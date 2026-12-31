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

enum { COLA = 16000, ANCHO = 300, PAGINAS = 4, RELLENO = 100000 };
static uint8_t *datos, *pedido; /* pedido: un 1 por cada byte que se ha pedido */
static size_t largo;

static void traer(size_t desde, size_t n) {
    if (n == 0) desde = 0, n = largo;
    memset(pedido + desde, 1, n);
    ASAN_UNPOISON_MEMORY_REGION(datos + desde, n);
}

static uint64_t huella(int paginas) {
    kv_err e;
    uint64_t h = 14695981039346656037u;
    kv_doc *d = kv_doc_abrir_memoria(datos, largo, &e);
    if (!d) return (uint64_t)e;
    static uint8_t px[ANCHO * ANCHO * 4];
    for (int i = 0; i < kv_doc_paginas(d) && i < paginas; i++) {
        kv_pintar p = {.pagina = i, .pixel = KV_RGBA, .ancho = ANCHO, .alto = ANCHO, .w = ANCHO, .h = ANCHO, .hilos = 1};
        h ^= (uint64_t)kv_doc_pintar(d, &p, px, ANCHO * 4);
        for (size_t k = 0; k < sizeof(px); k++) h = (h ^ px[k]) * 1099511628211u;
        const kv_texto *t = kv_doc_texto(d, i);
        h = (h ^ (uint64_t)(t ? kv_texto_n(t) : -1)) * 1099511628211u;
        if (t) kv_texto_soltar(t);
    }
    kv_doc_cerrar(d);
    return h;
}

/* Devuelve cuántos bytes ha pedido. */
static size_t probar(const char *que, int paginas) {
    size_t n = 0;
    pedido = calloc(largo, 1);
    if (!pedido) abort();
    const uint64_t entero = huella(paginas);
    ASAN_POISON_MEMORY_REGION(datos, largo);
    bp_trozos_poner(datos, largo, traer);
    const uint64_t trozos = huella(paginas);
    bp_trozos_poner(NULL, 0, NULL);
    ASAN_UNPOISON_MEMORY_REGION(datos, largo);
    COMPROBAR(entero == trozos, "%s", que);
    for (size_t i = 0; i < largo; i++) n += pedido[i];
    COMPROBAR(n > 0, "%s", que);
    free(pedido);
    return n;
}

/* Cada página, con 100 KB de contenido: los PDF de datos/ son tan pequeños que con el principio y el final ya están enteros. */
static void grande(void) {
    static char pag[PAGINAS][200], cont[PAGINAS][RELLENO + 200];
    trozo o[3 + 2 * PAGINAS] = {{(const uint8_t *)"<</Type/Catalog/Pages 2 0 R>>", 29}};
    char hijos[200];
    size_t n = 0;
    pon(hijos, sizeof(hijos), &n, "<</Type/Pages/Count %d/Kids[", PAGINAS);
    for (int i = 0; i < PAGINAS; i++) pon(hijos, sizeof(hijos), &n, "%d 0 R ", 4 + 2 * i);
    pon(hijos, sizeof(hijos), &n, "]>>");
    o[1] = (trozo){(const uint8_t *)hijos, n};
    o[2] = (trozo){(const uint8_t *)"<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>", 47};
    for (int i = 0; i < PAGINAS; i++) {
        n = 0;
        pon(pag[i], sizeof(pag[i]), &n, "<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 300]/Contents %d 0 R/Resources<</Font<</F 3 0 R>>>>>>", 5 + 2 * i);
        o[3 + 2 * i] = (trozo){(const uint8_t *)pag[i], n};
        n = 0;
        pon(cont[i], sizeof(cont[i]), &n, "<</Length %d>>stream\n", RELLENO);
        const size_t ini = n;
        pon(cont[i], sizeof(cont[i]), &n, "0.%d 0.5 0 rg %d 20 90 90 re f BT /F 40 Tf 20 200 Td (Hoja %d) Tj ET\n", i + 1, 10 + 40 * i, i);
        memset(cont[i] + n, ' ', RELLENO - (n - ini));
        n = ini + RELLENO;
        pon(cont[i], sizeof(cont[i]), &n, "\nendstream");
        o[4 + 2 * i] = (trozo){(const uint8_t *)cont[i], n};
    }
    datos = pdf_trozos(o, 3 + 2 * PAGINAS, "", &largo);
    const size_t una = probar("grande, una página", 1), todas = probar("grande, todas", PAGINAS);
    COMPROBAR(una < 2 * RELLENO, "%zu de %zu", una, largo);
    COMPROBAR(todas > PAGINAS * RELLENO, "%zu de %zu", todas, largo);
    free(datos);
}

int main(int argc, char **argv) {
    kv_fuentes(KV_FUENTES);
    grande();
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
        probar(argv[i], PAGINAS);
        free(datos);
    }
    return fallos != 0;
}
