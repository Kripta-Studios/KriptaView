/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF que aún se está bajando: con ASan se prohíbe leer el fichero entero, y solo se permite lo que el motor pide. Si leyera algo sin
 * pedirlo, la prueba se cae. Lo dibujado tiene que ser lo mismo que con el fichero entero. Con -DBP_TROZOS=ON y -fsanitize=address. */
#include "prueba.h"

#ifdef SANEADORES
#include <sanitizer/asan_interface.h>
#else /* sin él solo se compara el dibujo */
#define ASAN_POISON_MEMORY_REGION(p, n) ((void)(p), (void)(n))
#define ASAN_UNPOISON_MEMORY_REGION(p, n) ((void)(p), (void)(n))
#endif

extern void bp_trozos_poner(const uint8_t *datos, size_t n, void (*traer)(size_t desde, size_t n));

enum { COLA = 16000, ANCHO = 300, PAGINAS = 10, RELLENO = 100000, TROZO = 1 << 16 /* lo que baja la web de una vez */ };
static uint8_t *datos, *pedido; /* pedido: un 1 por cada byte que se ha pedido */
static size_t largo;

static void traer(size_t desde, size_t n) {
    if (n == 0) desde = 0, n = largo;
    memset(pedido + desde, 1, n);
    ASAN_UNPOISON_MEMORY_REGION(datos + desde, n);
}

static uint64_t huella(int desde, int paginas) {
    kv_err e;
    uint64_t h = 14695981039346656037u;
    kv_doc *d = kv_doc_abrir_memoria(datos, largo, &e);
    if (!d) return (uint64_t)e;
    static uint8_t px[ANCHO * ANCHO * 4];
    for (int i = desde; i < kv_doc_paginas(d) && i < desde + paginas; i++) {
        kv_pintar p = {.pagina = i, .pixel = KV_RGBA, .ancho = ANCHO, .alto = ANCHO, .w = ANCHO, .h = ANCHO, .hilos = 1};
        h ^= (uint64_t)kv_doc_pintar(d, &p, px, ANCHO * 4);
        for (size_t k = 0; k < sizeof(px); k++) h = (h ^ px[k]) * 1099511628211u;
        const kv_texto *t = kv_doc_texto(d, i);
        h = (h ^ (uint64_t)(t ? kv_texto_n(t) : -1)) * 1099511628211u;
        if (t) kv_texto_soltar(t);
        kv_enlace *v = NULL;
        const int n = kv_doc_enlaces(d, i, &v);
        for (int k = 0; k < n; k++) h = (h ^ (uint64_t)(v[k].destino.pagina + 2)) * 1099511628211u;
        kv_enlaces_liberar(v, n);
    }
    kv_doc_cerrar(d);
    return h;
}

/* Devuelve cuántos trozos ha pedido. */
static int probar(const char *que, int desde, int paginas) {
    int n = 0;
    pedido = calloc(largo, 1);
    if (!pedido) abort();
    const uint64_t entero = huella(desde, paginas);
    ASAN_POISON_MEMORY_REGION(datos, largo);
    bp_trozos_poner(datos, largo, traer);
    const uint64_t trozos = huella(desde, paginas);
    bp_trozos_poner(NULL, 0, NULL);
    ASAN_UNPOISON_MEMORY_REGION(datos, largo);
    COMPROBAR(entero == trozos, "%s", que);
    for (size_t i = 0; i < largo; i += TROZO) n += memchr(pedido + i, 1, largo - i < TROZO ? largo - i : TROZO) != NULL;
    COMPROBAR(n > 0, "%s", que);
    free(pedido);
    return n;
}

/* Cada página, con 100 KB de contenido: los PDF de datos/ son tan pequeños que con el principio y el final ya están enteros. Y con un
 * enlace a otra. Con `ramas`, cada página cuelga de su propio nodo: hay tantas como hijos, pero los hijos no son páginas. */
static void grande(const char *que, bool ramas) {
    enum { FIJOS = 3, POR = 4, TODOS = FIJOS + POR * PAGINAS }; /* de cada página: la rama, ella, su contenido y su enlace */
    static char v[TODOS][RELLENO + 200];
    trozo o[TODOS];
    size_t n[TODOS] = {0};
    pon(v[0], sizeof(v[0]), &n[0], "<</Type/Catalog/Pages 2 0 R>>");
    pon(v[1], sizeof(v[1]), &n[1], "<</Type/Pages/Count %d/Kids[", PAGINAS);
    pon(v[2], sizeof(v[2]), &n[2], "<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>");
    for (int i = 0; i < PAGINAS; i++) {
        const int k = FIJOS + POR * i, rama = k + 1, pag = k + 2, cont = k + 3, enlace = k + 4;
        pon(v[1], sizeof(v[1]), &n[1], "%d 0 R ", ramas ? rama : pag);
        pon(v[k], sizeof(v[k]), &n[k], "<</Type/Pages/Parent 2 0 R/Count 1/Kids[%d 0 R]>>", pag);
        pon(v[k + 1], sizeof(v[k + 1]), &n[k + 1],
            "<</Type/Page/Parent %d 0 R/MediaBox[0 0 300 300]/Contents %d 0 R/Annots[%d 0 R]/Resources<</Font<</F 3 0 R>>>>>>", ramas ? rama : 2, cont, enlace);
        pon(v[k + 2], sizeof(v[k + 2]), &n[k + 2], "<</Length %d>>stream\n", RELLENO);
        const size_t ini = n[k + 2];
        pon(v[k + 2], sizeof(v[k + 2]), &n[k + 2], "0.%d 0.5 0 rg %d 20 90 90 re f BT /F 40 Tf 20 200 Td (Hoja %d) Tj ET\n", i % 9, 20 * i, i);
        memset(v[k + 2] + n[k + 2], ' ', RELLENO - (n[k + 2] - ini));
        n[k + 2] = ini + RELLENO;
        pon(v[k + 2], sizeof(v[k + 2]), &n[k + 2], "\nendstream");
        pon(v[k + 3], sizeof(v[k + 3]), &n[k + 3], "<</Type/Annot/Subtype/Link/Rect[0 0 50 50]/Dest[%d 0 R/Fit]>>", FIJOS + POR * ((i + 4) % PAGINAS) + 2);
    }
    pon(v[1], sizeof(v[1]), &n[1], "]>>");
    for (int i = 0; i < TODOS; i++) o[i] = (trozo){(const uint8_t *)v[i], n[i]};
    datos = pdf_trozos(o, TODOS, "", &largo);
    const int una = probar(que, 0, 1), ultima = probar(que, PAGINAS - 1, 1), todas = probar(que, 0, PAGINAS);
    /* el principio, el final, la página (dos, o tres si las pilla a medias) y la del enlace */
    if (!ramas) COMPROBAR(una <= 6 && ultima <= 6, "%s: %d y %d trozos de %d", que, una, ultima, todas);
    COMPROBAR(todas > PAGINAS, "%s: %d trozos", que, todas);
    free(datos);
}

int main(int argc, char **argv) {
    kv_fuentes(KV_FUENTES);
    grande("hojas", false);
    grande("ramas", true);
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        COMPROBAR(f != NULL, "%s", argv[i]);
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        const size_t n = (size_t)ftell(f);
        rewind(f);
        largo = n + COLA; /* saltos de línea detrás: si no, la busca del final abarcaría un PDF pequeño entero */
        datos = malloc(largo);
        if (!datos) return 1;
        memset(datos, '\n', largo);
        COMPROBAR(fread(datos, 1, n, f) == n, "%s", argv[i]);
        fclose(f);
        probar(argv[i], 0, PAGINAS);
        free(datos);
    }
    return fallos != 0;
}
