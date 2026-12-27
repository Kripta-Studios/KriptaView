/* SPDX-License-Identifier: AGPL-3.0-only */
/* El visor abre hasta tres motores por documento: uno para dibujar, otro para la segunda tesela a la vez y otro para el texto. Una
 * página ha de salir igual con los tres, también si es lo primero que leen.
 * Aquí las dos páginas van seguidas en un flujo de objetos de más de 16 KB, que el motor infla solo hasta poco más allá de lo que
 * lee: al pasar por la primera queda inflado un trozo de la segunda, y se prueba a cortarla por todas partes antes de /Resources. */
#include <pthread.h>

#include "prueba.h"

enum { LADO = 60, OBJETOS = 4000, PAGINA = 500, PRIMERA = 10, CORTES = 40 };

static void entrada(uint8_t *x, int tipo, size_t donde, int cual) {
    const uint8_t e[7] = {(uint8_t)tipo, (uint8_t)(donde >> 24), (uint8_t)(donde >> 16), (uint8_t)(donde >> 8), (uint8_t)donde,
                          (uint8_t)(cual >> 8), (uint8_t)cual};
    memcpy(x, e, sizeof(e));
}

/* `b` en formato zlib, sin comprimir. */
static uint8_t *zlib_tal_cual(const char *b, size_t n, size_t *sale) {
    enum { BLOQUE = 60000 };
    uint8_t *z = malloc(n + 5 * (n / BLOQUE + 1) + 6);
    if (!z) abort();
    size_t m = 0;
    uint32_t s1 = 1, s2 = 0;
    z[m++] = 0x78;
    z[m++] = 0x01;
    for (size_t i = 0; i < n; i += BLOQUE) {
        const size_t k = n - i < BLOQUE ? n - i : BLOQUE;
        const uint8_t c[5] = {i + k == n, (uint8_t)k, (uint8_t)(k >> 8), (uint8_t)~k, (uint8_t)(~k >> 8)};
        memcpy(z + m, c, 5);
        memcpy(z + m + 5, b + i, k);
        m += 5 + k;
    }
    for (size_t i = 0; i < n; i++) {
        s1 = (s1 + (uint8_t)b[i]) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    const uint8_t fin[4] = {(uint8_t)(s2 >> 8), (uint8_t)s2, (uint8_t)(s1 >> 8), (uint8_t)s1};
    memcpy(z + m, fin, 4);
    *sale = m + 4;
    return z;
}

/* Con `blancos` delante de los /Resources de la segunda página. */
static uint8_t *hacer(int blancos, size_t *largo) {
    enum { FLUJO = 6, TABLA = 7, PLANOS = 5, N = PRIMERA + 2, CAP = 1 << 19 };
    static const char *const obj[] = {"<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [10 0 R 11 0 R] /Count 2 /MediaBox [0 0 60 60] >>",
        "<< /Length 5 >>\nstream\n/X Do\nendstream",
        ("<< /Type /XObject /Subtype /Form /BBox [0 0 60 60] /Resources << /Font << /F 5 0 R >> >> /Length 58 >>\nstream\n"
         "1 0 0 rg 0 0 60 60 re f BT /F 10 Tf 5 5 Td (Hola) Tj ET   \nendstream"),
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"};
    char *cab = malloc(CAP), *t = malloc(CAP), *b = malloc(CAP);
    if (!cab || !t || !b) abort();
    size_t c = 0, k = 0, m = 0, pos[TABLA + 1] = {0};
    for (int i = 0; i < OBJETOS; i++) {
        const int num = i == PAGINA || i == PAGINA + 1 ? PRIMERA + i - PAGINA : 900;
        pon(cab, CAP, &c, "%d %zu ", num, k);
        if (i == PAGINA) pon(t, CAP, &k, "<< /Type /Page /Parent 2 0 R >> ");
        else if (i == PAGINA + 1)
            pon(t, CAP, &k, "<< /Type /Page /Parent 2 0 R /Contents 3 0 R%*s/Resources << /XObject << /X 4 0 R >> >> >> ",
                blancos, "");
        else pon(t, CAP, &k, "<< /Nada %d >> ", i);
    }
    if (c + k > CAP) abort();
    memcpy(cab + c, t, k);
    size_t nz;
    uint8_t *z = zlib_tal_cual(cab, c + k, &nz), x[7 * N];
    pon(b, CAP, &m, "%%PDF-1.7\n");
    for (int i = 0; i < PLANOS; i++) {
        pos[i + 1] = m;
        pon(b, CAP, &m, "%d 0 obj\n%s\nendobj\n", i + 1, obj[i]);
    }
    pos[FLUJO] = m;
    pon(b, CAP, &m, "%d 0 obj\n<< /Type /ObjStm /N %d /First %zu /Filter /FlateDecode /Length %zu >>\nstream\n", FLUJO, OBJETOS, c, nz);
    if (m + nz + 1000 > CAP) abort();
    memcpy(b + m, z, nz);
    m += nz;
    pon(b, CAP, &m, "\nendstream\nendobj\n");
    pos[TABLA] = m;
    for (int i = 0; i < N; i++) {
        if (i >= PRIMERA) entrada(x + 7 * i, 2, FLUJO, PAGINA + i - PRIMERA);
        else entrada(x + 7 * i, i > 0 && i <= TABLA, i <= TABLA ? pos[i] : 0, 0);
    }
    pon(b, CAP, &m, "%d 0 obj\n<< /Type /XRef /Size %d /W [1 4 2] /Root 1 0 R /Length %zu >>\nstream\n", TABLA, N, sizeof(x));
    memcpy(b + m, x, sizeof(x));
    m += sizeof(x);
    pon(b, CAP, &m, "\nendstream\nendobj\nstartxref\n%zu\n%%%%EOF\n", pos[TABLA]);
    free(cab);
    free(t);
    free(z);
    *largo = m;
    return (uint8_t *)b;
}

typedef struct tesela { kv_doc *d; bool bien; } tesela;

static void *dibujar(void *p) {
    tesela *t = p;
    uint8_t px[LADO * LADO * 4];
    kv_pintar q = {.pagina = 1, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO};
    t->bien = kv_doc_pintar(t->d, &q, px, LADO * 4) == 0;
    for (int i = 0; i < LADO * LADO; i++) t->bien &= px[4 * i] > 250 && px[4 * i + 1] < 5 && px[4 * i + 2] < 5;
    return NULL;
}

int main(void) {
    enum { VUELTAS = 5 };
    int teselas = 0, textos = 0;
    for (int blancos = 0; blancos < CORTES; blancos++) {
        size_t n;
        uint8_t *b = hacer(blancos, &n);
        for (int v = 0; v < VUELTAS; v++) {
            kv_err e;
            kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
            COMPROBAR(d && kv_doc_paginas(d) == 2, "abrir: %d", (int)e);
            if (!d) break;
            if (v == 0) {
                const kv_texto *t = kv_doc_texto(d, 1);
                textos += !t || kv_texto_n(t) != 4;
                if (t) kv_texto_soltar(t);
            }
            tesela t[2] = {{.d = d}, {.d = d}};
            pthread_t h;
            const bool dos = pthread_create(&h, NULL, dibujar, &t[0]) == 0;
            dibujar(&t[1]);
            if (dos) pthread_join(h, NULL);
            else abort();
            teselas += !t[0].bien || !t[1].bien;
            kv_doc_cerrar(d);
        }
        free(b);
    }
    COMPROBAR(teselas == 0, "con dos teselas a la vez sale mal en %d de %d", teselas, CORTES * VUELTAS);
    COMPROBAR(textos == 0, "el texto sale mal con %d cortes de %d", textos, CORTES);
    return fallos != 0;
}
