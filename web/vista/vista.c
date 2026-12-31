/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo del núcleo que necesita la interfaz web en el mismo fotograma: disposición, plan de teselas y selección de texto.
 * El motor está en un Worker. Aquí el documento es solo una tabla de tamaños, y las texturas, números que da JavaScript. */
#include <stdlib.h>
#include <string.h>

#include "kv.h"
#include "kv_texto.h"
#include "plan.h"

#define EXPORTAR(nombre) __attribute__((export_name(#nombre))) nombre
#define IMPORTAR(nombre) __attribute__((import_module("kv"), import_name(#nombre))) nombre

enum { MAX_HOJAS = 64, MAX_PIEZAS = 1024, MAX_CAJAS = 4096, MAX_LOTE = 384 };

struct kv_doc {
    int paginas, sabidos;
    unsigned version;
    float *tam;             /* ancho y alto de cada página, en puntos */
};

int kv_doc_tam_sabidos(kv_doc *d);

int kv_doc_paginas(const kv_doc *d) { return d->paginas; }
int kv_doc_tam_sabidos(kv_doc *d) { return d->sabidos; }
unsigned kv_doc_version(const kv_doc *d) { return d->version; }
void kv_doc_tam(kv_doc *d, int pagina, float *ancho, float *alto) {
    if (pagina < 0 || pagina >= d->paginas) pagina = 0;
    *ancho = d->tam[2 * pagina];
    *alto = d->tam[2 * pagina + 1];
}

/* ---------- memoria que comparte con JavaScript ---------- */

static struct {
    double d[8];
    float f[8];
    int i[9];
} paso;                                /* argumentos y resultados por puntero */
static kv_hoja hojas[MAX_HOJAS];
static kv_pieza piezas[MAX_PIEZAS];
static kv_cuad cajas[MAX_CAJAS];

void *EXPORTAR(v_paso)(void);
void *EXPORTAR(v_hojas)(void);
void *EXPORTAR(v_piezas)(void);
void *EXPORTAR(v_cajas)(void);
void *EXPORTAR(v_pedir)(size_t n);
void EXPORTAR(v_soltar)(void *p);
void *v_paso(void) { return &paso; }
void *v_hojas(void) { return hojas; }
void *v_piezas(void) { return piezas; }
void *v_cajas(void) { return cajas; }
void *v_pedir(size_t n) { return malloc(n); }
void v_soltar(void *p) { free(p); }

/* ---------- documento ---------- */

kv_doc *EXPORTAR(v_doc)(int paginas);
float *EXPORTAR(v_doc_tam)(kv_doc *d);
void EXPORTAR(v_doc_sabidos)(kv_doc *d, int n);
void EXPORTAR(v_doc_version)(kv_doc *d, unsigned version);
void EXPORTAR(v_doc_soltar)(kv_doc *d);

kv_doc *v_doc(int paginas) {
    kv_doc *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->paginas = paginas;
    d->tam = calloc((size_t)paginas * 2, sizeof(float));
    if (d->tam) return d;
    free(d);
    return NULL;
}
float *v_doc_tam(kv_doc *d) { return d->tam; }
void v_doc_sabidos(kv_doc *d, int n) { d->sabidos = n; }
void v_doc_version(kv_doc *d, unsigned version) { d->version = version; }
void v_doc_soltar(kv_doc *d) {
    free(d->tam);
    free(d);
}

/* ---------- teselas ---------- */

void IMPORTAR(soltar)(int textura);

static void al_soltar(void *ctx, void *textura) {
    (void)ctx;
    soltar((int)(intptr_t)textura);
}

kv_teselas *EXPORTAR(v_teselas)(kv_doc *d, size_t tope);
kv_teselas *v_teselas(kv_doc *d, size_t tope) {
    const kv_plataforma p = {.soltar = al_soltar, .pixel = KV_RGBA};
    return kv_teselas_sin_hilos(d, &p, tope);
}

/* El encargo más urgente queda en v_paso; devuelve su id más 1. 0: no hay; si es solo por ahora, los milisegundos que hay que esperar, en negativo. */
int EXPORTAR(v_encargo)(kv_teselas *t);
int v_encargo(kv_teselas *t) {
    kv_encargo e;
    int espera = 0;
    if (!kv_teselas_encargo(t, &e, &espera)) return -espera;
    const int v[9] = {e.pintar.pagina, e.pintar.ancho, e.pintar.alto, e.pintar.x, e.pintar.y, e.pintar.w, e.pintar.h, (int)e.pintar.tema, e.pintar.giro};
    memcpy(paso.i, v, sizeof(v));
    return e.id + 1;
}

/* Un lote para uno de los `partes` Workers libres: lo que hay que pintar en v_paso y los id en v_ids. Devuelve cuántos son; si
 * ninguno, 0 o los milisegundos que hay que esperar, en negativo. */
static kv_encargo lote[MAX_LOTE];
static int ids[MAX_LOTE];
int *EXPORTAR(v_ids)(void);
int EXPORTAR(v_lote)(kv_teselas *t, int partes);
int *v_ids(void) { return ids; }
int v_lote(kv_teselas *t, int partes) {
    int espera = 0, n = kv_teselas_lote(t, partes, lote, MAX_LOTE, &espera);
    if (!n) return -espera;
    const kv_pintar *p = &lote[0].pintar;
    const int v[9] = {p->pagina, p->ancho, p->alto, p->x, p->y, p->w, p->h, (int)p->tema, p->giro};
    memcpy(paso.i, v, sizeof(v));
    for (int i = 0; i < n; i++) ids[i] = lote[i].id;
    return n;
}

/* Deja las hojas en v_hojas y las piezas en v_piezas. Devuelve hojas | visibles << 8 | piezas << 16. */
int EXPORTAR(v_fotograma)(kv_vista *v, kv_teselas *t, int w, int h, double velocidad, int en_gesto, int tema);
int v_fotograma(kv_vista *v, kv_teselas *t, int w, int h, double velocidad, int en_gesto, int tema) {
    int visibles = 0;
    int n = kv_vista_fotograma(v, h, velocidad, hojas, MAX_HOJAS, &visibles);
    const kv_fotograma f = {
        .hojas = hojas, .n = n, .n_visibles = visibles, .ventana_w = w, .ventana_h = h, .giro = kv_vista_giro_actual(v),
        .tema = (kv_tema)tema, .velocidad = velocidad, .en_gesto = en_gesto != 0};
    int k = kv_teselas_fotograma(t, &f, piezas, MAX_PIEZAS);
    return n | visibles << 8 | k << 16;
}

/* ---------- texto ---------- */

kv_texto *EXPORTAR(v_texto)(kv_car *cars, int n);   /* se queda con `cars`, que viene de v_pedir */
int EXPORTAR(v_texto_cajas)(const kv_texto *t, int desde, int hasta);
kv_texto *v_texto(kv_car *cars, int n) { return kv_texto_de_cars(cars, n); }
int v_texto_cajas(const kv_texto *t, int desde, int hasta) {
    int n = kv_texto_cajas(t, desde, hasta, cajas, MAX_CAJAS);
    return n < MAX_CAJAS ? n : MAX_CAJAS;
}
