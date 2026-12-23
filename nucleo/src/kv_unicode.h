/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que hace falta de Unicode para buscar, copiar y seleccionar. No depende de nada. */
#ifndef KV_UNICODE_H
#define KV_UNICODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint32_t kv_uni_minuscula(uint32_t u);
int kv_uni_descomponer(uint32_t u, uint32_t t[4]);          /* forma canónica (NFD); devuelve cuántos */
uint32_t kv_uni_componer(uint32_t base, uint32_t marca);    /* 0 si no hay carácter compuesto */
int kv_uni_compat(uint32_t u, uint32_t t[4]);               /* ligaduras y formas de presentación: ﬁ -> f, i */
bool kv_uni_es_marca(uint32_t u);                           /* acento u otra marca que se combina */
bool kv_uni_es_letra(uint32_t u);                           /* letra o cifra */
bool kv_uni_es_espacio(uint32_t u);
bool kv_uni_es_rtl(uint32_t u);                             /* hebreo, árabe... */
bool kv_uni_es_cjk(uint32_t u);                             /* se escribe sin espacios */
bool kv_uni_es_hangul(uint32_t u);                          /* sílabas */
bool kv_uni_es_guion(uint32_t u);                           /* de los que parten una palabra */
uint32_t kv_uni_marca_de_acento(uint32_t u);                /* ´ -> U+0301; 0 si no es un acento suelto */
uint32_t kv_uni_symbol(int codigo);                         /* codificación propia de Symbol y ZapfDingbats */
uint32_t kv_uni_zapf(int codigo);
uint32_t kv_uni_zapf_nombre(int numero);                    /* glifo «a<numero>» de ZapfDingbats */
int kv_uni_a_utf8(uint32_t u, char t[4]);
int kv_uni_de_utf8(const char *s, size_t n, uint32_t *u);   /* n > 0; bytes leídos; U+FFFD si no es válido */

#endif /* KV_UNICODE_H */
