/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo mínimo para probar: COMPROBAR cuenta fallos y un PDF que se arma en memoria a partir de sus objetos. */
#ifndef PRUEBA_H
#define PRUEBA_H

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kv.h"

/* De una serie de vueltas, con los saneadores basta una de cada cinco: van entre 10 y 40 veces más despacio. */
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define SANEADORES 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__) || defined(SANEADORES)
enum { SALTO = 5 };
#else
enum { SALTO = 1 };
#endif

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

/* Escribe al final de `b`, donde caben `cap` bytes y ya hay `*n`. */
__attribute__((format(printf, 4, 5))) static inline void pon(char *b, size_t cap, size_t *n, const char *f, ...) {
    va_list v;
    va_start(v, f);
    int k = vsnprintf(b + *n, cap - *n, f, v);
    va_end(v);
    if (k < 0 || (size_t)k >= cap - *n) abort();
    *n += (size_t)k;
}

typedef struct trozo { const uint8_t *s; size_t n; } trozo;

/* PDF con obj[0] como objeto 1 (el catálogo), obj[1] como 2... y `mas` en el tráiler. Se libera con free(). */
static inline uint8_t *pdf_trozos(const trozo *obj, int n, const char *mas, size_t *largo) {
    size_t cap = 256 + strlen(mas) + (size_t)n * 64, m = 0;
    for (int i = 0; i < n; i++) cap += obj[i].n;
    char *b = malloc(cap);
    size_t *off = malloc((size_t)n * sizeof(*off));
    if (!b || !off) abort();
    pon(b, cap, &m, "%%PDF-1.7\n");
    for (int i = 0; i < n; i++) {
        off[i] = m;
        pon(b, cap, &m, "%d 0 obj\n", i + 1);
        memcpy(b + m, obj[i].s, obj[i].n);
        m += obj[i].n;
        pon(b, cap, &m, "\nendobj\n");
    }
    size_t xref = m;
    pon(b, cap, &m, "xref\n0 %d\n0000000000 65535 f \n", n + 1);
    for (int i = 0; i < n; i++) pon(b, cap, &m, "%010zu 00000 n \n", off[i]);
    pon(b, cap, &m, "trailer\n<< /Size %d /Root 1 0 R %s >>\nstartxref\n%zu\n%%%%EOF\n", n + 1, mas, xref);
    free(off);
    *largo = m;
    return (uint8_t *)b;
}

static inline uint8_t *pdf_con(const char *const *obj, int n, const char *mas, size_t *largo) {
    trozo *t = malloc((size_t)n * sizeof(*t));
    if (!t) abort();
    for (int i = 0; i < n; i++) t[i] = (trozo){(const uint8_t *)obj[i], strlen(obj[i])};
    uint8_t *b = pdf_trozos(t, n, mas, largo);
    free(t);
    return b;
}

static inline uint8_t *pdf_de(const char *const *obj, int n, size_t *largo) { return pdf_con(obj, n, "", largo); }

/* Un fichero entero, desde el principio y con un 0 detrás. free(). */
static inline uint8_t *leer_de(FILE *f, size_t *n) {
    if (!f || fseek(f, 0, SEEK_END) != 0) abort();
    long l = ftell(f);
    uint8_t *b = l >= 0 ? malloc((size_t)l + 1) : NULL;
    if (!b || fseek(f, 0, SEEK_SET) != 0) abort();
    *n = fread(b, 1, (size_t)l, f);
    b[*n] = 0;
    return b;
}

static inline uint8_t *leer_fichero(const char *ruta, size_t *n) {
    FILE *f = fopen(ruta, "rb");
    uint8_t *b = leer_de(f, n);
    fclose(f);
    return b;
}

static inline int veces(const uint8_t *b, size_t n, const char *que) {
    size_t k = strlen(que);
    int v = 0;
    for (size_t i = 0; i + k <= n; i++) v += memcmp(b + i, que, k) == 0;
    return v;
}

/* ¿Empieza por estos bytes? Lo que se guarda va detrás del original. */
static inline bool empieza_por(const char *ruta, const uint8_t *b, size_t n) {
    size_t m;
    uint8_t *p = leer_fichero(ruta, &m);
    bool si = m >= n && memcmp(p, b, n) == 0;
    free(p);
    return si;
}

/* El mismo documento con un flujo XRef sin comprimir en vez de la tabla. */
static inline uint8_t *pdf_flujo(const char *const *obj, int n, size_t *largo) {
    size_t m, xref = 0;
    uint8_t *p = pdf_de(obj, n, &m);
    for (size_t i = 0; i + 6 < m; i++)
        if (memcmp(p + i, "\nxref\n", 6) == 0) xref = i + 1;
    uint8_t *q = malloc(xref + 512 + (size_t)n * 6);
    if (!q) abort();
    memcpy(q, p, xref);
    const uint8_t *fila = (const uint8_t *)strchr((char *)p + xref + 5, '\n') + 1; /* la del objeto 0 */
    m = xref + (size_t)snprintf((char *)q + xref, 200,
                                "%d 0 obj\n<< /Type /XRef /W [1 4 1] /Size %d /Root 1 0 R /ID [<00> <00>] /Length %d >>\nstream\n",
                                n + 1, n + 2, (n + 2) * 6);
    for (int i = 0; i < n + 2; i++) {
        size_t off = i == n + 1 ? xref : i ? strtoul((const char *)fila + (size_t)i * 20, NULL, 10) : 0;
        q[m++] = i != 0;
        for (int b = 24; b >= 0; b -= 8) q[m++] = (uint8_t)(off >> b);
        q[m++] = 0;
    }
    m += (size_t)snprintf((char *)q + m, 200, "\nendstream\nendobj\nstartxref\n%zu\n%%%%EOF", xref);
    free(p);
    *largo = m;
    return q;
}

/* El motor v1.0.0 no dibuja en Linux las fuentes estándar que no van incrustadas. */
static inline bool hay_letras(void) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents 4 0 R /Resources << /Font << /F 5 0 R >> >> >>",
        "<< /Length 32 >>\nstream\nBT /F 40 Tf 5 40 Td (HHH) Tj ET  \nendstream",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    };
    static uint8_t px[100 * 100 * 4];
    size_t n;
    uint8_t *pdf = pdf_de(obj, 5, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_pintar p = {.ancho = 100, .alto = 100, .w = 100, .h = 100, .hilos = 1};
    bool hay = false;
    if (d && kv_doc_pintar(d, &p, px, 400) == 0)
        for (size_t i = 0; i < sizeof(px); i++) hay |= px[i] != 0xFF;
    kv_doc_cerrar(d);
    free(pdf);
    return hay;
}

#endif
