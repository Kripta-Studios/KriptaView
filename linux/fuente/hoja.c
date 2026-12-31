/* SPDX-License-Identifier: AGPL-3.0-only */
/* El panel que sube desde abajo, como en el teléfono: ajustes de lectura, propiedades y acerca de. Detrás se sigue viendo
 * la página, con los cambios en el acto. Se cierra con Esc, pulsando fuera o con su botón. El foco no sale de él. */
#include "lector.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { ANCHO = 640 };

static GtkWidget *rotulo(const char *s, const char *estilo) {
    GtkWidget *w = gtk_label_new(s);
    dar_clase(w, estilo);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    return w;
}

static gboolean colocar(GtkOverlay *encima, GtkWidget *w, GdkRectangle *r, ventana *v) {
    if (w != v->hoja_abajo) return FALSE;
    int ancho = gtk_widget_get_allocated_width(GTK_WIDGET(encima)), alto = gtk_widget_get_allocated_height(GTK_WIDGET(encima));
    int minimo, natural;
    gtk_widget_get_preferred_width(w, &minimo, NULL);
    r->width = MIN(ancho, MAX(minimo, MIN(ANCHO, ancho-16)));
    gtk_widget_get_preferred_height_for_width(w, r->width, &minimo, &natural);
    r->height = MIN(natural, MAX(minimo, (int)(alto*.9)));
    r->x = (ancho-r->width)/2;
    r->y = alto-r->height;
    return TRUE;
}

static void vaciar(ventana *v) {
    GtkWidget *hijo = gtk_bin_get_child(GTK_BIN(v->hoja_abajo));
    if (hijo) gtk_widget_destroy(hijo);
    gtk_widget_hide(v->hoja_abajo);
    gtk_widget_hide(v->velo);
}

static gboolean retirar(gpointer datos) {
    ventana *v = datos;
    v->retirar_hoja = 0;
    vaciar(v);
    return G_SOURCE_REMOVE;
}

/* El velo dice si está abierta: el panel tarda un momento en empezar a subir. */
void cerrar_hoja(ventana *v) {
    if (!v->marco || !gtk_widget_get_visible(v->velo)) return;
    gtk_revealer_set_transition_duration(GTK_REVEALER(v->hoja_abajo), 200);
    gtk_revealer_set_reveal_child(GTK_REVEALER(v->hoja_abajo), FALSE);
    gtk_widget_hide(v->velo);
    if (!v->retirar_hoja) v->retirar_hoja = g_timeout_add(230, retirar, v);
    GtkWidget *foco = v->foco_antes;
    if (foco) g_object_remove_weak_pointer(G_OBJECT(foco), (gpointer *)&v->foco_antes);
    v->foco_antes = NULL;
    if (foco && gtk_widget_get_mapped(foco) && gtk_widget_is_sensitive(foco)) gtk_widget_grab_focus(foco);
    else if (v->doc) gtk_widget_grab_focus(v->hoja);
}

static gboolean pulsar_fuera(GtkWidget *w, GdkEventButton *e, ventana *v) {
    (void)w;
    if (e->type == GDK_BUTTON_PRESS) cerrar_hoja(v);
    return TRUE;
}

static gboolean parar(GtkWidget *w, GdkEvent *e, gpointer datos) {
    (void)w; (void)e; (void)datos;
    return TRUE;
}

static void pulsar_cerrar(GtkButton *b, ventana *v) {
    (void)b;
    cerrar_hoja(v);
}

/* Tab no sale del panel mientras está abierto. */
bool tecla_hoja(ventana *v, guint k, bool may) {
    if (!gtk_widget_get_visible(v->velo)) return false;
    if (k == GDK_KEY_Escape) { cerrar_hoja(v); return true; }
    if (k != GDK_KEY_Tab && k != GDK_KEY_ISO_Left_Tab && k != GDK_KEY_KP_Tab) return false;
    GtkDirectionType d = may || k == GDK_KEY_ISO_Left_Tab ? GTK_DIR_TAB_BACKWARD : GTK_DIR_TAB_FORWARD;
    if (!gtk_widget_child_focus(v->hoja_abajo, d)) {
        gtk_window_set_focus(GTK_WINDOW(v->marco), NULL);
        gtk_widget_child_focus(v->hoja_abajo, d);
    }
    return true;
}

static gboolean subir(gpointer datos) {
    ventana *v = datos;
    if (v->marco && gtk_widget_get_visible(v->velo)) {
        gtk_revealer_set_transition_duration(GTK_REVEALER(v->hoja_abajo), 320);
        gtk_revealer_set_reveal_child(GTK_REVEALER(v->hoja_abajo), TRUE);
    }
    return G_SOURCE_REMOVE;
}

/* Da la caja en la que poner el contenido. Quien llama lo enseña con gtk_widget_show_all y tema_parte. */
GtkWidget *abrir_hoja(ventana *v, const char *titulo) {
    if (v->retirar_hoja) { g_source_remove(v->retirar_hoja); v->retirar_hoja = 0; }
    GtkWidget *foco = v->foco_antes ? NULL : gtk_window_get_focus(GTK_WINDOW(v->marco));
    if (foco && gtk_widget_is_ancestor(foco, v->hoja_abajo)) foco = NULL;
    vaciar(v);
    if (foco) {
        v->foco_antes = foco;
        g_object_add_weak_pointer(G_OBJECT(foco), (gpointer *)&v->foco_antes);
    }
    GtkWidget *fondo = gtk_event_box_new(), *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    dar_clase(fondo, "kv-hoja");
    gtk_container_add(GTK_CONTAINER(fondo), caja);
    gtk_container_add(GTK_CONTAINER(v->hoja_abajo), fondo);
    AtkObject *accesible = gtk_widget_get_accessible(fondo);
    atk_object_set_role(accesible, ATK_ROLE_DIALOG);
    nombre_accesible(fondo, titulo);
    g_signal_connect(fondo, "button-press-event", G_CALLBACK(parar), NULL);
    GtkWidget *asa = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    dar_clase(asa, "kv-asa");
    gtk_widget_set_halign(asa, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(asa, 12);
    gtk_box_pack_start(GTK_BOX(caja), asa, FALSE, FALSE, 0);
    GtkWidget *arriba = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(arriba, 28);
    gtk_widget_set_margin_end(arriba, 16);
    gtk_widget_set_margin_top(arriba, 4);
    GtkWidget *t = rotulo(titulo, "kv-aviso-grande");
    atk_object_set_role(gtk_widget_get_accessible(t), ATK_ROLE_HEADING);
    gtk_box_pack_start(GTK_BOX(arriba), t, TRUE, TRUE, 0);
    GtkWidget *cerrar = gtk_button_new();
    gtk_container_add(GTK_CONTAINER(cerrar), icono("cerrar", 22));
    gtk_button_set_relief(GTK_BUTTON(cerrar), GTK_RELIEF_NONE);
    dar_clase(cerrar, "kv-plano");
    nombre_accesible(cerrar, T("Cerrar el panel"));
    gtk_widget_set_tooltip_text(cerrar, T("Cerrar el panel (Esc)"));
    g_signal_connect(cerrar, "clicked", G_CALLBACK(pulsar_cerrar), v);
    gtk_box_pack_end(GTK_BOX(arriba), cerrar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(caja), arriba, FALSE, FALSE, 0);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL), *dentro = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 120);
    gtk_widget_set_margin_start(dentro, 28);
    gtk_widget_set_margin_end(dentro, 28);
    gtk_widget_set_margin_bottom(dentro, 20);
    gtk_container_add(GTK_CONTAINER(scroll), dentro);
    gtk_box_pack_start(GTK_BOX(caja), scroll, TRUE, TRUE, 0);
    gtk_widget_show_all(fondo);
    gtk_widget_show(v->velo);
    gtk_widget_show(v->hoja_abajo);
    /* Ya enseñado y con su contenido, para que suba desde el borde y no aparezca de golpe. */
    v->refs++;
    g_idle_add_full(G_PRIORITY_HIGH_IDLE+30, subir, v, (GDestroyNotify)dejar_ventana);
    gtk_widget_grab_focus(cerrar);
    return dentro;
}

void instalar_hoja(ventana *v, GtkOverlay *encima) {
    v->velo = gtk_event_box_new();
    dar_clase(v->velo, "kv-velo");
    gtk_widget_set_no_show_all(v->velo, TRUE);
    gtk_widget_add_events(v->velo, GDK_BUTTON_PRESS_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    g_signal_connect(v->velo, "button-press-event", G_CALLBACK(pulsar_fuera), v);
    g_signal_connect(v->velo, "scroll-event", G_CALLBACK(parar), NULL);
    gtk_overlay_add_overlay(encima, v->velo);
    v->hoja_abajo = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(v->hoja_abajo), GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
    gtk_widget_set_no_show_all(v->hoja_abajo, TRUE);
    gtk_overlay_add_overlay(encima, v->hoja_abajo);
    g_signal_connect(encima, "get-child-position", G_CALLBACK(colocar), v);
}

/* ==================== Piezas ==================== */

static void apartado(GtkWidget *caja, const char *s) {
    GtkWidget *w = rotulo(s, "kv-seccion");
    atk_object_set_role(gtk_widget_get_accessible(w), ATK_ROLE_HEADING);
    gtk_widget_set_margin_start(w, 4);
    gtk_widget_set_margin_top(w, 14);
    gtk_widget_set_margin_bottom(w, 8);
    gtk_container_add(GTK_CONTAINER(caja), w);
}

typedef void (*elegir_fn)(ventana *v, int cual);

static void al_elegir(GtkToggleButton *b, ventana *v) {
    if (!gtk_toggle_button_get_active(b)) return;
    elegir_fn fn = (elegir_fn)G_CALLBACK(g_object_get_data(G_OBJECT(b), "elegir"));
    fn(v, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "cual")));
}

static void selector(ventana *v, GtkWidget *caja, const char *nombre, const char *const *textos, const char *const *iconos,
                     int n, int elegido, elegir_fn fn) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *primero = NULL;
    dar_clase(fila, GTK_STYLE_CLASS_LINKED);
    dar_clase(fila, "kv-selector");
    gtk_box_set_homogeneous(GTK_BOX(fila), TRUE);
    nombre_accesible(fila, nombre);
    for (int i = 0; i < n; i++) {
        GtkWidget *b = gtk_radio_button_new_from_widget(primero ? GTK_RADIO_BUTTON(primero) : NULL);
        if (!primero) primero = b;
        gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(b), FALSE);
        GtkWidget *dentro = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2), *t = gtk_label_new(textos[i]);
        gtk_widget_set_halign(dentro, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(dentro, GTK_ALIGN_CENTER);
        gtk_label_set_ellipsize(GTK_LABEL(t), PANGO_ELLIPSIZE_END);
        if (iconos) gtk_container_add(GTK_CONTAINER(dentro), icono(iconos[i], 22));
        gtk_container_add(GTK_CONTAINER(dentro), t);
        gtk_container_add(GTK_CONTAINER(b), dentro);
        nombre_accesible(b, textos[i]);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), i == elegido);
        g_object_set_data(G_OBJECT(b), "cual", GINT_TO_POINTER(i));
        g_object_set_data(G_OBJECT(b), "elegir", (gpointer)G_CALLBACK(fn));
        gtk_container_add(GTK_CONTAINER(fila), b);
    }
    GList *hijos = gtk_container_get_children(GTK_CONTAINER(fila));
    for (GList *l = hijos; l; l = l->next) g_signal_connect(l->data, "toggled", G_CALLBACK(al_elegir), v);
    g_list_free(hijos);
    gtk_container_add(GTK_CONTAINER(caja), fila);
}

static GtkWidget *interruptor(ventana *v, GtkWidget *caja, const char *nombre, bool si, GCallback fn) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *t = rotulo(nombre, "kv-parrafo"), *s = gtk_switch_new();
    gtk_widget_set_size_request(fila, -1, 48);
    gtk_widget_set_margin_start(fila, 4);
    gtk_widget_set_margin_end(fila, 4);
    gtk_label_set_line_wrap(GTK_LABEL(t), TRUE);
    gtk_switch_set_active(GTK_SWITCH(s), si);
    gtk_widget_set_valign(s, GTK_ALIGN_CENTER);
    nombre_accesible(s, nombre);
    g_signal_connect(s, "notify::active", fn, v);
    gtk_box_pack_start(GTK_BOX(fila), t, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(fila), s, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(caja), fila);
    return s;
}

static GtkWidget *fila_pulsable(GtkWidget *caja, const char *nombre, const char *dibujo) {
    GtkWidget *b = gtk_button_new(), *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(fila), rotulo(nombre, "kv-parrafo"), TRUE, TRUE, 0);
    if (dibujo) gtk_box_pack_end(GTK_BOX(fila), icono(dibujo, 24), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(b), fila);
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    dar_clase(b, "kv-plano");
    dar_clase(b, "kv-fila");
    nombre_accesible(b, nombre);
    gtk_container_add(GTK_CONTAINER(caja), b);
    return b;
}

/* ==================== Ajustes de lectura ==================== */

typedef struct color_libre {
    ventana *v;
    GtkWidget *caja, *muestra, *barras[3];
    guint espera;
    bool poniendo;
} color_libre;

static void soltar_libre(gpointer datos) {
    color_libre *c = datos;
    if (c->espera) g_source_remove(c->espera);
    g_free(c);
}

static unsigned color_de_barras(color_libre *c) {
    double r, g, b, h = gtk_range_get_value(GTK_RANGE(c->barras[0]))/360.;
    gtk_hsv_to_rgb(h >= 1 ? 0 : h, gtk_range_get_value(GTK_RANGE(c->barras[1]))/100., gtk_range_get_value(GTK_RANGE(c->barras[2]))/100.,
                   &r, &g, &b);
    return ((unsigned)lround(r*255)<<16) | ((unsigned)lround(g*255)<<8) | (unsigned)lround(b*255);
}

static gboolean pintar_muestra(GtkWidget *w, cairo_t *cr, color_libre *c) {
    kv_tema t = kv_tema_fondo_propio(color_de_barras(c));
    GdkRGBA papel = color_gdk(kv_tema_color(t, 0xffffff)), tinta = color_gdk(kv_tema_color(t, 0));
    int ancho = gtk_widget_get_allocated_width(w), alto = gtk_widget_get_allocated_height(w), tw, th;
    cairo_arc(cr, 16, 16, 16, G_PI, 1.5*G_PI);
    cairo_arc(cr, ancho-16, 16, 16, 1.5*G_PI, 2*G_PI);
    cairo_arc(cr, ancho-16, alto-16, 16, 0, G_PI/2);
    cairo_arc(cr, 16, alto-16, 16, G_PI/2, G_PI);
    cairo_close_path(cr);
    gdk_cairo_set_source_rgba(cr, &papel);
    cairo_fill(cr);
    PangoLayout *l = gtk_widget_create_pango_layout(w, T("Texto sobre este fondo"));
    pango_layout_get_pixel_size(l, &tw, &th);
    cairo_move_to(cr, (ancho-tw)/2., (alto-th)/2.);
    gdk_cairo_set_source_rgba(cr, &tinta);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
    return FALSE;
}

static gboolean aplicar_libre(gpointer datos) {
    color_libre *c = datos;
    c->espera = 0;
    cambiar_papel(c->v, kv_tema_fondo_propio(color_de_barras(c)));
    return G_SOURCE_REMOVE;
}

static void mover_barra(GtkRange *r, color_libre *c) {
    (void)r;
    gtk_widget_queue_draw(c->muestra);
    if (!c->poniendo && !c->espera) c->espera = g_timeout_add(40, aplicar_libre, c);
}

static void barra_color(color_libre *c, int i, const char *nombre, double tope) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *t = rotulo(nombre, "kv-detalle");
    gtk_label_set_width_chars(GTK_LABEL(t), 11);
    GtkWidget *b = c->barras[i] = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, tope, 1);
    gtk_scale_set_draw_value(GTK_SCALE(b), FALSE);
    gtk_range_set_increments(GTK_RANGE(b), 1, 10);
    nombre_accesible(b, nombre);
    gtk_box_pack_start(GTK_BOX(fila), t, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fila), b, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(c->caja), fila);
    g_signal_connect(b, "value-changed", G_CALLBACK(mover_barra), c);
}

static GtkWidget *hacer_libre(ventana *v) {
    color_libre *c = g_new0(color_libre, 1);
    c->v = v;
    c->caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    g_object_set_data_full(G_OBJECT(c->caja), "libre", c, soltar_libre);
    c->muestra = gtk_drawing_area_new();
    gtk_widget_set_has_window(c->muestra, FALSE);
    gtk_widget_set_size_request(c->muestra, -1, 56);
    gtk_widget_set_margin_top(c->muestra, 12);
    dar_clase(c->muestra, "kv-parrafo");
    nombre_accesible(c->muestra, T("Texto sobre este fondo"));
    g_signal_connect(c->muestra, "draw", G_CALLBACK(pintar_muestra), c);
    gtk_container_add(GTK_CONTAINER(c->caja), c->muestra);
    c->poniendo = true;
    barra_color(c, 0, T("Tono"), 360);
    barra_color(c, 1, T("Saturación"), 100);
    barra_color(c, 2, T("Brillo"), 100);
    dar_clase(c->barras[0], "kv-tono");
    GdkRGBA rgb = color_gdk(color_propio(v));
    double h, s, b;
    gtk_rgb_to_hsv(rgb.red, rgb.green, rgb.blue, &h, &s, &b);
    gtk_range_set_value(GTK_RANGE(c->barras[0]), h*360);
    gtk_range_set_value(GTK_RANGE(c->barras[1]), s*100);
    gtk_range_set_value(GTK_RANGE(c->barras[2]), b*100);
    c->poniendo = false;
    return c->caja;
}

static void elegir_papel(ventana *v, int i) {
    static const kv_tema temas[] = {KV_CLARO, KV_SEPIA, KV_OSCURO, KV_INVERTIR};
    cambiar_papel(v, i < 4 ? temas[i] : kv_tema_fondo_propio(color_propio(v)));
    GtkWidget *libre = g_object_get_data(G_OBJECT(v->hoja_abajo), "libre");
    if (libre) gtk_widget_set_visible(libre, i == 4);
}

static void elegir_aspecto(ventana *v, int i) { cambiar_aspecto(v, (modo_interfaz)i); }

static void elegir_modo(ventana *v, int i) {
    documento *d = v->doc;
    if (!d) return;
    if (v->presentacion) presentar(v, false);
    preferencias *p = ajustes_de(v);
    d->doble = i == 2;
    if (i < 2) d->modo = i ? KV_PAGINA : KV_CONTINUO;
    p->modo = d->modo;
    p->doble = d->doble;
    p->modificado = true;
    aplicar_disposicion(v, true);
    actualizar(v);
}

static void cambiar_ancha(GtkSwitch *s, GParamSpec *propiedad, ventana *v) {
    (void)propiedad;
    preferencias *p = ajustes_de(v);
    p->doble_ancha = gtk_switch_get_active(s);
    p->modificado = true;
    aplicar_disposicion(v, true);
    actualizar(v);
}

static void cambiar_portada(GtkSwitch *s, GParamSpec *propiedad, ventana *v) {
    (void)propiedad;
    if (!v->doc) return;
    preferencias *p = ajustes_de(v);
    p->portada = v->doc->portada = gtk_switch_get_active(s);
    p->modificado = true;
    aplicar_disposicion(v, true);
    actualizar(v);
}

static void girar(GtkButton *b, ventana *v) {
    activar(v, g_object_get_data(G_OBJECT(b), "sentido"));
}

static void olvidar_libre(GtkWidget *hoja) {
    g_object_set_data(G_OBJECT(hoja), "libre", NULL);
}

void ajustes_lectura(ventana *v) {
    documento *d = v->doc;
    if (!d) return;
    if (v->presentacion) presentar(v, false);
    GtkWidget *caja = abrir_hoja(v, T("Ajustes de lectura"));
    apartado(caja, T("Colores de la página"));
    const char *papeles[] = {T("Original"), T("Sepia"), T("Gris"), T("Invertir"), T("Otro")};
    int cual = es_propio(d->tema) ? 4 : d->tema == KV_SEPIA ? 1 : d->tema == KV_OSCURO ? 2 : d->tema == KV_INVERTIR ? 3 : 0;
    selector(v, caja, T("Colores de la página"), papeles, NULL, 5, cual, elegir_papel);
    GtkWidget *libre = hacer_libre(v);
    gtk_container_add(GTK_CONTAINER(caja), libre);
    g_object_set_data(G_OBJECT(v->hoja_abajo), "libre", libre);
    g_signal_connect_swapped(libre, "destroy", G_CALLBACK(olvidar_libre), v->hoja_abajo);
    apartado(caja, T("Aspecto"));
    const char *aspectos[] = {T("Sistema"), T("Claro"), T("Oscuro")};
    selector(v, caja, T("Aspecto"), aspectos, NULL, 3, aspecto_elegido(v), elegir_aspecto);
    apartado(caja, T("Disposición"));
    const char *modos[] = {T("Continua"), T("Por páginas"), T("Doble")};
    const char *const iconos[] = {"continua", "pagina", "doble"};
    selector(v, caja, T("Disposición"), modos, iconos, 3, d->doble ? 2 : d->modo == KV_PAGINA ? 1 : 0, elegir_modo);
    GtkWidget *ancha = interruptor(v, caja, T("Doble con la ventana ancha"), ajustes_de(v)->doble_ancha, G_CALLBACK(cambiar_ancha));
    gtk_widget_set_margin_top(gtk_widget_get_parent(ancha), 12);
    interruptor(v, caja, T("Primera página sola"), d->portada, G_CALLBACK(cambiar_portada));
    GtkWidget *b = fila_pulsable(caja, T("Girar las páginas"), "girar");
    gtk_widget_set_tooltip_text(b, T("Girar a la derecha (R)"));
    g_object_set_data(G_OBJECT(b), "sentido", (gpointer)(guintptr)"girar");
    g_signal_connect(b, "clicked", G_CALLBACK(girar), v);
    b = fila_pulsable(caja, T("Girar a la izquierda"), NULL);
    gtk_widget_set_tooltip_text(b, T("Girar a la izquierda (Mayús+R)"));
    g_object_set_data(G_OBJECT(b), "sentido", (gpointer)(guintptr)"antigiro");
    g_signal_connect(b, "clicked", G_CALLBACK(girar), v);
    gtk_widget_show_all(caja);
    gtk_widget_set_visible(libre, cual == 4);
    tema_parte(v, v->hoja_abajo);
}

/* ==================== Acerca de ==================== */

static char *carpeta_avisos(void) {
    char *exe = g_file_read_link("/proc/self/exe", NULL), *dir = exe ? g_path_get_dirname(exe) : NULL, *r = NULL;
    /* Instalado, junto a la documentación; recién compilado, en la carpeta de compilación. */
    static const char *const sitios[] = {"../share/doc/kriptaview/licencias", "licencias"};
    for (guint i = 0; dir && !r && i < G_N_ELEMENTS(sitios); i++) {
        r = g_canonicalize_filename(sitios[i], dir);
        if (!g_file_test(r, G_FILE_TEST_IS_DIR)) g_clear_pointer(&r, g_free);
    }
    g_free(dir);
    g_free(exe);
    return r;
}

/* «2_LICENSE.txt»: el número solo sirve para ordenarlos. */
static char *nombre_aviso(const char *f) {
    const char *a = strchr(f, '_'), *z = strrchr(f, '.');
    a = a ? a+1 : f;
    char *s = z && z > a ? g_strndup(a, (gsize)(z-a)) : g_strdup(a);
    return g_strdelimit(s, "_", ' ');
}

static gint por_numero(gconstpointer a, gconstpointer b) {
    return atoi(*(char *const *)a) - atoi(*(char *const *)b);
}

static void leer_aviso(documento *d, gpointer datos) {
    (void)d;
    char **par = datos;
    char *crudo = NULL;
    if (!g_file_get_contents(par[0], &crudo, NULL, NULL)) return;
    par[1] = g_utf8_make_valid(crudo, -1);
    g_free(crudo);
}

static void ver_texto_aviso(ventana *v, documento *d, gpointer datos) {
    (void)d;
    char **par = datos;
    if (!par[1]) { aviso(v, T("No se pudo leer el texto.")); return; }
    char *base = g_path_get_basename(par[0]), *nombre = nombre_aviso(base);
    GtkWidget *caja = abrir_hoja(v, nombre);
    GtkWidget *b = gtk_button_new_with_label(T("Volver a «Acerca de»"));
    dar_clase(b, "kv-plano");
    gtk_widget_set_halign(b, GTK_ALIGN_START);
    g_signal_connect_swapped(b, "clicked", G_CALLBACK(acerca_de), v);
    gtk_container_add(GTK_CONTAINER(caja), b);
    GtkWidget *t = rotulo(par[1], "kv-detalle");
    gtk_label_set_selectable(GTK_LABEL(t), TRUE);
    gtk_label_set_line_wrap(GTK_LABEL(t), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(t), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(t), 80);
    gtk_container_add(GTK_CONTAINER(caja), t);
    gtk_widget_show_all(caja);
    tema_parte(v, v->hoja_abajo);
    gtk_widget_grab_focus(b);
    g_free(nombre);
    g_free(base);
}

static void ver_aviso(GtkButton *b, ventana *v) {
    char **par = g_new0(char *, 3);
    par[0] = g_strdup(g_object_get_data(G_OBJECT(b), "ruta"));
    tarea(v, v->doc, par, leer_aviso, ver_texto_aviso, (GDestroyNotify)g_strfreev);
}

static void ver_codigo(GtkButton *b, ventana *v) {
    (void)b;
    GError *error = NULL;
    if (!gtk_show_uri_on_window(GTK_WINDOW(v->marco), "https://github.com/Kripta-Studios/KriptaView", GDK_CURRENT_TIME, &error))
        aviso(v, "https://github.com/Kripta-Studios/KriptaView");
    g_clear_error(&error);
}

static GtkWidget *parrafo(GtkWidget *caja, const char *s, const char *estilo, bool suave) {
    GtkWidget *w = rotulo(s, estilo);
    if (suave) dar_clase(w, "kv-suave");
    gtk_label_set_line_wrap(GTK_LABEL(w), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(w), 64);
    gtk_widget_set_margin_start(w, 4);
    gtk_widget_set_margin_top(w, 8);
    gtk_container_add(GTK_CONTAINER(caja), w);
    return w;
}

void acerca_de(ventana *v) {
    if (v->presentacion) presentar(v, false);
    GtkWidget *caja = abrir_hoja(v, T("Acerca de"));
    parrafo(caja, "KriptaView", "kv-titulo", false);
    char *version = g_strdup_printf(T("Versión %s"), KV_VERSION);
    gtk_label_set_selectable(GTK_LABEL(parrafo(caja, version, "kv-parrafo", true)), TRUE);
    g_free(version);
    parrafo(caja, T("© 2026 Kripta Studios. Software libre con la licencia GNU Affero General Public License, versión 3 "
                    "(AGPL-3.0-only): se puede usar, estudiar, compartir y cambiar. Se ofrece sin garantía."), "kv-parrafo", false);
    parrafo(caja, T("Nombres y logotipos. El código es libre bajo la AGPL-3.0: se puede usar, modificar y redistribuir según esa licencia. La licencia no concede derechos sobre los nombres «Kripta Studios», «KriptaPDF» y «KriptaView» ni sobre sus logotipos e iconos (AGPL-3.0, sección 7, apartado e). Las versiones modificadas deben usar otro nombre y no presentarse como oficiales. Sí se puede, y se agradece, decir que un proyecto deriva de KriptaPDF o es compatible con él, y hay que conservar los avisos de autoría. Los nombres y el código de terceros son de sus autores."), "kv-detalle", true);
    GtkWidget *b = fila_pulsable(caja, T("Código fuente"), NULL);
    gtk_widget_set_tooltip_text(b, "https://github.com/Kripta-Studios/KriptaView");
    g_signal_connect(b, "clicked", G_CALLBACK(ver_codigo), v);
    char *dir = carpeta_avisos();
    GDir *g = dir ? g_dir_open(dir, 0, NULL) : NULL;
    if (g) {
        parrafo(caja, T("Licencia y avisos de terceros"), "kv-detalle", true);
        GPtrArray *nombres = g_ptr_array_new_with_free_func(g_free);
        for (const char *f; (f = g_dir_read_name(g)); )
            if (g_str_has_suffix(f, ".txt")) g_ptr_array_add(nombres, g_strdup(f));
        g_dir_close(g);
        g_ptr_array_sort(nombres, por_numero);
        for (guint i = 0; i < nombres->len; i++) {
            const char *f = g_ptr_array_index(nombres, i);
            char *nombre = nombre_aviso(f);
            b = fila_pulsable(caja, nombre, "expandir");
            g_object_set_data_full(G_OBJECT(b), "ruta", g_build_filename(dir, f, NULL), g_free);
            g_signal_connect(b, "clicked", G_CALLBACK(ver_aviso), v);
            g_free(nombre);
        }
        g_ptr_array_unref(nombres);
    }
    g_free(dir);
    gtk_widget_show_all(caja);
    tema_parte(v, v->hoja_abajo);
}
