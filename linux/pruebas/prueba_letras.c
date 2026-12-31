/* SPDX-License-Identifier: AGPL-3.0-only */
/* La letra que el PDF no lleva sale de una fuente que el motor no conoce y que solo encuentra Fontconfig. Con «ninguna», no hay de dónde
 * sacarla y el documento lo dice, que es lo que mira la ventana para avisar. */
#include "lector.h"
#include "letra.h"
#include "prueba.h"
#include <glib/gstdio.h>

int main(int argc, char **argv) {
    bool ninguna = argc > 1 && !strcmp(argv[1], "ninguna");
    char *carpeta = g_dir_make_tmp("kv-letras-XXXXXX", NULL), *fuente = g_build_filename(carpeta, "una.otf", NULL),
         *config = g_build_filename(carpeta, "fonts.conf", NULL), *cache = g_build_filename(carpeta, "cache", NULL);
    char *xml = g_strdup_printf("<fontconfig><dir>%s</dir><cachedir>%s</cachedir></fontconfig>", carpeta, cache);
    COMPROBAR(g_file_set_contents(config, xml, -1, NULL), "escribir %s", config);
    if (!ninguna) COMPROBAR(g_file_set_contents(fuente, (const char *)CUADRO, sizeof(CUADRO), NULL), "escribir %s", fuente);
    g_setenv("FONTCONFIG_FILE", config, TRUE);
    letras_del_sistema();

    size_t n;
    kv_err e;
    uint8_t *pdf = pdf_de(OBJ, N, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d, "abrir: %d", e);
    if (d) {
        static uint8_t px[200 * 200 * 4];
        kv_pintar p = {.ancho = 200, .alto = 200, .w = 200, .h = 200, .hilos = 1};
        COMPROBAR(kv_doc_pintar(d, &p, px, 800) == 0, "pintar");
        int tinta = 0;
        for (int i = 0; i < 140 * 200; i++) tinta += px[4 * i] < 128;
        COMPROBAR(tinta == (ninguna ? 0 : 3 * 40 * 40), "tres cuadros de 40: %d", tinta);
        COMPROBAR(!kv_doc_sin_letra(d) == !ninguna, "lo que falta: %u", kv_doc_sin_letra(d));
        kv_doc_cerrar(d);
    }
    free(pdf);
    g_unlink(fuente);
    g_unlink(config);
    GDir *g = g_dir_open(cache, 0, NULL);
    for (const char *s; g && (s = g_dir_read_name(g));) {
        char *r = g_build_filename(cache, s, NULL);
        g_unlink(r);
        g_free(r);
    }
    if (g) g_dir_close(g);
    g_rmdir(cache);
    COMPROBAR(!g_rmdir(carpeta), "borrar %s", carpeta);
    g_free(xml), g_free(cache), g_free(config), g_free(fuente), g_free(carpeta);
    return fallos != 0;
}
