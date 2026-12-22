/* SPDX-License-Identifier: AGPL-3.0-only */
/* Saca el texto de un PDF para compararlo con el de otros programas.
 *   kv_texto_volcar FICHERO           el texto, como se copia, con un salto de página entre páginas
 *   kv_texto_volcar -c FICHERO        un carácter por línea: página, código, marcas y caja
 *   kv_texto_volcar -t FICHERO        microsegundos por página y caracteres
 *   kv_texto_volcar -b TEXTO FICHERO  busca */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "kv.h"

static double us(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec * 1e-3;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    int modo = argv[1][0] == 0x2D ? argv[1][1] : 0;
    kv_err e;
    kv_doc *d = kv_doc_abrir(argv[argc - 1], &e);
    if (!d) {
        fprintf(stderr, "%s: no se abre (%d)\n", argv[argc - 1], (int)e);
        return 1;
    }
    int n = kv_doc_paginas(d);
    long total = 0;
    double suma = 0, primera = 0;
    if (modo == 0x62) {
        double t0 = us();
        for (int p = 0; p < n; p++) {
            const kv_texto *t = kv_doc_texto(d, p);
            kv_hallazgo h[256];
            int k = kv_texto_buscar(t, p, argv[2], 0, h, 256);
            for (int i = 0; i < k; i++) {
                char *s = kv_texto_utf8(t, h[i].desde - 20, h[i].hasta + 20);
                printf("%d: %d-%d ...%s...\n", p + 1, h[i].desde, h[i].hasta, s);
                free(s);
            }
            kv_texto_soltar(t);
        }
        fprintf(stderr, "%d páginas, %.0f us\n", n, us() - t0);
        kv_doc_cerrar(d);
        return 0;
    }
    for (int p = 0; p < n; p++) {
        double mejor = 1e18;
        const kv_texto *t = NULL;
        for (int v = 0; v < 1; v++) {
            kv_texto_soltar(t);
            double a = us();
            t = kv_doc_texto(d, p);
            a = us() - a;
            if (v == 0) primera += a;
            if (a < mejor) mejor = a;
        }
        suma += mejor;
        total += kv_texto_n(t);
        if (modo == 0x63) {
            const kv_car *c = kv_texto_cars(t);
            for (int i = 0; i < kv_texto_n(t); i++)
                printf("%d %X %u %.2f %.2f %.2f %.2f\n", p, c[i].u, c[i].marcas, c[i].caja.x[0], c[i].caja.y[0], c[i].caja.x[2], c[i].caja.y[2]);
        } else if (modo == 0) {
            char *s = kv_texto_utf8(t, 0, kv_texto_n(t));
            printf("%s\n\f", s);
            free(s);
        }
        kv_texto_soltar(t);
    }
    if (modo == 0x74) printf("%d páginas, %ld caracteres, %.0f us/página (la primera vez, %.0f)\n", n, total, suma / n, primera / n);
    kv_doc_cerrar(d);
    return 0;
}
