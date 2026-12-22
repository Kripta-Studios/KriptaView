/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo mínimo para probar: COMPROBAR cuenta fallos y un PDF que se arma en memoria a partir de sus objetos. */
#ifndef PRUEBA_H
#define PRUEBA_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kv.h"

static int fallos;
#define COMPROBAR(c, ...)                                                    \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "%s:%d: FALLO (%s): ", __FILE__, __LINE__, #c);  \
            fprintf(stderr, __VA_ARGS__);                                    \
            fputc('\n', stderr);                                             \
            fallos++;                                                        \
        }                                                                    \
    } while (0)

/* PDF con obj[0] como objeto 1 (el catálogo), obj[1] como 2... y `mas` en el tráiler. Se libera con free(). */
static inline uint8_t *pdf_con(const char *const *obj, int n, const char *mas, size_t *largo) {
    size_t cap = 256 + strlen(mas) + (size_t)n * 64, m = 0;
    for (int i = 0; i < n; i++) cap += strlen(obj[i]);
    char *b = malloc(cap);
    size_t *off = malloc((size_t)n * sizeof(*off));
    if (!b || !off) abort();
    m += (size_t)snprintf(b + m, cap - m, "%%PDF-1.7\n");
    for (int i = 0; i < n; i++) {
        off[i] = m;
        m += (size_t)snprintf(b + m, cap - m, "%d 0 obj\n%s\nendobj\n", i + 1, obj[i]);
    }
    size_t xref = m;
    m += (size_t)snprintf(b + m, cap - m, "xref\n0 %d\n0000000000 65535 f \n", n + 1);
    for (int i = 0; i < n; i++) m += (size_t)snprintf(b + m, cap - m, "%010zu 00000 n \n", off[i]);
    m += (size_t)snprintf(b + m, cap - m, "trailer\n<< /Size %d /Root 1 0 R %s >>\nstartxref\n%zu\n%%%%EOF\n", n + 1, mas, xref);
    free(off);
    *largo = m;
    return (uint8_t *)b;
}

static inline uint8_t *pdf_de(const char *const *obj, int n, size_t *largo) { return pdf_con(obj, n, "", largo); }

#endif
