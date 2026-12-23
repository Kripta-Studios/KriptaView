/* SPDX-License-Identifier: AGPL-3.0-only */
/* Colecciones de caracteres de Adobe (Japan1, GB1, CNS1, Korea1): de CID a Unicode, y CMap predefinidos de PDF. Todo sale
 * de tablas constantes comprimidas; no se prepara nada de antemano y se puede llamar desde cualquier hilo. */
#ifndef KV_CID_H
#define KV_CID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KV_CID_VARIOS 8

/* Colección por su /Ordering; -1 si no es ninguna de las cuatro. */
int kv_cid_coleccion(const char *orden, size_t n);
/* Texto de un CID: cuántos caracteres (0: no se sabe). Descomprime hasta 64 valores. */
int kv_cid_unicode(int coleccion, uint32_t cid, uint32_t u[KV_CID_VARIOS]);

/* CMap predefinido que no es Unicode ni Identity, con su nombre de /Encoding (acabado en H o V); -1 si no se conoce. */
int kv_cmap_de(const char *nombre);
int kv_cmap_coleccion(int cmap);
/* Otro CMap que vale para los códigos que este no trae, o -1. */
int kv_cmap_base(int cmap);

typedef struct kv_cmap_lector { const uint8_t *p; uint32_t quedan, fin, cid; } kv_cmap_lector;
typedef struct kv_cmap_espacio { uint32_t a, b; int nb; } kv_cmap_espacio;
/* Empieza a leer los rangos, y deja en `e` los espacios de códigos (hasta 8). Devuelve cuántos son. */
int kv_cmap_abrir(kv_cmap_lector *l, int cmap, kv_cmap_espacio e[8]);
/* Códigos a..b -> cid, cid + 1..., de menor a mayor y sin solaparse. */
bool kv_cmap_rango(kv_cmap_lector *l, uint32_t *a, uint32_t *b, uint32_t *cid);

#endif /* KV_CID_H */
