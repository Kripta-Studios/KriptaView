/* SPDX-License-Identifier: AGPL-3.0-only */
/* La huella de lo que se dibuja, para comparar dos equipos o dos versiones byte a byte:
 *   huella carpeta_de_fuentes páginas zoom < lista_de_ficheros > huellas.txt
 * Una línea por página: nombre, página, medidas y FNV-1a de 64 bits de los píxeles. Y otra con el tiempo, que empieza por #. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "kv.h"

static double ahora(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    kv_fuentes(argv[1]);
    const int tope = atoi(argv[2]);
    const float zoom = strtof(argv[3], NULL);
    char ruta[4096];
    double abrir = 0, pintar = 0;
    long hechas = 0;
    while (fgets(ruta, sizeof(ruta), stdin)) {
        ruta[strcspn(ruta, "\r\n")] = 0;
        if (!ruta[0]) continue;
        const char *nombre = strrchr(ruta, '/');
        nombre = nombre ? nombre + 1 : ruta;
        kv_err e = KV_OK;
        double t = ahora();
        kv_doc *d = kv_doc_abrir(ruta, &e);
        abrir += ahora() - t;
        if (!d) {
            printf("%s error %d\n", nombre, (int)e);
            fflush(stdout);
            continue;
        }
        const int n = kv_doc_paginas(d);
        for (int i = 0; i < n && i < tope; i++) {
            float a, b;
            kv_doc_tam(d, i, &a, &b);
            float z = zoom;
            while (a * z > 4000 || b * z > 4000) z /= 2;
            kv_pintar p = {.pagina = i, .pixel = KV_BGRA};
            p.ancho = p.w = a * z < 1 ? 1 : (int)(a * z);
            p.alto = p.h = b * z < 1 ? 1 : (int)(b * z);
            const size_t paso = (size_t)p.ancho * 4, m = paso * (size_t)p.alto;
            uint8_t *px = malloc(m);
            if (!px) return 3;
            t = ahora();
            const int r = kv_doc_pintar(d, &p, px, paso);
            pintar += ahora() - t;
            hechas++;
            uint64_t h = 14695981039346656037u;
            for (size_t k = 0; k < m; k++) h = (h ^ px[k]) * 1099511628211u;
            printf("%s %d %dx%d %d %016llx\n", nombre, i, p.ancho, p.alto, r, (unsigned long long)h);
            const char *guarda = getenv("KV_HUELLA_GUARDA"); /* los píxeles, para ver en qué se distinguen */
            if (guarda) {
                char f[4200];
                snprintf(f, sizeof(f), "%s/%s.%d.ppm", guarda, nombre, i);
                FILE *s = fopen(f, "wb");
                if (s) {
                    fprintf(s, "P6\n%d %d\n255\n", p.ancho, p.alto);
                    for (size_t k = 0; k < m; k += 4) fwrite((uint8_t[]){px[k + 2], px[k + 1], px[k]}, 1, 3, s);
                    fclose(s);
                }
            }
            free(px);
        }
        fflush(stdout);
        kv_doc_cerrar(d);
    }
    printf("# abrir %.3f s, dibujar %.3f s, %ld paginas\n", abrir, pintar, hechas);
    return 0;
}
