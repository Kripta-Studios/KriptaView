/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir un PDF y dibujar sus primeras páginas, en un proceso nuevo cada vez: kv_primera [-w ANCHO] [-n PÁGINAS] [-t HILOS] pdf
 * Escribe milisegundos hasta la primera página dibujada (desde main), hasta la última y la memoria máxima en KiB. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#include "kv.h"

static double ahora(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

int main(int c, char **v) {
    double t0 = ahora(), primera = 0.0;
    int ancho = 1600, n = 1, hilos = 0, i = 1;
    for (; i + 1 < c && v[i][0] == '-'; i += 2) *(v[i][1] == 'w' ? &ancho : v[i][1] == 't' ? &hilos : &n) = atoi(v[i + 1]);
    kv_err e;
    kv_doc *d = i < c && ancho > 0 ? kv_doc_abrir(v[i], &e) : NULL;
    if (!d) return 1;
    if (n > kv_doc_paginas(d)) n = kv_doc_paginas(d);
    for (int p = 0; p < n; p++) {
        float w, h;
        kv_doc_tam(d, p, &w, &h);
        int alto = (int)(ancho * h / w + 0.5f);
        uint8_t *px = malloc((size_t)ancho * (size_t)alto * 4);
        kv_pintar q = {.pagina = p, .ancho = ancho, .alto = alto, .w = ancho, .h = alto, .hilos = hilos};
        if (!px || kv_doc_pintar(d, &q, px, (size_t)ancho * 4) != 0) return 1;
        free(px);
        if (p == 0) primera = ahora() - t0;
    }
    double fin = ahora() - t0;
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
#if defined(__APPLE__)
    r.ru_maxrss /= 1024;
#endif
    printf("%.2f %.2f %ld\n", primera, fin, (long)r.ru_maxrss);
    return 0;
}
