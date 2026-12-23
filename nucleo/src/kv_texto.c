/* SPDX-License-Identifier: AGPL-3.0-only */
/* Texto de una página: caché, selección y copia. Todo menos `obtener` trabaja solo con kv_car. */
#include "kv_interno.h"
#include "kv_texto.h"
#include "kv_unicode.h"

#include <time.h>

/* ==================== Caché ==================== */

enum { TOPE_TEXTOS = 16 << 20, CUBOS = 512 };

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
    atomic_int esperan;              /* hilos que quieren un texto ya: la búsqueda les cede el paso */
    kv_extractor *x;                 /* bajo mu_bt */
    guiones guiones;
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

/* Con mu_textos. */
static const kv_texto *en_cache(struct kv_textos *c, int pagina) {
    if (!c) return NULL;
    for (entrada *e = c->cubo[pagina % CUBOS]; e; e = e->otra) {
        if (e->pagina != pagina) continue;
        desenlazar(c, e);
        al_frente(c, e);
        return tomar_ref(e->t);
    }
    return NULL;
}

/* Con mu_textos. Con `desalojar`, tira lo menos usado para hacerle sitio; sin él, solo entra si cabe. */
static void guardar(struct kv_textos *c, int pagina, kv_texto *t, bool desalojar) {
    if (!desalojar && c->bytes + t->bytes > TOPE_TEXTOS) return;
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

/* cortar no es NULL: trabajo de fondo. */
static const kv_texto *obtener(kv_doc *d, int pagina, const atomic_bool *cortar) {
    if (!d || pagina < 0 || pagina >= kv_doc_paginas(d)) return vacio();
    pthread_mutex_lock(&d->mu_textos);
    if (!d->textos) d->textos = calloc(1, sizeof(*d->textos));
    struct kv_textos *c = d->textos;
    const kv_texto *t = en_cache(c, pagina);
    pthread_mutex_unlock(&d->mu_textos);
    if (t || !c) return t;

    if (cortar) {
        while (atomic_load(&c->esperan) > 0 && !atomic_load(cortar)) {
            struct timespec p = {0, 300000};
            nanosleep(&p, NULL);
        }
    } else {
        atomic_fetch_add(&c->esperan, 1);
    }
    kv_glifos g = {0};
    bp_doc *b = kv_lectura_tomar(d);
    if (!cortar) atomic_fetch_sub(&c->esperan, 1);
    if (!b) return vacio();
    unsigned version = d->v_bt;
    pthread_mutex_lock(&d->mu_textos); /* quizá lo ha sacado otro mientras se esperaba */
    t = en_cache(c, pagina);
    pthread_mutex_unlock(&d->mu_textos);
    if (!t) kv_extraer(b, &c->x, pagina, cortar, &g);
    kv_lectura_dejar(d);
    if (t) return t;
    if (cortar && atomic_load(cortar)) {
        free(g.v);
        return NULL;
    }

    kv_car *cars;
    int n = kv_texto_ordenar(&g, &cars);
    free(g.v);
    if (n > 0) {
        pthread_mutex_lock(&d->mu_textos);
        marcar_guiones(&c->guiones, cars, n);
        pthread_mutex_unlock(&d->mu_textos);
    }
    kv_texto *nuevo = n < 0 ? NULL : kv_texto_de_cars(cars, n);
    if (!nuevo) return NULL;
    pthread_mutex_lock(&d->mu_textos);
    t = en_cache(c, pagina);
    /* si entretanto han cambiado las capas, vale para quien lo pidió, pero ya no para los demás */
    if (!t && version == kv_doc_version(d)) guardar(c, pagina, nuevo, cortar == NULL);
    pthread_mutex_unlock(&d->mu_textos);
    if (!t) return nuevo;
    kv_texto_soltar(nuevo);
    return t;
}

const kv_texto *kv_doc_texto(kv_doc *d, int pagina) { return obtener(d, pagina, NULL); }
const kv_texto *kv_doc_texto_fondo(kv_doc *d, int pagina, const atomic_bool *cortar) { return obtener(d, pagina, cortar); }

const kv_texto *kv_doc_texto_si_esta(kv_doc *d, int pagina) {
    if (!d || pagina < 0 || pagina >= kv_doc_paginas(d)) return NULL;
    pthread_mutex_lock(&d->mu_textos);
    const kv_texto *t = en_cache(d->textos, pagina);
    pthread_mutex_unlock(&d->mu_textos);
    return t;
}

void kv_textos_recortar(kv_doc *d) {
    pthread_mutex_lock(&d->mu_textos);
    struct kv_textos *c = d->textos;
    while (c && c->primera) quitar(c, c->primera);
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
static const kv_linea *linea_de(const kv_texto *t, int i) {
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
        if (a < d1 || (a == d1 && du < d2)) {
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
    const kv_linea *l = linea_de(t, i < 0 ? 0 : i >= t->n ? t->n - 1 : i);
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
    for (const kv_linea *l = linea_de(t, desde); l < t->lineas + t->n_lineas && l->desde < hasta; l++, n++) {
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

/* Las líneas de un párrafo se copian seguidas, con la palabra partida ya unida, y cada párrafo acaba en salto. */
char *kv_texto_utf8(const kv_texto *t, int desde, int hasta) {
    if (!recortar(t, &desde, &hasta)) return calloc(1, 1);
    char *s = malloc((size_t)(hasta - desde) * 5 + 1);
    if (!s) return NULL;
    size_t k = 0;
    const kv_car *c = t->cars;
    for (int i = desde; i < hasta; i++) {
        bool ultimo = i + 1 == hasta;
        if (!ultimo && kv_texto_guion_partido(c, t->n, i)) continue;
        if (c[i].u != 0xAD) k += (size_t)kv_uni_a_utf8(c[i].u, s + k);
        if (ultimo || !(c[i].marcas & KV_CAR_FIN_LINEA)) continue;
        if (c[i].marcas & KV_CAR_FIN_PARRAFO) s[k++] = '\n';
        else if (!kv_texto_pegadas(c, t->n, i)) s[k++] = ' ';
    }
    s[k] = 0;
    char *g = realloc(s, k + 1);
    return g ? g : s;
}
