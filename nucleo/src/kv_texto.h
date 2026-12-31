/* SPDX-License-Identifier: AGPL-3.0-only */
/* Interior de la capa de texto, en tres pasos:
 *   kv_texto_extraer.c y kv_texto_fuentes.c  del PDF a glifos sueltos, en el orden del contenido. Lo único que usa
 *                                            el motor; otro motor solo tiene que dar su kv_extraer.
 *   kv_texto_orden.c                         de glifos a kv_car: espacios, líneas, párrafos y orden de lectura.
 *   kv_texto.c y kv_busqueda.c               caché, selección, copia y búsqueda, sobre kv_car. */
#ifndef KV_TEXTO_H
#define KV_TEXTO_H

#include <stdatomic.h>

#include "kv.h"

/* ==================== Glifos ==================== */

typedef struct kv_glifo {
    float x, y;       /* origen, sobre la línea base, en puntos de la página */
    float dx, dy;     /* dirección de avance (unitaria) */
    float ancho;      /* del glifo en esa dirección, >= 0 */
    float hueco;      /* lo que el contenido añade a la pluma detrás de él (Tc, Tw) */
    float asc, desc;  /* hacia arriba, (dy, -dx), y hacia abajo desde la línea base */
    float tam;        /* cuerpo de la letra */
    uint32_t u;
} kv_glifo;

typedef struct kv_glifos {
    kv_glifo *v;
    int n, cap;
    bool falta;       /* no ha habido memoria para leerlo todo: no se guarda */
} kv_glifos;
enum { KV_GLIFOS_MAX = 1 << 19 }; /* por página */

/* Añade el glifo `m` con el texto u[0..n): se reparte la caja entre los caracteres y deshace ligaduras y formas de
 * presentación. false si no cabe más. */
bool kv_glifos_poner(kv_glifos *g, const kv_glifo *m, const uint32_t *u, int n);

/* ==================== Extracción ==================== */

typedef struct kv_extractor kv_extractor; /* lo que se guarda de una página a otra (fuentes); bajo mu_bt */
struct bp_doc;
/* Añade a `g` los glifos de la página, dentro de su caja visible. Con la lectura tomada (`b`). Se corta, y devuelve false,
 * en cuanto *cortar es cierto o *esperan no es 0 (pueden ser NULL). */
bool kv_extraer(struct bp_doc *b, kv_extractor **x, int pagina, const atomic_bool *cortar, const atomic_int *esperan, kv_glifos *g);
void kv_extractor_liberar(kv_extractor *x);

/* ==================== Orden ==================== */

/* Marca interna, además de las de kv.h: acaba la línea pero lo siguiente va seguido, sin espacio. En coreano, una palabra
 * partida; en un guion, que es de la palabra y no de la partición. */
#define KV_CAR_SIGUE 0x100u

/* Deja en *cars los caracteres en orden de lectura (malloc) y devuelve cuántos; -1 sin memoria. Modifica `g`. */
int kv_texto_ordenar(kv_glifos *g, kv_car **cars);

/* ==================== Texto de una página ==================== */

/* Línea visual y su marco: d es la dirección de avance; u se mide sobre ella y v hacia abajo, (-dy, dx). */
typedef struct kv_linea {
    int desde, hasta;
    float dx, dy;
    float u0, u1, v0, v1;
    int bloque;       /* párrafos o columna a que pertenece, y su extensión en u */
    float b0, b1;
} kv_linea;

struct kv_texto {
    atomic_int refs;
    int n, n_lineas;
    kv_car *cars;
    kv_linea *lineas;
    size_t bytes;
};

/* Se queda con `cars` (malloc), también si falla (NULL: sin memoria). */
kv_texto *kv_texto_de_cars(kv_car *cars, int n);
/* Línea que contiene el carácter i (0 <= i < n). */
const kv_linea *kv_texto_linea_de(const kv_texto *t, int i);
/* cars[i] acaba línea: ¿se une a la siguiente sin espacio? */
bool kv_texto_pegadas(const kv_car *cars, int n, int i);
/* ¿Se parte aquí una palabra? cars[i] es el guion con que acaba la línea y la palabra sigue en la siguiente. */
bool kv_texto_guion_partido(const kv_car *cars, int n, int i);

/* Para la búsqueda: solo los caracteres y sus marcas, sin cajas. Cede el paso a quien espera para leer, no toca la caché de
 * páginas y se corta con *cortar. El documento se queda con una copia compacta, así que la segunda vez no hay que leer
 * nada. `s` se reutiliza de una página a otra; al acabar, free de `v` y de `bytes`. false si se corta o sin memoria. */
typedef struct kv_letras { kv_car *v; int n, cap; uint8_t *bytes; size_t cap_bytes; bool falta; } kv_letras; /* falta: hay algo, pero no ha habido memoria para todo */
bool kv_doc_letras(kv_doc *d, int pagina, const atomic_bool *cortar, kv_letras *s);

#endif /* KV_TEXTO_H */
