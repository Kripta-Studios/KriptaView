/* SPDX-License-Identifier: AGPL-3.0-only */
/* El plan de teselas de la web: lo que añade a las funciones kv_teselas_* de kv.h, que aquí también están (plan.c). */
#ifndef PLAN_H
#define PLAN_H

#include "kv.h"

/* De la plataforma solo se usan `soltar`, `pixel` y `sin_valores`. */
kv_teselas *kv_teselas_sin_hilos(kv_doc *d, const kv_plataforma *p, size_t tope_bytes);
typedef struct kv_encargo { int id; kv_pintar pintar; } kv_encargo;
/* Lo más urgente que nadie esté dibujando ya. false si no hay nada o ya van demasiadas a la vez; con *espera_ms > 0, hay que
 * volver a preguntar pasado ese tiempo. */
bool kv_teselas_encargo(kv_teselas *t, kv_encargo *e, int *espera_ms);
/* Lo mismo, con sus vecinas: teselas que se pintan de una vez, para repartir entre `partes` dibujantes libres. Todas llevan el
 * mismo `pintar`, el del conjunto, y se entregan una a una con la misma textura (se soltará tantas veces como se entregue).
 * Devuelve cuántas son, 0 si no hay nada. */
int kv_teselas_lote(kv_teselas *t, int partes, kv_encargo *v, int max, int *espera_ms);
/* `textura` pasa a ser del plan. NULL si no se ha podido dibujar: se volverá a encargar. Devuelve si hay algo que enseñar. */
bool kv_teselas_entregar(kv_teselas *t, int id, void *textura, size_t bytes);
/* ¿Lo visible estaba entero y nítido en el último fotograma? Las piezas solas no lo dicen: puede faltar alguna. */
bool kv_teselas_completo(const kv_teselas *t);

#endif
