/* SPDX-License-Identifier: AGPL-3.0-only */
/* Decodificar las fotos en una tarea. De un JPEG solo se amplía una vista
 * pequeña y se entrega el original al escritor de PDF. De un PNG se guarda
 * el color sin premultiplicar y la transparencia, incluso con filas alineadas. */
#include "lector.h"
#include <math.h>
#include <string.h>

enum { LADO_PREVIA = 1536 };

imagen_nota *retener_imagen(imagen_nota *im) {
    if (im) g_atomic_int_inc(&im->refs);
    return im;
}

void soltar_imagen(imagen_nota *im) {
    if (!im || !g_atomic_int_dec_and_test(&im->refs)) return;
    if (im->vista) cairo_surface_destroy(im->vista);
    if (im->datos) g_bytes_unref(im->datos);
    g_free(im);
}

static void medidas(int *w, int *h) {
    int mayor = MAX(*w,*h);
    if (mayor <= LADO_PREVIA) return;
    *w = MAX(1, (int)lround(*w*(double)LADO_PREVIA/mayor));
    *h = MAX(1, (int)lround(*h*(double)LADO_PREVIA/mayor));
}

/* No pedir una superficie a la pantalla de GTK desde la tarea. */
static cairo_surface_t *previa(GdkPixbuf *pixbuf) {
    int w = gdk_pixbuf_get_width(pixbuf), h = gdk_pixbuf_get_height(pixbuf);
    int ancho = w, alto = h;
    medidas(&w, &h);
    GdkPixbuf *p = w == ancho && h == alto ? g_object_ref(pixbuf) :
                   gdk_pixbuf_scale_simple(pixbuf, w, h, GDK_INTERP_BILINEAR);
    if (!p) return NULL;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        g_object_unref(p);
        return NULL;
    }
    const guint8 *src = gdk_pixbuf_read_pixels(p);
    int paso = gdk_pixbuf_get_rowstride(p), canales = gdk_pixbuf_get_n_channels(p);
    guint8 *destino = cairo_image_surface_get_data(s);
    int fila = cairo_image_surface_get_stride(s);
    for (int y = 0; y < h; y++) {
        const guint8 *u = src + (gsize)y*paso;
        guint32 *d = (guint32 *)(destino + (gsize)y*fila);
        for (int x = 0; x < w; x++, u += canales) {
            guint a = canales == 4 ? u[3] : 255;
            d[x] = (a<<24) | (((u[0]*a+127)/255)<<16) | (((u[1]*a+127)/255)<<8) | ((u[2]*a+127)/255);
        }
    }
    cairo_surface_mark_dirty(s);
    g_object_unref(p);
    return s;
}

static GBytes *rgba(GdkPixbuf *p) {
    int w = gdk_pixbuf_get_width(p), h = gdk_pixbuf_get_height(p);
    int paso = gdk_pixbuf_get_rowstride(p), canales = gdk_pixbuf_get_n_channels(p);
    const guint8 *src = gdk_pixbuf_read_pixels(p);
    gsize n = (gsize)w*h*4;
    if (canales == 4 && paso == w*4)
        return g_bytes_new_with_free_func(src, n, g_object_unref, g_object_ref(p));
    guint8 *datos = g_try_malloc(n);
    if (!datos) return NULL;
    for (int y = 0; y < h; y++) {
        guint8 *d = datos + (gsize)y*w*4;
        const guint8 *u = src + (gsize)y*paso;
        if (canales == 4) memcpy(d, u, (gsize)w*4);
        else for (int x = 0; x < w; x++, d += 4, u += 3) {
            d[0] = u[0]; d[1] = u[1]; d[2] = u[2]; d[3] = 255;
        }
    }
    return g_bytes_new_take(datos, n);
}

static imagen_nota *imagen(GdkPixbuf *pixbuf, GBytes *jpeg) {
    if (!pixbuf || gdk_pixbuf_get_bits_per_sample(pixbuf) != 8 ||
        gdk_pixbuf_get_colorspace(pixbuf) != GDK_COLORSPACE_RGB) return NULL;
    imagen_nota *im = g_new0(imagen_nota, 1);
    im->refs = 1;
    im->datos = jpeg ? g_bytes_ref(jpeg) : rgba(pixbuf);
    if (im->datos) {
        kv_imagen *a = &im->original;
        if (jpeg) a->jpeg = g_bytes_get_data(im->datos, &a->n_jpeg);
        else {
            a->rgba = g_bytes_get_data(im->datos, NULL);
            a->ancho = gdk_pixbuf_get_width(pixbuf);
            a->alto = gdk_pixbuf_get_height(pixbuf);
        }
        if (kv_imagen_tam(a, &im->ancho, &im->alto)) im->vista = previa(pixbuf);
    }
    if (!im->vista) { soltar_imagen(im); return NULL; }
    return im;
}

imagen_nota *imagen_de_pixbuf(GdkPixbuf *pixbuf) {
    return imagen(pixbuf, NULL);
}

void pintar_imagen(cairo_t *cr, imagen_nota *im, kv_rect caja, double alfa) {
    int w = cairo_image_surface_get_width(im->vista), h = cairo_image_surface_get_height(im->vista);
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_translate(cr, caja.x0, caja.y0);
    cairo_scale(cr, (caja.x1-caja.x0)/w, (caja.y1-caja.y0)/h);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_clip(cr);
    cairo_set_source_surface(cr, im->vista, 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint_with_alpha(cr, alfa);
    cairo_restore(cr);
}

typedef struct carga {
    GFile *archivo;
    GCancellable *cancelar;
    imagen_nota *im;
    GError *error;
    bool jpeg;
} carga;

static void tamano(GdkPixbufLoader *loader, int w, int h, carga *c) {
    if (c->jpeg) {
        medidas(&w, &h);
        gdk_pixbuf_loader_set_size(loader, w, h);
        return;
    }
    /* Consultar el límite de RGBA del escritor antes de reservar los píxeles. */
    const uint8_t muestra[4] = {0};
    kv_imagen png = {.rgba=muestra, .ancho=w, .alto=h};
    if (!kv_imagen_tam(&png, NULL, NULL)) {
        gdk_pixbuf_loader_set_size(loader, 1, 1);
        g_set_error_literal(&c->error, G_IO_ERROR, G_IO_ERROR_FAILED, T("La imagen es demasiado grande para el PDF."));
    }
}

static void leer(documento *d, gpointer datos) {
    (void)d;
    carga *c = datos;
    GFileInputStream *f = g_file_read(c->archivo, c->cancelar, &c->error);
    if (!f) return;
    GdkPixbufLoader *loader = NULL;
    GByteArray *original = NULL;
    guint8 buf[32768];
    gsize n = 0;
    while (!c->error && g_input_stream_read_all(G_INPUT_STREAM(f), buf, sizeof(buf), &n, c->cancelar, &c->error) && n) {
        if (!loader) {
            c->jpeg = n >= 2 && buf[0] == 0xff && buf[1] == 0xd8;
            if (!c->jpeg && (n < 8 || memcmp(buf, "\211PNG\r\n\032\n", 8))) break;
            loader = gdk_pixbuf_loader_new_with_type(c->jpeg ? "jpeg" : "png", &c->error);
            if (!loader) break;
            g_signal_connect(loader, "size-prepared", G_CALLBACK(tamano), c);
            if (c->jpeg) original = g_byte_array_new();
        }
        if (original) {
            if (n > G_MAXUINT-original->len) {
                g_set_error_literal(&c->error, G_IO_ERROR, G_IO_ERROR_FAILED,
                                    T("El archivo de imagen es demasiado grande."));
                break;
            }
            g_byte_array_append(original, buf, (guint)n);
        }
        GError *error = NULL;
        if (!gdk_pixbuf_loader_write(loader, buf, n, &error)) {
            if (!c->error) c->error = error;
            else g_clear_error(&error);
            break;
        }
    }
    g_object_unref(f);
    if (!loader) return;
    GError *error = NULL;
    bool bien = gdk_pixbuf_loader_close(loader, &error);
    if (!c->error) c->error = error;
    else g_clear_error(&error);
    if (bien && !c->error && !g_cancellable_is_cancelled(c->cancelar)) {
        GdkPixbuf *p = gdk_pixbuf_loader_get_pixbuf(loader);
        GdkPixbuf *orientada = p ? gdk_pixbuf_apply_embedded_orientation(p) : NULL;
        GBytes *jpeg = original ? g_byte_array_free_to_bytes(original) : NULL;
        original = NULL;
        c->im = imagen(orientada, jpeg);
        if (jpeg) g_bytes_unref(jpeg);
        g_clear_object(&orientada);
    }
    if (original) g_byte_array_unref(original);
    g_object_unref(loader);
}

static void liberar(gpointer datos) {
    carga *c = datos;
    g_clear_object(&c->archivo);
    g_clear_object(&c->cancelar);
    g_clear_error(&c->error);
    soltar_imagen(c->im);
    g_free(c);
}

static void lista(ventana *v, documento *d, gpointer datos) {
    (void)d;
    carga *c = datos;
    if (v->notas.pendiente != c->cancelar) return;
    terminar_anotacion(v);
    if (c->im) situar_imagen(v, c->im, -1, NULL);
    else aviso(v, c->error ? c->error->message : T("No se pudo leer la imagen. Elige un PNG o un JPEG."));
}

void cargar_imagen(ventana *v, GFile *archivo) {
    if (!archivo || !permite_editar(v)) return;
    elegir_util(v, KV_NOTA_OTRA);
    carga *c = g_new0(carga, 1);
    c->archivo = g_object_ref(archivo);
    c->cancelar = iniciar_anotacion(v);
    tarea(v, v->doc, c, leer, lista, liberar);
}

static void elegida(GtkDialog *dlg, int respuesta, ventana *v) {
    GFile *f = respuesta == GTK_RESPONSE_ACCEPT ? gtk_file_chooser_get_file(GTK_FILE_CHOOSER(dlg)) : NULL;
    g_signal_handlers_disconnect_by_func(dlg, (gpointer)G_CALLBACK(gtk_widget_destroyed), &v->notas.editor);
    v->notas.editor = NULL;
    cerrar_selector(dlg);
    if (f) {
        cargar_imagen(v, f);
        g_object_unref(f);
    }
}

void elegir_imagen(ventana *v) {
    if (v->presentacion || v->notas.editor || !permite_editar(v)) return;
    GtkWidget *dlg = v->notas.editor = gtk_file_chooser_dialog_new(T("Insertar imagen"), GTK_WINDOW(v->marco),
        GTK_FILE_CHOOSER_ACTION_OPEN, T("_Cancelar"), GTK_RESPONSE_CANCEL, T("_Insertar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkFileFilter *filtro = gtk_file_filter_new();
    gtk_file_filter_set_name(filtro, T("Imágenes PNG y JPEG"));
    gtk_file_filter_add_mime_type(filtro, "image/png");
    gtk_file_filter_add_mime_type(filtro, "image/jpeg");
    gtk_file_filter_add_pattern(filtro, "*.[Pp][Nn][Gg]");
    gtk_file_filter_add_pattern(filtro, "*.[Jj][Pp][Gg]");
    gtk_file_filter_add_pattern(filtro, "*.[Jj][Pp][Ee][Gg]");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), filtro);
    g_signal_connect(dlg, "destroy", G_CALLBACK(gtk_widget_destroyed), &v->notas.editor);
    g_signal_connect(dlg, "response", G_CALLBACK(elegida), v);
    gtk_widget_show(dlg);
}

static void elegir_origen(GtkButton *boton, ventana *v) {
    gtk_popover_popdown(gtk_menu_button_get_popover(GTK_MENU_BUTTON(v->notas.insertar)));
    if (g_object_get_data(G_OBJECT(boton), "firma")) dibujar_firma(v, -1, (kv_rect){0});
    else elegir_imagen(v);
}

GtkWidget *boton_insertar(ventana *v) {
    GtkWidget *b = gtk_menu_button_new();
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(b, T("Insertar una imagen o dibujar una firma"));
    nombre_accesible(b, T("Imagen o firma"));
    GtkWidget *flecha = gtk_bin_get_child(GTK_BIN(b));
    if (flecha) gtk_container_remove(GTK_CONTAINER(b), flecha);
    GtkWidget *cara = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_container_add(GTK_CONTAINER(cara), simbolo("insert-image-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_container_add(GTK_CONTAINER(cara), simbolo("pan-down-symbolic", GTK_ICON_SIZE_MENU));
    gtk_container_add(GTK_CONTAINER(b), cara);
    GtkWidget *pop = gtk_popover_new(b);
    GtkWidget *menu = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_container_set_border_width(GTK_CONTAINER(menu), 5);
    for (int i = 0; i < 2; i++) {
        const char *accion = i ? T("Dibujar firma…") : T("Insertar imagen…");
        const char *atajo = i ? T("Ctrl+Mayús+D") : T("Ctrl+Mayús+I");
        GtkWidget *item = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(item), GTK_RELIEF_NONE);
        nombre_accesible(item, accion);
        gtk_widget_set_tooltip_text(item, atajo);
        GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 24);
        GtkWidget *a = gtk_label_new(accion), *t = gtk_label_new(atajo);
        gtk_label_set_xalign(GTK_LABEL(a), 0);
        gtk_style_context_add_class(gtk_widget_get_style_context(t), "dim-label");
        gtk_box_pack_start(GTK_BOX(fila), a, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(fila), t, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(item), fila);
        g_object_set_data(G_OBJECT(item), "firma", GINT_TO_POINTER(i));
        g_signal_connect(item, "clicked", G_CALLBACK(elegir_origen), v);
        gtk_container_add(GTK_CONTAINER(menu), item);
    }
    gtk_container_add(GTK_CONTAINER(pop), menu);
    gtk_widget_show_all(menu);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(b), pop);
    return b;
}
