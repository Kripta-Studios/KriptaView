/* SPDX-License-Identifier: AGPL-3.0-only */
/* La firma dibujada solo existe en el diálogo y, tras confirmarla, en la
 * edición del documento. El papel y la pauta no se incluyen en el sello. */
#include "lector.h"
#include <math.h>

enum { ANCHO = 504, ALTO = 184, ESCALA = 3 };
typedef struct rubrica {
    ventana *v;
    int pagina;
    kv_rect caja;
    GtkWidget *dialogo, *papel, *tinta, *deshacer, *rehacer, *borrar;
    GPtrArray *trazos, *apartados;
    GArray *actual;
    GdkEventSequence *dedo;
} rubrica;

static void soltar(gpointer datos) {
    rubrica *r = datos;
    g_clear_pointer(&r->actual, g_array_unref);
    g_ptr_array_unref(r->trazos);
    g_ptr_array_unref(r->apartados);
    g_free(r);
}

static void estado(rubrica *r) {
    bool escrito = r->trazos->len > 0;
    gtk_widget_set_sensitive(r->deshacer, !r->actual && escrito);
    gtk_widget_set_sensitive(r->rehacer, !r->actual && r->apartados->len);
    gtk_widget_set_sensitive(r->borrar, !r->actual && escrito);
    gtk_dialog_set_response_sensitive(GTK_DIALOG(r->dialogo), GTK_RESPONSE_ACCEPT, !r->actual && escrito);
    gtk_widget_queue_draw(r->papel);
}

static void mover_trazo_firma(rubrica *r, bool rehacer) {
    GPtrArray *de = rehacer ? r->apartados : r->trazos;
    GPtrArray *a = rehacer ? r->trazos : r->apartados;
    if (r->actual || !de->len) return;
    g_ptr_array_add(a, g_array_ref(g_ptr_array_index(de, de->len-1)));
    g_ptr_array_remove_index(de, de->len-1);
    estado(r);
}

static void accion(GtkButton *boton, rubrica *r) {
    if (GTK_WIDGET(boton) == r->borrar) {
        g_ptr_array_set_size(r->trazos, 0);
        g_ptr_array_set_size(r->apartados, 0);
        estado(r);
    } else mover_trazo_firma(r, GTK_WIDGET(boton) == r->rehacer);
}

static void cancelar_trazo_firma(rubrica *r) {
    g_clear_pointer(&r->actual, g_array_unref);
    r->dedo = NULL;
    estado(r);
}

/* Enlazar los puntos medios con arcos tangentes. La misma curva sirve
 * para la vista del diálogo y la versión transparente de alta resolución. */
static void curva(cairo_t *cr, const GArray *linea) {
    const kv_punto *p = (const kv_punto *)linea->data;
    if (!linea->len) return;
    cairo_move_to(cr, p->x, p->y);
    if (linea->len == 1) cairo_rel_line_to(cr, 0, 0);
    for (guint i = 1; i < linea->len; i++) {
        const kv_punto a = p[i-1], b = p[i];
        double x = (a.x+b.x)*.5, y = (a.y+b.y)*.5;
        if (i == 1) cairo_line_to(cr, x, y);
        else {
            kv_punto previo = p[i-2];
            cairo_curve_to(cr, a.x+(previo.x-a.x)/6., a.y+(previo.y-a.y)/6.,
                           a.x+(b.x-a.x)/6., a.y+(b.y-a.y)/6., x, y);
        }
        if (i+1 == linea->len) cairo_line_to(cr, b.x, b.y);
    }
    cairo_stroke(cr);
}

static void escribir(cairo_t *cr, rubrica *r) {
    if (gtk_combo_box_get_active(GTK_COMBO_BOX(r->tinta))) cairo_set_source_rgb(cr, .05, .06, .07);
    else cairo_set_source_rgb(cr, .07, .19, .42);
    cairo_set_line_width(cr, 2.4);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    for (guint i = 0; i < r->trazos->len; i++) curva(cr, g_ptr_array_index(r->trazos, i));
    if (r->actual) curva(cr, r->actual);
}

static gboolean pintar(GtkWidget *papel, cairo_t *cr, rubrica *r) {
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_scale(cr, gtk_widget_get_allocated_width(papel)/(double)ANCHO, gtk_widget_get_allocated_height(papel)/(double)ALTO);
    cairo_set_source_rgb(cr, .57, .62, .68);
    cairo_set_dash(cr, (double[]){4,4}, 2, 0);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, 12, 132.5);
    cairo_line_to(cr, ANCHO-12, 132.5);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    escribir(cr, r);
    return FALSE;
}

static imagen_nota *recortar(rubrica *r) {
    double x0 = ANCHO, y0 = ALTO, x1 = 0, y1 = 0;
    for (guint i = 0; i < r->trazos->len; i++) {
        const GArray *trazo = g_ptr_array_index(r->trazos, i);
        for (guint j = 0; j < trazo->len; j++) {
            kv_punto p = g_array_index(trazo, kv_punto, j);
            x0 = MIN(x0,p.x); y0 = MIN(y0,p.y);
            x1 = MAX(x1,p.x); y1 = MAX(y1,p.y);
        }
    }
    if (x1 < x0 || y1 < y0) return NULL;
    int w = (int)ceil((x1-x0+8)*ESCALA), h = (int)ceil((y1-y0+8)*ESCALA);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(s);
    cairo_scale(cr, ESCALA, ESCALA);
    cairo_translate(cr, 4-x0, 4-y0);
    escribir(cr, r);
    GdkPixbuf *p = cairo_status(cr) == CAIRO_STATUS_SUCCESS ? gdk_pixbuf_get_from_surface(s, 0, 0, w, h) : NULL;
    cairo_destroy(cr);
    cairo_surface_destroy(s);
    imagen_nota *im = imagen_de_pixbuf(p);
    g_clear_object(&p);
    return im;
}

static void trazar(rubrica *r, double x, double y) {
    double w = gtk_widget_get_allocated_width(r->papel), h = gtk_widget_get_allocated_height(r->papel);
    if (!r->actual || !isfinite(x) || !isfinite(y) || w < 1 || h < 1) return;
    kv_punto p = {CLAMP(x*ANCHO/w, 0., ANCHO), CLAMP(y*ALTO/h, 0., ALTO)};
    if (r->actual->len) {
        kv_punto a = g_array_index(r->actual, kv_punto, r->actual->len-1);
        if (hypot(a.x-p.x, a.y-p.y) < .55) return;
    }
    g_array_append_val(r->actual, p);
    gtk_widget_queue_draw(r->papel);
}

static void empezar(rubrica *r, GdkEventSequence *dedo, double x, double y) {
    if (r->actual) return;
    r->dedo = dedo;
    r->actual = g_array_new(FALSE, FALSE, sizeof(kv_punto));
    trazar(r, x, y);
    estado(r);
}

static void terminar(rubrica *r, double x, double y) {
    if (!r->actual) return;
    trazar(r, x, y);
    if (!r->actual->len) { cancelar_trazo_firma(r); return; }
    g_ptr_array_set_size(r->apartados, 0);
    g_ptr_array_add(r->trazos, g_steal_pointer(&r->actual));
    r->dedo = NULL;
    estado(r);
}

static gboolean tocar(GtkWidget *papel, GdkEventTouch *e, rubrica *r) {
    (void)papel;
    if (e->type == GDK_TOUCH_BEGIN) empezar(r, e->sequence, e->x, e->y);
    else if (e->sequence == r->dedo) {
        if (e->type == GDK_TOUCH_UPDATE) trazar(r, e->x, e->y);
        else if (e->type == GDK_TOUCH_END) terminar(r, e->x, e->y);
        else if (e->type == GDK_TOUCH_CANCEL) cancelar_trazo_firma(r);
    }
    return TRUE;
}

static gboolean pulsar(GtkWidget *papel, GdkEventButton *e, rubrica *r) {
    (void)papel;
    if (e->button != 1 || gdk_event_get_pointer_emulated((GdkEvent *)e)) return FALSE;
    if (e->type == GDK_BUTTON_PRESS) empezar(r, NULL, e->x, e->y);
    else if (e->type == GDK_BUTTON_RELEASE && !r->dedo) terminar(r, e->x, e->y);
    return TRUE;
}

static gboolean mover(GtkWidget *papel, GdkEventMotion *e, rubrica *r) {
    (void)papel;
    if (r->dedo || !r->actual || gdk_event_get_pointer_emulated((GdkEvent *)e)) return FALSE;
    trazar(r, e->x, e->y);
    return TRUE;
}

static gboolean soltar_puntero(GtkWidget *papel, GdkEventGrabBroken *e, rubrica *r) {
    (void)papel;
    if (!e->keyboard && r->actual) cancelar_trazo_firma(r);
    return FALSE;
}

static gboolean tecla(GtkWidget *dlg, GdkEventKey *k, rubrica *r) {
    if (k->keyval == GDK_KEY_Escape && r->actual) { cancelar_trazo_firma(r); return TRUE; }
    if (!(k->state & GDK_CONTROL_MASK)) return FALSE;
    guint t = gdk_keyval_to_lower(k->keyval);
    if (t == GDK_KEY_z || t == GDK_KEY_y) {
        mover_trazo_firma(r, t == GDK_KEY_y || (k->state & GDK_SHIFT_MASK));
        return TRUE;
    }
    if (t != GDK_KEY_Return && t != GDK_KEY_KP_Enter) return FALSE;
    if (r->trazos->len && !r->actual) gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    return TRUE;
}

static void responder(GtkDialog *dlg, int respuesta, rubrica *r) {
    ventana *v = r->v;
    imagen_nota *im = NULL;
    if (respuesta == GTK_RESPONSE_ACCEPT) {
        if (r->actual || !r->trazos->len) return;
        im = recortar(r);
    }
    int pagina = r->pagina;
    kv_rect caja = r->caja;
    gtk_widget_destroy(GTK_WIDGET(dlg));
    if (im) {
        situar_imagen(v, im, pagina, pagina < 0 ? NULL : &caja);
        soltar_imagen(im);
    } else if (respuesta == GTK_RESPONSE_ACCEPT) aviso(v, T("No se pudo preparar la firma."));
}

static GtkWidget *boton_de_trazo(rubrica *r, const char *icono, const char *nombre) {
    GtkWidget *b = icono ? boton_simbolo(icono) :
                           gtk_button_new_with_mnemonic(T("_Borrar todo"));
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(b, nombre);
    nombre_accesible(b, nombre);
    g_signal_connect(b, "clicked", G_CALLBACK(accion), r);
    return b;
}

static void preparar_papel(GtkWidget *papel, gpointer datos) {
    (void)datos;
    if (!gtk_widget_get_has_window(papel)) return;
    /* Un cambio de sentido de la pluma entre dos fotogramas también cuenta. */
    GdkWindow *w = gtk_widget_get_window(papel);
    gdk_window_set_event_compression(w, FALSE);
    GdkCursor *puntero = gdk_cursor_new_for_display(gtk_widget_get_display(papel), GDK_CROSSHAIR);
    gdk_window_set_cursor(w, puntero);
    g_clear_object(&puntero);
}

static GtkWidget *zona_dibujo(rubrica *r) {
    GtkWidget *papel = r->papel = gtk_drawing_area_new();
    gtk_widget_set_size_request(papel, ANCHO, ALTO);
    nombre_accesible(papel, T("Zona para dibujar la firma"));
    atk_object_set_role(gtk_widget_get_accessible(papel), ATK_ROLE_CANVAS);
    gtk_widget_add_events(papel, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK |
                          GDK_POINTER_MOTION_MASK | GDK_TOUCH_MASK);
    g_signal_connect(papel, "realize", G_CALLBACK(preparar_papel), NULL);
    g_signal_connect(papel, "draw", G_CALLBACK(pintar), r);
    g_signal_connect(papel, "button-press-event", G_CALLBACK(pulsar), r);
    g_signal_connect(papel, "button-release-event", G_CALLBACK(pulsar), r);
    g_signal_connect(papel, "motion-notify-event", G_CALLBACK(mover), r);
    g_signal_connect(papel, "touch-event", G_CALLBACK(tocar), r);
    g_signal_connect(papel, "grab-broken-event", G_CALLBACK(soltar_puntero), r);
    GtkWidget *marco = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(marco), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(marco), papel);
    return marco;
}

static GtkWidget *herramientas(rubrica *r) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *nombre = gtk_label_new_with_mnemonic(T("_Tinta"));
    gtk_widget_set_margin_end(nombre, 4);
    r->tinta = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(r->tinta), T("Azul oscuro"));
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(r->tinta), T("Negro"));
    gtk_combo_box_set_active(GTK_COMBO_BOX(r->tinta), 0);
    gtk_label_set_mnemonic_widget(GTK_LABEL(nombre), r->tinta);
    g_signal_connect_swapped(r->tinta, "changed", G_CALLBACK(gtk_widget_queue_draw), r->papel);
    gtk_box_pack_start(GTK_BOX(fila), nombre, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fila), r->tinta, FALSE, FALSE, 0);
    r->deshacer = boton_de_trazo(r, "edit-undo-symbolic", T("Deshacer el último trazo (Ctrl+Z)"));
    r->rehacer = boton_de_trazo(r, "edit-redo-symbolic", T("Rehacer el trazo (Ctrl+Mayús+Z)"));
    r->borrar = boton_de_trazo(r, NULL, T("Borrar todos los trazos"));
    gtk_box_pack_end(GTK_BOX(fila), r->borrar, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(fila), r->rehacer, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(fila), r->deshacer, FALSE, FALSE, 0);
    return fila;
}

void dibujar_firma(ventana *v, int pagina, kv_rect caja) {
    if (v->presentacion || v->notas.editor || !permite_editar(v)) return;
    elegir_util(v, KV_NOTA_OTRA);
    rubrica *r = g_new0(rubrica, 1);
    r->v = v;
    r->pagina = pagina;
    r->caja = caja;
    r->trazos = g_ptr_array_new_with_free_func((GDestroyNotify)g_array_unref);
    r->apartados = g_ptr_array_new_with_free_func((GDestroyNotify)g_array_unref);
    GtkWidget *dlg = r->dialogo = v->notas.editor = gtk_dialog_new_with_buttons(T("Dibujar firma"), GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR,
        T("_Cancelar"), GTK_RESPONSE_CANCEL, T("_Colocar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_resizable(GTK_WINDOW(dlg), FALSE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget *ok = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(ok), "suggested-action");
    gtk_widget_set_tooltip_text(ok, T("Colocar sobre la página (Ctrl+Intro)"));
    GtkWidget *c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(c), 14);
    gtk_box_set_spacing(GTK_BOX(c), 10);
    GtkWidget *guia = gtk_label_new(T("Dibuja tu firma con el ratón, el lápiz o el dedo."));
    gtk_label_set_xalign(GTK_LABEL(guia), 0);
    gtk_container_add(GTK_CONTAINER(c), guia);
    gtk_container_add(GTK_CONTAINER(c), zona_dibujo(r));
    gtk_container_add(GTK_CONTAINER(c), herramientas(r));
    GtkWidget *nota = gtk_label_new(pagina < 0 ?
        T("La firma se inserta como imagen. No se aplica una firma digital.") :
        T("Se añadirá una imagen sobre el espacio de firma. La firma digital seguirá pendiente."));
    gtk_label_set_xalign(GTK_LABEL(nota), 0);
    gtk_label_set_line_wrap(GTK_LABEL(nota), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(nota), 62);
    gtk_container_add(GTK_CONTAINER(c), nota);
    atk_object_set_description(gtk_widget_get_accessible(dlg), gtk_label_get_text(GTK_LABEL(nota)));
    g_object_set_data_full(G_OBJECT(dlg), "rubrica", r, soltar);
    g_signal_connect(dlg, "destroy", G_CALLBACK(gtk_widget_destroyed), &v->notas.editor);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(tecla), r);
    g_signal_connect(dlg, "response", G_CALLBACK(responder), r);
    estado(r);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
}
