/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los cambios pertenecen al documento, no a las páginas de la caché. Los
 * campos repetidos comparten el nombre completo. Para los anónimos se usa
 * el identificador de su widget. El PDF de partida nunca se sobrescribe. */
#include "lector.h"
#include <math.h>
#include <string.h>
#include <glib/gstdio.h>

typedef struct valor {
    gint refs;
    int id;
    char *texto;
} valor;

static valor *nuevo_valor(int id, const char *texto) {
    valor *e = g_new(valor, 1);
    e->refs = 1;
    e->id = id;
    e->texto = g_strdup(texto ? texto : "");
    return e;
}

static void soltar_valor(gpointer datos) {
    valor *e = datos;
    if (!g_atomic_int_dec_and_test(&e->refs)) return;
    g_free(e->texto);
    g_free(e);
}

static GHashTable *tabla(void) {
    return g_hash_table_new_full(g_str_hash, g_str_equal, g_free, soltar_valor);
}

GHashTable *copiar_cambios(documento *d) {
    if (!d->cambios || !g_hash_table_size(d->cambios)) return NULL;
    GHashTable *copia = tabla();
    GHashTableIter i;
    gpointer k, v;
    g_hash_table_iter_init(&i, d->cambios);
    while (g_hash_table_iter_next(&i, &k, &v)) {
        valor *e = v;
        g_atomic_int_inc(&e->refs);
        g_hash_table_insert(copia, g_strdup(k), e);
    }
    return copia;
}

static const char *clave(const kv_campo *c, char id[32]) {
    if (*c->nombre) return c->nombre;
    g_snprintf(id, 32, "\001%d", c->id);
    return id;
}

static const valor *buscado(GHashTable *t, const kv_campo *c) {
    char id[32];
    return t ? g_hash_table_lookup(t, clave(c, id)) : NULL;
}

static bool casilla(const kv_campo *c) {
    return c->tipo == KV_CAMPO_CASILLA || c->tipo == KV_CAMPO_RADIO;
}

static bool marcado(const kv_campo *c, const valor *e) {
    if (!e) return c->marcado;
    if (!*e->texto) return false;
    return c->tipo == KV_CAMPO_RADIO ? c->id == e->id : !c->valor || !strcmp(e->texto, c->valor);
}

static bool editable(const kv_campo *c) {
    return c->id && !(c->marcas & (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_CONTRASENA)) &&
           c->tipo != KV_CAMPO_FIRMA && c->tipo != KV_CAMPO_BOTON;
}

char *describir_campo(const kv_campo *k, GHashTable *cambios) {
    const valor *e = buscado(cambios, k);
    const char *nombre = k->rotulo && *k->rotulo ? k->rotulo : *k->nombre ? k->nombre : "Sin nombre";
    const char *tipo = "Campo";
    const char *s = e ? e->texto : k->valor;
    if (k->marcas & KV_CAMPO_CONTRASENA) s = "contenido oculto";
    else if (casilla(k)) {
        tipo = k->tipo == KV_CAMPO_RADIO ? "Opción" : "Casilla";
        s = marcado(k, e) ? "marcada" : "sin marcar";
    } else if (k->tipo == KV_CAMPO_FIRMA) {
        tipo = "Firma";
        s = k->marcado ? "sin verificar" : "sin firmar";
    } else if (k->tipo == KV_CAMPO_BOTON) tipo = "Botón";
    else if (k->tipo == KV_CAMPO_LISTA || k->tipo == KV_CAMPO_DESPLEGABLE) tipo = "Lista";
    return g_strdup_printf("%s · %s · %s%s%s", tipo, nombre, s && *s ? s : "vacío",
                           k->marcas & KV_CAMPO_OBLIGATORIO ? " · obligatorio" : "",
                           editable(k) ? "" : " · solo lectura");
}

bool hay_cambios(const documento *d) {
    /* Volver al valor inicial también modifica una copia ya guardada. */
    return d && d->revision != d->guardada;
}

void actualizar_estado(ventana *v) {
    documento *d = v->doc;
    bool pendiente = hay_cambios(d);
    if ((pendiente || d->guardando) && gtk_widget_get_visible(v->abrir_copia)) {
        gtk_widget_hide(v->abrir_copia);
        gtk_widget_hide(v->aviso);
    }
    if (gtk_widget_get_visible(v->guardar) != pendiente) {
        gtk_widget_set_visible(v->guardar, pendiente);
        /* Una cabecera de tamaño fijo puede conservar la asignación de
         * 1 × 1 del botón oculto hasta el próximo cambio de ventana. */
        gtk_widget_queue_allocate(v->barra);
        gtk_widget_queue_allocate(v->marco);
    }
    gtk_widget_set_sensitive(v->guardar, !d->guardando);
    estado_anotador(v);
    char *nombre = g_filename_display_basename(d->ruta);
    char *titulo = g_strdup_printf("%s%s — KriptaView", pendiente ? "• " : "", nombre);
    gtk_window_set_title(GTK_WINDOW(v->marco), titulo);
    g_free(titulo);
    g_free(nombre);
    gtk_widget_queue_draw(v->hoja);
}

void cambiar_campo(ventana *v, const kv_campo *c, const char *texto) {
    documento *d = v->doc;
    if (!d || !editable(c) || !texto || !permite_editar(v)) return;
    if (!d->cambios) d->cambios = tabla();
    char id[32];
    const char *k = clave(c, id);
    const valor *anterior = buscado(d->cambios, c);
    if (anterior && anterior->id == c->id && !strcmp(anterior->texto, texto)) return;
    bool igual = casilla(c) ? c->marcado == (*texto != 0) : !strcmp(c->valor ? c->valor : "", texto);
    if (igual && !anterior) return;
    antes_de_editar(d);
    if (igual) g_hash_table_remove(d->cambios, k);
    else g_hash_table_replace(d->cambios, g_strdup(k), nuevo_valor(c->id, texto));
    terminar_edicion(v, false);
}

static void marcar(cairo_t *cr, bool radio, double w, double h, bool si) {
    double l = fmin(w, h);
    cairo_set_line_width(cr, l*.06);
    if (radio) cairo_arc(cr, w*.5, h*.5, l*.435, 0, 2*G_PI);
    else cairo_rectangle(cr, .07*l, .07*l, w-.14*l, h-.14*l);
    cairo_stroke(cr);
    if (!si) return;
    if (radio) {
        cairo_arc(cr, w*.5, h*.5, l*.26, 0, 2*G_PI);
        cairo_fill(cr);
    } else {
        cairo_set_line_width(cr, l*.11);
        cairo_move_to(cr, w*.21, h*.52);
        cairo_line_to(cr, w*.42, h*.73);
        cairo_line_to(cr, w*.80, h*.25);
        cairo_stroke(cr);
    }
}

static void rotular(cairo_t *cr, const char *texto, double w, double h, bool varias) {
    if (!texto || !*texto || w <= 3 || h <= 2) return;
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *f = pango_font_description_new();
    pango_font_description_set_family(f, "Sans");
    pango_font_description_set_absolute_size(f, fmin(11., h*.68)*PANGO_SCALE);
    pango_layout_set_font_description(l, f);
    pango_font_description_free(f);
    pango_layout_set_width(l, (int)fmin((w-3)*PANGO_SCALE, G_MAXINT));
    pango_layout_set_height(l, varias ? (int)fmin((h-2)*PANGO_SCALE, G_MAXINT) : -1);
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
    pango_layout_set_single_paragraph_mode(l, !varias);
    pango_layout_set_text(l, texto, -1);
    int alto;
    pango_layout_get_size(l, NULL, &alto);
    cairo_move_to(cr, 2, varias ? 1 : (h-(double)alto/PANGO_SCALE)*.5);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

void pintar_campos(cairo_t *cr, const capa *c, GHashTable *cambios, kv_tema tema, bool imprimiendo) {
    double x0, y0, x1, y1;
    cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
    for (int j = 0; j < c->n_campos; j++) {
        const kv_campo *k = c->campos+j;
        kv_rect r = k->caja;
        if (r.x1 <= x0 || r.x0 >= x1 || r.y1 <= y0 || r.y0 >= y1 ||
            k->tipo == KV_CAMPO_FIRMA || k->tipo == KV_CAMPO_BOTON || (k->marcas & KV_CAMPO_CONTRASENA)) continue;
        double w = r.x1-r.x0, h = r.y1-r.y0;
        if (w <= 0 || h <= 0) continue;
        const valor *e = buscado(cambios, k);
        if (imprimiendo && !e) continue;
        if (!editable(k) && !e) continue;
        cairo_save(cr);
        cairo_translate(cr, r.x0, r.y0);
        cairo_rectangle(cr, 0, 0, w, h);
        cairo_clip(cr);
        if (imprimiendo) cairo_set_source_rgb(cr, 1, 1, 1);
        else if (tema == KV_OSCURO) cairo_set_source_rgb(cr, .14, .20, .29);
        else if (tema == KV_SEPIA) cairo_set_source_rgb(cr, .93, .90, .82);
        else cairo_set_source_rgb(cr, .91, .95, 1.);
        cairo_paint(cr);
        if (tema == KV_OSCURO) cairo_set_source_rgb(cr, .90, .93, .99);
        else cairo_set_source_rgb(cr, .08, .16, .26);
        if (casilla(k)) marcar(cr, k->tipo == KV_CAMPO_RADIO, w, h, marcado(k, e));
        else {
            const char *s = e ? e->texto : k->valor;
            rotular(cr, s, w, h, k->marcas & KV_CAMPO_VARIAS_LINEAS);
            if (!imprimiendo) {
                cairo_set_source_rgba(cr, .18, .45, .82, e ? .9 : .52);
                cairo_rectangle(cr, 0, h-1., w, 1.);
                cairo_fill(cr);
            }
        }
        cairo_restore(cr);
    }
}

/* El diálogo retiene la capa, para que una actualización del encuadre no
 * invalide las opciones. Las listas largas se cargan en grupos pequeños. */
typedef struct editor {
    ventana *v;
    documento *d;
    capa *c;
    const kv_campo *campo;
    GtkWidget *control, *error;
    guint cargar;
    int hasta;
    char *inicial;
} editor;

static void soltar_editor(gpointer datos) {
    editor *e = datos;
    if (e->cargar) g_source_remove(e->cargar);
    soltar_capa(e->c);
    g_free(e->inicial);
    g_free(e);
}

static gboolean opciones(gpointer datos) {
    editor *e = datos;
    int fin = MIN(e->campo->n_opciones, e->hasta+100);
    while (e->hasta < fin) {
        const char *s = e->campo->opciones[e->hasta];
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(e->control), s);
        if (!strcmp(e->inicial, s) && gtk_combo_box_get_active(GTK_COMBO_BOX(e->control)) < 0 &&
            !(e->campo->marcas & KV_CAMPO_EDITABLE)) gtk_combo_box_set_active(GTK_COMBO_BOX(e->control), e->hasta);
        e->hasta++;
    }
    if (e->hasta < e->campo->n_opciones) return G_SOURCE_CONTINUE;
    e->cargar = 0;
    return G_SOURCE_REMOVE;
}

static void respuesta_campo(GtkDialog *dlg, int respuesta, editor *e) {
    if (respuesta != GTK_RESPONSE_OK || e->v->doc != e->d) {
        gtk_widget_destroy(GTK_WIDGET(dlg));
        return;
    }
    char *s;
    if (GTK_IS_COMBO_BOX_TEXT(e->control))
        s = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(e->control));
    else if (GTK_IS_TEXT_VIEW(e->control)) {
        GtkTextIter a, b;
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->control));
        gtk_text_buffer_get_bounds(buf, &a, &b);
        s = gtk_text_buffer_get_text(buf, &a, &b, FALSE);
    } else s = g_strdup(gtk_entry_get_text(GTK_ENTRY(e->control)));
    const kv_campo *k = e->campo;
    if (!s || (k->largo && g_utf8_strlen(s, -1) > k->largo)) {
        char *mensaje = s ? g_strdup_printf("Máximo de %d caracteres.", k->largo) : g_strdup("Elige una opción.");
        gtk_label_set_text(GTK_LABEL(e->error), mensaje);
        gtk_widget_show(e->error);
        g_free(mensaje);
        g_free(s);
        return;
    }
    if (strcmp(s, e->inicial)) cambiar_campo(e->v, k, s);
    g_free(s);
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

void editar_campo(ventana *v, capa *c, const kv_campo *k) {
    if (!v->doc || !c || !k) return;
    if (!editable(k)) {
        const char *s = "Este campo es de solo lectura.";
        if (k->tipo == KV_CAMPO_FIRMA)
            s = k->marcado ? "El documento contiene una firma sin verificar." : "Espacio reservado para una firma.";
        else if (k->tipo == KV_CAMPO_BOTON) s = "Este botón del formulario no está disponible.";
        else if (k->marcas & KV_CAMPO_CONTRASENA) s = "No se admiten campos de contraseña.";
        aviso(v, s);
        return;
    }
    if (!permite_editar(v)) return;
    const valor *anterior = buscado(v->doc->cambios, k);
    if (casilla(k)) {
        bool si = marcado(k, anterior);
        if (k->tipo == KV_CAMPO_RADIO && si) return;
        cambiar_campo(v, k, si ? "" : k->valor && *k->valor ? k->valor : "Yes");
        return;
    }
    editor *e = g_new0(editor, 1);
    e->v = v;
    e->d = v->doc;
    e->campo = k;
    e->c = c;
    g_atomic_int_inc(&c->refs);
    e->inicial = g_strdup(anterior ? anterior->texto : k->valor ? k->valor : "");
    GtkWidget *dlg = gtk_dialog_new_with_buttons("Rellenar formulario", GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "_Cancelar", GTK_RESPONSE_CANCEL, "_Aplicar", GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *caja = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(caja), 18);
    gtk_box_set_spacing(GTK_BOX(caja), 10);
    const char *nombre = k->rotulo && *k->rotulo ? k->rotulo : *k->nombre ? k->nombre : "Campo de formulario";
    char *titulo = g_strdup_printf("%s%s", nombre, k->marcas & KV_CAMPO_OBLIGATORIO ? " (obligatorio)" : "");
    GtkWidget *rotulo = gtk_label_new(titulo);
    g_free(titulo);
    gtk_label_set_line_wrap(GTK_LABEL(rotulo), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(rotulo), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(rotulo), 42);
    gtk_label_set_xalign(GTK_LABEL(rotulo), 0);
    gtk_container_add(GTK_CONTAINER(caja), rotulo);
    GtkWidget *envoltorio = NULL;
    if (k->tipo == KV_CAMPO_LISTA || k->tipo == KV_CAMPO_DESPLEGABLE) {
        bool escribe = k->marcas & KV_CAMPO_EDITABLE;
        e->control = escribe ? gtk_combo_box_text_new_with_entry() : gtk_combo_box_text_new();
        if (escribe) {
            GtkWidget *entrada = gtk_bin_get_child(GTK_BIN(e->control));
            gtk_entry_set_text(GTK_ENTRY(entrada), e->inicial);
            gtk_entry_set_activates_default(GTK_ENTRY(entrada), TRUE);
        }
        if (opciones(e)) e->cargar = g_idle_add(opciones, e);
    } else if (k->marcas & KV_CAMPO_VARIAS_LINEAS) {
        e->control = gtk_text_view_new();
        gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(e->control), GTK_WRAP_WORD_CHAR);
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->control));
        gtk_text_buffer_set_text(buf, e->inicial, -1);
        envoltorio = gtk_scrolled_window_new(NULL, NULL);
        gtk_widget_set_size_request(envoltorio, 340, 140);
        gtk_container_add(GTK_CONTAINER(envoltorio), e->control);
    } else {
        e->control = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(e->control), e->inicial);
        gtk_entry_set_activates_default(GTK_ENTRY(e->control), TRUE);
        if (k->largo && k->largo <= 65535) gtk_entry_set_max_length(GTK_ENTRY(e->control), k->largo);
    }
    nombre_accesible(e->control, nombre);
    gtk_widget_set_size_request(e->control, 310, -1);
    gtk_box_pack_start(GTK_BOX(caja), envoltorio ? envoltorio : e->control, TRUE, TRUE, 0);
    e->error = gtk_label_new(NULL);
    gtk_widget_set_no_show_all(e->error, TRUE);
    gtk_container_add(GTK_CONTAINER(caja), e->error);
    g_object_set_data_full(G_OBJECT(dlg), "editor", e, soltar_editor);
    g_signal_connect(dlg, "response", G_CALLBACK(respuesta_campo), e);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(e->control);
}

/* Una instantánea evita que lo escrito cambie a mitad de guardado o que
 * una modificación posterior se dé por guardada al terminar la anterior. */
typedef struct guardado {
    char *ruta;
    foto_edicion *foto;
    guint64 revision;
    bool cerrar, mismo;
    kv_err error;
} guardado;

kv_cambio *valores_campos(GHashTable *cambios, int *n) {
    *n = 0;
    if (!cambios) return NULL;
    kv_cambio *lista = g_new(kv_cambio, g_hash_table_size(cambios));
    GHashTableIter i;
    g_hash_table_iter_init(&i, cambios);
    gpointer dato;
    while (g_hash_table_iter_next(&i, NULL, &dato)) {
        const valor *e = dato;
        lista[(*n)++] = (kv_cambio){e->id, e->texto};
    }
    return lista;
}

bool mismo_fichero(const char *original, const char *destino) {
    GStatBuf src, dst;
    return !strcmp(original, destino) || (!g_stat(original, &src) && !g_stat(destino, &dst) &&
                                         src.st_dev == dst.st_dev && src.st_ino == dst.st_ino);
}

static void guardar(documento *d, gpointer datos) {
    guardado *g = datos;
    g->mismo = mismo_fichero(d->ruta, g->ruta);
    g->error = g->mismo ? KV_E_ARGUMENTO : guardar_foto(d, g->foto, g->ruta, -1);
}

static void confirmar(ventana *v, documento *d, gpointer datos) {
    guardado *g = datos;
    d->guardando = false;
    if (g->error == KV_OK) {
        d->guardada = g->revision;
        g_free(d->ultima_copia);
        d->ultima_copia = g_steal_pointer(&g->ruta);
    }
    actualizar_estado(v);
    if (g->mismo) aviso(v, "Elige un nombre distinto para conservar el original.");
    else if (g->error == KV_E_CONTRASENA) aviso(v, "No se pueden guardar cambios con este tipo de cifrado.");
    else if (g->error == KV_E_LETRA) aviso(v, "El texto sobre la página contiene caracteres que no se pueden dibujar.");
    else if (g->error == KV_E_ARGUMENTO) aviso(v, "Revisa los valores del formulario y las anotaciones.");
    else if (g->error != KV_OK) aviso(v, "No se pudo guardar la copia. Comprueba el destino y sus permisos.");
    else if (g->cerrar && !hay_cambios(d)) gtk_window_close(GTK_WINDOW(v->marco));
    else if (hay_cambios(d)) aviso(v, "Copia guardada. Hay cambios posteriores sin guardar.");
    else aviso_copia(v);
}

static void liberar_guardado(gpointer datos) {
    guardado *g = datos;
    g_free(g->ruta);
    soltar_foto(g->foto);
    g_free(g);
}

void guardar_en(ventana *v, const char *ruta, bool cerrar) {
    documento *d = v->doc;
    if (!d || d->guardando || !ruta || !*ruta) return;
    guardado *g = g_new0(guardado, 1);
    g->ruta = g_canonicalize_filename(ruta, NULL);
    g->cerrar = cerrar;
    g->revision = d->revision;
    g->foto = tomar_foto(d);
    d->guardando = true;
    actualizar_estado(v);
    tarea(v, d, g, guardar, confirmar, liberar_guardado);
}

static void elegir_destino(GtkDialog *dlg, int respuesta, ventana *v) {
    if (respuesta == GTK_RESPONSE_ACCEPT && v->doc == g_object_get_data(G_OBJECT(dlg), "documento")) {
        bool cerrar = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dlg), "cerrar"));
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        guardar_en(v, ruta, cerrar);
        g_free(ruta);
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

void guardar_copia(ventana *v, bool cerrar) {
    if (!v->doc) return;
    if (preparando_anotacion(v)) return;
    if (v->doc->guardando) { aviso(v, "Ya se está guardando una copia."); return; }
    GtkWidget *dlg = gtk_file_chooser_dialog_new("Guardar una copia", GTK_WINDOW(v->marco),
        GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancelar", GTK_RESPONSE_CANCEL, "_Guardar", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkFileChooser *selector = GTK_FILE_CHOOSER(dlg);
    gtk_file_chooser_set_do_overwrite_confirmation(selector, TRUE);
    char *directorio = g_path_get_dirname(v->doc->ruta);
    gtk_file_chooser_set_current_folder(selector, directorio);
    char *nombre = g_filename_display_basename(v->doc->ruta);
    char *ext = strrchr(nombre, '.');
    if (ext && !g_ascii_strcasecmp(ext, ".pdf")) *ext = 0;
    char *destino = g_strdup_printf("%s - copia.pdf", nombre);
    gtk_file_chooser_set_current_name(selector, destino);
    g_free(directorio);
    g_free(nombre);
    g_free(destino);
    if (v->doc->revision) {
        GtkWidget *advertencia = gtk_label_new("Las firmas existentes solo cubren el documento original.");
        gtk_label_set_line_wrap(GTK_LABEL(advertencia), TRUE);
        gtk_file_chooser_set_extra_widget(selector, advertencia);
    }
    g_object_set_data(G_OBJECT(dlg), "cerrar", GINT_TO_POINTER(cerrar));
    g_object_set_data(G_OBJECT(dlg), "documento", v->doc);
    g_signal_connect(dlg, "response", G_CALLBACK(elegir_destino), v);
    gtk_widget_show_all(dlg);
}

static void al_cerrar(GtkDialog *dlg, int respuesta, ventana *v) {
    gtk_widget_destroy(GTK_WIDGET(dlg));
    if (respuesta == GTK_RESPONSE_ACCEPT) guardar_copia(v, true);
    else if (respuesta == GTK_RESPONSE_REJECT) gtk_widget_destroy(v->marco);
}

gboolean confirmar_cierre(GtkWidget *w, GdkEvent *ev, ventana *v) {
    (void)ev;
    if (preparando_anotacion(v)) return TRUE;
    if (!hay_cambios(v->doc)) return FALSE;
    GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(w), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "¿Guardar los cambios antes de cerrar?");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg),
        "El documento original se conservará. Si descartas los cambios se perderán las ediciones pendientes.");
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Descartar", GTK_RESPONSE_REJECT, "_Cancelar", GTK_RESPONSE_CANCEL,
                           "_Guardar una copia…", GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    g_signal_connect(dlg, "response", G_CALLBACK(al_cerrar), v);
    gtk_widget_show(dlg);
    return TRUE;
}
