/* SPDX-License-Identifier: AGPL-3.0-only */
/* Búsqueda en una página y en todo el documento.
 *
 * El texto y la consulta se pliegan igual (minúsculas, sin acentos, ligaduras deshechas, cualquier blanco o salto de
 * línea en un espacio) y se comparan carácter a carácter. */
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "kv_texto.h"
#include "kv_unicode.h"

/* ==================== Plegado ==================== */

#define GUION_PARTIDO 0xFFFFFFFEu /* guion de fin de línea: casa con «-» o con nada */
#define SALTO_OPCIONAL 0xFFFFFFFDu /* casa con un espacio o con nada */

typedef struct plegado { uint32_t *u; int *i; int n, cap; bool mal; } plegado; /* u[k] sale del carácter i[k] */

static void mas(plegado *p, uint32_t u, int i) {
    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 256;
        uint32_t *a = realloc(p->u, (size_t)cap * sizeof(*a));
        if (a) p->u = a;
        int *b = realloc(p->i, (size_t)cap * sizeof(*b));
        if (b) p->i = b;
        if (!a || !b) {
            p->mal = true;
            return;
        }
        p->cap = cap;
    }
    p->u[p->n] = u;
    p->i[p->n++] = i;
}

static void espacio(plegado *p, int i) {
    if (p->n > 0 && p->u[p->n - 1] != ' ') mas(p, ' ', i);
}

static void plegar(plegado *p, uint32_t u, int i, unsigned op) {
    if (u < 0x80) {
        if (u <= 0x20) espacio(p, i);
        else mas(p, op & KV_BUSCAR_MAYUSCULAS ? u : kv_uni_minuscula(u), i);
        return;
    }
    if (kv_uni_es_espacio(u)) {
        espacio(p, i);
        return;
    }
    if (u == 0xAD || u == 0x200C || u == 0x200D) return;
    uint32_t c[4], t[4];
    int nc = kv_uni_compat(u, c);
    for (int a = 0; a < nc; a++) {
        int nt = kv_uni_descomponer(c[a], t);
        for (int b = 0; b < nt; b++) {
            uint32_t v = t[b];
            if (!(op & KV_BUSCAR_ACENTOS)) {
                if (kv_uni_es_marca(v)) continue;
                /* letras con trazo y dobles, que Unicode no descompone */
                static const struct { uint16_t u; char t[3]; } sueltas[] = {
                    {0xC6, "AE"}, {0xD0, "D"}, {0xD8, "O"}, {0xDF, "ss"}, {0xE6, "ae"}, {0xF0, "d"}, {0xF8, "o"}, {0x110, "D"},
                    {0x111, "d"}, {0x131, "i"}, {0x141, "L"}, {0x142, "l"}, {0x152, "OE"}, {0x153, "oe"}, {0x1E9E, "SS"}};
                const char *s = NULL;
                for (size_t k = 0; v < 0x1E9F && k < sizeof(sueltas) / sizeof(sueltas[0]); k++)
                    if (sueltas[k].u == v) s = sueltas[k].t;
                if (s) {
                    for (; *s; s++) mas(p, op & KV_BUSCAR_MAYUSCULAS ? (uint32_t)*s : kv_uni_minuscula((uint32_t)*s), i);
                    continue;
                }
            }
            if (!(op & KV_BUSCAR_MAYUSCULAS)) v = v == 0x3C2 ? 0x3C3 : kv_uni_minuscula(v);
            if (v == 0x2018 || v == 0x2019 || v == 0x2032) v = '\'';
            else if (v == 0x201C || v == 0x201D || v == 0x201E || v == 0x2033) v = '"';
            else if ((v >= 0x2010 && v <= 0x2015) || v == 0x2212) v = '-';
            mas(p, v, i);
        }
    }
}

static void plegar_texto(plegado *p, const kv_texto *t, unsigned op) {
    const kv_car *c = t->cars;
    p->n = 0;
    for (int i = 0; i < t->n; i++) {
        if ((c[i].marcas & KV_CAR_FIN_LINEA) == 0) {
            plegar(p, c[i].u, i, op);
        } else if (kv_texto_guion_partido(c, t->n, i) || (kv_uni_es_guion(c[i].u) && (c[i].marcas & KV_CAR_SIGUE))) {
            mas(p, GUION_PARTIDO, i);
        } else {
            plegar(p, c[i].u, i, op);
            if (i + 1 == t->n) continue;
            /* en coreano las líneas se cortan entre palabras o por cualquier sílaba, y no siempre se sabe */
            if (kv_uni_es_guion(c[i].u) || (kv_uni_es_hangul(c[i].u) && kv_uni_es_hangul(c[i + 1].u))) mas(p, SALTO_OPCIONAL, i);
            else if (!kv_texto_pegadas(c, t->n, i)) espacio(p, i);
        }
    }
}

static void plegar_consulta(plegado *q, const char *s, unsigned op) {
    size_t n = s ? strlen(s) : 0;
    if (n > 4096) n = 4096;
    for (size_t i = 0; i < n;) {
        uint32_t u;
        i += (size_t)kv_uni_de_utf8(s + i, n - i, &u);
        plegar(q, u, 0, op);
    }
    if (q->n > 0 && q->u[q->n - 1] == ' ') q->n--;
}

/* ==================== Una página ==================== */

typedef struct lista { kv_hallazgo *v; int n, cap, tope; } lista;

static bool hallar(lista *l, kv_hallazgo h) {
    if (l->n >= l->tope) return false;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        kv_hallazgo *v = realloc(l->v, (size_t)cap * sizeof(*v));
        if (!v) return false;
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n++] = h;
    return true;
}

/* Dónde acaba en `t` la consulta que empieza en p, o -1. */
static int casa(const plegado *t, int p, const plegado *q) {
    int j = p;
    for (int k = 0; k < q->n;) {
        if (j >= t->n) return -1;
        if (t->u[j] == GUION_PARTIDO) {
            j++;
            if (q->u[k] == '-') {
                k++;
                if (k < q->n && q->u[k] == ' ') k++;
            }
        } else if (t->u[j] == SALTO_OPCIONAL) {
            j++;
            if (q->u[k] == ' ') k++;
        } else if (t->u[j++] != q->u[k++]) {
            return -1;
        }
    }
    return j;
}

static bool de_palabra(uint32_t u) { return (kv_uni_es_letra(u) || u == '_' || kv_uni_es_marca(u)) && !kv_uni_es_cjk(u); }

/* ¿Hay frontera de palabra entre los caracteres i - 1 e i? */
static bool frontera(const kv_texto *t, int i) {
    if (i <= 0 || i >= t->n) return true;
    const kv_car *c = t->cars;
    if (kv_texto_guion_partido(c, t->n, i - 1) || kv_texto_guion_partido(c, t->n, i)) return false;
    if ((c[i - 1].marcas & KV_CAR_SIGUE) && kv_uni_es_hangul(c[i - 1].u)) return !de_palabra(c[i].u);
    return (c[i - 1].marcas & KV_CAR_FIN_LINEA) || !de_palabra(c[i - 1].u) || !de_palabra(c[i].u);
}

static bool buscar(const kv_texto *t, int pagina, const plegado *q, unsigned op, plegado *aux, lista *l) {
    if (q->n == 0 || t->n == 0) return true;
    plegar_texto(aux, t, op);
    if (aux->mal) return true;
    uint32_t primero = q->u[0];
    for (int p = 0; p < aux->n;) {
        if (aux->u[p] != primero && !(primero == '-' && aux->u[p] == GUION_PARTIDO)) {
            p++;
            continue;
        }
        int j = casa(aux, p, q);
        if (j < 0 || (j < aux->n && kv_uni_es_marca(aux->u[j]))) { /* «e» no es «é» cuando cuentan los acentos */
            p++;
            continue;
        }
        kv_hallazgo h = {pagina, aux->i[p], aux->i[j - 1] + 1};
        while (h.hasta < t->n && kv_uni_es_marca(t->cars[h.hasta].u)) h.hasta++;
        if ((op & KV_BUSCAR_PALABRA) && !(frontera(t, h.desde) && frontera(t, h.hasta))) {
            p++;
            continue;
        }
        if (!hallar(l, h)) return false;
        p = j;
    }
    return true;
}

int kv_texto_buscar(const kv_texto *t, int pagina, const char *consulta, unsigned opciones, kv_hallazgo *v, int tope) {
    if (!t || !v || tope <= 0) return 0;
    plegado q = {0}, aux = {0};
    plegar_consulta(&q, consulta, opciones);
    lista l = {.tope = tope};
    if (!q.mal) (void)buscar(t, pagina, &q, opciones, &aux, &l);
    if (l.n) memcpy(v, l.v, (size_t)l.n * sizeof(*v));
    free(l.v);
    free(q.u);
    free(q.i);
    free(aux.u);
    free(aux.i);
    return l.n;
}

/* ==================== Todo el documento ==================== */

enum { MAX_HALLAZGOS = 1 << 20, AVISO_MS = 60 };

struct kv_busqueda {
    kv_doc *d;
    unsigned opciones;
    int primera;
    kv_busqueda_aviso aviso;
    void *ctx;
    plegado q;
    pthread_t hilo;
    bool hay_hilo;
    atomic_bool cortar;

    pthread_mutex_t mu;        /* lo de abajo */
    lista detras, delante;     /* de `primera` al final, y las del principio, que van antes al leer */
    int vistas;
    bool terminada;
};

static double ahora_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

static void *hilo_busqueda(void *arg) {
    kv_busqueda *b = arg;
    int n = kv_doc_paginas(b->d), total = 0, avisados = 0;
    double ultimo = -1e9;
    plegado aux = {0};
    lista l = {0};
    for (int k = 0; k < n && b->q.n > 0 && total < MAX_HALLAZGOS && !atomic_load(&b->cortar); k++) {
        int pagina = (int)(((int64_t)b->primera + k) % n);
        const kv_texto *t = kv_doc_texto_fondo(b->d, pagina, &b->cortar);
        l.n = 0;
        l.tope = MAX_HALLAZGOS - total;
        if (t) (void)buscar(t, pagina, &b->q, b->opciones, &aux, &l);
        kv_texto_soltar(t);
        pthread_mutex_lock(&b->mu);
        lista *a = pagina >= b->primera ? &b->detras : &b->delante;
        for (int i = 0; i < l.n && hallar(a, l.v[i]); i++) total++;
        b->vistas = k + 1;
        pthread_mutex_unlock(&b->mu);
        if (total > avisados && b->aviso && !atomic_load(&b->cortar) && ahora_ms() - ultimo >= AVISO_MS) {
            b->aviso(b->ctx);
            ultimo = ahora_ms();
            avisados = total;
        }
    }
    free(l.v);
    free(aux.u);
    free(aux.i);
    if (atomic_load(&b->cortar)) return NULL;
    pthread_mutex_lock(&b->mu);
    b->terminada = true;
    pthread_mutex_unlock(&b->mu);
    if (b->aviso) b->aviso(b->ctx);
    return NULL;
}

kv_busqueda *kv_busqueda_nueva(kv_doc *d, const char *consulta, unsigned opciones, int pagina, kv_busqueda_aviso aviso, void *ctx) {
    if (!d) return NULL;
    kv_busqueda *b = calloc(1, sizeof(*b));
    if (!b) return NULL;
    int n = kv_doc_paginas(d);
    b->d = d;
    b->opciones = opciones;
    b->primera = pagina < 0 ? 0 : pagina >= n ? n - 1 : pagina;
    b->aviso = aviso;
    b->ctx = ctx;
    b->detras.tope = b->delante.tope = MAX_HALLAZGOS;
    plegar_consulta(&b->q, consulta, opciones);
    pthread_mutex_init(&b->mu, NULL);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 2u << 20);
    b->hay_hilo = !b->q.mal && pthread_create(&b->hilo, &at, hilo_busqueda, b) == 0;
    pthread_attr_destroy(&at);
    if (!b->hay_hilo) b->terminada = true;
    return b;
}

void kv_busqueda_cerrar(kv_busqueda *b) {
    if (!b) return;
    atomic_store(&b->cortar, true);
    if (b->hay_hilo) pthread_join(b->hilo, NULL);
    pthread_mutex_destroy(&b->mu);
    free(b->detras.v);
    free(b->delante.v);
    free(b->q.u);
    free(b->q.i);
    free(b);
}

int kv_busqueda_leer(kv_busqueda *b, int desde, kv_hallazgo *v, int tope) {
    if (!b || !v || desde < 0) return 0;
    int k = 0;
    pthread_mutex_lock(&b->mu);
    for (int i = desde; k < tope && i < b->delante.n; i++) v[k++] = b->delante.v[i];
    int j = desde > b->delante.n ? desde - b->delante.n : 0;
    for (; k < tope && j < b->detras.n; j++) v[k++] = b->detras.v[j];
    pthread_mutex_unlock(&b->mu);
    return k;
}

void kv_busqueda_estado(kv_busqueda *b, int *hallazgos, int *paginas_vistas, bool *terminada) {
    if (!b) {
        if (hallazgos) *hallazgos = 0;
        if (paginas_vistas) *paginas_vistas = 0;
        if (terminada) *terminada = true;
        return;
    }
    pthread_mutex_lock(&b->mu);
    if (hallazgos) *hallazgos = b->detras.n + b->delante.n;
    if (paginas_vistas) *paginas_vistas = b->vistas;
    if (terminada) *terminada = b->terminada;
    pthread_mutex_unlock(&b->mu);
}
