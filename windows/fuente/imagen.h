/* SPDX-License-Identifier: AGPL-3.0-only */
/* Imágenes en ficheros, con lo que trae Windows (WIC). BGRA de arriba abajo, sin huecos entre filas. Bloquean. */
#ifndef IMAGEN_H
#define IMAGEN_H

#include "comun.h"

bool imagen_escribir(const wchar_t *ruta, const uint8_t *px, int w, int h, bool jpeg); /* se sustituye de golpe */
uint8_t *imagen_leer(const wchar_t *ruta, int *w, int *h); /* free() */

#endif
