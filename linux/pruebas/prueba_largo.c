/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un documento largo recién abierto: seleccionar todo y resaltar marca también las páginas que nadie ha leído todavía.
 * Su nombre es el más largo que admite el sistema de ficheros: hay que poder guardar en él y proponer otro que quepa. */
#include "pruebas_gtk.h"

enum { PAGINAS = 300, RENGLONES = 2, ABRIR = 0, MARCAR, GUARDAR, HECHO };

typedef struct guion {
    ventana *v;
    char *carpeta, *ruta;
    int fase;
    gint64 limite;
} guion;

static char *preparar(const char *carpeta) {
    GPtrArray *obj = g_ptr_array_new_with_free_func(g_free);
    GString *hijos = g_string_new(NULL);
    for (int i = 0; i < PAGINAS; i++) g_string_append_printf(hijos, "%d 0 R ", 3+2*i);
    g_ptr_array_add(obj, g_strdup("<< /Type /Catalog /Pages 2 0 R >>"));
    g_ptr_array_add(obj, g_strdup_printf("<< /Type /Pages /Count %d /Kids [%s] /MediaBox [0 0 400 400] /Resources << /Font << "
                                         "/F << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >> >> >>", PAGINAS, hijos->str));
    for (int i = 0; i < PAGINAS; i++) {
        char *s = g_strdup_printf("BT /F 14 Tf 40 300 Td (Muelle %d) Tj 0 -30 Td (marea alta) Tj ET", i+1);
        g_ptr_array_add(obj, g_strdup_printf("<< /Type /Page /Parent 2 0 R /Contents %d 0 R >>", 4+2*i));
        g_ptr_array_add(obj, g_strdup_printf("<< /Length %zu >>\nstream\n%s\nendstream", strlen(s), s));
        g_free(s);
    }
    size_t n;
    uint8_t *pdf = pdf_de((const char *const *)obj->pdata, (int)obj->len, &n);
    GString *nombre = g_string_new("a");
    while (nombre->len < 251) g_string_append(nombre, "ñ");
    g_string_append(nombre, ".pdf");
    char *ruta = g_build_filename(carpeta, nombre->str, NULL);
    /* g_file_set_contents se vale de un temporal con el mismo nombre y algo más, y no cabe. */
    FILE *f = fopen(ruta, "wb");
    bool preparado = f && fwrite(pdf, 1, n, f) == n;
    if (f && fclose(f)) preparado = false;
    COMPROBAR(nombre->len == 255 && preparado, "preparar el documento largo");
    free(pdf);
    g_string_free(nombre, TRUE);
    g_string_free(hijos, TRUE);
    g_ptr_array_unref(obj);
    return ruta;
}

static int leidas(documento *d) {
    int n = 0;
    for (int p = 0; p < PAGINAS; p++) n += capa_de(d, p) != NULL;
    return n;
}

static void comprobar_marcas(const char *ruta) {
    kv_doc *d = kv_doc_abrir(ruta, NULL);
    COMPROBAR(d, "volver a abrir el documento guardado");
    int mal = 0;
    for (int p = 0; d && p < PAGINAS; p++) {
        kv_nota *notas;
        int n = kv_doc_notas(d, p, &notas);
        mal += n != 1 || notas->clase != KV_NOTA_RESALTADO || notas->n_cuadros != RENGLONES;
        kv_notas_liberar(notas, n);
    }
    COMPROBAR(!mal, "resaltar las %d páginas, cada una una vez y entera: %d mal", PAGINAS, mal);
    kv_doc_cerrar(d);
}

static void comprobar_nombre(const char *ruta) {
    char *s = nombre_copia(ruta, "copia");
    COMPROBAR(strlen(s) <= 255 && strlen(s) > 250 && g_utf8_validate(s, -1, NULL) && g_str_has_suffix(s, "ñ - copia.pdf"),
              "proponer un nombre que quepa: %zu bytes", strlen(s));
    g_free(s);
    s = nombre_copia("/tmp/Mareas.PDF", "copia");
    COMPROBAR(!strcmp(s, "Mareas - copia.pdf"), "el nombre corto, entero: %s", s);
    g_free(s);
}

static gboolean avanzar(gpointer datos) {
    guion *g = datos;
    ventana *v = g->v;
    documento *d = v->doc;
    if (g_get_monotonic_time() > g->limite) {
        COMPROBAR(false, "se agota el plazo en la fase %d", g->fase);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    if (g->fase == ABRIR && d && !gtk_widget_get_visible(v->espera)) {
        COMPROBAR(d->paginas == PAGINAS && leidas(d) < PAGINAS/2, "casi todo sin leer al seleccionar: %d", leidas(d));
        seleccionar_documento(v);
        marcar_seleccion(v, KV_NOTA_RESALTADO, 0xffdc38, NULL);
        g->fase = MARCAR;
    } else if (g->fase == MARCAR && !v->notas.pendiente && d->apuntes) {
        guardar_cambios(v, SEGUIR);
        g->fase = GUARDAR;
    } else if (g->fase == GUARDAR && !d->guardando) {
        COMPROBAR(!hay_cambios(d), "guardar en el propio fichero");
        comprobar_marcas(g->ruta);
        g->fase = HECHO;
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void comenzar(GtkApplication *app, guion *g) {
    g->v = crear_ventana(app, NULL);
    g->limite = g_get_monotonic_time()+90*G_USEC_PER_SEC;
    abrir(g->v, g->ruta, NULL);
    g_timeout_add(5, avanzar, g);
}

int main(int argc, char **argv) {
    (void)argc;
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    guion g = {.carpeta=g_dir_make_tmp("kriptaview-XXXXXX", NULL)};
    if (!g.carpeta) return 1;
    g_setenv("XDG_DATA_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CONFIG_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CACHE_HOME", g.carpeta, TRUE);
    g.ruta = preparar(g.carpeta);
    comprobar_nombre(g.ruta);
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), 1, argv);
    COMPROBAR(fallos || g.fase == HECHO, "terminó en la fase %d", g.fase);
    g_object_unref(app);
    olvidar_recientes();
    vaciar(g.carpeta);
    g_free(g.carpeta);
    g_free(g.ruta);
    if (!fallos) printf("Largo: %d páginas resaltadas y guardadas sin haberlas leído antes.\n", PAGINAS);
    return r || fallos ? 1 : 0;
}
