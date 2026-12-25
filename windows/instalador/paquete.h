/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que lleva dentro el instalador: un tamaño (8 bytes, sin comprimir) y, comprimido con LZMS, por cada fichero: largo del
 * nombre (2), nombre UTF-16 con su ruta desde la carpeta del programa, tamaño (8) y contenido. */
#ifndef PAQUETE_H
#define PAQUETE_H
#include <windows.h>
#include <compressapi.h>
#include <stdint.h>
enum { PAQUETE_TOPE = 1 << 28 };
#endif
