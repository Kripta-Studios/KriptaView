/* SPDX-License-Identifier: AGPL-3.0-only */
/* Valores en tres lugares: edición, página y F8. Los cálculos de la vista
 * son provisionales y no se mezclan con lo que se entrega al guardar. */
#include "pruebas_gtk.h"
#include <glib/gstdio.h>

#define EUROS "/F << /S /JavaScript /JS (AFNumber_Format\\(2, 2, 0, 0, \" \\\\u20AC\", false\\)) >>"

static bool crear_formulario(const char *ruta) {
    static const char *const objetos[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm << /DA (/Helv 0 Tf 0 g) "
        "/Fields [4 0 R 5 0 R 6 0 R 7 0 R 8 0 R 9 0 R 10 0 R] /CO [5 0 R 6 0 R 7 0 R] >> >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 310 320] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [4 0 R 5 0 R 6 0 R 7 0 R 8 0 R 9 0 R 10 0 R] >>",
        "<< /Subtype /Widget /FT /Tx /T (Precio) /Q 2 /Rect [20 250 210 280] /V (1.234) /AA << " EUROS " >> >>",
        "<< /Subtype /Widget /FT /Tx /T (Suma) /Q 2 /Rect [20 200 210 230] /V (0) /Ff 1 /AA << " EUROS
        " /C << /S /JavaScript /JS (event.value=getField\\('Precio'\\).value * 2;) >> >> >>",
        "<< /Subtype /Widget /FT /Tx /T (Ajuste) /Rect [20 150 210 180] /V (0) /AA << "
        "/F << /S /JavaScript /JS (AFNumber_Format\\(2, 2, 1, 0, \" \\\\u20AC\", false\\)) >> "
        "/C << /S /JavaScript /JS (event.value=getField\\('Suma'\\).value * -0.5;) >> >> >>",
        "<< /Subtype /Widget /FT /Tx /T (Otro) /Rect [20 100 210 130] /Ff 1 /F 4 /V (42) "
        "/AA << /C << /S /JavaScript /JS (event.value=otraCuenta\\(\\);) >> >> >>",
        "<< /Subtype /Widget /FT /Tx /T (Codigo) /Rect [20 50 210 80] /MaxLen 5 /Ff 16777216 /V (17309) >>",
        "<< /Subtype /Widget /FT /Tx /T (Giro) /Rect [235 50 270 285] /MK << /R 90 >> /V (Rosa) >>",
        "<< /Subtype /Widget /FT /Tx /T (Color) /Rect [20 10 210 40] /F 4 /V (Verde) /AP << /N 11 0 R >> >>",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 190 30] /Length 34 >>\nstream\n"
        "0.12 0.62 0.21 rg 0 0 190 30 re f\nendstream"
    };
    size_t n;
    uint8_t *pdf = pdf_de(objetos, G_N_ELEMENTS(objetos), &n);
    bool ok = g_file_set_contents(ruta, (const char *)pdf, (gssize)n, NULL);
    free(pdf);
    return ok;
}

static bool contiene(capa *c, int i, documento *d, const char *s) {
    char *t = describir_campo(c, i, d);
    bool si = strstr(t, s) != NULL;
    if (!si) g_printerr("Se esperaba %s en «%s»\n", s, t);
    g_free(t);
    return si;
}

static bool descripcion_contiene(GtkWidget *entrada, const char *s) {
    AtkRelationSet *conjunto = atk_object_ref_relation_set(gtk_widget_get_accessible(entrada));
    AtkRelation *r = atk_relation_set_get_relation_by_type(conjunto, ATK_RELATION_DESCRIBED_BY);
    GPtrArray *objetos = r ? atk_relation_get_target(r) : NULL;
    const char *texto = objetos && objetos->len ? atk_object_get_name(g_ptr_array_index(objetos, 0)) : NULL;
    bool si = texto && strstr(texto, s);
    g_object_unref(conjunto);
    return si;
}

static bool fila_contiene(GtkTreeView *vista, int i, const char *s) {
    GtkTreeIter fila;
    GtkTreeModel *m = gtk_tree_view_get_model(vista);
    if (!gtk_tree_model_iter_nth_child(m, &fila, NULL, i)) return false;
    char *t = NULL;
    gtk_tree_model_get(m, &fila, 0, &t, -1);
    bool si = t && strstr(t, s);
    g_free(t);
    return si;
}

/* Lo oscuro de «Otro», que no trae su dibujo, a 2 píxeles por punto. */
static int tinta_de_otro(cairo_surface_t *s) {
    int n = 0, paso = cairo_image_surface_get_stride(s);
    cairo_surface_flush(s);
    const guint8 *px = cairo_image_surface_get_data(s);
    for (int y = 380; y < 440; y++)
        for (int x = 40; x < 420; x++) n += px[y*paso+4*x+1] < 200;
    return n;
}

/* El valor de un campo sin dibujo propio, una sola vez: o el motor o nosotros. */
static void comprobar_una_vez(kv_doc *pdf) {
    kv_pintar q = {.ancho=620, .alto=640, .w=620, .h=640, .pixel=KV_BGRA, .hilos=2};
    cairo_surface_t *buf[4];
    for (int i = 0; i < 4; i++) {
        buf[i] = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 620, 640);
        cairo_t *cr = cairo_create(buf[i]);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_destroy(cr);
        cairo_surface_flush(buf[i]);
    }
    for (int i = 0; i < 2; i++) {
        q.sin_valores = i && plataforma_cairo(NULL).sin_valores;
        COMPROBAR(!kv_doc_pintar(pdf, &q, cairo_image_surface_get_data(buf[i]), (size_t)cairo_image_surface_get_stride(buf[i])), "dibujar la página");
        cairo_surface_mark_dirty(buf[i]);
    }
    COMPROBAR(tinta_de_otro(buf[0]) > 10, "una portada lleva el valor");
    COMPROBAR(!tinta_de_otro(buf[1]), "en la página, el motor no escribe el valor que escribimos nosotros");
    q.sin_valores = false;
    COMPROBAR(completar_campos_impresos(pdf, &q, buf[2]) && pintar_hoja_impresa(pdf, q, buf[3]), "la hoja impresa");
    int solo = tinta_de_otro(buf[2]), hoja = tinta_de_otro(buf[3]);
    COMPROBAR(solo > 10 && hoja == solo, "en papel el valor sale una vez, %d píxeles y %d", hoja, solo);
    for (int i = 0; i < 4; i++) cairo_surface_destroy(buf[i]);
}

static void comprobar_dibujo(capa *c, documento *d) {
    cairo_surface_t *buf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 620, 640);
    kv_pintar q = {.ancho=620, .alto=640, .w=620, .h=640, .pixel=KV_BGRA, .hilos=2,
                   .sin_valores=plataforma_cairo(NULL).sin_valores};
    int paso = cairo_image_surface_get_stride(buf), rojos = 0, codigo = 0, giro = 0, fijo = 0, verdes = 0;
    guint8 *px = cairo_image_surface_get_data(buf);
    COMPROBAR(!kv_doc_pintar(d->pdf, &q, px, (size_t)paso), "dibujar el formulario con su aspecto original");
    cairo_surface_mark_dirty(buf);
    cairo_t *cr = cairo_create(buf);
    cairo_scale(cr, 2, 2);
    pintar_campos(cr, c, d, false);
    cairo_surface_flush(buf);
    for (int y = 0; y < 640; y++) {
        const guint32 *linea = (const guint32 *)(px+y*paso);
        for (int x = 0; x < 620; x++) {
            guint32 p = linea[x];
            if (y >= 280 && y < 340 && x >= 40 && x < 420)
                rojos += ((p>>16)&255) > 125 && ((p>>8)&255) < 70 && (p&255) < 70;
            if (y >= 565 && y < 615 && x >= 45 && x < 415)
                verdes += ((p>>16)&255) < 70 && ((p>>8)&255) > 120 && (p&255) < 85;
            if (((p>>8)&255) < 70) {
                if (y >= 380 && y < 440 && x >= 40 && x < 420) fijo++;
                if (y >= 480 && y < 538 && x >= 40 && x < 420) codigo |= 1 << ((x-40)/76);
                if (x >= 470 && x < 540 && y >= 70 && y < 538) giro++;
            }
        }
    }
    COMPROBAR(rojos > 10, "el ajuste negativo se distingue en la página, %d píxeles", rojos);
    COMPROBAR(codigo == 31 && giro > 10, "cinco casillas y texto girado, %d y %d", codigo, giro);
    COMPROBAR(fijo > 10 && verdes == 370*50, "suplir el texto de solo lectura y conservar el dibujo verde, %d y %d", fijo, verdes);
    cairo_destroy(cr);
    cairo_surface_destroy(buf);
}

/* Solo «Otro» tiene valor sin dibujo propio y permiso de impresión.
 * El campo verde ya se ve en la página, el código es solo de pantalla. */
static void comprobar_giros(kv_doc *pdf) {
    for (int giro = 0; giro < 360; giro += 90) {
        int a = giro%180 ? 640 : 620, b = giro%180 ? 620 : 640;
        kv_pintar q = {.ancho=a, .alto=b, .w=a, .h=b, .pixel=KV_BGRA, .giro=giro};
        cairo_surface_t *buf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, a, b);
        cairo_t *cr = cairo_create(buf);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_destroy(cr);
        COMPROBAR(completar_campos_impresos(pdf, &q, buf), "completar campos a %d grados", giro);
        cairo_surface_flush(buf);
        int dentro = 0, fuera = 0, paso = cairo_image_surface_get_stride(buf);
        guint8 *px = cairo_image_surface_get_data(buf);
        for (int y = 0; y < b; y++) {
            const guint32 *linea = (const guint32 *)(px+y*paso);
            for (int x = 0; x < a; x++) {
                if ((linea[x] & 0x00ffffff) == 0x00ffffff) continue;
                int u = giro == 0 ? x : giro == 90 ? y : giro == 180 ? 619-x : 619-y;
                int v = giro == 0 ? y : giro == 90 ? 639-x : giro == 180 ? 639-y : x;
                if (u >= 40 && u < 420 && v >= 380 && v < 440) dentro++;
                else fuera++;
            }
        }
        COMPROBAR(dentro > 10 && !fuera, "giro %d, tinta dentro del campo %d y fuera %d", giro, dentro, fuera);
        cairo_surface_destroy(buf);
    }
}

/* Encontrar en la salida de GTK el campo verde, de 190 puntos, y a partir
 * de él las dos filas anteriores, sin asumir tamaño ni márgenes del papel. */
static void comprobar_papel(const char *ruta) {
    kv_err error;
    kv_doc *pdf = kv_doc_abrir(ruta, &error);
    COMPROBAR(pdf, "abrir la impresión del formulario");
    if (!pdf) return;
    float w, h;
    kv_doc_tam(pdf, 0, &w, &h);
    int a = (int)round(w), b = (int)round(h);
    kv_pintar q = {.ancho=a, .alto=b, .w=a, .h=b, .hilos=2, .pixel=KV_RGBA};
    guint8 *px = g_malloc0_n((gsize)a*b, 4);
    COMPROBAR(!kv_doc_pintar(pdf, &q, px, 4u*a), "dibujar la impresión del formulario");
    int x0 = a, y0 = b, x1 = -1;
    for (int y = 0; y < b; y++)
        for (int x = 0; x < a; x++) {
            const guint8 *p = px+4*(y*a+x);
            if (p[0] < 85 && p[1] > 105 && p[2] < 100) {
                x0 = MIN(x0, x); x1 = MAX(x1, x); y0 = MIN(y0, y);
            }
        }
    COMPROBAR(x1-x0 > 100, "encontrar el campo con aspecto propio al imprimir");
    if (x1 > x0) {
        double z = (x1-x0+1)/190.;
        int fijo = 0, codigo = 0;
        for (int y = 0; y < y0; y++)
            for (int x = x0; x <= x1; x++) {
                const guint8 *p = px+4*(y*a+x);
                if (p[0] > 100 || p[1] > 100 || p[2] > 100) continue;
                double arriba = (y0-y)/z;
                if (arriba > 60 && arriba < 90) fijo++;
                if (arriba > 10 && arriba < 40) codigo++;
            }
        COMPROBAR(fijo > 8 && !codigo, "en papel, el valor de solo lectura %d y el de solo pantalla %d", fijo, codigo);
    }
    g_free(px);
    kv_doc_cerrar(pdf);
}

static void comprobar_guardado(const char *ruta) {
    kv_err error;
    kv_doc *pdf = kv_doc_abrir(ruta, &error);
    kv_campo *k = NULL;
    int n = pdf ? kv_doc_campos(pdf, 0, &k) : 0;
    COMPROBAR(n == 7 && !g_strcmp0(k[0].valor, "258,25") && !g_strcmp0(k[1].valor, "516,5") &&
              !g_strcmp0(k[2].valor, "-258,25") && !g_strcmp0(k[3].valor, "42"), "importes de la copia");
    if (pdf) kv_doc_cerrar(pdf);
    kv_campos_liberar(k, n);
}

/* 0 mientras carga el documento o espera resultados, 1 si ha terminado. */
int prueba_calculos(ventana *principal, ventana **otra, const char *carpeta) {
    static char *ruta, *copia, *papel;
    static int paso, espera;
    if (!*otra) {
        ruta = g_build_filename(carpeta, "importes.pdf", NULL);
        copia = g_build_filename(carpeta, "importes guardados.pdf", NULL);
        papel = g_build_filename(carpeta, "importes impresos.pdf", NULL);
        COMPROBAR(crear_formulario(ruta), "preparar el formulario de cálculo");
        *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(principal->marco)), ruta);
        return 0;
    }
    ventana *v = *otra;
    documento *d = v->doc;
    capa *c = capa_de(d, 0);
    if (!c || v->primera_pintura || d->guardando || v->impresiones) return 0;
    COMPROBAR(c->n_campos == 7, "siete campos, leídos %d", c->n_campos);
    if (fallos) goto fin;
    const kv_campo *k = c->campos;
    switch (paso) {
    case 0: {
        COMPROBAR(contiene(c, 0, d, "1,23 €"), "no interpretar el punto de /V como separador de miles");
        editar_campo(v, c, k);
        GtkWidget *e = foco_dialogo(v);
        COMPROBAR(GTK_IS_ENTRY(e) && !strcmp(gtk_entry_get_text(GTK_ENTRY(e)), "1,234"), "editar sin formato");
        if (fallos) goto fin;
        COMPROBAR(descripcion_contiene(e, "1,23 €"), "vista previa del valor normalizado inicial");
        gtk_entry_set_text(GTK_ENTRY(e), "1.234,5");
        COMPROBAR(descripcion_contiene(e, "1.234,50 €"), "vista previa accesible al escribir");
        gtk_dialog_response(GTK_DIALOG(gtk_widget_get_toplevel(e)), GTK_RESPONSE_OK);
        COMPROBAR(d->calculando && contiene(c, 0, d, "1.234,50 €"), "aplicar formato y pedir los totales");
        COMPROBAR(d->aviso_calculo && contiene(c, 3, d, "sin cálculo automático"), "avisar de un total sin soporte");
        aviso(v, "Otro aviso");
        cambiar_campo(v, k, "99");
        activar(v, "deshacer");
        COMPROBAR(contiene(c, 0, d, "1.234,50 €"), "recuperar la última cantidad");
        activar(v, "rehacer");
        COMPROBAR(contiene(c, 0, d, "99,00 €"), "rehacer con un cálculo aún pendiente");
        COMPROBAR(!strcmp(gtk_label_get_text(GTK_LABEL(v->mensaje)), "Otro aviso"), "avisar solo una vez");
        activar(v, "elementos");
        break;
    }
    case 1: {
        GtkWidget *lista = foco_dialogo(v);
        if (d->calculando || !GTK_IS_TREE_VIEW(lista)) return 0;
        COMPROBAR(contiene(c, 1, d, "198,00 €"), "descartar los cálculos antiguos");
        GtkTreePath *fila = gtk_tree_path_new_from_indices(1, -1);
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(lista), fila, NULL, FALSE);
        gtk_tree_path_free(fila);
        /* Forzar una entrega tardía cuando F8 ya ha creado las filas. */
        cambiar_campo(v, k, "258,25");
        COMPROBAR(d->calculando && contiene(c, 1, d, "calculando"), "no mostrar un total desfasado");
        break;
    }
    case 2: {
        GtkWidget *lista = foco_dialogo(v);
        if (d->calculando || !GTK_IS_TREE_VIEW(lista)) return 0;
        bool listo = fila_contiene(GTK_TREE_VIEW(lista), 1, "516,50 €");
        if (!listo && ++espera < 40) return 0;
        GtkTreePath *foco = NULL;
        gtk_tree_view_get_cursor(GTK_TREE_VIEW(lista), &foco, NULL);
        COMPROBAR(listo && foco && gtk_tree_path_get_indices(foco)[0] == 1, "actualizar el total sin mover el foco de F8");
        if (foco) gtk_tree_path_free(foco);
        COMPROBAR(fila_contiene(GTK_TREE_VIEW(lista), 2, "negativo") && contiene(c, 2, d, "258,25 €"),
                  "el lector de pantalla anuncia el signo aunque el formato solo use rojo");
        cerrar_lectura(v);
        COMPROBAR(g_hash_table_size(d->cambios) == 1 && d->calculados && g_hash_table_size(d->calculados) == 2,
                  "separar los dos cálculos del único campo editado");
        comprobar_dibujo(c, d);
        comprobar_giros(d->pdf);
        comprobar_una_vez(d->pdf);
        guardar_en(v, copia, false);
        imprimir(v, papel);
        break;
    }
    case 3:
        comprobar_guardado(copia);
        comprobar_papel(papel);
        cambiar_campo(v, k+2, "0");
        COMPROBAR(contiene(c, 2, d, "editado manualmente") && contiene(c, 2, d, "0,00 €"),
                  "sustituir el cálculo por cero aunque el valor inicial ya fuera cero");
        activar(v, "deshacer");
        for (int i = 0; i < 3; i++) activar(v, "deshacer");
        COMPROBAR(!d->calculados && contiene(c, 0, d, "1,23 €"), "deshacer todos los cambios");
        break;
    default:
        if (d->calculando) return 0;
        COMPROBAR(!d->calculados && contiene(c, 1, d, "0,00 €"), "un resultado tardío no resucita un campo deshecho");
        cambiar_campo(v, k, "42");
        goto fin;
    }
    paso++;
    avanza();
    if (!fallos) return 0;
fin:
    gtk_widget_destroy(v->marco);
    *otra = NULL;
    g_remove(ruta); g_remove(copia); g_remove(papel);
    g_free(ruta); g_free(copia); g_free(papel);
    return fallos ? -1 : 1;
}
