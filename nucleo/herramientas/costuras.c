/* SPDX-License-Identifier: AGPL-3.0-only */
/* Compara una página pintada entera con la misma a teselas: costuras fichero.pdf... Una línea por página distinta. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kv.h"

int main(int argc, char **argv) {
    enum { T = 256 };
    int paginas = 0, distintas = 0;
    for (int a = 1; a < argc; a++) {
        kv_err e;
        kv_doc *d = kv_doc_abrir(argv[a], &e);
        if (!d) { printf("NO ABRE %d %s\n", e, argv[a]); continue; }
        for (int p = 0; p < kv_doc_paginas(d) && p < 3; p++) {
            float w, h;
            kv_doc_tam(d, p, &w, &h);
            float z = 900.0f / (w > h ? w : h);
            int W = (int)(w * z + 0.5f), H = (int)(h * z + 0.5f);
            if (W < 1) W = 1;
            if (H < 1) H = 1;
            size_t paso = (size_t)W * 4;
            uint8_t *x = malloc(paso * (size_t)H), *y = malloc(paso * (size_t)H);
            kv_pintar q = {.pagina = p, .ancho = W, .alto = H, .w = W, .h = H, .hilos = 2};
            int r = kv_doc_pintar(d, &q, x, paso);
            for (int v = 0; v < H; v += T)
                for (int u = 0; u < W; u += T) {
                    kv_pintar t = q;
                    t.x = u; t.y = v;
                    t.w = W - u < T ? W - u : T;
                    t.h = H - v < T ? H - v : T;
                    r |= kv_doc_pintar(d, &t, y + (size_t)v * paso + (size_t)u * 4, paso);
                }
            size_t n = 0, borde = 0;
            int mx = 0;
            for (int v = 0; v < H; v++)
                for (int u = 0; u < W; u++) {
                    int m = 0;
                    for (int c = 0; c < 3; c++) {
                        int k = abs(x[(size_t)v * paso + (size_t)u * 4 + (size_t)c] - y[(size_t)v * paso + (size_t)u * 4 + (size_t)c]);
                        if (k > m) m = k;
                    }
                    if (m) n++;
                    if (m && (u % T < 2 || u % T > T - 3 || v % T < 2 || v % T > T - 3)) borde++;
                    if (m > mx) mx = m;
                }
            paginas++;
            if (n || r) {
                distintas++;
                printf("%6.3f %% distintos (%zu junto a la costura), máx. %d, r %d: %s p%d\n", 100.0 * (double)n / ((double)W * H), borde, mx, r, argv[a], p + 1);
            }
            free(x);
            free(y);
        }
        kv_doc_cerrar(d);
    }
    printf("%d páginas, %d distintas\n", paginas, distintas);
    return 0;
}
