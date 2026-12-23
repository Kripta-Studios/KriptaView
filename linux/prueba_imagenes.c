/* SPDX-License-Identifier: AGPL-3.0-only */
/* Desde la apertura asíncrona hasta los píxeles de la copia. La primera
 * imagen tiene transparencia, la segunda se orienta al leer el Exif. */
#include "lector.h"
#include "prueba.h"
#include <glib/gstdio.h>

void pulsar_tecla(GtkWidget *w, guint tecla, guint estado);
void contacto(ventana *v, GdkEventType tipo, int dedo, double x, double y);

static bool preparar(const char *archivo, const char *png, const char *jpg) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] >> >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 400 360] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [4 0 R] >>",
        "<< /Type /Annot /Subtype /Widget /FT /Sig /T (Firma) /Rect [135 155 265 205] /P 3 0 R >>"
    };
    size_t largo;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &largo);
    bool bien = g_file_set_contents(archivo, (const char *)pdf, (gssize)largo, NULL);
    free(pdf);
    if (!bien) return false;

    GdkPixbuf *p = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 48, 24);
    for (int y = 0; y < 24; y++) {
        guint8 *fila = gdk_pixbuf_get_pixels(p)+gdk_pixbuf_get_rowstride(p)*y;
        for (int x = 0; x < 48; x++) {
            fila[4*x] = x < 16 ? 255 : 0;
            fila[4*x+1] = x < 16 ? 0 : 255;
            fila[4*x+2] = 0;
            fila[4*x+3] = x < 16 ? 255 : x < 32 ? 128 : 0;
        }
    }
    bien = gdk_pixbuf_save(p, png, "png", NULL, NULL);
    g_object_unref(p);
    if (!bien) return false;
    p = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 32, 16);
    for (int y = 0; y < 16; y++) {
        guint8 *fila = gdk_pixbuf_get_pixels(p)+gdk_pixbuf_get_rowstride(p)*y;
        for (int x = 0; x < 32; x++) {
            fila[3*x] = x < 16 ? 255 : 0;
            fila[3*x+1] = 0;
            fila[3*x+2] = x < 16 ? 0 : 255;
        }
    }
    char *imagen = NULL;
    gsize n = 0;
    bien = gdk_pixbuf_save_to_buffer(p, &imagen, &n, "jpeg", NULL, "quality", "98", NULL);
    g_object_unref(p);
    if (!bien) return false;
    static const char exif[] = "\xff\xe1\x00\x22" "Exif\0\0II\x2a\0\x08\0\0\0\x01\0"
                               "\x12\x01\x03\0\x01\0\0\0\x06\0\0\0\0\0\0\0";
    GString *s = g_string_new_len(imagen, 2);
    g_string_append_len(s, exif, sizeof(exif)-1);
    g_string_append_len(s, imagen+2, n-2);
    g_string_append(s, "DESPUES-DE-LA-FOTO");
    bien = g_file_set_contents(jpg, s->str, s->len, NULL);
    g_string_free(s, TRUE);
    g_free(imagen);
    return bien;
}

static void filas(void) {
    guint8 px[] = {99,8,7,128,66,33,23,255,1,1,1,1, 120,80,40,255,50,253,81,0};
    GdkPixbuf *p = gdk_pixbuf_new_from_data(px, GDK_COLORSPACE_RGB, TRUE, 8, 2, 2, 12, NULL, NULL);
    imagen_nota *im = imagen_de_pixbuf(p);
    g_object_unref(p);
    COMPROBAR(im && im->original.rgba && !memcmp(im->original.rgba, px, 8) &&
              !memcmp(im->original.rgba+8, px+12, 8), "RGBA sin relleno de fila ni premultiplicación");
    soltar_imagen(im);
    guint8 rgb[] = {35,77,115,0,66,199,248};
    p = gdk_pixbuf_new_from_data(rgb, GDK_COLORSPACE_RGB, FALSE, 8, 1, 2, 4, NULL, NULL);
    im = imagen_de_pixbuf(p);
    g_object_unref(p);
    COMPROBAR(im && im->original.rgba && im->original.rgba[3] == 255 && im->original.rgba[4] == 66 &&
              im->original.rgba[6] == 248 && im->original.rgba[7] == 255, "RGB alineado con alfa opaco");
    soltar_imagen(im);
}

static void cargar(ventana *v, const char *nombre) {
    GFile *f = g_file_new_for_path(nombre);
    cargar_imagen(v, f);
    g_object_unref(f);
    COMPROBAR(v->notas.pendiente && !colocando(v), "la lectura se inicia en segundo plano");
}

static void desplazar_imagen(ventana *v, int x, int y) {
    kv_vista *a = v->doc->vista;
    double x0, y0, x1, y1;
    kv_vista_a_pantalla(a, 0, 200, 180, &x0, &y0);
    kv_vista_a_pantalla(a, 0, x, y, &x1, &y1);
    pulsar_posicion(v, x0/v->escala, y0/v->escala);
    arrastrar_nota(v, x1/v->escala, y1/v->escala, true);
}

static bool color(const guint8 *p, int r, int g, int b) {
    return abs(p[0]-r) < 14 && abs(p[1]-g) < 14 && abs(p[2]-b) < 14;
}

static void comprobar_pixeles(const guint8 *px, int ancho, int alto) {
    double z = MIN(ancho/400., alto/360.);
    int x0 = (int)lround((ancho-400*z)*.5), y0 = (int)lround((alto-360*z)*.5);
    int dx[] = {135, 200, 265, 348, 348}, dy[] = {180, 180, 180, 60, 120};
    int valores[][3] = {{255,0,0},{127,255,127},{255,255,255},{255,0,0},{0,0,255}};
    for (int i = 0; i < 5; i++) {
        int x = x0+(int)lround(dx[i]*z), y = y0+(int)lround(dy[i]*z);
        const guint8 *p = px+4*(y*ancho+x);
        COMPROBAR(color(p, valores[i][0], valores[i][1], valores[i][2]),
                  "muestra %d en %d×%d, posición %d,%d: %d,%d,%d", i, ancho, alto, x, y, p[0], p[1], p[2]);
    }
}

static void comprobar_lienzo(ventana *v) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 400, 360);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    dibujar_sellos(v->doc, 0, cr);
    dibujar_posicion(v, 0, cr, 1);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    guint8 *px = g_malloc(4*400*360);
    for (int y = 0; y < 360; y++) {
        const guint32 *p = (const guint32 *)(cairo_image_surface_get_data(s)+y*cairo_image_surface_get_stride(s));
        for (int x = 0; x < 400; x++) {
            guint8 *u = px+4*(400*y+x);
            u[0] = p[x]>>16; u[1] = p[x]>>8; u[2] = p[x]; u[3] = p[x]>>24;
        }
    }
    comprobar_pixeles(px, 400, 360);
    cairo_surface_destroy(s);
    g_free(px);
}

static void comprobar_salida(const char *nombre, bool papel) {
    kv_err error;
    kv_doc *pdf = kv_doc_abrir(nombre, &error);
    if (!pdf) { COMPROBAR(false, "abrir la salida de imágenes"); return; }
    float w, h;
    kv_doc_tam(pdf, 0, &w, &h);
    int a = (int)lround(w), b = (int)lround(h);
    kv_pintar q = {.ancho=a, .alto=b, .w=a, .h=b, .pixel=KV_RGBA, .hilos=2};
    guint8 *px = g_malloc0_n((gsize)a*b, 4);
    COMPROBAR(!kv_doc_pintar(pdf, &q, px, 4u*a), "dibujar la salida");
    comprobar_pixeles(px, a, b);
    g_free(px);
    if (!papel) {
        kv_nota *lista = NULL;
        int n = kv_doc_notas(pdf, 0, &lista), png = 0, jpg = 0;
        for (int i = 0; i < n; i++) {
            kv_nota *s = lista+i;
            if (s->clase != KV_NOTA_SELLO || s->recolorea) continue;
            float w = s->caja.x1-s->caja.x0, h = s->caja.y1-s->caja.y0;
            if (fabs(w-2*h) < .02 && !g_strcmp0(s->texto, "Transparencia")) png++;
            if (fabs(h-2*w) < .02) jpg++;
        }
        COMPROBAR(png == 1 && jpg == 1, "conservar los dos sellos, las proporciones y el comentario");
        kv_notas_liberar(lista, n);
        char *bytes = NULL;
        gsize largo;
        COMPROBAR(g_file_get_contents(nombre, &bytes, &largo, NULL) &&
                  !memmem(bytes, largo, "DESPUES-DE-LA-FOTO", 18) && !memmem(bytes, largo, "Exif\0", 5) &&
                  memmem(bytes, largo, "/DCTDecode", 10), "JPEG sin volver a comprimir, sin EXIF ni cola");
        g_free(bytes);
    }
    kv_doc_cerrar(pdf);
}

static void comprobar_png(ventana *v, capa *c) {
    const kv_nota *notas;
    COMPROBAR(colocando(v) && !hay_cambios(v->doc), "esperar confirmación para añadir la imagen");
    if (fallos) return;
    pulsar_tecla(v->marco, GDK_KEY_Return, 0);
    COMPROBAR(notas_pagina(v->doc, c, &notas) == 1 && notas[0].clase == KV_NOTA_SELLO &&
              !notas[0].recolorea && notas[0].id < 0, "una imagen editable sin color");
    double x, y;
    kv_vista_a_pantalla(v->doc->vista, 0, 200, 180, &x, &y);
    COMPROBAR(abrir_elemento(v, x/v->escala, y/v->escala) && v->notas.editor,
              "pulsar el sello recién añadido sobre el campo de firma");
    if (fallos) return;
    GtkWidget *texto = gtk_window_get_focus(GTK_WINDOW(v->notas.editor));
    COMPROBAR(GTK_IS_TEXT_VIEW(texto), "editar el comentario");
    if (fallos) return;
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(texto)), "Transparencia", -1);
    gtk_dialog_response(GTK_DIALOG(v->notas.editor), GTK_RESPONSE_ACCEPT);
    activar(v, "deshacer");
    activar(v, "deshacer");
    COMPROBAR(!hay_cambios(v->doc), "deshacer comentario e imagen");
    activar(v, "rehacer");
    activar(v, "rehacer");
    COMPROBAR(notas_pagina(v->doc, c, &notas) == 1 && !g_strcmp0(notas[0].texto, "Transparencia"),
              "rehacer el sello y su descripción");
}

GtkWidget *buscar_hijo(GtkWidget *w, GType tipo);

static void dedo(GtkWidget *papel, GdkEventType tipo, int x, int y) {
    static int id;
    GdkEvent *e = gdk_event_new(tipo);
    e->touch.window = g_object_ref(gtk_widget_get_window(papel));
    e->touch.sequence = (GdkEventSequence *)&id;
    e->touch.x = x;
    e->touch.y = y;
    gboolean usado = FALSE;
    g_signal_emit_by_name(papel, "touch-event", e, &usado);
    COMPROBAR(usado, "el papel recibe el contacto");
    gdk_event_free(e);
}

static void comenzar_firma(ventana *v, capa *c) {
    pulsar_tecla(v->marco, GDK_KEY_D, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    GtkWidget *dlg = v->notas.editor;
    COMPROBAR(dlg && !gtk_widget_get_sensitive(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT)),
              "el botón de colocar espera al primer trazo");
    if (dlg) gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_CANCEL);
    COMPROBAR(!v->notas.editor && !v->notas.pos && !hay_cambios(v->doc), "cancelar no deja una imagen");
    if (c->n_campos != 1) { COMPROBAR(false, "falta el campo de firma"); return; }
    char *t = describir_campo(c, 0, v->doc);
    COMPROBAR(strstr(t, "sin firmar") && strstr(t, "imagen"), "explicar el campo en F8");
    g_free(t);
    kv_campo firmado = c->campos[0];
    firmado.marcado = true;
    COMPROBAR(!permite_firma_visible(v->doc, &firmado), "respetar un campo firmado");
    firmado.marcado = false;
    firmado.marcas |= KV_CAMPO_SOLO_LECTURA;
    COMPROBAR(!permite_firma_visible(v->doc, &firmado), "respetar el campo de solo lectura");
    double x, y;
    kv_vista_a_pantalla(v->doc->vista, 0, 200, 180, &x, &y);
    COMPROBAR(abrir_elemento(v, x/v->escala, y/v->escala) && v->notas.editor, "abrir la firma en su recuadro");
}

static void verificar_firma(ventana *v) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 400, 360);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr, .2, .8, .4);
    cairo_paint(cr);
    dibujar_sellos(v->doc, 0, cr);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    int tinta = 0, fondo = 0;
    for (int y = 155; y < 205; y++) {
        const guint32 *p = (const guint32 *)(cairo_image_surface_get_data(s)+y*cairo_image_surface_get_stride(s));
        for (int x = 135; x < 265; x++) {
            if (((p[x]>>8)&255) < 150) tinta++;
            if (p[x] == 0xff33cc66U) fondo++;
        }
    }
    COMPROBAR(tinta > 60 && fondo > 5300, "firma de tinta transparente sin papel: %d de tinta y %d de fondo", tinta, fondo);
    cairo_surface_destroy(s);

    foto_edicion *f = tomar_foto(v->doc);
    kv_err error;
    kv_doc *d = abrir_foto(v->doc, f, &error);
    soltar_foto(f);
    if (!d) { COMPROBAR(false, "componer la copia con la firma visible"); return; }
    kv_nota *notas = NULL;
    int n = kv_doc_notas(d, 0, &notas);
    COMPROBAR(n == 1 && notas[0].clase == KV_NOTA_SELLO, "la rúbrica es un sello");
    if (n == 1) {
        kv_rect r = notas[0].caja;
        COMPROBAR(r.x0 >= 135 && r.x1 <= 265 && r.y0 >= 155 && r.y1 <= 205 &&
                  fabs(r.x0+r.x1-400) < .02 && fabs(r.y0+r.y1-360) < .02,
                  "firma ajustada al rectángulo reservado");
    }
    kv_notas_liberar(notas, n);
    kv_campo *campos = NULL;
    int m = kv_doc_campos(d, 0, &campos);
    COMPROBAR(m == 1 && campos[0].tipo == KV_CAMPO_FIRMA && !campos[0].marcado, "la firma digital sigue vacía");
    kv_campos_liberar(campos, m);
    kv_doc_cerrar(d);
}

static void terminar_firma(ventana *v, GtkWidget *papel) {
    GtkWidget *dlg = v->notas.editor;
    GtkWidget *ok = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    dedo(papel, GDK_TOUCH_BEGIN, 15, 20);
    dedo(papel, GDK_TOUCH_UPDATE, 280, 70);
    dedo(papel, GDK_TOUCH_CANCEL, 280, 70);
    COMPROBAR(!gtk_widget_get_sensitive(ok), "el contacto cancelado no forma parte del dibujo");
    dedo(papel, GDK_TOUCH_BEGIN, 80, 95);
    dedo(papel, GDK_TOUCH_UPDATE, 140, 32);
    dedo(papel, GDK_TOUCH_UPDATE, 205, 132);
    dedo(papel, GDK_TOUCH_UPDATE, 270, 41);
    dedo(papel, GDK_TOUCH_UPDATE, 345, 122);
    dedo(papel, GDK_TOUCH_END, 420, 91);
    COMPROBAR(gtk_widget_get_sensitive(ok), "el primer trazo permite continuar");
    pulsar_tecla(dlg, GDK_KEY_z, GDK_CONTROL_MASK);
    COMPROBAR(!gtk_widget_get_sensitive(ok) && !hay_cambios(v->doc), "deshacer dentro del diálogo");
    pulsar_tecla(dlg, GDK_KEY_Z, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    COMPROBAR(gtk_widget_get_sensitive(ok), "rehacer dentro del diálogo");
    pulsar_tecla(dlg, GDK_KEY_Return, GDK_CONTROL_MASK);
    COMPROBAR(!v->notas.editor && colocando(v) && !hay_cambios(v->doc), "presentar la firma antes de confirmar");
    if (fallos) return;
    double x, y;
    kv_vista_a_pantalla(v->doc->vista, 0, 60, 75, &x, &y);
    x /= v->escala; y /= v->escala;
    contacto(v, GDK_TOUCH_BEGIN, 0, x, y);
    contacto(v, GDK_TOUCH_UPDATE, 0, x+55, y+30);
    contacto(v, GDK_TOUCH_CANCEL, 0, x+55, y+30);
    COMPROBAR(colocando(v) && !hay_cambios(v->doc), "cancelar el contacto conserva la firma");
    ir_a(v, 0);
    COMPROBAR(colocando(v), "navegar no descarta un dibujo pendiente");
    pulsar_tecla(v->marco, GDK_KEY_Return, 0);
    verificar_firma(v);
    activar(v, "deshacer");
    COMPROBAR(!hay_cambios(v->doc), "retirar la firma en una sola operación");
}

int prueba_imagenes(ventana *principal, ventana **otra, const char *carpeta) {
    static char *ruta, *png, *jpg, *salida, *papel;
    static int paso;
    if (!*otra) {
        ruta = g_build_filename(carpeta, "imagenes.pdf", NULL);
        png = g_build_filename(carpeta, "señal.png", NULL);
        jpg = g_build_filename(carpeta, "vertical.jpg", NULL);
        salida = g_build_filename(carpeta, "insertadas.pdf", NULL);
        papel = g_build_filename(carpeta, "impresas.pdf", NULL);
        filas();
        COMPROBAR(preparar(ruta, png, jpg), "preparar imágenes de prueba");
        if (fallos) goto fin;
        *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(principal->marco)), ruta);
        return 0;
    }
    ventana *v = *otra;
    documento *d = v->doc;
    capa *c = capa_de(d, 0);
    if (!c || v->primera_pintura || v->notas.pendiente || d->guardando || v->impresiones) return 0;
    switch (paso) {
    case 0:
        ajustar(v, KV_AJUSTE_PAGINA);
        comenzar_firma(v, c);
        break;
    case 1: {
        GtkWidget *papel_firma = buscar_hijo(v->notas.editor, GTK_TYPE_DRAWING_AREA);
        COMPROBAR(papel_firma, "zona de dibujo");
        if (fallos) goto fin;
        if (gtk_widget_get_allocated_width(papel_firma) < 400) return 0;
        terminar_firma(v, papel_firma);
        if (fallos) goto fin;
        cargar(v, jpg);
        pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
        COMPROBAR(!v->notas.pendiente && !colocando(v), "cancelar la lectura");
        cargar(v, png);
        break;
    }
    case 2:
        comprobar_png(v, c);
        if (!fallos) cargar(v, jpg);
        break;
    case 3:
        COMPROBAR(colocando(v), "colocar la foto girada");
        if (fallos) goto fin;
        desplazar_imagen(v, 348, 90);
        comprobar_lienzo(v);
        pulsar_tecla(v->marco, GDK_KEY_Return, 0);
        comprobar_lienzo(v);
        if (fallos) goto fin;
        guardar_en(v, salida, false);
        imprimir(v, papel);
        /* La captura en curso retiene los datos de las dos imágenes. */
        activar(v, "deshacer");
        break;
    default:
        comprobar_salida(salida, false);
        comprobar_salida(papel, true);
        activar(v, "rehacer");
        comprobar_lienzo(v);
        cargar(v, jpg);
        goto fin;
    }
    paso++;
    if (!fallos) return 0;
fin:
    if (*otra) gtk_widget_destroy((*otra)->marco);
    *otra = NULL;
    g_remove(ruta); g_remove(png); g_remove(jpg); g_remove(salida); g_remove(papel);
    g_free(ruta); g_free(png); g_free(jpg); g_free(salida); g_free(papel);
    return fallos ? -1 : 1;
}
