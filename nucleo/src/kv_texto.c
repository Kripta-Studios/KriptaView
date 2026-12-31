/* SPDX-License-Identifier: AGPL-3.0-only */
/* Texto de una página: caché, selección y copia. Todo menos `obtener` trabaja solo con kv_car. */
#include "kv_interno.h"
#include "kv_texto.h"
#include "kv_unicode.h"

#include <limits.h>
#include <time.h>

/* ==================== Caché ==================== */

enum { TOPE_TEXTOS = 16 << 20, TOPE_LETRAS = 8 << 20, CUBOS = 512 };

typedef struct entrada {
    kv_texto *t;                     /* con una referencia de la caché */
    int pagina;
    struct entrada *ant, *sig;       /* por uso: primero, la más reciente */
    struct entrada *otra;            /* mismo cubo */
} entrada;

/* Palabras con guion vistas en lo que se lleva leído del documento: huellas en una tabla de dispersión. */
typedef struct guiones { uint64_t *h; int n, cap; } guiones;
enum { MAX_GUIONES = 4096 };

struct kv_textos {
    entrada *cubo[CUBOS];
    entrada *primera, *ultima;
    size_t bytes;
    kv_extractor *x;                 /* bajo mu_bt */
    guiones guiones;
    uint8_t **letras;                /* por página, el texto compacto de `compactar`; NULL, sin leer */
    size_t bytes_letras;
};

static const kv_texto *tomar_ref(kv_texto *t) {
    atomic_fetch_add_explicit(&t->refs, 1, memory_order_relaxed);
    return t;
}

void kv_texto_soltar(const kv_texto *ct) {
    kv_texto *t = (kv_texto *)(uintptr_t)ct;
    if (!t || atomic_fetch_sub_explicit(&t->refs, 1, memory_order_acq_rel) != 1) return;
    free(t->cars);
    free(t->lineas);
    free(t);
}

static void desenlazar(struct kv_textos *c, entrada *e) {
    if (e->ant) e->ant->sig = e->sig;
    else c->primera = e->sig;
    if (e->sig) e->sig->ant = e->ant;
    else c->ultima = e->ant;
}

static void al_frente(struct kv_textos *c, entrada *e) {
    e->ant = NULL;
    e->sig = c->primera;
    if (c->primera) c->primera->ant = e;
    else c->ultima = e;
    c->primera = e;
}

static void quitar(struct kv_textos *c, entrada *e) {
    entrada **p = &c->cubo[e->pagina % CUBOS];
    while (*p != e) p = &(*p)->otra;
    *p = e->otra;
    desenlazar(c, e);
    c->bytes -= e->t->bytes;
    kv_texto_soltar(e->t);
    free(e);
}

static entrada *buscar_entrada(const struct kv_textos *c, int pagina) {
    entrada *e = c->cubo[pagina % CUBOS];
    while (e && e->pagina != pagina) e = e->otra;
    return e;
}

/* Con mu_textos, las dos. Mirar no cuenta como uso. */
static const kv_texto *mirar_cache(const struct kv_textos *c, int pagina) {
    entrada *e = buscar_entrada(c, pagina);
    return e ? tomar_ref(e->t) : NULL;
}

static const kv_texto *en_cache(struct kv_textos *c, int pagina) {
    entrada *e = c ? buscar_entrada(c, pagina) : NULL;
    if (!e) return NULL;
    desenlazar(c, e);
    al_frente(c, e);
    return tomar_ref(e->t);
}

/* Con mu_textos. Tira lo menos usado para hacerle sitio. */
static void guardar(struct kv_textos *c, int pagina, kv_texto *t) {
    entrada *e = malloc(sizeof(*e));
    if (!e) return;
    *e = (entrada){.t = t, .pagina = pagina, .otra = c->cubo[pagina % CUBOS]};
    (void)tomar_ref(t);
    c->cubo[pagina % CUBOS] = e;
    al_frente(c, e);
    c->bytes += t->bytes;
    while (c->bytes > TOPE_TEXTOS && c->ultima != e) quitar(c, c->ultima);
}

static const kv_texto *vacio(void) { return kv_texto_de_cars(NULL, 0); }

static bool alfabetica(uint32_t u) { return kv_uni_es_letra(u) && !(u >= '0' && u <= '9'); }

/* Huella de lo que hay a los dos lados del guion c[i], sin mayúsculas; 0 si no está entre letras. */
static uint64_t huella(const kv_car *c, int n, int i) {
    int a = i, b = i + 1;
    while (a > 0 && i - a < 64 && alfabetica(c[a - 1].u) && !(c[a - 1].marcas & KV_CAR_FIN_LINEA)) a--;
    while (b < n && b - i < 64 && alfabetica(c[b].u) && (b == i + 1 || !(c[b - 1].marcas & KV_CAR_FIN_LINEA))) b++;
    if (a == i || b == i + 1) return 0;
    uint64_t h = 0xCBF29CE484222325u;
    for (int k = a; k < b; k++) h = (h ^ (k == i ? '-' : kv_uni_minuscula(c[k].u))) * 0x100000001B3u;
    return h ? h : 1;
}

static uint64_t *hueco(const guiones *g, uint64_t h) {
    int i = (int)(h >> 32) & (g->cap - 1);
    while (g->h[i] && g->h[i] != h) i = (i + 1) & (g->cap - 1);
    return &g->h[i];
}

static void apuntar(guiones *g, uint64_t h) {
    if (g->n >= MAX_GUIONES) return;
    if (g->n * 2 >= g->cap) {
        guiones m = {.cap = g->cap ? g->cap * 2 : 64};
        if (!(m.h = calloc((size_t)m.cap, sizeof(*m.h)))) return;
        for (int i = 0; i < g->cap; i++)
            if (g->h[i]) *hueco(&m, g->h[i]) = g->h[i];
        m.n = g->n;
        free(g->h);
        *g = m;
    }
    uint64_t *p = hueco(g, h);
    g->n += *p == 0;
    *p = h;
}

/* «well-» y «known» en dos líneas: si «well-known» sale entero en otro sitio, el guion es suyo. */
static void marcar_guiones(guiones *g, kv_car *c, int n) {
    bool alguno = false;
    for (int i = 1; i + 1 < n; i++) {
        if (!kv_uni_es_guion(c[i].u) || c[i].u == 0xAD) continue;
        if (c[i].marcas & KV_CAR_FIN_LINEA) {
            alguno = true;
        } else {
            uint64_t h = huella(c, n, i);
            if (h) apuntar(g, h);
        }
    }
    for (int i = 1; alguno && g->n > 0 && i + 1 < n; i++)
        if ((c[i].marcas & KV_CAR_FIN_LINEA) && c[i].u != 0xAD && kv_texto_guion_partido(c, n, i) && *hueco(g, huella(c, n, i)))
            c[i].marcas |= KV_CAR_SIGUE;
}

/* Con mu_textos: la caché, que se crea la primera vez. */
static struct kv_textos *textos_de(kv_doc *d) {
    if (!d->textos) d->textos = calloc(1, sizeof(*d->textos));
    return d->textos;
}

/* Antes de dejar la lectura: lo leído a medias no vale, y las fuentes que se guardan pueden estar igual. */
static void descartar(struct kv_textos *c, kv_glifos *g) {
    g->falta = true;
    kv_extractor_liberar(c->x);
    c->x = NULL;
}

static const kv_texto *texto_de(kv_doc *d, int pagina, bool *falta) {
    if (!d || pagina < 0 || pagina >= kv_doc_paginas(d)) return vacio();
    pthread_mutex_lock(&d->mu_textos);
    struct kv_textos *c = textos_de(d);
    const kv_texto *t = en_cache(c, pagina);
    pthread_mutex_unlock(&d->mu_textos);
    *falta = !c;
    if (t || !c) return t;

    kv_glifos g = {0};
    bp_doc *b = kv_lectura_tomar(d);
    *falta = !b;
    if (!b) return vacio();
    unsigned version = d->v_bt;
    pthread_mutex_lock(&d->mu_textos); /* quizá lo ha sacado otro mientras se esperaba */
    t = en_cache(c, pagina);
    pthread_mutex_unlock(&d->mu_textos);
    if (!t) (void)kv_extraer(b, &c->x, pagina, NULL, NULL, &g);
    if (g.falta || kv_lectura_falta(d)) descartar(c, &g);
    kv_lectura_dejar(d);
    if (t) return t;

    kv_car *cars;
    int n = kv_texto_ordenar(&g, &cars);
    free(g.v);
    if (n > 0) {
        pthread_mutex_lock(&d->mu_textos);
        marcar_guiones(&c->guiones, cars, n);
        pthread_mutex_unlock(&d->mu_textos);
    }
    kv_texto *nuevo = n < 0 ? NULL : kv_texto_de_cars(cars, n);
    *falta = !nuevo || g.falta;
    if (!nuevo) return NULL;
    pthread_mutex_lock(&d->mu_textos);
    t = en_cache(c, pagina);
    /* si entretanto han cambiado las capas, vale para quien lo pidió, pero ya no para los demás */
    if (!t && !g.falta && version == kv_doc_version(d)) guardar(c, pagina, nuevo);
    pthread_mutex_unlock(&d->mu_textos);
    if (!t) return nuevo;
    kv_texto_soltar(nuevo);
    return t;
}

/* Quien lo pide se queda con él mientras la página esté a la vista: si ha faltado memoria, merece la pena esperar un poco. Si la
 * falta dura, no se espera otra vez en un rato, que copiar muchas páginas no acabaría nunca. */
const kv_texto *kv_doc_texto(kv_doc *d, int pagina) {
    enum { INTENTOS = 3, RATO = 75 }; /* en esperas: 1,2 s y 30 s */
    bool falta = false;
    const kv_texto *t = texto_de(d, pagina, &falta);
    for (int k = 0; falta && ahora_ms() >= atomic_load(&d->texto_sin_esperar); k++) {
        if (k == INTENTOS) atomic_store(&d->texto_sin_esperar, ahora_ms() + (double)kv_espera_memoria * RATO);
        if (k == INTENTOS || !kv_archivo_entero(d) || !kv_esperar_memoria(d, 1)) break;
        kv_texto_soltar(t);
        t = texto_de(d, pagina, &falta);
    }
    return t;
}

/* ==================== Letras para buscar ==================== */

/* Cuatro bytes con el largo y los caracteres en UTF-8, que en texto corriente es un byte por letra. Los que llevan marcas
 * van tras un byte 0x10..0x1F con ellas; también los menores de 0x20, que si no se confundirían. */
static uint8_t *compactar(const kv_car *c, int n, size_t *bytes) {
    static const uint8_t blanca[4] = {0};
    size_t k = 4;
    for (int i = 0; i < n; i++)
        k += (c[i].marcas != 0 || c[i].u < 0x20 ? 1u : 0u) + (c[i].u < 0x80 ? 1u : c[i].u < 0x800 ? 2u : c[i].u < 0x10000 ? 3u : 4u);
    *bytes = k;
    if (n == 0) return (uint8_t *)(uintptr_t)blanca; /* hay documentos con miles de páginas sin texto */
    uint8_t *s = malloc(k);
    if (!s) return NULL;
    uint32_t largo = (uint32_t)(k - 4);
    memcpy(s, &largo, 4);
    k = 4;
    for (int i = 0; i < n; i++) {
        uint32_t m = c[i].marcas;
        if (m != 0 || c[i].u < 0x20) s[k++] = (uint8_t)(0x10 | (m & 7) | (m & KV_CAR_SIGUE ? 8 : 0));
        if (c[i].u < 0x80) s[k++] = (uint8_t)c[i].u;
        else k += (size_t)kv_uni_a_utf8(c[i].u, (char *)s + k);
    }
    return s;
}

static bool blanca(const uint8_t *s) {
    uint32_t n;
    memcpy(&n, s, 4);
    return n == 0;
}

/* Lo contrario, sobre `s`, sin rellenar las cajas. */
static bool descompactar(const uint8_t *p, size_t bytes, kv_letras *s) {
    s->n = 0;
    if (bytes > (size_t)s->cap) {
        size_t cap = bytes + bytes / 2;
        kv_car *v = cap <= INT_MAX ? realloc(s->v, cap * sizeof(*v)) : NULL;
        if (!v) return false;
        s->v = v;
        s->cap = (int)cap;
    }
    for (size_t i = 0; i < bytes;) {
        kv_car *c = &s->v[s->n++];
        c->marcas = 0;
        if (p[i] >= 0x10 && p[i] < 0x20) {
            c->marcas = (p[i] & 7u) | (p[i] & 8 ? KV_CAR_SIGUE : 0);
            i++;
        }
        if (p[i] < 0x80) c->u = p[i++];
        else i += (size_t)kv_uni_de_utf8((const char *)p + i, bytes - i, &c->u);
    }
    return true;
}

/* Con mu_textos: ¿está la página? Sus bytes, a s->bytes; el cerrojo se suelta antes de descompactarla. */
static bool copiar_letras(const struct kv_textos *c, int pagina, kv_letras *s, size_t *n) {
    const uint8_t *p = c->letras ? c->letras[pagina] : NULL;
    if (!p) return false;
    uint32_t largo;
    memcpy(&largo, p, 4);
    if (largo > s->cap_bytes) {
        uint8_t *b = realloc(s->bytes, (size_t)largo * 2);
        if (!b) return false;
        s->bytes = b;
        s->cap_bytes = (size_t)largo * 2;
    }
    if (largo) memcpy(s->bytes, p + 4, largo);
    *n = largo;
    return true;
}

/* Con mu_textos. Lo que no cabe se vuelve a leer en la búsqueda siguiente. */
static void guardar_letras(struct kv_textos *c, int paginas, int pagina, const kv_car *v, int n) {
    if (!c->letras) {
        if ((size_t)paginas > TOPE_LETRAS / 4 / sizeof(*c->letras)) return;
        c->letras = calloc((size_t)paginas, sizeof(*c->letras));
        if (!c->letras) return;
        c->bytes_letras = (size_t)paginas * sizeof(*c->letras);
    }
    if (c->letras[pagina] || c->bytes_letras >= TOPE_LETRAS) return;
    size_t k;
    uint8_t *p = compactar(v, n, &k);
    if (!p) return;
    if (n > 0 && c->bytes_letras + k > TOPE_LETRAS) {
        free(p);
        return;
    }
    c->letras[pagina] = p;
    if (n > 0) c->bytes_letras += k;
}

/* Con mu_textos. */
static void soltar_letras(struct kv_textos *c, int paginas) {
    for (int i = 0; c->letras && i < paginas; i++)
        if (c->letras[i] && !blanca(c->letras[i])) free(c->letras[i]);
    free(c->letras);
    c->letras = NULL;
    c->bytes_letras = 0;
}

static bool cortado(const atomic_bool *cortar) { return cortar && atomic_load_explicit(cortar, memory_order_relaxed); }

bool kv_doc_letras(kv_doc *d, int pagina, const atomic_bool *cortar, kv_letras *s) {
    enum { INTENTOS = 4 };
    s->n = 0;
    s->falta = false;
    int paginas = d ? kv_doc_paginas(d) : 0;
    if (pagina < 0 || pagina >= paginas) return false;
    size_t bytes = 0;
    pthread_mutex_lock(&d->mu_textos);
    struct kv_textos *c = textos_de(d);
    bool esta = c && copiar_letras(c, pagina, s, &bytes);
    const kv_texto *t = c && !esta ? mirar_cache(c, pagina) : NULL;
    pthread_mutex_unlock(&d->mu_textos);
    if (!c) return false;
    if (esta) return descompactar(s->bytes, bytes, s);

    kv_car *cars = NULL;
    int n = 0;
    unsigned version = 0;
    if (!t) {
        kv_glifos g = {0};
        bool entera = false;
        /* Si mientras tanto alguien quiere leer, se deja la página y se empieza de nuevo cuando acabe (con las fuentes ya
         * cargadas); a la cuarta, hasta el final, o con la interfaz moviéndose no se avanzaría. */
        for (int k = 1; !entera; k++) {
            kv_ceder(d);
            if (cortado(cortar)) break;
            g.n = 0;
            g.falta = false;
            bp_doc *b = kv_lectura_tomar(d);
            if (!b) break;
            version = d->v_bt;
            entera = kv_extraer(b, &c->x, pagina, cortar, k < INTENTOS ? &d->esperan : NULL, &g);
            if (g.falta || kv_lectura_falta(d)) descartar(c, &g);
            kv_lectura_dejar(d);
        }
        if (entera) n = kv_texto_ordenar(&g, &cars);
        free(g.v);
        if (!entera || n < 0) return false;
        s->falta = g.falta;
    }
    pthread_mutex_lock(&d->mu_textos);
    if (n > 0) marcar_guiones(&c->guiones, cars, n);
    /* si entretanto han cambiado las capas, ya no valen para los demás */
    const entrada *e = t ? buscar_entrada(c, pagina) : NULL;
    if (t ? e && e->t == t : !s->falta && version == kv_doc_version(d))
        guardar_letras(c, paginas, pagina, t ? t->cars : cars, t ? t->n : n);
    pthread_mutex_unlock(&d->mu_textos);
    if (t) {
        bool cabe = t->n <= s->cap;
        if (!cabe) {
            kv_car *v = realloc(s->v, (size_t)t->n * sizeof(*v));
            if (v) {
                s->v = v;
                s->cap = t->n;
                cabe = true;
            }
        }
        if (cabe && t->n > 0) memcpy(s->v, t->cars, (size_t)t->n * sizeof(*s->v));
        if (cabe) s->n = t->n;
        kv_texto_soltar(t);
        return cabe;
    }
    free(s->v);
    s->v = cars;
    s->n = s->cap = n;
    return true;
}

void kv_textos_recortar(kv_doc *d) {
    pthread_mutex_lock(&d->mu_textos);
    struct kv_textos *c = d->textos;
    while (c && c->primera) quitar(c, c->primera);
    if (c) soltar_letras(c, kv_doc_paginas(d));
    pthread_mutex_unlock(&d->mu_textos);
    if (c && pthread_mutex_trylock(&d->mu_bt) == 0) {
        kv_extractor_liberar(c->x);
        c->x = NULL;
        pthread_mutex_unlock(&d->mu_bt);
    }
}

void kv_textos_liberar(kv_doc *d) {
    kv_textos_recortar(d);
    if (d->textos) free(d->textos->guiones.h);
    free(d->textos);
    d->textos = NULL;
}

/* ==================== Líneas y bloques ==================== */

static float en_u(const kv_linea *l, float x, float y) { return x * l->dx + y * l->dy; }
static float en_v(const kv_linea *l, float x, float y) { return -x * l->dy + y * l->dx; }

/* Lo que ocupa un carácter en el marco de la línea: [*a, *b] a lo largo y [*c, *d] a lo alto. */
static void extension(const kv_linea *l, const kv_cuad *q, float *a, float *b, float *c, float *d) {
    *a = *c = INFINITY;
    *b = *d = -INFINITY;
    for (int i = 0; i < 4; i++) {
        float u = en_u(l, q->x[i], q->y[i]), v = en_v(l, q->x[i], q->y[i]);
        *a = fminf(*a, u);
        *b = fmaxf(*b, u);
        *c = fminf(*c, v);
        *d = fmaxf(*d, v);
    }
}

static void medir(kv_linea *l, const kv_car *c) {
    float dx = 0, dy = 0;
    for (int i = l->desde; i < l->hasta; i++) {
        dx += c[i].caja.x[2] - c[i].caja.x[3];
        dy += c[i].caja.y[2] - c[i].caja.y[3];
    }
    float n = hypotf(dx, dy);
    l->dx = n > 0 ? dx / n : 1;
    l->dy = n > 0 ? dy / n : 0;
    l->u0 = l->v0 = INFINITY;
    l->u1 = l->v1 = -INFINITY;
    for (int i = l->desde; i < l->hasta; i++) {
        float a, b, v0, v1;
        extension(l, &c[i].caja, &a, &b, &v0, &v1);
        l->u0 = fminf(l->u0, a);
        l->u1 = fmaxf(l->u1, b);
        l->v0 = fminf(l->v0, v0);
        l->v1 = fmaxf(l->v1, v1);
    }
}

/* ¿Sigue `l` al bloque de borde izquierdo b0 y derecho b1 que acaba en la línea `a`? Con letra parecida, justo debajo y
 * sin salirse: o empieza en el mismo margen, o cabe dentro, o es el bloque el que cabe en ella (centrado). */
static bool sigue_bloque(const kv_linea *a, const kv_linea *l, float b0, float b1) {
    float ha = a->v1 - a->v0, hl = l->v1 - l->v0, h = fmaxf(ha, hl), hueco = l->v0 - a->v1;
    if (a->dx * l->dx + a->dy * l->dy < 0.996f || ha > 1.5f * hl || hl > 1.5f * ha) return false;
    if (hueco < -0.5f * h || hueco > 1.6f * h || l->u0 >= b1 || l->u1 <= b0) return false;
    float ancho = b1 - b0;
    if (l->u0 > b0 - 3 * h && l->u1 < b1 + 3 * h) return true;
    return fabsf(l->u0 - b0) < 3 * h && (l->u1 - l->u0) < 3 * ancho;
}

kv_texto *kv_texto_de_cars(kv_car *cars, int n) {
    kv_texto *t = calloc(1, sizeof(*t));
    int nl = 0;
    for (int i = 0; i < n; i++) nl += (cars[i].marcas & KV_CAR_FIN_LINEA) != 0 || i == n - 1;
    kv_linea *l = nl ? malloc((size_t)nl * sizeof(*l)) : NULL;
    if (!t || (nl && !l)) {
        free(t);
        free(l);
        free(cars);
        return NULL;
    }
    for (int i = 0, k = 0, desde = 0; i < n; i++) {
        if (!(cars[i].marcas & KV_CAR_FIN_LINEA) && i != n - 1) continue;
        l[k] = (kv_linea){.desde = desde, .hasta = i + 1};
        medir(&l[k++], cars);
        desde = i + 1;
    }
    for (int i = 0, bloque = 0; i < nl; bloque++) {
        float b0 = l[i].u0, b1 = l[i].u1;
        int j = i + 1;
        for (; j < nl && sigue_bloque(&l[j - 1], &l[j], b0, b1); j++) {
            b0 = fminf(b0, l[j].u0);
            b1 = fmaxf(b1, l[j].u1);
            float sobra = l[j - 1].v1 - l[j].v0; /* si las cajas se pisan, la frontera va a medias */
            if (sobra > 0) {
                l[j - 1].v1 -= sobra * 0.5f;
                l[j].v0 = l[j - 1].v1;
            }
        }
        for (; i < j; i++) {
            l[i].b0 = b0;
            l[i].b1 = b1;
            l[i].bloque = bloque;
        }
    }
    atomic_init(&t->refs, 1);
    t->n = n;
    t->cars = cars;
    t->n_lineas = nl;
    t->lineas = l;
    t->bytes = sizeof(*t) + sizeof(entrada) + (size_t)n * sizeof(*cars) + (size_t)nl * sizeof(*l);
    return t;
}

int kv_texto_n(const kv_texto *t) { return t ? t->n : 0; }
const kv_car *kv_texto_cars(const kv_texto *t) { return t ? t->cars : NULL; }

/* Línea que contiene el carácter i (0 <= i < n). */
const kv_linea *kv_texto_linea_de(const kv_texto *t, int i) {
    int lo = 0, hi = t->n_lineas - 1;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (t->lineas[m].desde <= i) lo = m;
        else hi = m - 1;
    }
    return &t->lineas[lo];
}

/* ==================== Puntos ==================== */

static float fuera(float x, float a, float b) { return x < a ? a - x : x > b ? x - b : 0; }

/* Un punto que está dentro de dos líneas: una nota pequeña junto a un título, o renglones muy juntos. Es de la que tiene ahí
 * una letra y no un espacio; si la tienen las dos, de la que le queda más centrada. */
static float encaje(const kv_texto *t, const kv_linea *l, float u, float v) {
    float centro = fabsf(v - 0.5f * (l->v0 + l->v1)) / fmaxf(l->v1 - l->v0, 1e-3f);
    for (int i = l->desde; i < l->hasta; i++) {
        float a, b, c, e;
        extension(l, &t->cars[i].caja, &a, &b, &c, &e);
        if (u >= a && u <= b && t->cars[i].u > ' ') return centro;
    }
    return 1 + centro;
}

/* Línea que corresponde al punto. Con margen, la más cercana. Sin él (se arrastra una selección), la distancia se cuenta
 * al bloque: a la derecha del final corto de un párrafo se está en esa línea y no en la columna de al lado. */
static const kv_linea *linea_en(const kv_texto *t, float x, float y, float margen) {
    const kv_linea *mejor = NULL;
    float d1 = INFINITY, d2 = INFINITY;
    for (int i = 0; i < t->n_lineas; i++) {
        const kv_linea *l = &t->lineas[i];
        float u = en_u(l, x, y), v = en_v(l, x, y);
        float du = fuera(u, l->u0, l->u1), dv = fuera(v, l->v0, l->v1);
        float a = margen < 0 ? hypotf(fuera(u, l->b0, l->b1), dv) : hypotf(du, dv);
        bool mas = a < d1 || (a == d1 && du < d2);
        if (!mas && a == 0 && du == 0 && d1 == 0 && d2 == 0) mas = encaje(t, l, u, v) < encaje(t, mejor, en_u(mejor, x, y), en_v(mejor, x, y));
        if (mas) {
            mejor = l;
            d1 = a;
            d2 = du;
        }
    }
    return mejor && (margen < 0 || d1 <= margen) ? mejor : NULL;
}

static int car_en_linea(const kv_texto *t, const kv_linea *l, float u, bool *segunda_mitad) {
    int mejor = l->desde;
    float d = INFINITY;
    for (int i = l->desde; i < l->hasta; i++) {
        float a, b, c, e;
        extension(l, &t->cars[i].caja, &a, &b, &c, &e);
        float f = fuera(u, a, b);
        if (f < d || (f == d && f == 0)) { /* si dos se tocan, el que empieza ahí */
            mejor = i;
            d = f;
            *segunda_mitad = u > (a + b) * 0.5f;
        }
    }
    return mejor;
}

int kv_texto_en_punto(const kv_texto *t, float x, float y, float margen) {
    if (!t || t->n == 0) return -1;
    const kv_linea *l = linea_en(t, x, y, margen);
    if (!l) return -1;
    bool segunda = false;
    int i = car_en_linea(t, l, en_u(l, x, y), &segunda);
    if (kv_uni_es_rtl(t->cars[i].u)) segunda = !segunda;
    return segunda ? i + 1 : i;
}

int kv_texto_car_en_punto(const kv_texto *t, float x, float y, float margen) {
    if (!t || t->n == 0) return -1;
    const kv_linea *l = linea_en(t, x, y, fmaxf(margen, 0));
    bool segunda;
    return l ? car_en_linea(t, l, en_u(l, x, y), &segunda) : -1;
}

bool kv_texto_bloque(const kv_texto *t, float x, float y, kv_rect *caja) {
    if (!t || t->n == 0) return false;
    const kv_linea *dentro = NULL;
    float menor = INFINITY;
    for (int i = 0; i < t->n_lineas;) {
        /* caja de cada bloque; si varios contienen el punto, el más pequeño */
        const kv_linea *l = &t->lineas[i];
        float v0 = INFINITY, v1 = -INFINITY;
        for (; i < t->n_lineas && t->lineas[i].bloque == l->bloque; i++) {
            v0 = fminf(v0, t->lineas[i].v0);
            v1 = fmaxf(v1, t->lineas[i].v1);
        }
        float h = 0.5f * (l->v1 - l->v0), u = en_u(l, x, y), v = en_v(l, x, y), area = (l->b1 - l->b0) * (v1 - v0);
        if (fuera(u, l->b0, l->b1) > h || fuera(v, v0, v1) > h || area >= menor) continue;
        menor = area;
        dentro = l;
    }
    if (!dentro) return false;
    kv_rect r = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (const kv_linea *l = dentro; l < t->lineas + t->n_lineas && l->bloque == dentro->bloque; l++) {
        for (int k = 0; k < 4; k++) {
            float u = k & 1 ? l->u1 : l->u0, v = k & 2 ? l->v1 : l->v0;
            float px = u * l->dx - v * l->dy, py = u * l->dy + v * l->dx;
            r.x0 = fminf(r.x0, px);
            r.y0 = fminf(r.y0, py);
            r.x1 = fmaxf(r.x1, px);
            r.y1 = fmaxf(r.y1, py);
        }
    }
    if (caja) *caja = r;
    return true;
}

/* ==================== Palabras y líneas ==================== */

/* Comillas, rayas y puntos suspensivos: en chino y japonés van a cuerpo entero y sin espacios. */
static bool puntuacion_ancha(uint32_t u) { return u == 0x2014 || u == 0x2015 || (u >= 0x2018 && u <= 0x201D) || u == 0x2025 || u == 0x2026; }

bool kv_texto_pegadas(const kv_car *c, int n, int i) {
    if (i + 1 >= n || (c[i].marcas & KV_CAR_SIGUE)) return true;
    bool a = kv_uni_es_cjk(c[i].u), b = kv_uni_es_cjk(c[i + 1].u);
    return (a && b) || (a && puntuacion_ancha(c[i + 1].u)) || (b && puntuacion_ancha(c[i].u));
}

bool kv_texto_guion_partido(const kv_car *c, int n, int i) {
    if (!(c[i].marcas & KV_CAR_FIN_LINEA) || (c[i].marcas & (KV_CAR_FIN_PARRAFO | KV_CAR_SIGUE)) || !kv_uni_es_guion(c[i].u)) return false;
    if (i == 0 || i + 1 >= n || !alfabetica(c[i - 1].u) || !alfabetica(c[i + 1].u)) return false;
    if (kv_uni_minuscula(c[i + 1].u) != c[i + 1].u) return false;
    if (c[i].u == 0xAD) return true;
    /* «pre- y posventa», «one- and two-sided»: ese guion no parte nada */
    static const char *const nexos[] = {"y", "e", "o", "u", "and", "or", "to", "et", "ou", "und", "oder", "bis", "i"};
    for (size_t k = 0; k < sizeof(nexos) / sizeof(nexos[0]); k++) {
        int j = 0;
        while (nexos[k][j] && i + 1 + j < n && c[i + 1 + j].u == (uint32_t)nexos[k][j]) j++;
        if (!nexos[k][j] && (i + 1 + j >= n || !kv_uni_es_letra(c[i + 1 + j].u))) return false;
    }
    return true;
}

/* 0: ninguna; si no, los caracteres de la misma clase forman palabra. */
static int clase_palabra(uint32_t u) {
    if (kv_uni_es_cjk(u)) return u >= 0x3040 && u < 0x30A0 ? 2 : (u >= 0x30A0 && u < 0x3100) || u >= 0xFF66 ? 3 : u >= 0x3400 ? 4 : 0;
    return kv_uni_es_letra(u) || kv_uni_es_marca(u) || u == '_' || u == 0xAD ? 1 : 0;
}

/* ¿Van en la misma palabra los caracteres i e i + 1? */
static bool unidos(const kv_texto *t, int i) {
    const kv_car *c = t->cars;
    if (i < 0 || i + 1 >= t->n) return false;
    if (kv_texto_guion_partido(c, t->n, i)) return true;
    if ((c[i].marcas & KV_CAR_FIN_LINEA) && !((c[i].marcas & KV_CAR_SIGUE) && kv_uni_es_hangul(c[i].u))) return false;
    if (kv_texto_guion_partido(c, t->n, i + 1)) return true;
    int a = clase_palabra(c[i].u), b = clase_palabra(c[i + 1].u);
    if (a && b) return a == b || kv_uni_es_marca(c[i + 1].u);
    if (kv_uni_es_espacio(c[i].u) && kv_uni_es_espacio(c[i + 1].u)) return true;
    /* apóstrofo entre letras, coma o punto entre cifras */
    int s = !a ? i : i + 1;
    if (s == 0 || s + 1 >= t->n || (c[s].marcas & KV_CAR_FIN_LINEA)) return false;
    uint32_t p = c[s - 1].u, q = c[s + 1].u, u = c[s].u;
    if (u == '\'' || u == 0x2019 || u == 0xB7) return alfabetica(p) && alfabetica(q) && !(c[s - 1].marcas & KV_CAR_FIN_LINEA);
    return (u == '.' || u == ',') && p - '0' < 10u && q - '0' < 10u && !(c[s - 1].marcas & KV_CAR_FIN_LINEA);
}

void kv_texto_palabra(const kv_texto *t, int i, int *desde, int *hasta) {
    *desde = *hasta = 0;
    if (!t || t->n == 0) return;
    if (i >= t->n) i = t->n - 1;
    if (i < 0) i = 0;
    /* `i` es una posición de cursor: al final de una palabra también cuenta esa palabra */
    if (i > 0 && !clase_palabra(t->cars[i].u) && clase_palabra(t->cars[i - 1].u) && !(t->cars[i - 1].marcas & KV_CAR_FIN_LINEA) &&
        !unidos(t, i - 1))
        i--;
    int a = i, b = i;
    while (unidos(t, a - 1)) a--;
    while (unidos(t, b)) b++;
    *desde = a;
    *hasta = b + 1;
}

void kv_texto_linea(const kv_texto *t, int i, int *desde, int *hasta) {
    *desde = *hasta = 0;
    if (!t || t->n == 0) return;
    const kv_linea *l = kv_texto_linea_de(t, i < 0 ? 0 : i >= t->n ? t->n - 1 : i);
    *desde = l->desde;
    *hasta = l->hasta;
}

/* ==================== Cajas y copia ==================== */

static bool recortar(const kv_texto *t, int *desde, int *hasta) {
    if (!t) return false;
    if (*desde > *hasta) {
        int s = *desde;
        *desde = *hasta;
        *hasta = s;
    }
    if (*desde < 0) *desde = 0;
    if (*hasta > t->n) *hasta = t->n;
    return *desde < *hasta;
}

int kv_texto_cajas(const kv_texto *t, int desde, int hasta, kv_cuad *cajas, int tope) {
    if (!recortar(t, &desde, &hasta)) return 0;
    int n = 0;
    for (const kv_linea *l = kv_texto_linea_de(t, desde); l < t->lineas + t->n_lineas && l->desde < hasta; l++, n++) {
        if (n >= tope || !cajas) continue;
        float u0 = INFINITY, u1 = -INFINITY, v0 = INFINITY, v1 = -INFINITY;
        for (int i = l->desde > desde ? l->desde : desde; i < l->hasta && i < hasta; i++) {
            float a, b, c, d;
            extension(l, &t->cars[i].caja, &a, &b, &c, &d);
            u0 = fminf(u0, a);
            u1 = fmaxf(u1, b);
            v0 = fminf(v0, c);
            v1 = fmaxf(v1, d);
        }
        v0 = fmaxf(v0, l->v0);
        v1 = fminf(v1, l->v1);
        for (int k = 0; k < 4; k++) {
            float u = k == 1 || k == 2 ? u1 : u0, v = k >= 2 ? v1 : v0;
            cajas[n].x[k] = u * l->dx - v * l->dy;
            cajas[n].y[k] = u * l->dy + v * l->dx;
        }
    }
    return n;
}

/* Las líneas de un párrafo se copian seguidas, con la palabra partida ya unida, y cada párrafo acaba en salto.
 * El mapa sigue las mismas decisiones que la copia. Solo lo necesita quien muestra el texto con otro cursor. */
char *kv_texto_utf8_mapa(const kv_texto *t, int desde, int hasta, int **posiciones) {
    if (posiciones) *posiciones = NULL;
    if (!recortar(t, &desde, &hasta)) {
        int n = kv_texto_n(t);
        desde = hasta = hasta < 0 ? 0 : hasta > n ? n : hasta;
    }
    size_t n = (size_t)(hasta - desde);
    if (n > (SIZE_MAX - 1) / 5) return NULL;
    char *s = malloc(n * 5 + 1);
    if (!s) return NULL;
    int *mapa = NULL;
    if (posiciones) {
        /* Cada línea puede añadir a lo sumo un separador. */
        size_t lineas = t && (size_t)t->n_lineas < n ? (size_t)t->n_lineas : n;
        size_t cap = n + lineas + 1;
        if (cap <= SIZE_MAX / sizeof(int)) mapa = malloc(cap * sizeof(int));
        if (!mapa) { free(s); return NULL; }
    }
    size_t k = 0, m = 0;
    const kv_car *c = kv_texto_cars(t);
    for (int i = desde; i < hasta; i++) {
        bool ultimo = i + 1 == hasta;
        if (!ultimo && kv_texto_guion_partido(c, t->n, i)) continue;
        if (c[i].u != 0xAD) {
            k += (size_t)kv_uni_a_utf8(c[i].u, s + k);
            if (mapa) mapa[m++] = i + ((c[i].marcas & KV_CAR_INVENTADO) != 0);
        }
        if (ultimo || !(c[i].marcas & KV_CAR_FIN_LINEA)) continue;
        if (c[i].marcas & KV_CAR_FIN_PARRAFO) s[k++] = '\n';
        else if (!kv_texto_pegadas(c, t->n, i)) s[k++] = ' ';
        else continue;
        if (mapa) mapa[m++] = i + 1;
    }
    if (mapa) {
        mapa[m] = hasta;
        *posiciones = mapa;
    }
    s[k] = 0;
    char *g = realloc(s, k + 1);
    return g ? g : s;
}

char *kv_texto_utf8(const kv_texto *t, int desde, int hasta) {
    return kv_texto_utf8_mapa(t, desde, hasta, NULL);
}
