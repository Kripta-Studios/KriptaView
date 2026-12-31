/* SPDX-License-Identifier: AGPL-3.0-only */
/* Prueba del plan de teselas de la web (web/vista/plan.c), sin motor: cada encargo se da una vez, por orden de urgencia, y se
 * puede entregar en cualquier orden. Con el clang o el gcc del equipo: pruebas/plan.sh */
#include "plan.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXIGIR(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)
#define MIB (1024u * 1024u)

struct kv_doc { int tomados, sueltos; };
typedef struct textura { int w, h; } textura;

int kv_doc_paginas(const kv_doc *d) { (void)d; return 100; }
unsigned kv_doc_version(const kv_doc *d) { (void)d; return 0; }
void kv_doc_tam(kv_doc *d, int p, float *w, float *h) {
    (void)d;
    *w = 600;
    *h = p == 10 ? 300 : 800;
}
static void soltar(void *ctx, void *t) {
    ((kv_doc *)ctx)->sueltos++;
    free(t);
}
static kv_fotograma foto(kv_hoja *hojas) {
    return (kv_fotograma){.hojas = hojas, .n = 1, .n_visibles = 1, .ventana_w = 800, .ventana_h = 900};
}

static textura *dibujada(kv_doc *d, const kv_encargo *e) {
    textura *tx = calloc(1, sizeof(*tx) + 4);
    EXIGIR(tx != NULL && e->pintar.pixel == KV_BGRA && e->pintar.hilos == 1);
    *tx = (textura){.w = e->pintar.w, .h = e->pintar.h};
    d->tomados++;
    return tx;
}

/* Entrega un lote: todas sus teselas, con lo mismo dibujado. Aquí, una textura para cada una, que soltar() las libera. */
static bool entregar_lote(kv_doc *d, kv_teselas *t, const kv_encargo *v, int n) {
    bool nuevo = false;
    for (int i = 0; i < n; i++) {
        EXIGIR(!memcmp(&v[i].pintar, &v->pintar, sizeof(v->pintar)));
        for (int k = 0; k < i; k++) EXIGIR(v[k].id != v[i].id);
        nuevo |= kv_teselas_entregar(t, v[i].id, dibujada(d, v + i), (size_t)v->pintar.w * (size_t)v->pintar.h * 4 / (size_t)n);
    }
    return nuevo;
}
/* Los píxeles de la hoja (de 600 de ancho, en x = 0) que tapan las piezas nítidas; ninguna puede pisar a otra. */
static int nitidos(const kv_pieza *p, int n) {
    double area = 0;
    for (int i = 0; i < n; i++) if (p[i].nitida) area += p[i].w * p[i].h;
    return (int)(area + .5);
}

int main(void) {
    enum { MAX = 384 };
    kv_doc d = {0};
    kv_teselas *t = kv_teselas_sin_hilos(&d, &(kv_plataforma){.ctx = &d, .soltar = soltar, .pixel = KV_BGRA}, 32 * MIB);
    EXIGIR(t);
    kv_hoja h[] = {{4, 0, 0, 600, 800}, {5, 0, 820, 600, 800}};
    kv_fotograma f = foto(h);
    f.n = f.n_visibles = 2;
    static kv_pieza p[MAX];
    static kv_encargo a[MAX], b[MAX];
    int espera, w, alto, na, nb;
    EXIGIR(!kv_teselas_lote(t, 1, a, MAX, &espera) && !espera);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, MAX) && !kv_teselas_miniatura(t, 10, 120, NULL, NULL));
    /* Lo que se ve de una hoja, de una vez si solo hay un dibujante y a partes si hay más. */
    na = kv_teselas_lote(t, 2, a, MAX, &espera);
    EXIGIR((na == 3 * 7 || na == 3 * 6) && a->pintar.pagina == 4 && a->pintar.w == 600 && a->pintar.h < 456);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, MAX));
    nb = kv_teselas_lote(t, 1, b, MAX, &espera);
    EXIGIR(na + nb == 3 * 13 && b->pintar.pagina == 4 && !a->pintar.y != !b->pintar.y);
    const int de_a = na == 3 * 7 ? 448 : 352;
    EXIGIR(entregar_lote(&d, t, b, nb) && !kv_teselas_entregar(t, b->id, NULL, 0)); /* ya está entregado */
    nb = kv_teselas_lote(t, 1, b, MAX, &espera);
    EXIGIR(nb == 3 * 2 && b->pintar.pagina == 5 && !b->pintar.y);
    EXIGIR(entregar_lote(&d, t, b, nb));
    int n = kv_teselas_fotograma(t, &f, p, MAX);
    EXIGIR(nitidos(p, n) == 600 * (800 - de_a) + 600 * 128 && !kv_teselas_completo(t));
    /* El que ha fallado se encarga otra vez. */
    for (int i = 0; i < na; i++) EXIGIR(!kv_teselas_entregar(t, a[i].id, NULL, 0));
    na = kv_teselas_lote(t, 1, a, MAX, &espera);
    EXIGIR(na && a->pintar.pagina == 4 && a->pintar.h >= de_a);
    EXIGIR(entregar_lote(&d, t, a, na));
    /* Lo demás, hasta la miniatura, sin repetir nada ni pisar lo que ya está. */
    for (int k = 0; (nb = kv_teselas_lote(t, 1, b, MAX, &espera)); k++) {
        EXIGIR(k < 20 && !espera);
        (void)entregar_lote(&d, t, b, nb);
        if (b->pintar.pagina == 10) EXIGIR(nb == 1 && b->pintar.w == 120 && b->pintar.h == 60);
    }
    EXIGIR(kv_teselas_miniatura(t, 10, 120, &w, &alto) && w == 120 && alto == 60);
    n = kv_teselas_fotograma(t, &f, p, MAX);
    EXIGIR(nitidos(p, n) == 600 * 800 + 600 * 128 && kv_teselas_completo(t) && !kv_teselas_lote(t, 1, b, MAX, &espera));
    /* Al alejar no quedan huecos: está la hoja pequeña. */
    kv_hoja lejos[] = {{4, 0, 0, 300, 400}, {5, 0, 410, 300, 400}};
    f.hojas = lejos;
    n = kv_teselas_fotograma(t, &f, p, MAX);
    bool cuatro = false, cinco = false;
    for (int i = 0; i < n; i++) {
        cuatro |= !p[i].nitida && p[i].y < 1 && p[i].h > 399;
        cinco |= !p[i].nitida && p[i].y > 409 && p[i].y < 411 && p[i].h > 399;
    }
    EXIGIR(cuatro && cinco && !kv_teselas_completo(t));
    /* Lo que ya no hace falta se suelta al llegar. */
    na = kv_teselas_lote(t, 1, a, MAX, &espera);
    EXIGIR(na && a->pintar.pagina == 5);
    h[0].pagina = 20;
    f.hojas = h;
    f.n = f.n_visibles = 1;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, MAX));
    int sueltos = d.sueltos;
    EXIGIR(!entregar_lote(&d, t, a, na) && d.sueltos == sueltos + na);
    while ((na = kv_teselas_lote(t, 1, a, MAX, &espera))) (void)entregar_lote(&d, t, a, na);
    n = kv_teselas_fotograma(t, &f, p, MAX);
    EXIGIR(nitidos(p, n) == 600 * 800);
    /* A toda velocidad, primero el borrador; el nítido, pasado el plazo que se indica. */
    h[0].pagina = 30;
    f.velocidad = 25.0 * f.ventana_h;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, MAX));
    na = kv_teselas_lote(t, 1, a, MAX, &espera);
    EXIGIR(na == 1 && a->pintar.pagina == 30 && a->pintar.alto < 800);
    EXIGIR(!kv_teselas_lote(t, 1, b, MAX, &espera) && espera > 0 && espera <= 50);
    EXIGIR(entregar_lote(&d, t, a, na));
    f.velocidad = 0;
    EXIGIR(kv_teselas_fotograma(t, &f, p, MAX) == 1 && !p[0].nitida);
    na = kv_teselas_lote(t, 1, a, MAX, &espera);
    EXIGIR(na == 3 * 13 && a->pintar.alto == 800);
    /* Una ventana enorme no pasa del máximo de teselas: son mayores. */
    kv_teselas_liberar(t);
    t = kv_teselas_sin_hilos(&d, &(kv_plataforma){.ctx = &d, .soltar = soltar, .pixel = KV_BGRA}, 128 * MIB);
    EXIGIR(t);
    h[0] = (kv_hoja){40, 0, 0, 5000, 6600};
    f.ventana_w = 5120;
    f.ventana_h = 2880;
    (void)kv_teselas_fotograma(t, &f, p, MAX);
    na = kv_teselas_lote(t, 1, a, MAX, &espera);
    EXIGIR(na > 1 && a->pintar.pagina == 40 && a->pintar.w == 5000 && a->pintar.h >= 2880);
    /* Con alguno pendiente se puede cerrar. */
    kv_teselas_liberar(t);
    EXIGIR(d.sueltos == d.tomados);
    puts("Plan de teselas: urgencia, lotes, repetidos, huecos, frenado y texturas sueltas, bien.");
    return 0;
}

