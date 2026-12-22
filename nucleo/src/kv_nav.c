/* SPDX-License-Identifier: AGPL-3.0-only */
/* Metadatos, índice, enlaces y anotaciones. */
#include "kv_interno.h"

char *kv_doc_meta(kv_doc *d, const char *clave) { (void)d; (void)clave; return NULL; }
char *kv_doc_etiqueta(kv_doc *d, int pagina) { (void)d; (void)pagina; return NULL; }
int kv_doc_indice(kv_doc *d, kv_entrada **lista) { (void)d; *lista = NULL; return 0; }
void kv_indice_liberar(kv_entrada *lista, int n) { (void)n; free(lista); }
int kv_doc_enlaces(kv_doc *d, int pagina, kv_enlace **lista) { (void)d; (void)pagina; *lista = NULL; return 0; }
void kv_enlaces_liberar(kv_enlace *lista, int n) { (void)n; free(lista); }
int kv_doc_notas(kv_doc *d, int pagina, kv_nota **lista) { (void)d; (void)pagina; *lista = NULL; return 0; }
void kv_notas_liberar(kv_nota *lista, int n) { (void)n; free(lista); }
void kv_nav_liberar(kv_doc *d) { (void)d; }
