/* SPDX-License-Identifier: AGPL-3.0-only */
/* Texto de una página: selección, copia y búsqueda. */
#include "kv_interno.h"

struct kv_texto { atomic_int refs; int n; kv_car *cars; };

const kv_texto *kv_doc_texto(kv_doc *d, int pagina) {
    (void)d;
    (void)pagina;
    kv_texto *t = calloc(1, sizeof(*t));
    if (t) atomic_init(&t->refs, 1);
    return t;
}
const kv_texto *kv_doc_texto_si_esta(kv_doc *d, int pagina) { (void)d; (void)pagina; return NULL; }
void kv_texto_soltar(const kv_texto *t) { free((void *)t); }
int kv_texto_n(const kv_texto *t) { return t ? t->n : 0; }
const kv_car *kv_texto_cars(const kv_texto *t) { return t ? t->cars : NULL; }
void kv_textos_liberar(kv_doc *d) { (void)d; }
void kv_textos_recortar(kv_doc *d) { (void)d; }
