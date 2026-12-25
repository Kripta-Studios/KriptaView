/* SPDX-License-Identifier: AGPL-3.0-only */
/* La pantalla que se ve sin documento: los recientes, con su portada y por dónde se iban, y «Abrir PDF» siempre a mano.
 * La lista, las portadas y si los ficheros siguen en su sitio se leen fuera del hilo de GTK. */
#include "lector.h"
#include <glib/gstdio.h>
#include <math.h>
#include <string.h>

enum { ANCHO = 56, ALTO = 74, COLUMNA = 320 };

static GtkWidget *etiqueta(const char *s, const char *estilo, bool suave) {
    GtkWidget *w = gtk_label_new(s);
    dar_clase(w, estilo);
    if (suave) dar_clase(w, "kv-suave");
    return w;
}

char *hace_cuanto(gint64 fecha, gint64 ahora) {
    gint64 s = MAX(0, ahora-fecha);
    if (s < 60) return g_strdup(T("Ahora mismo"));
    if (s < 3600) {
        int n = (int)(s/60);
        return n == 1 ? g_strdup(T("hace 1 minuto")) : g_strdup_printf(T("hace %d minutos"), n);
    }
    if (s < 86400) {
        int n = (int)(s/3600);
        return n == 1 ? g_strdup(T("hace 1 hora")) : g_strdup_printf(T("hace %d horas"), n);
    }
    if (s < 7*86400) {
        int n = (int)(s/86400);
        return n == 1 ? g_strdup(T("ayer")) : g_strdup_printf(T("hace %d días"), n);
    }
    GDateTime *t = g_date_time_new_from_unix_local(fecha);
    char *r = t ? g_date_time_format(t, T("%d/%m/%Y")) : g_strdup("");
    if (t) g_date_time_unref(t);
    return r;
}

/* ==================== Aspecto ==================== */

static void marcar_aspecto(GtkWidget *b, ventana *v) {
    int a = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "aspecto"));
    g_object_set(b, "active", (int)aspecto_elegido(v) == a, NULL);
}

static void escoger_aspecto(GtkWidget *b, ventana *v) {
    cambiar_aspecto(v, (modo_interfaz)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "aspecto")));
}

GtkWidget *menu_aspecto(ventana *v) {
    const char *nombres[] = {T("Sistema"), T("Claro"), T("Oscuro")};
    GtkWidget *pop = gtk_popover_menu_new(), *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 6);
    dar_clase(caja, "kv-menu");
    gtk_container_add(GTK_CONTAINER(pop), caja);
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_model_button_new();
        g_object_set(b, "text", nombres[i], "role", GTK_BUTTON_ROLE_RADIO, NULL);
        g_object_set_data(G_OBJECT(b), "aspecto", GINT_TO_POINTER(i));
        g_signal_connect(b, "map", G_CALLBACK(marcar_aspecto), v);
        g_signal_connect(b, "clicked", G_CALLBACK(escoger_aspecto), v);
        gtk_container_add(GTK_CONTAINER(caja), b);
    }
    gtk_widget_show_all(caja);
    return pop;
}

/* ==================== Recientes ==================== */

typedef struct tarjeta {
    ventana *v;
    reciente *r;
    GtkWidget *fila, *portada, *detalle;
    cairo_surface_t *imagen;
} tarjeta;

static void soltar_tarjeta(gpointer datos) {
    tarjeta *t = datos;
    if (t->imagen) cairo_surface_destroy(t->imagen);
    soltar_reciente(t->r);
    g_free(t);
}

static void recorte(cairo_t *cr, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, w-r, r, r, -G_PI/2, 0);
    cairo_arc(cr, w-r, h-r, r, 0, G_PI/2);
    cairo_arc(cr, r, h-r, r, G_PI/2, G_PI);
    cairo_arc(cr, r, r, r, G_PI, 1.5*G_PI);
    cairo_close_path(cr);
}

static gboolean pintar_portada(GtkWidget *w, cairo_t *cr, tarjeta *t) {
    const GdkRGBA *hueco = color_kv(t->v, "superficie_mas_alta"), *borde = color_kv(t->v, "contorno");
    GdkRGBA tinta;
    gtk_style_context_get_color(gtk_widget_get_style_context(w), GTK_STATE_FLAG_NORMAL, &tinta);
    cairo_save(cr);
    recorte(cr, ANCHO, ALTO, 8);
    cairo_clip_preserve(cr);
    if (hueco) gdk_cairo_set_source_rgba(cr, hueco);
    else cairo_set_source_rgba(cr, tinta.red, tinta.green, tinta.blue, .1);
    cairo_fill(cr);
    if (t->imagen) {
        double iw = cairo_image_surface_get_width(t->imagen), ih = cairo_image_surface_get_height(t->imagen);
        double z = fmax(ANCHO/iw, ALTO/ih);
        cairo_translate(cr, (ANCHO-iw*z)/2, (ALTO-ih*z)/2);
        cairo_scale(cr, z, z);
        cairo_set_source_surface(cr, t->imagen, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
    } else {
        cairo_translate(cr, ANCHO/2.-14, ALTO/2.-14);
        if (borde) gdk_cairo_set_source_rgba(cr, borde);
        else cairo_set_source_rgba(cr, tinta.red, tinta.green, tinta.blue, .5);
        pintar_trazo(cr, "pagina", 28);
    }
    cairo_restore(cr);
    if (borde && t->imagen) {
        cairo_translate(cr, .5, .5);
        recorte(cr, ANCHO-1, ALTO-1, 8);
        gdk_cairo_set_source_rgba(cr, borde);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    return FALSE;
}

static void sin_lanzador(GObject *origen, GAsyncResult *r, gpointer datos) {
    ventana *v = datos;
    GError *error = NULL;
    GVariant *x = g_dbus_connection_call_finish(G_DBUS_CONNECTION(origen), r, &error);
    if (x) g_variant_unref(x);
    if (error && v->marco && v->carpeta) {
        /* Sin un gestor de ficheros que sepa señalar uno, basta con abrir la carpeta. */
        char *uri = g_filename_to_uri(v->carpeta, NULL, NULL);
        GError *otro = NULL;
        if (!uri || !gtk_show_uri_on_window(GTK_WINDOW(v->marco), uri, GDK_CURRENT_TIME, &otro))
            aviso(v, T("Ninguna aplicación puede abrirlo"));
        g_clear_error(&otro);
        g_free(uri);
    }
    g_clear_error(&error);
    dejar_ventana(v);
}

void ensenar_en_carpeta(ventana *v, const char *ruta) {
    g_free(v->carpeta);
    v->carpeta = g_path_get_dirname(ruta);
    GDBusConnection *bus = g_application_get_dbus_connection(g_application_get_default());
    char *uri = g_filename_to_uri(ruta, NULL, NULL);
    if (bus && uri) {
        const char *uris[] = {uri, NULL};
        v->refs++;
        g_dbus_connection_call(bus, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
            "org.freedesktop.FileManager1", "ShowItems", g_variant_new("(^ass)", uris, ""), NULL,
            G_DBUS_CALL_FLAGS_NONE, 5000, NULL, sin_lanzador, v);
    } else aviso(v, T("Ninguna aplicación puede abrirlo"));
    g_free(uri);
}

static void ver_vacio(ventana *v) {
    GList *hijos = gtk_container_get_children(GTK_CONTAINER(v->recientes));
    gtk_widget_set_visible(v->vacio, !hijos);
    gtk_widget_set_visible(v->recientes, hijos != NULL);
    g_list_free(hijos);
}

static gboolean retirar_fila(gpointer datos) {
    GtkWidget *fila = datos;
    if (!gtk_widget_get_parent(fila)) return G_SOURCE_REMOVE;
    const tarjeta *t = g_object_get_data(G_OBJECT(fila), "tarjeta");
    ventana *v = t->v;
    int i = gtk_flow_box_child_get_index(GTK_FLOW_BOX_CHILD(fila));
    gtk_widget_destroy(fila);
    ver_vacio(v);
    GtkFlowBox *caja = GTK_FLOW_BOX(v->recientes);
    GtkFlowBoxChild *otra = gtk_flow_box_get_child_at_index(caja, i);
    if (!otra && i > 0) otra = gtk_flow_box_get_child_at_index(caja, i-1);
    if (otra) gtk_widget_grab_focus(GTK_WIDGET(otra));
    return G_SOURCE_REMOVE;
}

static guint quitados; /* si se quita uno mientras se lee la lista, hay que volver a leerla */

static void quitar(GtkWidget *b, tarjeta *t) {
    (void)b;
    ventana *v = t->v;
    quitados++;
    quitar_reciente(t->r->ruta);
    char *uri = g_filename_to_uri(t->r->ruta, NULL, NULL);
    GtkRecentManager *m = gtk_recent_manager_get_default();
    GtkRecentInfo *info = uri ? gtk_recent_manager_lookup_item(m, uri, NULL) : NULL;
    if (info) {
        /* De la lista del escritorio solo se quita lo que no haya abierto también otra aplicación. */
        gsize n = 0;
        char **aplicaciones = gtk_recent_info_get_applications(info, &n);
        if (n == 1 && !strcmp(aplicaciones[0], "KriptaView")) gtk_recent_manager_remove_item(m, uri, NULL);
        g_strfreev(aplicaciones);
        gtk_recent_info_unref(info);
    }
    g_free(uri);
    /* El menú que se está pulsando cuelga de la fila: se quita cuando ya se haya cerrado. */
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, retirar_fila, g_object_ref(t->fila), g_object_unref);
    en_los_inicios(v, cargar_recientes);
    anunciar(v->marco, T("Quitado de recientes"));
}

static void ensenar(GtkWidget *b, tarjeta *t) {
    (void)b;
    ensenar_en_carpeta(t->v, t->r->ruta);
}

static void abrir_tarjeta(GtkFlowBox *caja, GtkFlowBoxChild *fila, ventana *v) {
    (void)caja;
    const tarjeta *t = g_object_get_data(G_OBJECT(fila), "tarjeta");
    if (t) abrir(v, t->r->ruta, NULL);
}

static gboolean menu_con_boton(GtkWidget *w, GdkEventButton *e, GtkWidget *mas) {
    (void)w;
    if (e->type != GDK_BUTTON_PRESS || e->button != 3) return FALSE;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(mas), TRUE);
    return TRUE;
}

static gboolean menu_con_tecla(GtkWidget *w, GdkEventKey *e, GtkWidget *mas) {
    if (e->keyval == GDK_KEY_Menu || (e->keyval == GDK_KEY_F10 && (e->state & GDK_SHIFT_MASK))) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(mas), TRUE);
        return TRUE;
    }
    if (e->keyval == GDK_KEY_Delete && gtk_widget_has_focus(w)) {
        quitar(NULL, g_object_get_data(G_OBJECT(w), "tarjeta"));
        return TRUE;
    }
    return FALSE;
}

static GtkWidget *entrada_menu(const char *nombre, GCallback fn, tarjeta *t) {
    GtkWidget *b = gtk_model_button_new();
    g_object_set(b, "text", nombre, NULL);
    g_signal_connect(b, "clicked", fn, t);
    return b;
}

static GtkWidget *hacer_tarjeta(ventana *v, const reciente *r, gint64 ahora) {
    tarjeta *t = g_new0(tarjeta, 1);
    t->v = v;
    t->r = g_new(reciente, 1);
    *t->r = *r;
    t->r->ruta = g_strdup(r->ruta);
    t->r->nombre = g_strdup(r->nombre);
    GtkWidget *hijo = t->fila = gtk_flow_box_child_new();
    g_object_set_data_full(G_OBJECT(hijo), "tarjeta", t, soltar_tarjeta);
    GtkWidget *toque = gtk_event_box_new(), *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(toque), FALSE);
    gtk_container_add(GTK_CONTAINER(hijo), toque);
    gtk_container_add(GTK_CONTAINER(toque), fila);
    gtk_widget_set_size_request(fila, COLUMNA-40, -1);
    t->portada = gtk_drawing_area_new();
    gtk_widget_set_has_window(t->portada, FALSE);
    gtk_widget_set_size_request(t->portada, ANCHO, ALTO);
    gtk_widget_set_valign(t->portada, GTK_ALIGN_CENTER);
    g_signal_connect(t->portada, "draw", G_CALLBACK(pintar_portada), t);
    gtk_box_pack_start(GTK_BOX(fila), t->portada, FALSE, FALSE, 0);
    GtkWidget *textos = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_valign(textos, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(fila), textos, TRUE, TRUE, 0);
    GtkWidget *nombre = etiqueta(r->nombre, "kv-nombre", false);
    gtk_label_set_xalign(GTK_LABEL(nombre), 0);
    gtk_label_set_line_wrap(GTK_LABEL(nombre), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(nombre), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_lines(GTK_LABEL(nombre), 2);
    gtk_label_set_ellipsize(GTK_LABEL(nombre), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_width_chars(GTK_LABEL(nombre), 12);
    gtk_container_add(GTK_CONTAINER(textos), nombre);
    char *cuando = hace_cuanto(r->fecha, ahora);
    char *sitio = r->paginas > 0 ? g_strdup_printf(T("Página %d de %d"), MIN(r->pagina, r->paginas-1)+1, r->paginas) : NULL;
    char *detalle = sitio ? g_strdup_printf("%s · %s", sitio, cuando) : g_strdup(cuando);
    t->detalle = etiqueta(detalle, "kv-detalle", true);
    gtk_label_set_xalign(GTK_LABEL(t->detalle), 0);
    gtk_label_set_ellipsize(GTK_LABEL(t->detalle), PANGO_ELLIPSIZE_END);
    gtk_container_add(GTK_CONTAINER(textos), t->detalle);
    if (r->paginas > 0) {
        GtkWidget *avance = gtk_progress_bar_new();
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(avance), r->paginas == 1 ? 1. : MIN(1., (double)r->pagina/(r->paginas-1)));
        gtk_widget_set_margin_top(avance, 4);
        nombre_accesible(avance, sitio);
        gtk_container_add(GTK_CONTAINER(textos), avance);
    }
    char *ayuda = g_filename_display_name(r->ruta);
    gtk_widget_set_tooltip_text(toque, ayuda);
    char *leido = g_strdup_printf("%s. %s", r->nombre, detalle);
    nombre_accesible(hijo, leido);
    GtkWidget *mas = gtk_menu_button_new(), *flecha = gtk_bin_get_child(GTK_BIN(mas));
    if (flecha) gtk_container_remove(GTK_CONTAINER(mas), flecha);
    gtk_container_add(GTK_CONTAINER(mas), icono("mas", 24));
    gtk_button_set_relief(GTK_BUTTON(mas), GTK_RELIEF_NONE);
    dar_clase(mas, "kv-plano");
    gtk_widget_set_valign(mas, GTK_ALIGN_CENTER);
    char *opciones = g_strdup_printf("%s: %s", T("Más opciones"), r->nombre);
    nombre_accesible(mas, opciones);
    gtk_widget_set_tooltip_text(mas, T("Más opciones"));
    GtkWidget *pop = gtk_popover_menu_new(), *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 6);
    dar_clase(caja, "kv-menu");
    gtk_container_add(GTK_CONTAINER(pop), caja);
    gtk_container_add(GTK_CONTAINER(caja), entrada_menu(T("Mostrar en la carpeta"), G_CALLBACK(ensenar), t));
    gtk_container_add(GTK_CONTAINER(caja), entrada_menu(T("Quitar de recientes"), G_CALLBACK(quitar), t));
    gtk_widget_show_all(caja);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(mas), pop);
    gtk_box_pack_end(GTK_BOX(fila), mas, FALSE, FALSE, 0);
    g_signal_connect(toque, "button-press-event", G_CALLBACK(menu_con_boton), mas);
    g_signal_connect(hijo, "key-press-event", G_CALLBACK(menu_con_tecla), mas);
    g_free(opciones);
    g_free(leido);
    g_free(ayuda);
    g_free(detalle);
    g_free(sitio);
    g_free(cuando);
    return hijo;
}

/* Lo que tarda se hace después de enseñar las filas: las portadas y si cada fichero sigue ahí. */
typedef struct cosecha {
    guint vez, quitados;
    bool hereda;
    GPtrArray *lista;
    cairo_surface_t **portadas;
    bool *ausente;
} cosecha;

static void soltar_cosecha(gpointer datos) {
    cosecha *c = datos;
    for (guint i = 0; c->portadas && i < c->lista->len; i++)
        if (c->portadas[i]) cairo_surface_destroy(c->portadas[i]);
    g_free(c->portadas);
    g_free(c->ausente);
    if (c->lista) g_ptr_array_unref(c->lista);
    g_free(c);
}

static void leer_lista(documento *d, gpointer datos) {
    (void)d;
    cosecha *c = datos;
    c->hereda = falta_heredar();
    c->lista = recientes_visibles();
}

static void leer_portadas(documento *d, gpointer datos) {
    (void)d;
    cosecha *c = datos;
    if (!c->lista) c->lista = recientes_visibles();
    c->portadas = g_new0(cairo_surface_t *, c->lista->len+1);
    c->ausente = g_new0(bool, c->lista->len+1);
    for (guint i = 0; i < c->lista->len; i++) {
        const reciente *r = g_ptr_array_index(c->lista, i);
        c->ausente[i] = !g_file_test(r->ruta, G_FILE_TEST_EXISTS);
        char *ruta = ruta_portada(r->ruta);
        cairo_surface_t *s = cairo_image_surface_create_from_png(ruta);
        if (cairo_surface_status(s) == CAIRO_STATUS_SUCCESS && cairo_image_surface_get_width(s) > 0) c->portadas[i] = s;
        else cairo_surface_destroy(s);
        g_free(ruta);
    }
}

static void poner_portadas(ventana *v, documento *d, gpointer datos) {
    (void)d;
    cosecha *c = datos;
    if (c->vez != v->relleno) return;
    GList *hijos = gtk_container_get_children(GTK_CONTAINER(v->recientes));
    for (GList *l = hijos; l; l = l->next) {
        tarjeta *t = g_object_get_data(G_OBJECT(l->data), "tarjeta");
        for (guint i = 0; t && i < c->lista->len; i++) {
            const reciente *r = g_ptr_array_index(c->lista, i);
            if (strcmp(r->ruta, t->r->ruta)) continue;
            if (c->portadas[i]) {
                if (t->imagen) cairo_surface_destroy(t->imagen);
                t->imagen = g_steal_pointer(&c->portadas[i]);
            }
            if (c->ausente[i]) {
                dar_clase(t->fila, "kv-ausente");
                gtk_label_set_text(GTK_LABEL(t->detalle), T("El fichero ya no está en su sitio"));
                char *leido = g_strdup_printf("%s. %s", r->nombre, T("El fichero ya no está en su sitio"));
                nombre_accesible(t->fila, leido);
                g_free(leido);
            }
            gtk_widget_queue_draw(t->portada);
            break;
        }
    }
    g_list_free(hijos);
}

/* Solo las portadas: la lista y el foco se quedan como están. */
void refrescar_portadas(ventana *v) {
    cosecha *c = g_new0(cosecha, 1);
    c->vez = v->relleno;
    tarea_previa(v, NULL, c, leer_portadas, poner_portadas, soltar_cosecha);
}

static void poner_lista(ventana *v, documento *d, gpointer datos) {
    (void)d;
    cosecha *c = datos;
    if (c->hereda) heredar_escritorio();
    if (c->vez != v->relleno) return;
    if (c->hereda || c->quitados != quitados) { cargar_recientes(v); return; }
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
    bool tenia = foco && gtk_widget_is_ancestor(foco, v->recientes);
    /* El foco sigue en el mismo documento, aunque haya cambiado de sitio en la lista. */
    GtkWidget *suya = !tenia ? NULL : GTK_IS_FLOW_BOX_CHILD(foco) ? foco : gtk_widget_get_ancestor(foco, GTK_TYPE_FLOW_BOX_CHILD);
    const tarjeta *elegida = suya ? g_object_get_data(G_OBJECT(suya), "tarjeta") : NULL;
    char *ruta = elegida ? g_strdup(elegida->r->ruta) : NULL;
    GtkWidget *a_la_que = NULL;
    GList *viejas = gtk_container_get_children(GTK_CONTAINER(v->recientes));
    for (GList *l = viejas; l; l = l->next) gtk_widget_destroy(l->data);
    g_list_free(viejas);
    gint64 ahora = g_get_real_time()/G_USEC_PER_SEC;
    for (guint i = 0; i < c->lista->len; i++) {
        GtkWidget *w = hacer_tarjeta(v, g_ptr_array_index(c->lista, i), ahora);
        gtk_widget_show_all(w);
        tema_parte(v, w);
        gtk_container_add(GTK_CONTAINER(v->recientes), w);
        if (!i || !g_strcmp0(ruta, ((const reciente *)g_ptr_array_index(c->lista, i))->ruta)) a_la_que = w;
    }
    g_free(ruta);
    ver_vacio(v);
    if (a_la_que && (tenia || !foco)) gtk_widget_grab_focus(a_la_que);
    cosecha *sigue = g_new0(cosecha, 1);
    sigue->vez = c->vez;
    sigue->lista = g_steal_pointer(&c->lista);
    tarea_previa(v, NULL, sigue, leer_portadas, poner_portadas, soltar_cosecha);
}

/* La 1.0 solo dejaba rastro en la lista de recientes del escritorio. */
void heredar_escritorio(void) {
    if (!falta_heredar()) return;
    GPtrArray *a = g_ptr_array_new_with_free_func(soltar_reciente);
    GList *items = gtk_recent_manager_get_items(gtk_recent_manager_get_default());
    for (GList *l = items; l; l = l->next) {
        GtkRecentInfo *info = l->data;
        char *ruta = gtk_recent_info_is_local(info) && gtk_recent_info_has_application(info, "KriptaView") ?
                     g_filename_from_uri(gtk_recent_info_get_uri(info), NULL, NULL) : NULL;
        if (!ruta) continue;
        reciente *r = g_new0(reciente, 1);
        r->ruta = ruta;
        r->nombre = g_filename_display_basename(ruta);
        r->fecha = gtk_recent_info_get_modified(info);
        r->ajuste = KV_AJUSTE_AUTO;
        r->visible = true;
        guint i = 0;
        while (i < a->len && ((reciente *)g_ptr_array_index(a, i))->fecha >= r->fecha) i++;
        g_ptr_array_insert(a, (int)i, r);
    }
    g_list_free_full(items, (GDestroyNotify)gtk_recent_info_unref);
    heredar_recientes(a);
    g_ptr_array_unref(a);
}

void cargar_recientes(ventana *v) {
    cosecha *c = g_new0(cosecha, 1);
    c->vez = ++v->relleno;
    c->quitados = quitados;
    tarea(v, NULL, c, leer_lista, poner_lista, soltar_cosecha);
}

/* ==================== Pantallas ==================== */

static gboolean pintar_dibujo(GtkWidget *w, cairo_t *cr, ventana *v) {
    const GdkRGBA *c = color_kv(v, "contorno");
    GdkRGBA tinta;
    gtk_style_context_get_color(gtk_widget_get_style_context(w), GTK_STATE_FLAG_NORMAL, &tinta);
    tinta.alpha = .4;
    gdk_cairo_set_source_rgba(cr, c ? c : &tinta);
    pintar_emblema(cr, 160);
    return FALSE;
}

GtkWidget *pantalla_inicio(ventana *v) {
    GtkWidget *encima = gtk_overlay_new(), *scroll = gtk_scrolled_window_new(NULL, NULL);
    dar_clase(scroll, "kv-inicio");
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(encima), scroll);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(scroll), caja);
    v->recientes = gtk_flow_box_new();
    dar_clase(v->recientes, "kv-recientes");
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(v->recientes), TRUE);
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(v->recientes), GTK_SELECTION_NONE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(v->recientes), 6);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(v->recientes), 8);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(v->recientes), 4);
    gtk_widget_set_valign(v->recientes, GTK_ALIGN_START);
    gtk_widget_set_margin_start(v->recientes, 10);
    gtk_widget_set_margin_end(v->recientes, 10);
    gtk_widget_set_margin_top(v->recientes, 8);
    gtk_widget_set_margin_bottom(v->recientes, 96); /* que «Abrir PDF» no tape la última fila */
    nombre_accesible(v->recientes, T("Recientes"));
    g_signal_connect(v->recientes, "child-activated", G_CALLBACK(abrir_tarjeta), v);
    gtk_container_add(GTK_CONTAINER(caja), v->recientes);
    GtkWidget *vacio = v->vacio = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_valign(vacio, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(vacio, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(caja), vacio, TRUE, TRUE, 24);
    GtkWidget *dibujo = gtk_drawing_area_new();
    gtk_widget_set_has_window(dibujo, FALSE);
    gtk_widget_set_size_request(dibujo, 160, 160);
    gtk_widget_set_halign(dibujo, GTK_ALIGN_CENTER);
    g_signal_connect(dibujo, "draw", G_CALLBACK(pintar_dibujo), v);
    gtk_container_add(GTK_CONTAINER(vacio), dibujo);
    gtk_container_add(GTK_CONTAINER(vacio), etiqueta(T("Aún no hay nada"), "kv-aviso-grande", false));
    GtkWidget *texto_vacio = etiqueta(T("Aquí aparecerán los documentos que abras, por la página en la que los dejaste."),
                                      "kv-parrafo", true);
    gtk_label_set_line_wrap(GTK_LABEL(texto_vacio), TRUE);
    gtk_label_set_justify(GTK_LABEL(texto_vacio), GTK_JUSTIFY_CENTER);
    gtk_label_set_max_width_chars(GTK_LABEL(texto_vacio), 38);
    gtk_container_add(GTK_CONTAINER(vacio), texto_vacio);
    gtk_widget_show_all(caja);
    gtk_widget_hide(v->recientes);
    gtk_widget_hide(vacio);
    gtk_widget_set_no_show_all(v->recientes, TRUE);
    gtk_widget_set_no_show_all(vacio, TRUE);
    GtkWidget *b = boton_accion(v, "abrir", T("Abrir PDF"), T("Abrir PDF (Ctrl+O)"), "abrir");
    dar_clase(b, "kv-abrir");
    gtk_widget_set_halign(b, GTK_ALIGN_END);
    gtk_widget_set_valign(b, GTK_ALIGN_END);
    gtk_widget_set_margin_end(b, 24);
    gtk_widget_set_margin_bottom(b, 24);
    gtk_overlay_add_overlay(GTK_OVERLAY(encima), b);
    return encima;
}

GtkWidget *pantalla_error(ventana *v) {
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL), *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    dar_clase(scroll, "kv-inicio");
    gtk_container_add(GTK_CONTAINER(scroll), caja);
    gtk_widget_set_halign(caja, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(caja, GTK_ALIGN_CENTER);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 24);
    gtk_container_add(GTK_CONTAINER(caja), etiqueta(T("No se puede abrir el documento"), "kv-aviso-grande", false));
    v->motivo = etiqueta(NULL, "kv-parrafo", true);
    gtk_label_set_line_wrap(GTK_LABEL(v->motivo), TRUE);
    gtk_label_set_justify(GTK_LABEL(v->motivo), GTK_JUSTIFY_CENTER);
    gtk_label_set_max_width_chars(GTK_LABEL(v->motivo), 48);
    gtk_container_add(GTK_CONTAINER(caja), v->motivo);
    GtkWidget *b = boton_accion(v, "abrir", T("Abrir otro documento"), T("Abrir otro documento (Ctrl+O)"), "abrir");
    dar_clase(b, "kv-abrir");
    gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
    gtk_container_add(GTK_CONTAINER(caja), b);
    return scroll;
}

static void ver_barras(ventana *v, bool con_documento) {
    GtkStyleContext *c = gtk_widget_get_style_context(v->marco);
    if (con_documento) gtk_style_context_remove_class(c, "kv-en-inicio");
    else gtk_style_context_add_class(c, "kv-en-inicio");
    gtk_widget_set_visible(v->rotulo, !con_documento);
    gtk_widget_set_visible(v->boton_aspecto, !con_documento);
    gtk_widget_set_visible(v->acerca, !con_documento);
    gtk_widget_set_visible(v->salir, con_documento);
    gtk_widget_set_visible(v->titulo, con_documento);
    gtk_widget_set_visible(v->marcador, con_documento);
    gtk_widget_set_visible(v->lupa, con_documento);
    gtk_widget_set_visible(v->menu, con_documento);
    gtk_widget_set_sensitive(v->menu, con_documento);
    if (con_documento) return;
    gtk_widget_hide(v->guardar);
    gtk_widget_hide(v->boton_firmas);
    gtk_widget_hide(v->notas.alternar);
}

void ver_documento(ventana *v) {
    ver_barras(v, true);
    gtk_stack_set_visible_child_name(GTK_STACK(v->pila), "documento");
}

void ver_inicio(ventana *v) {
    v->barra_oculta = false;
    gtk_widget_show(v->barra);
    gtk_window_set_title(GTK_WINDOW(v->marco), "KriptaView");
    ver_barras(v, false);
    gtk_stack_set_visible_child_name(GTK_STACK(v->pila), "inicio");
}

void mostrar_inicio(ventana *v) {
    if (v->doc) return;
    if (v->completa) activar(v, "completa");
    ver_inicio(v);
    cargar_recientes(v);
}

static ventana *en_inicio(gpointer marco) {
    ventana *v = g_object_get_data(G_OBJECT(marco), "kv-ventana");
    return v && !v->doc && !g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(v->pila)), "inicio") ? v : NULL;
}

/* La lista es de todas las ventanas: lo que cambia en una se ve en las demás que estén en el inicio. */
void en_los_inicios(const ventana *menos, void (*hacer)(ventana *)) {
    GApplication *app = g_application_get_default();
    for (GList *l = app ? gtk_application_get_windows(GTK_APPLICATION(app)) : NULL; l; l = l->next) {
        ventana *v = en_inicio(l->data);
        if (v && v != menos) hacer(v);
    }
}

/* Una ventana en el inicio que no esté abriendo nada ni preguntando la contraseña o qué abrir. */
ventana *inicio_libre(GtkApplication *app) {
    GList *todas = gtk_window_list_toplevels();
    ventana *libre = NULL;
    for (GList *l = gtk_application_get_windows(app); l && !libre; l = l->next) {
        ventana *v = en_inicio(l->data);
        if (!v || gtk_widget_get_visible(v->espera)) continue;
        bool pregunta = false;
        for (GList *p = todas; p; p = p->next)
            pregunta |= gtk_window_get_modal(p->data) && gtk_widget_get_visible(p->data) &&
                        gtk_window_get_transient_for(p->data) == l->data;
        if (!pregunta) libre = v;
    }
    g_list_free(todas);
    return libre;
}

/* Con un documento a la vista, el error se cuenta en un aviso y el documento sigue. Sin él, ocupa la ventana. */
void mostrar_error(ventana *v, const char *razon) {
    if (v->doc) { aviso(v, razon); return; }
    ver_barras(v, false);
    gtk_widget_show(v->salir);
    gtk_label_set_text(GTK_LABEL(v->motivo), razon);
    gtk_stack_set_visible_child_name(GTK_STACK(v->pila), "error");
    char *leido = g_strdup_printf("%s. %s", T("No se puede abrir el documento"), razon);
    anunciar(v->marco, leido);
    g_free(leido);
}

void volver_al_inicio(ventana *v) {
    v->abrir_id++; /* lo que se esté abriendo ya no interesa */
    gtk_widget_hide(v->espera);
    if (!v->doc) { mostrar_inicio(v); return; }
    if (v->presentacion) presentar(v, false);
    cerrar_hoja(v);
    gtk_widget_hide(v->aviso);
    gtk_window_set_focus(GTK_WINDOW(v->marco), NULL);
    desconectar(v);
    en_los_inicios(v, cargar_recientes);
    mostrar_inicio(v);
}
