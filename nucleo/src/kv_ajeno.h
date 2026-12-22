/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un motor ajeno acoplado a un documento. Todo, con mu_bp tomado, salvo abrir y cerrar. */
#ifndef KV_AJENO_H
#define KV_AJENO_H

#include "kv_interno.h"
#include "kv_motor.h"

typedef struct kv_ajeno {
    kv_motor m;
    void *doc;
    int32_t n;
    void *mapa;            /* el fichero, si lo ha tenido que proyectar */
    size_t n_mapa;
    uint8_t *casa;         /* por página: 0 sin mirar, 1 coloca igual que KriptaPDF, 2 no */
    struct { uint8_t *px; int pagina, w, h; } hoja; /* última página entera, si el motor no sabe recortar */
} kv_ajeno;

bool kv_ajeno_dibujar(kv_doc *d, int pagina, int W, int H, int x, int y, int w, int h, int hilos, uint8_t *px);
void kv_ajeno_recortar(kv_ajeno *a);
void kv_ajeno_cerrar(kv_ajeno *a);

#endif
