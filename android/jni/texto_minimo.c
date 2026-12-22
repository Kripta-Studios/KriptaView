/* SPDX-License-Identifier: AGPL-3.0-only */
/* PROVISIONAL, hasta que nucleo/src/kv_texto.c esté hecho: un documento sin texto. */
#include "kv.h"

int kv_texto_en_punto(const kv_texto *t, float x, float y, float m) { (void)t; (void)x; (void)y; (void)m; return -1; }
void kv_texto_palabra(const kv_texto *t, int i, int *a, int *b) { (void)t; *a = *b = i; }
void kv_texto_linea(const kv_texto *t, int i, int *a, int *b) { (void)t; *a = *b = i; }
int kv_texto_cajas(const kv_texto *t, int a, int b, kv_cuad *c, int n) { (void)t; (void)a; (void)b; (void)c; (void)n; return 0; }
char *kv_texto_utf8(const kv_texto *t, int a, int b) { (void)t; (void)a; (void)b; return NULL; }
kv_busqueda *kv_busqueda_nueva(kv_doc *d, const char *q, unsigned o, int p, kv_busqueda_aviso f, void *c) {
    (void)d; (void)q; (void)o; (void)p; (void)f; (void)c;
    return NULL;
}
void kv_busqueda_cerrar(kv_busqueda *b) { (void)b; }
int kv_busqueda_leer(kv_busqueda *b, int d, kv_hallazgo *v, int n) { (void)b; (void)d; (void)v; (void)n; return 0; }
void kv_busqueda_estado(kv_busqueda *b, int *h, int *p, bool *f) { (void)b; *h = *p = 0; *f = true; }
