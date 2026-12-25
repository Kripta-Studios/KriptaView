/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que comparten kv_nav.c, kv_formularios.c, kv_anotaciones.c y kv_escribir.c: lectura de objetos con presupuesto y cadenas. */
#ifndef KV_NAV_INTERNO_H
#define KV_NAV_INTERNO_H

#include "kv_interno.h"

/* ==================== Cadenas (kv_cadenas.c) ==================== */

typedef struct kv_buf { char *s; size_t n, cap; bool mal; } kv_buf; /* mal: faltó memoria */
void kv_buf_mas(kv_buf *b, const void *s, size_t n);
void kv_buf_car(kv_buf *b, uint32_t u); /* en UTF-8 */
#if defined(__GNUC__)
#ifndef KV_PRINTF /* en Windows lo da windows/kv_windows.h */
#define KV_PRINTF printf
#endif
__attribute__((format(KV_PRINTF, 2, 3)))
#endif
void kv_buf_f(kv_buf *b, const char *formato, ...);
char *kv_buf_fin(kv_buf *b); /* se libera con free(); NULL si está vacío o faltó memoria */

/* Lee un carácter; lo que no es UTF-8 válido sale como U+FFFD de byte en byte. */
uint32_t kv_utf8_leer(const uint8_t **p, const uint8_t *fin);

typedef enum kv_limpieza {
    KV_LINEA,   /* una línea: saltos, controles y blancos seguidos pasan a un espacio, con tope de largo */
    KV_PARRAFO, /* conserva los saltos (como \n) */
    KV_CRUDO    /* solo cambia la codificación */
} kv_limpieza;
/* Cadena de texto de PDF (UTF-16 con BOM, UTF-8 con BOM o PDFDocEncoding) a UTF-8. NULL si queda vacía. */
char *kv_cadena(const uint8_t *s, size_t n, kv_limpieza modo);
/* Texto de un XML (/RC): sin etiquetas y con las entidades resueltas. */
char *kv_xml_texto(const uint8_t *s, size_t n, kv_limpieza modo);
/* Una clave de /Info buscada en un paquete XMP. */
char *kv_xmp(const uint8_t *x, size_t n, const char *clave);
/* «D:20240131120000+01'00'» a ISO 8601; si no se entiende, tal cual. Se queda con `s`. */
char *kv_fecha(char *s);
/* URI lista para abrir: absoluta, en ASCII y de un esquema permitido; si no, NULL. `base` puede ser NULL. */
char *kv_uri(const uint8_t *s, size_t n, const char *base);
/* Número de página con el estilo de /PageLabels (D, R, r, A o a). */
void kv_numero(kv_buf *b, int64_t n, char estilo);

/* ==================== Lectura (kv_nav.c) ==================== */

/* Una consulta: el documento de lectura tomado, dos arenas y un presupuesto que acota lo que puede costar un PDF hostil
 * (bytes de objetos leídos y tiempo). Agotado, las lecturas dan NULL y la consulta acaba con lo que tenga. */
typedef struct kv_lector {
    kv_doc *d;
    bp_doc *b;
    struct kv_nav *nav;
    bp_arena a;        /* lo que dura toda la consulta */
    bp_arena t;        /* lo de un elemento; la vacía kv_paso */
    const bp_val *catalogo;
    char *base;        /* /URI /Base del catálogo */
    bool base_leida;
    size_t gastado;
    unsigned cargas;
    double limite;
    bool agotado;
} kv_lector;

bool kv_lector_abrir(kv_lector *l, kv_doc *d); /* false: nada que cerrar */
void kv_lector_cerrar(kv_lector *l);
bool kv_paso(kv_lector *l); /* entre elementos: vacía `t`; false si el presupuesto está agotado */

bp_val *kv_objeto(kv_lector *l, bp_arena *ar, int num);
bp_val *kv_res(kv_lector *l, bp_arena *ar, const bp_val *v);                 /* sigue las referencias */
bp_val *kv_de(kv_lector *l, bp_arena *ar, const bp_val *dic, const char *k); /* valor ya resuelto; admite flujos */
/* `n` números finitos de una lista. */
bool kv_numeros(kv_lector *l, bp_arena *ar, const bp_val *v, int desde, int n, double *r);
bool kv_rect_de(kv_lector *l, bp_arena *ar, const bp_val *dic, const char *k, double r[4]);
char *kv_texto_val(const bp_val *v, kv_limpieza modo); /* de una cadena o un nombre; si no, NULL */
char *kv_texto_de(kv_lector *l, bp_arena *ar, const bp_val *dic, const char *k, kv_limpieza modo);
/* Contenido de un flujo sin filtro o con FlateDecode, hasta `tope` bytes. free(). */
uint8_t *kv_flujo(kv_lector *l, bp_arena *ar, const bp_val *v, size_t tope, size_t *n);

static inline const bp_val *kv_dic(const bp_val *v) {
    if (v && v->type == BP_VAL_STREAM) v = v->u.stream.dict;
    return v && v->type == BP_VAL_DICT ? v : NULL;
}
static inline bool kv_es(const bp_val *v, bp_val_type tipo) { return v && v->type == tipo; }
static inline int kv_num_ref(const bp_val *v) { return kv_es(v, BP_VAL_REF) ? v->u.ref.num : 0; } /* 0: no es una referencia */

/* En los bytes de un PDF: posición de la última tabla XRef, y el diccionario del tráiler de la que está en `pos` (`flujo`:
 * es un flujo XRef). */
int64_t kv_ultimo_xref(const uint8_t *d, size_t n, bp_arena *ar);
const bp_val *kv_trailer(const uint8_t *d, size_t n, bp_arena *ar, int64_t pos, bool *flujo);

/* La página `i` y lo que hereda (sin /Resources). false si no está en el árbol. */
bool kv_pagina(kv_lector *l, bp_arena *ar, int i, bp_page_resolved *p);
int kv_pagina_de(kv_lector *l, int num); /* la página que es ese objeto; -1 si ninguna */
/* La lista de /Annots dura toda la consulta. Antes de usar p, completar su geometría
 * con kv_geometria_anotaciones una vez encontrado un elemento del tipo buscado. */
const bp_val *kv_anotaciones_pagina(kv_lector *l, int i, bp_page_resolved *p);
static inline bool kv_geometria_anotaciones(kv_lector *l, int i, bp_page_resolved *p) {
    return p->page_dict || kv_pagina(l, &l->a, i, p);
}
/* Lo que se ve de la página, en los puntos de kv.h: siempre empieza en (0, 0). */
void kv_tamano(const bp_page_resolved *p, double *w, double *h);
/* Rectángulo del espacio de usuario a los puntos de kv.h, recortado a la página. false si no queda nada. */
bool kv_caja(const bp_page_resolved *p, const double r[4], kv_rect *c);
enum { TOPE_ANOTACIONES = 1 << 16 }; /* por página */
/* false: anotación oculta (/F, contenido opcional). */
bool kv_anotacion_visible(kv_lector *l, bp_arena *ar, const bp_val *an);

/* Para una tarea larga que ha pedido quien usa el lector: entre elementos, como kv_paso, pero sin contar lo gastado. */
void kv_sin_prisa(kv_lector *l);
int kv_num_info(kv_lector *l); /* objeto de /Info, o 0 */
/* La página a la que lleva un /Dest o /A; -1 si a ninguna. */
int kv_accion_pagina(kv_lector *l, bp_arena *ar, const bp_val *dic);
/* Un destino explícito: el objeto de la página, y en `b` lo que va detrás de ella (« /XYZ 0 700 null»). 0 si no lleva a
 * ninguna. Sigue los nombres. */
int kv_destino_crudo(kv_lector *l, bp_arena *ar, const bp_val *v, kv_buf *b);
/* La etiqueta de una página por partes; el prefijo es del documento. false si no tiene. Antes, kv_doc_etiqueta. */
typedef struct kv_rotulo { char estilo; int64_t numero; const char *prefijo; } kv_rotulo;
bool kv_rotulo_de(const kv_doc *d, int pagina, kv_rotulo *r);

/* Todas las parejas de un árbol de nombres o de números, en orden. `lista` es /Names o /Nums. Cada nodo se visita una
 * vez. `ar` se vacía entre nodos, y la función puede usar kv_paso. */
typedef void (*kv_arbol_hoja)(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *valor);
void kv_arbol(kv_lector *l, const bp_val *raiz, const char *lista, kv_arbol_hoja fn, void *ctx);

/* Sitio para uno más en un vector. NULL sin memoria, y el vector queda como estaba. */
void *kv_crecer(void *v, int n, int *cap, size_t tam);

#endif /* KV_NAV_INTERNO_H */
