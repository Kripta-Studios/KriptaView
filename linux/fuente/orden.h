/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_ORDEN_H
#define KV_ORDEN_H

#include <stddef.h>
#include "kv.h"

/* Destino → origen. La selección pertenece a posiciones, también cuando
 * dos de ellas remiten a la misma hoja. Cada estado se libera con free(). */
typedef struct orden {
    int originales, n, omitidas, repetidas;
    unsigned char *sel;
    kv_copiada hojas[];
} orden;

typedef enum paso_orden {
    OR_EXTRAER, OR_QUITAR, OR_DUPLICAR, OR_SUBIR, OR_BAJAR,
    OR_MOVER, OR_HORARIO, OR_ANTIHORARIO
} paso_orden;

size_t orden_bytes(int n);
orden *orden_inicial(int originales, int actual, const char **error);
/* Números del PDF original desde 1, con intervalos en ambos sentidos. */
orden *orden_intervalos(int originales, const char *texto, const char **error);
/* Los PDF de origen se numeran uno a continuación de otro. Un deshacer
 * recupera el total anterior sin copiar una ruta por cada página. */
orden *orden_agregar_pdf(const orden *o, int paginas, const char **error);
/* Intervalos respecto de un solo PDF que ya está incorporado. Al añadir
 * se selecciona el tramo nuevo, listo para desplazarlo o girarlo. */
orden *orden_desde_pdf(const orden *o, int base, int paginas, const char *texto, bool agregar, const char **error);
/* Conserva el estado anterior para deshacer. En OR_MOVER, destino es la
 * posición final de la primera hoja del grupo en la copia, desde cero. */
orden *orden_cambiar(const orden *o, paso_orden paso, int destino, const char **error);

/* El estado actual y hasta cien pasos para deshacer, con un límite
 * conjunto de 32 MiB. El historial es dueño de todos los estados. */
enum { OR_ESTADOS = 101 };
typedef struct orden_historia {
    orden *estados[OR_ESTADOS];
    int actual, n;
    size_t bytes;
} orden_historia;

/* Toma la propiedad incluso cuando no hay cambio y devuelve cero. */
int orden_recordar(orden_historia *h, orden *o);
orden *orden_recuperar(orden_historia *h, int paso);
void orden_olvidar(orden_historia *h);

#endif
