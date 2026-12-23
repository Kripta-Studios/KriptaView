/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo justo para comprobar firmas: resúmenes por partes, RSA y ECDSA. Solo comprueba (todo es público): nada de esto
 * sirve para firmar, porque el tiempo que tarda depende de los datos. */
#ifndef KV_CRIPTO_H
#define KV_CRIPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum kv_resumen { KV_SIN_RESUMEN, KV_SHA1, KV_SHA256, KV_SHA384, KV_SHA512 } kv_resumen;
enum { KV_RESUMEN_MAX = 64 };

typedef struct kv_hash {
    kv_resumen r;
    uint64_t h[8];
    uint8_t b[128];
    size_t n;
    uint64_t total;
} kv_hash;
void kv_hash_ini(kv_hash *c, kv_resumen r);
void kv_hash_mas(kv_hash *c, const void *datos, size_t n);
size_t kv_hash_fin(kv_hash *c, uint8_t sale[KV_RESUMEN_MAX]); /* cuántos bytes */

typedef struct kv_bytes { const uint8_t *p; size_t n; } kv_bytes;

/* `h`: el resumen ya hecho con `r`. */
bool kv_rsa_pkcs1(kv_bytes modulo, kv_bytes exponente, kv_bytes firma, kv_resumen r, const uint8_t *h);
bool kv_rsa_pss(kv_bytes modulo, kv_bytes exponente, kv_bytes firma, kv_resumen r, kv_resumen mascara, size_t sal, const uint8_t *h);
int kv_bits(kv_bytes x); /* de un número en big-endian */

typedef enum kv_curva { KV_P256, KV_P384, KV_P521, KV_BP256, KV_BP384, KV_BP512, KV_CURVAS } kv_curva;
/* `clave`: el punto sin comprimir (04 x y). */
bool kv_ecdsa(kv_curva curva, kv_bytes clave, kv_bytes r, kv_bytes s, const uint8_t *h, size_t n_h);

#endif /* KV_CRIPTO_H */
