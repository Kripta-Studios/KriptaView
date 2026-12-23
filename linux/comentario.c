/* SPDX-License-Identifier: AGPL-3.0-only */
/* Edición de las notas del PDF y de las pendientes. El diálogo retiene sus
 * propios valores, aunque la página salga de la caché mientras está abierto. */
#include "lector.h"
#include <math.h>

typedef struct editor {
    ventana *v;
    documento *d;
    GtkWidget *texto, *color, *error;
    kv_nota_clase clase;
    kv_rect caja;
    int pagina, id, rgb;
    char *anterior;
} editor;

enum { ELIMINAR = 1 };

static void soltar_editor(gpointer datos) {
    editor *e = datos;
    g_free(e->anterior);
    g_free(e);
}

static void al_cerrar(GtkWidget *dlg, editor *e) {
    if (e->v->notas.editor == dlg) e->v->notas.editor = NULL;
}

static void error_texto(editor *e, const char *mensaje) {
    gtk_label_set_text(GTK_LABEL(e->error), mensaje);
    gtk_widget_show(e->error);
    gtk_widget_grab_focus(e->texto);
    anunciar(e->texto, mensaje);
}

static int color_actual(editor *e) {
    GdkRGBA c;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(e->color), &c);
    return ((int)lround(c.red*255)<<16) | ((int)lround(c.green*255)<<8) | (int)lround(c.blue*255);
}

static bool validar(editor *e, const char *s) {
    if (!e->id || e->clase == KV_NOTA_TEXTO) {
        const char *p = s;
        while (*p && g_unichar_isspace(g_utf8_get_char(p))) p = g_utf8_next_char(p);
        if (!*p) {
            error_texto(e, "Escribe un texto para la anotación.");
            return false;
        }
    }
    if (e->clase == KV_NOTA_TEXTO) {
        char *letras = g_convert(s, -1, "WINDOWS-1252", "UTF-8", NULL, NULL, NULL);
        if (!letras) {
            error_texto(e, "La fuente del PDF solo admite letras latinas occidentales. Una nota admite cualquier texto.");
            return false;
        }
        g_free(letras);
    }
    return true;
}

static void responder(GtkDialog *dlg, int respuesta, editor *e) {
    ventana *v = e->v;
    if (v->marco && v->doc == e->d && respuesta == ELIMINAR && e->id) {
        modificar_nota(v, e->pagina, e->id, NULL, -1, true);
        anunciar(v->hoja, "Anotación eliminada. Ctrl+Z para deshacer");
    } else if (v->marco && v->doc == e->d && respuesta == GTK_RESPONSE_ACCEPT) {
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->texto));
        GtkTextIter a, b;
        gtk_text_buffer_get_bounds(buf, &a, &b);
        char *s = gtk_text_buffer_get_text(buf, &a, &b, FALSE);
        if (!validar(e, s)) { g_free(s); return; }
        int color = color_actual(e);
        if (e->id) {
            bool cambio = g_strcmp0(s, e->anterior) != 0;
            if (cambio || color != e->rgb) {
                modificar_nota(v, e->pagina, e->id, cambio ? s : NULL, color != e->rgb ? color : -1, false);
                anunciar(v->hoja, "Anotación modificada");
            }
        } else if (e->pagina < 0) {
            marcar_seleccion(v, KV_NOTA_RESALTADO, color, s);
        } else {
            kv_nota_nueva nota = {.pagina=e->pagina, .clase=e->clase, .color=color, .opacidad=1,
                                  .caja=e->caja, .cuerpo=12, .texto=s};
            agregar_nota(v, &nota);
            anunciar(v->hoja, "Anotación añadida");
        }
        g_free(s);
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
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

static void dialogo(ventana *v, int pagina, kv_nota_clase clase, kv_rect caja, const kv_nota *nota) {
    if (v->notas.editor || !permite_editar(v)) return;
    editor *e = g_new0(editor, 1);
    e->v = v;
    e->d = v->doc;
    e->pagina = pagina;
    e->clase = clase;
    e->caja = caja;
    e->id = nota ? nota->id : 0;
    e->rgb = nota && nota->color >= 0 ? nota->color : v->notas.colores[clase];
    e->anterior = g_strdup(nota && nota->texto ? nota->texto : "");
    const char *titulo = nota ? clase_nota(nota) : pagina < 0 ? "Comentar selección" :
                         clase == KV_NOTA_ICONO ? "Añadir nota" : "Añadir texto";
    GtkWidget *dlg = v->notas.editor = gtk_dialog_new_with_buttons(titulo, GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR,
        "_Cancelar", GTK_RESPONSE_CANCEL, nota ? "_Aplicar" : "_Añadir", GTK_RESPONSE_ACCEPT, NULL);
    g_object_set_data_full(G_OBJECT(dlg), "editor", e, soltar_editor);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget *ok = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(ok), "suggested-action");
    gtk_widget_set_tooltip_text(ok, "Aplicar (Ctrl+Intro)");
    GtkWidget *c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(c), 12);
    gtk_box_set_spacing(GTK_BOX(c), 10);
    if (nota && nota->autor && *nota->autor) {
        GtkWidget *autor = gtk_label_new(nota->autor);
        gtk_label_set_max_width_chars(GTK_LABEL(autor), 40);
        gtk_label_set_ellipsize(GTK_LABEL(autor), PANGO_ELLIPSIZE_END);
        gtk_label_set_xalign(GTK_LABEL(autor), 0);
        gtk_box_pack_start(GTK_BOX(c), autor, FALSE, FALSE, 0);
    }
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
    nombre_accesible(e->texto, clase == KV_NOTA_TEXTO ? "Texto sobre la página" : "Comentario");
    gtk_container_add(GTK_CONTAINER(scroll), e->texto);
    e->error = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(e->error), 0);
    gtk_label_set_max_width_chars(GTK_LABEL(e->error), 40);
    gtk_label_set_line_wrap(GTK_LABEL(e->error), TRUE);
    gtk_widget_set_no_show_all(e->error, TRUE);
    gtk_box_pack_start(GTK_BOX(c), e->error, FALSE, FALSE, 0);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(c), fila, FALSE, FALSE, 0);
    GtkWidget *etiqueta = gtk_label_new_with_mnemonic("Co_lor");
    gtk_container_add(GTK_CONTAINER(fila), etiqueta);
    GdkRGBA color = {((e->rgb>>16)&255)/255., ((e->rgb>>8)&255)/255., (e->rgb&255)/255., 1};
    e->color = gtk_color_button_new_with_rgba(&color);
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(e->color), FALSE);
    gtk_color_button_set_title(GTK_COLOR_BUTTON(e->color), "Color de la anotación");
    gtk_label_set_mnemonic_widget(GTK_LABEL(etiqueta), e->color);
    nombre_accesible(e->color, "Color de la anotación");
    gtk_container_add(GTK_CONTAINER(fila), e->color);
    if (nota) {
        GtkWidget *borrar = gtk_button_new_with_mnemonic("_Eliminar");
        gtk_widget_set_tooltip_text(borrar, "Eliminar la anotación y sus respuestas. Ctrl+Z para deshacer");
        gtk_style_context_add_class(gtk_widget_get_style_context(borrar), "destructive-action");
        g_signal_connect(borrar, "clicked", G_CALLBACK(eliminar), dlg);
        gtk_box_pack_end(GTK_BOX(fila), borrar, FALSE, FALSE, 0);
    }
    g_signal_connect(dlg, "destroy", G_CALLBACK(al_cerrar), e);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(al_teclear), e);
    g_signal_connect(dlg, "response", G_CALLBACK(responder), e);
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
