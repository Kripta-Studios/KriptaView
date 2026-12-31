/* SPDX-License-Identifier: AGPL-3.0-only */
/* kv_fuentes_pedir: las letras de Asia oriental que el PDF no lleva dentro. Con U+2E9A, que no es ninguna letra y no está en la fuente de ningún
 * sistema: así sale lo mismo en todos. */
#include <unistd.h>

#include "letra.h"
#include "prueba.h"

/* Otra, variable y con CFF2: el cuadro mide media letra de ancho al peso 400 y una entera al 700. */
static const uint8_t VARIABLE[] = {
    79, 84, 84, 79, 0, 7, 0, 64, 0, 2, 0, 48, 67, 70, 70, 50, 178, 82, 123, 226, 0, 0, 1, 16, 0, 0, 0, 85, 99, 109, 97, 112,
    0, 15, 93, 105, 0, 0, 0, 232, 0, 0, 0, 40, 102, 118, 97, 114, 125, 85, 105, 146, 0, 0, 1, 104, 0, 0, 0, 36, 104, 101, 97, 100,
    97, 11, 67, 216, 0, 0, 0, 124, 0, 0, 0, 54, 104, 104, 101, 97, 5, 102, 5, 102, 0, 0, 0, 180, 0, 0, 0, 36, 104, 109, 116, 120,
    3, 232, 0, 0, 0, 0, 0, 224, 0, 0, 0, 6, 109, 97, 120, 112, 0, 2, 80, 0, 0, 0, 0, 216, 0, 0, 0, 6, 0, 1, 0, 0,
    0, 1, 0, 0, 122, 102, 222, 181, 95, 15, 60, 245, 0, 3, 3, 232, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 255, 136, 1, 244, 3, 112, 0, 0, 0, 3, 0, 2, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 3, 112, 255, 136, 0, 0, 3, 232,
    0, 0, 1, 244, 1, 244, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 80, 0, 0, 2, 0, 0,
    3, 232, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 3, 0, 10, 0, 0, 0, 12, 0, 12, 0, 0, 0, 0, 0, 28, 0, 0, 0, 0,
    0, 0, 0, 1, 0, 0, 46, 154, 0, 0, 46, 154, 0, 0, 0, 1, 2, 0, 5, 0, 7, 214, 12, 36, 187, 17, 155, 24, 0, 0, 0, 0,
    0, 30, 0, 1, 0, 0, 0, 12, 0, 1, 0, 0, 0, 22, 0, 1, 0, 1, 0, 0, 64, 0, 64, 0, 0, 0, 0, 0, 0, 1, 0, 0,
    0, 0, 0, 2, 1, 1, 1, 20, 139, 251, 12, 21, 248, 136, 248, 136, 140, 16, 250, 124, 252, 136, 252, 136, 140, 16, 6, 0, 0, 0, 1, 1,
    1, 4, 139, 224, 18, 0, 0, 0, 0, 1, 0, 0, 0, 16, 0, 2, 0, 1, 0, 20, 0, 0, 0, 8, 119, 103, 104, 116, 1, 144, 0, 0,
    1, 144, 0, 0, 2, 188, 0, 0, 0, 0, 1, 0,
};

static int tinta(kv_doc *d, int desde, int hasta) {
    static uint8_t px[200 * 200 * 4];
    kv_pintar p = {.ancho = 200, .alto = 200, .w = 200, .h = 200, .hilos = 1};
    COMPROBAR(kv_doc_pintar(d, &p, px, 800) == 0, "pintar");
    int n = 0;
    for (int i = desde * 200; i < hasta * 200; i++) n += px[4 * i] < 128;
    return n;
}

/* Con lápiz: un cuadro entero, y media letra de ancho en vertical */
static void a_lapiz(kv_pluma *p, const kv_letra *l, uint32_t desde, uint32_t hasta) {
    COMPROBAR(strcmp(l->ruta, "a lápiz") == 0 && desde <= 0x2E9A && 0x2E9A < hasta, "%s, de %x a %x", l->ruta, desde, hasta);
    for (int v = 0; v < 2; v++) {
        const double x = v ? 500.0 : 1000.0;
        kv_pluma_letra(p, 0x2E9A, 1000.0, v);
        kv_pluma_mover(p, 0, -120);
        kv_pluma_linea(p, x, -120);
        kv_pluma_curva(p, x, 200, x, 500, x, 880);
        kv_pluma_linea(p, 0, 880);
    }
}

static int preguntas, responde, negrita;
static char fichero[64], variable[64];
static int dar(int escritura, int estilo, uint32_t u, kv_letra *l) {
    if (u != 0x2E9A) return 0;
    preguntas++;
    COMPROBAR(escritura == KV_LETRA_CHINA_SIMPLIFICADA, "escritura %d", escritura);
    COMPROBAR(!(estilo & KV_LETRA_NEGRITA) == !negrita, "estilo %d", estilo);
    if (responde == 2 || responde == 4) {
        snprintf(l->ruta, sizeof(l->ruta), "%s", responde == 2 ? fichero : variable);
    } else if (responde == 3) {
        snprintf(l->ruta, sizeof(l->ruta), "a lápiz");
        l->trazar = a_lapiz;
    } else {
        l->datos = CUADRO;
        l->n = sizeof(CUADRO);
    }
    return responde != 0;
}

static void escribir(const char *ruta, const void *b, size_t n) {
    FILE *f = fopen(ruta, "wb");
    COMPROBAR(f && fwrite(b, 1, n, f) == n, "escribir %s", ruta);
    if (f) fclose(f);
}

/* La tinta de la página con `de` cambiado por `a`, que mide lo mismo. */
static int cambiada(const uint8_t *pdf, size_t n, const char *de, const char *a) {
    uint8_t *otro = malloc(n);
    memcpy(otro, pdf, n);
    int veces = 0;
    for (size_t i = 0; i + strlen(de) <= n; i++) if (memcmp(otro + i, de, strlen(de)) == 0) memcpy(otro + i, a, strlen(a)), veces++;
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(otro, n, &e);
    COMPROBAR(d && veces && strlen(de) == strlen(a), "abrir: %d", e);
    const int t = d ? tinta(d, 0, 200) : -1;
    kv_doc_cerrar(d);
    free(otro);
    return t;
}

int main(void) {
    kv_fuentes(KV_FUENTES);
    size_t n;
    kv_err e;
    uint8_t *pdf = pdf_de(OBJ, N, &n);

    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d, "abrir: %d", e);
    COMPROBAR(kv_doc_sin_letra(d) == 0, "aún no se ha dibujado nada");
    COMPROBAR(tinta(d, 0, 140) == 0, "sin quien la dé, no hay letra");
    COMPROBAR(kv_doc_sin_letra(d) == 1u << KV_LETRA_CHINA_SIMPLIFICADA, "y se sabe de qué escritura: %u", kv_doc_sin_letra(d));
    kv_doc_cerrar(d);

    kv_fuentes_pedir(dar);
    d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(tinta(d, 0, 140) == 0 && kv_doc_sin_letra(d) != 0, "la función dice que no la tiene");
    COMPROBAR(tinta(d, 0, 140) == 0 && preguntas == 1, "no se le pregunta dos veces: %d", preguntas);
    kv_doc_cerrar(d);

    snprintf(fichero, sizeof(fichero), "%s/kv_letras_%d.otf", KV_TMP, (int)getpid());
    snprintf(variable, sizeof(variable), "%s/kv_letras_v%d.otf", KV_TMP, (int)getpid());
    escribir(fichero, CUADRO, sizeof(CUADRO));
    escribir(variable, VARIABLE, sizeof(VARIABLE));
    for (responde = 1; responde <= 3; responde++) { /* por sus bytes, por su ruta y a lápiz */
        d = kv_doc_abrir_memoria(pdf, n, &e);
        COMPROBAR(tinta(d, 0, 140) == 120 * 40, "tres cuadros de 40: %d", tinta(d, 0, 140));
        COMPROBAR(kv_doc_sin_letra(d) == 0, "no falta ninguna");
        kv_doc_cerrar(d);
    }
    /* en vertical, desde 100 hacia abajo caben dos y media, y empiezan 10 fuera de la página: la forma que se ha dado aparte y, sin ella,
     * la de siempre */
    responde = 3;
    int t = cambiada(pdf, n, "/Identity-H", "/Identity-V");
    COMPROBAR(t == 10 * 100, "la forma vertical: %d", t);
    responde = 1;
    t = cambiada(pdf, n, "/Identity-H", "/Identity-V");
    COMPROBAR(t == 30 * 100, "sin forma vertical: %d", t);
    /* de la variable, el peso que toca */
    responde = 4;
    t = cambiada(pdf, n, "/SimSun", "/SimSun");
    COMPROBAR(t == 3 * 20 * 40, "variable, normal: %d", t);
    negrita = 1;
    t = cambiada(pdf, n, "/SimSun", "/KHeavy");
    negrita = 0;
    COMPROBAR(t == 3 * 40 * 40, "variable, negrita: %d", t);
    responde = 1;

    /* Un campo que se rellena con ella: guardado y abierto otra vez, se ve, y no con interrogaciones */
    char ruta[64];
    snprintf(ruta, sizeof(ruta), "%s/kv_letras_%d.pdf", KV_TMP, (int)getpid());
    d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_cambio c = {8, LETRA LETRA};
    COMPROBAR((e = kv_doc_rellenar(d, &c, 1, ruta, -1)) == KV_OK, "rellenar: %d", e);
    kv_doc_cerrar(d);
    d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d, "volver a abrir: %d", e);
    if (d) {
        t = tinta(d, 140, 180);
        COMPROBAR(t > 700 && t < 900, "dos cuadros de 20: %d", t);
        kv_campo *v;
        const int k = kv_doc_campos(d, 0, &v);
        COMPROBAR(k == 1 && v[0].valor && strcmp(v[0].valor, LETRA LETRA) == 0, "el valor");
        kv_campos_liberar(v, k);
        kv_doc_cerrar(d);
    }
    remove(ruta);
    remove(fichero);
    remove(variable);
    free(pdf);
    return fallos != 0;
}
