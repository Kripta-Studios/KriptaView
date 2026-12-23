/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_DIFERENCIAS_H
#define KV_DIFERENCIAS_H

#include "kv.h"
#include <cairo.h>
#include <glib.h>

typedef enum clase_diferencia {
    CAMBIO_VISIBLE, OTRO_TAMANO, SOLO_ANTES, SOLO_AHORA, REVISAR_PAGINA
} clase_diferencia;

typedef struct diferencia {
    int pagina;
    clase_diferencia clase;
    kv_rect zona;   /* fracciones del ancho y el alto, desde arriba a la izquierda */
} diferencia;

enum { TAM_LOTE = 32, LADO_MUESTRA = 768 };

typedef struct lote_diferencias {
    int siguiente, n;
    diferencia filas[TAM_LOTE];
} lote_diferencias;

/* Se ejecutan fuera de la interfaz. Cancelar se consulta entre páginas. */
void comparar_lote(kv_doc *a, kv_doc *b, int desde, gint *cancelar, lote_diferencias *lote);
cairo_surface_t *muestra_pagina(kv_doc *pdf, int pagina, const kv_rect *recorte);
kv_rect ampliar_cambio(kv_rect zona);

#endif
