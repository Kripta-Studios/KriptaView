/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef SITIO_H
#define SITIO_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include "kv.h"

/* Para saber si el fichero sigue siendo el que se abrió. */
typedef struct huella {
    dev_t disco;
    ino_t nodo;
    int64_t tam, segundos, nanos;
} huella;

typedef enum sitio_err {
    SITIO_BIEN = 0,
    SITIO_CAMBIADO,     /* otro programa lo ha cambiado, movido o borrado desde que se abrió */
    SITIO_SIN_PERMISO,  /* de solo lectura, o la carpeta no deja poner ficheros */
    SITIO_SIN_ESPACIO,
    SITIO_DATOS,        /* lo ha rechazado `escribir`: el motivo lo sabe quien llama */
    SITIO_FALLO
} sitio_err;

bool leer_huella(const char *ruta, huella *h);
/* ¿Es `h`, apuntada antes de abrir, la de lo que se abrió? Si no, no hay que sustituir ese fichero con `d`. */
bool es_lo_abierto(const huella *h, const kv_doc *d);
bool puede_escribirse(const char *ruta);
/* Sustituye `ruta` por lo que ponga `escribir`, de golpe y solo si está completo y a salvo en el disco. Si algo falla, el
 * fichero queda como estaba y sin restos al lado. `h`: cómo era al abrirlo; al acabar bien, cómo es ahora. */
sitio_err sustituir_fichero(const char *ruta, huella *h, bool (*escribir)(void *ctx, int fd), void *ctx);

#endif
