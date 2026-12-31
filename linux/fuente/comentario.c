/* SPDX-License-Identifier: AGPL-3.0-only */
/* Edición de las notas del PDF y de las pendientes. El diálogo retiene sus
 * propios valores, aunque la página salga de la caché mientras está abierto. */
#include "lector.h"
#include <math.h>
#include <stdlib.h>

typedef struct editor {
    ventana *v;
    documento *d;
    GtkWidget *texto, *color, *error, *vista, *resumen;
    kv_nota_renglones *renglones;
    guint pendiente;
    kv_nota_clase clase;
    kv_rect caja;
    int pagina, id, rgb;
    char *anterior;
} editor;

enum { ELIMINAR = 1, MOVER };

static void soltar_editor(gpointer datos) {
    editor *e = datos;
    free(e->renglones);
    g_free(e->anterior);
    g_free(e);
}

static void al_cerrar(GtkWidget *dlg, editor *e) {
    if (e->vista) g_signal_handlers_disconnect_by_data(gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->texto)), e);
    if (e->pendiente) g_source_remove(e->pendiente);
    if (e->v->notas.editor == dlg) e->v->notas.editor = NULL;
}

static void error_texto(editor *e, const char *mensaje) {
    gtk_label_set_text(GTK_LABEL(e->error), mensaje);
    gtk_widget_show(e->error);
    gtk_widget_grab_focus(e->texto);
    anunciar(e->texto, mensaje);
}

static int color_actual(editor *e) {
    if (!e->color || !gtk_widget_get_sensitive(e->color)) return e->rgb;
    return color_elegido(e->color);
}

static char *contenido(editor *e) {
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->texto));
    GtkTextIter a, b;
    gtk_text_buffer_get_bounds(buf, &a, &b);
    return gtk_text_buffer_get_text(buf, &a, &b, FALSE);
}

static const char *medir_texto(editor *e, const char *s, kv_nota_renglones **r) {
    kv_nota_nueva q = {.pagina=e->pagina, .clase=KV_NOTA_TEXTO, .texto=s, .cuerpo=12, .caja=e->caja};
    return disponer_texto(e->d->pdf, &q, e->id <= 0, r);
}

static gboolean pintar_previa(GtkWidget *w, cairo_t *cr, editor *e) {
    (void)w;
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    if (!e->renglones) return FALSE;
    GdkRGBA c;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(e->color), &c);
    gdk_cairo_set_source_rgba(cr, &c);
    kv_rect r = e->renglones->caja;
    cairo_translate(cr, 8, 6);
    cairo_scale(cr, 1.4, 1.4);
    cairo_translate(cr, -r.x0, -r.y0);
    dibujar_renglones(cr, e->renglones, 12);
    return FALSE;
}

static gboolean preparar_previa(gpointer datos) {
    editor *e = datos;
    e->pendiente = 0;
    char *s = contenido(e);
    free(e->renglones);
    e->renglones = NULL;
    const char *error = *s ? medir_texto(e, s, &e->renglones) : NULL;
    g_free(s);
    char *estado;
    int alto = 0;
    if (e->renglones) {
        const kv_nota_renglones *r = e->renglones;
        alto = (int)ceil(fmin(20000., 1.4*(r->caja.y1-r->caja.y0)+12));
        const char *pie = r->caja.y0 < e->caja.y0-.01 ? T(" · Ajustado al pie") : "";
        estado = g_strdup_printf(T(r->n == 1 ? "Vista previa · %d línea%s" : "Vista previa · %d líneas%s"), r->n, pie);
    } else estado = g_strdup(T("Vista previa"));
    gtk_label_set_text(GTK_LABEL(e->resumen), estado);
    g_free(estado);
    gtk_widget_set_size_request(e->vista, -1, alto);
    gtk_widget_queue_draw(e->vista);
    if (error) {
        if (g_strcmp0(error, gtk_label_get_text(GTK_LABEL(e->error)))) anunciar(e->texto, error);
        gtk_label_set_text(GTK_LABEL(e->error), error);
    }
    gtk_widget_set_visible(e->error, !!error);
    return G_SOURCE_REMOVE;
}

static void al_escribir(GtkTextBuffer *buf, editor *e) {
    (void)buf;
    if (e->pendiente) g_source_remove(e->pendiente);
    e->pendiente = g_timeout_add(65, preparar_previa, e);
}

static void vista_previa(editor *e, GtkWidget *caja) {
    GtkWidget *seccion = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    e->resumen = gtk_label_new(T("Vista previa"));
    gtk_label_set_xalign(GTK_LABEL(e->resumen), 0);
    gtk_box_pack_start(GTK_BOX(seccion), e->resumen, FALSE, FALSE, 0);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_widget_set_size_request(scroll, -1, 116);
    e->vista = gtk_drawing_area_new();
    nombre_accesible(e->vista, T("Aspecto del texto sobre la página"));
    gtk_container_add(GTK_CONTAINER(scroll), e->vista);
    gtk_box_pack_start(GTK_BOX(seccion), scroll, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(caja), seccion, FALSE, FALSE, 0);
    g_signal_connect(e->vista, "draw", G_CALLBACK(pintar_previa), e);
    g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->texto)), "changed", G_CALLBACK(al_escribir), e);
}

static bool validar(editor *e, const char *s) {
    if (!e->id || e->clase == KV_NOTA_TEXTO) {
        const char *p = s;
        while (*p && g_unichar_isspace(g_utf8_get_char(p))) p = g_utf8_next_char(p);
        if (!*p) {
            error_texto(e, T("Escribe un texto para la anotación."));
            return false;
        }
    }
    if (e->clase == KV_NOTA_TEXTO) {
        kv_nota_renglones *r = NULL;
        const char *error = medir_texto(e, s, &r);
        if (!error && e->id < 0) e->caja = r->caja;
        free(r);
        if (error) { error_texto(e, error); return false; }
    }
    return true;
}

static void responder(GtkDialog *dlg, int respuesta, editor *e) {
    ventana *v = e->v;
    if (v->marco && v->doc == e->d && respuesta == ELIMINAR && e->id) {
        modificar_nota(v, e->pagina, e->id, NULL, -1, true);
        anunciar(v->hoja, T("Anotación eliminada. Ctrl+Z para deshacer"));
    } else if (v->marco && v->doc == e->d && (respuesta == GTK_RESPONSE_ACCEPT || respuesta == MOVER)) {
        char *s = contenido(e);
        if (!validar(e, s)) { g_free(s); return; }
        int color = color_actual(e);
        if (e->id) {
            bool cambio = g_strcmp0(s, e->anterior) != 0;
            if (cambio || color != e->rgb) {
                modificar_nota(v, e->pagina, e->id, cambio ? s : NULL, color != e->rgb ? color : -1, false);
                anunciar(v->hoja, T("Anotación modificada"));
            }
        } else if (e->pagina < 0) {
            marcar_seleccion(v, KV_NOTA_RESALTADO, color, s);
        } else {
            kv_nota_nueva nota = {.pagina=e->pagina, .clase=e->clase, .color=color, .opacidad=1,
                                  .caja=e->caja, .cuerpo=12, .texto=s};
            agregar_nota(v, &nota);
            anunciar(v->hoja, T("Anotación añadida"));
        }
        g_free(s);
        if (respuesta == MOVER && e->id) {
            kv_rect caja = e->caja;
            kv_nota_clase clase = e->clase;
            int pagina = e->pagina, id = e->id;
            gtk_widget_destroy(GTK_WIDGET(dlg));
            situar_nota(v, pagina, id, clase, caja);
            return;
        }
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

static void mover(GtkButton *boton, GtkDialog *dlg) {
    (void)boton;
    gtk_dialog_response(dlg, MOVER);
}

static void eliminar(GtkButton *boton, GtkDialog *dlg) {
    (void)boton;
    gtk_dialog_response(dlg, ELIMINAR);
}

static gboolean al_teclear(GtkWidget *dlg, GdkEventKey *k, editor *e) {
    (void)e;
    if (!(k->state & GDK_CONTROL_MASK) || (k->keyval != GDK_KEY_Return && k->keyval != GDK_KEY_KP_Enter)) return FALSE;
    gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    return TRUE;
}

static void elegir_color(editor *e, GtkWidget *fila, const kv_nota *nota) {
    GtkWidget *etiqueta = gtk_label_new_with_mnemonic(T("Co_lor"));
    gtk_container_add(GTK_CONTAINER(fila), etiqueta);
    GdkRGBA color = color_gdk((unsigned)e->rgb);
    e->color = gtk_color_button_new_with_rgba(&color);
    if (nota && nota->id > 0 && !nota->recolorea) {
        gtk_widget_set_sensitive(e->color, FALSE);
        gtk_widget_set_tooltip_text(e->color, T("Esta anotación no admite otro color."));
    }
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(e->color), FALSE);
    gtk_color_button_set_title(GTK_COLOR_BUTTON(e->color), T("Color de la anotación"));
    gtk_label_set_mnemonic_widget(GTK_LABEL(etiqueta), e->color);
    nombre_accesible(e->color, T("Color de la anotación"));
    gtk_container_add(GTK_CONTAINER(fila), e->color);
    if (e->vista) {
        g_signal_connect_swapped(e->color, "color-set", G_CALLBACK(gtk_widget_queue_draw), e->vista);
        preparar_previa(e);
    }
}

static void dialogo(ventana *v, int pagina, kv_nota_clase clase, kv_rect caja, const kv_nota *nota) {
    if (v->notas.editor || !permite_editar(v)) return;
    editor *e = g_new0(editor, 1);
    e->v = v;
    e->d = v->doc;
    e->pagina = pagina;
    e->clase = clase;
    e->caja = caja;
    e->id = nota ? nota->id : 0;
    if (clase != KV_NOTA_SELLO)
        e->rgb = nota && nota->color >= 0 ? nota->color : v->notas.colores[clase];
    e->anterior = g_strdup(nota && nota->texto ? nota->texto : "");
    const char *titulo = nota ? clase_nota(nota) : pagina < 0 ? T("Comentar selección") :
                         clase == KV_NOTA_ICONO ? T("Añadir nota") : T("Añadir texto");
    GtkWidget *dlg = v->notas.editor = gtk_dialog_new_with_buttons(titulo, GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR,
        T("_Cancelar"), GTK_RESPONSE_CANCEL, nota ? T("_Aplicar") : T("_Añadir"), GTK_RESPONSE_ACCEPT, NULL);
    g_object_set_data_full(G_OBJECT(dlg), "editor", e, soltar_editor);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget *ok = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(ok), "suggested-action");
    gtk_widget_set_tooltip_text(ok, T("Aplicar (Ctrl+Intro)"));
    GtkWidget *c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(c), 12);
    gtk_box_set_spacing(GTK_BOX(c), 10);
    char *dia = nota ? fecha_nota(nota) : NULL;
    bool firmada = nota && nota->autor && *nota->autor;
    if (firmada || dia) {
        char *s = firmada ? titulo_nota(nota) : NULL, *linea = s && dia ? g_strdup_printf("%s · %s", s, dia) : g_strdup(s ? s : dia);
        GtkWidget *autor = gtk_label_new(linea);
        g_free(linea);
        g_free(s);
        gtk_label_set_max_width_chars(GTK_LABEL(autor), 40);
        gtk_label_set_ellipsize(GTK_LABEL(autor), PANGO_ELLIPSIZE_END);
        gtk_label_set_xalign(GTK_LABEL(autor), 0);
        gtk_box_pack_start(GTK_BOX(c), autor, FALSE, FALSE, 0);
    }
    g_free(dia);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_widget_set_size_request(scroll, 352, 116);
    gtk_box_pack_start(GTK_BOX(c), scroll, TRUE, TRUE, 0);
    e->texto = gtk_text_view_new();
    GtkTextView *t = GTK_TEXT_VIEW(e->texto);
    gtk_text_view_set_wrap_mode(t, GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab(t, FALSE);
    gtk_text_view_set_left_margin(t, 9);
    gtk_text_view_set_right_margin(t, 9);
    gtk_text_view_set_top_margin(t, 8);
    gtk_text_view_set_bottom_margin(t, 8);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(t), e->anterior, -1);
    nombre_accesible(e->texto, clase == KV_NOTA_TEXTO ? T("Texto sobre la página") : T("Comentario"));
    gtk_container_add(GTK_CONTAINER(scroll), e->texto);
    if (clase == KV_NOTA_TEXTO && e->id <= 0) vista_previa(e, c);
    e->error = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(e->error), 0);
    gtk_label_set_max_width_chars(GTK_LABEL(e->error), 40);
    gtk_label_set_line_wrap(GTK_LABEL(e->error), TRUE);
    gtk_widget_set_no_show_all(e->error, TRUE);
    gtk_box_pack_start(GTK_BOX(c), e->error, FALSE, FALSE, 0);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(c), fila, FALSE, FALSE, 0);
    if (clase != KV_NOTA_SELLO) elegir_color(e, fila, nota);
    if (se_puede_mover(nota)) {
        GtkWidget *b = gtk_button_new_with_mnemonic(T("_Mover…"));
        gtk_widget_set_tooltip_text(b, T("Aplica los cambios y permite mover la anotación con el puntero o las flechas"));
        g_signal_connect(b, "clicked", G_CALLBACK(mover), dlg);
        gtk_container_add(GTK_CONTAINER(fila), b);
    }
    if (nota) {
        GtkWidget *borrar = gtk_button_new_with_mnemonic(T("_Eliminar"));
        gtk_widget_set_tooltip_text(borrar, T("Eliminar la anotación y sus respuestas. Ctrl+Z para deshacer"));
        gtk_style_context_add_class(gtk_widget_get_style_context(borrar), "destructive-action");
        g_signal_connect(borrar, "clicked", G_CALLBACK(eliminar), dlg);
        gtk_box_pack_end(GTK_BOX(fila), borrar, FALSE, FALSE, 0);
    }
    g_signal_connect(dlg, "destroy", G_CALLBACK(al_cerrar), e);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(al_teclear), e);
    g_signal_connect(dlg, "response", G_CALLBACK(responder), e);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(e->texto);
}

void editar_nota(ventana *v, int pagina, const kv_nota *n) {
    if (n && n->id) dialogo(v, pagina, n->clase, n->caja, n);
}

void comentar_seleccion(ventana *v) {
    dialogo(v, -1, KV_NOTA_RESALTADO, (kv_rect){0}, NULL);
}

void nueva_nota(ventana *v, int p, float x, float y, kv_nota_clase clase) {
    float w, h;
    kv_doc_tam(v->doc->pdf, p, &w, &h);
    float ancho = clase == KV_NOTA_TEXTO ? MIN(210.f, w) : 24.f;
    float alto = 24.f;
    if (clase == KV_NOTA_ICONO) { x -= 12; y -= 12; }
    x = CLAMP(x, 0.f, MAX(0.f, w-ancho));
    y = CLAMP(y, 0.f, MAX(0.f, h-alto));
    dialogo(v, p, clase, (kv_rect){x,y,x+ancho,y+alto}, NULL);
}
