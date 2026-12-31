/* SPDX-License-Identifier: AGPL-3.0-only */
/* De glifos sueltos a texto que se lee: quita los repetidos, pone los espacios que el PDF deja en huecos, junta líneas
 * y párrafos y, solo si el contenido viene desordenado, lo ordena por su sitio en la página.
 *
 * Marco de una línea: u se mide en su dirección de avance y v, hacia abajo, en perpendicular. Las medidas van en em
 * (el cuerpo de la letra) salvo que se diga otra cosa. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "kv_texto.h"
#include "kv_unicode.h"

#define ESPACIO 0.15f        /* hueco a partir del cual hay un espacio */
#define HUECO_ANCHO 1.2f     /* hueco que separa columnas o celdas */
#define MISMA_DIR 0.996f     /* coseno: 5 grados */

/* Trozo de línea: glifos seguidos en el contenido y en la página. */
typedef struct tramo {
    int a, b;
    float dx, dy, tam;
    float u0, u1, v, asc, desc;  /* en el marco propio; en el de la página si se reordena (alinear) */
    bool rtl;                    /* avanza hacia la izquierda: escritura de derecha a izquierda en orden lógico */
    bool corte;                  /* empieza línea aunque quepa en la anterior */
} tramo;

typedef struct linea { int a, b; float tam; } linea; /* tramos orden[a..b) */

typedef struct trabajo {
    kv_glifo *g;
    int n;
    tramo *t;
    int nt, ct;
    int *orden;
    linea *l;
    int nl;
    kv_car *c;
    int nc, cc;
} trabajo;

/* ==================== Glifos ==================== */

static bool cabe(kv_glifos *g, int n) {
    if (g->n + n <= g->cap) return true;
    if (g->n + n > KV_GLIFOS_MAX) return false;
    int cap = g->cap ? g->cap * 2 : 1024;
    while (cap < g->n + n) cap *= 2;
    kv_glifo *v = realloc(g->v, (size_t)cap * sizeof(*v));
    if (!v) {
        g->falta = true;
        return false;
    }
    g->v = v;
    g->cap = cap;
    return true;
}

bool kv_glifos_poner(kv_glifos *g, const kv_glifo *m, const uint32_t *u, int n) {
    if (n == 1 && u[0] < 0xFB00) {
        if (!cabe(g, 1)) return false;
        g->v[g->n] = *m;
        g->v[g->n++].u = u[0];
        return true;
    }
    uint32_t t[132];
    int k = 0;
    for (int i = 0; i < n && k < 128; i++) {
        if ((u[i] >= 0xFB00 && u[i] < 0xFE00) || (u[i] >= 0xFE70 && u[i] < 0xFF00)) k += kv_uni_compat(u[i], t + k);
        else t[k++] = u[i];
    }
    if (k == 0) return true;
    if (!cabe(g, k)) return false;
    float w = m->ancho / (float)k;
    for (int i = 0; i < k; i++) {
        kv_glifo *q = &g->v[g->n++];
        *q = *m;
        q->u = t[i];
        q->x += m->dx * w * (float)i;
        q->y += m->dy * w * (float)i;
        q->ancho = w;
        if (i < k - 1) q->hueco = 0;
    }
    return true;
}

/* Texto en negrita falsa o con sombra: el mismo carácter pintado dos veces casi en el mismo sitio. Solo puede empezar
 * en un glifo que no sigue al anterior, así que solo esos se buscan. */
/* false: sin memoria, y siguen ahí. */
static bool quitar_repetidos(kv_glifo *g, int n) {
    size_t cap = 256;
    while (cap < (size_t)n * 2) cap *= 2;
    int *tabla = calloc(cap, sizeof(*tabla)); /* índice + 1 */
    if (!tabla) return false;
    bool antes = false;
    int ex = 0;
    float tam = 0, celda = 1;
    for (int i = 0; i < n; i++) {
        kv_glifo *q = &g[i];
        if (q->u == ' ' || !(q->tam > 0)) continue;
        if (q->tam != tam) {
            tam = q->tam;
            (void)frexpf(tam * 0.25f, &ex);
            celda = ldexpf(1.0f, ex);
        }
        float tol = 0.12f * tam; /* tol < celda / 2 */
        bool sigue = false;
        if (i > 0) {
            const kv_glifo *p = q - 1;
            float d = (q->x - p->x) * p->dx + (q->y - p->y) * p->dy;
            sigue = d > 0.12f * q->tam && fabsf(-(q->x - p->x) * p->dy + (q->y - p->y) * p->dx) < 0.1f * q->tam;
        }
        bool repetido = false;
        for (int e = sigue && !antes ? 4 : 0; e < 5 && !repetido; e++) { /* las cuatro celdas que toca, y la suya */
            float sx = e == 4 ? 0 : e & 1 ? tol : -tol, sy = e == 4 ? 0 : e & 2 ? tol : -tol;
            uint32_t cx = (uint32_t)(int64_t)floorf((q->x + sx) / celda), cy = (uint32_t)(int64_t)floorf((q->y + sy) / celda);
            size_t h = ((cx * 0x9E3779B1u) ^ (cy * 0x85EBCA77u) ^ (q->u * 0xC2B2AE3Du) ^ (uint32_t)ex * 0x27D4EB2Fu);
            h = (h ^ h >> 15) & (cap - 1);
            for (int vueltas = 0; tabla[h] && vueltas < 16; vueltas++, h = (h + 1) & (cap - 1)) {
                const kv_glifo *p = &g[tabla[h] - 1];
                if (e == 4 || p->u != q->u || fabsf(p->x - q->x) > tol || fabsf(p->y - q->y) > tol ||
                    p->dx * q->dx + p->dy * q->dy < MISMA_DIR || p->tam > q->tam * 1.25f || q->tam > p->tam * 1.25f)
                    continue;
                repetido = true;
                break;
            }
            if (e == 4 && !tabla[h]) tabla[h] = i + 1;
        }
        antes = repetido;
        if (repetido) q->u = 0;
    }
    free(tabla);
    return true;
}

static bool centro_sobre(const kv_glifo *acento, const kv_glifo *letra) {
    float ex = acento->x - letra->x, ey = acento->y - letra->y;
    float u = ex * letra->dx + ey * letra->dy + acento->ancho * 0.5f, v = -ex * letra->dy + ey * letra->dx;
    return u > 0 && u < letra->ancho && fabsf(v) < 0.6f * letra->tam && acento->dx * letra->dx + acento->dy * letra->dy > MISMA_DIR;
}

/* TeX y otros pintan «á» como «´» y «a» uno encima de otro. */
static void componer_acentos(kv_glifo *g, int n) {
    for (int i = 0; i + 1 < n; i++) {
        uint32_t a = g[i].u, b = g[i + 1].u;
        if ((a < 0x5E || (a > 0x60 && a < 0x7E)) && (b < 0x5E || (b > 0x60 && b < 0x7E))) continue;
        for (int k = 0; k < 2; k++) {
            kv_glifo *acento = &g[i + k], *letra = &g[i + 1 - k];
            uint32_t marca = kv_uni_marca_de_acento(acento->u), base = letra->u;
            if (!marca || !kv_uni_es_letra(base) || !centro_sobre(acento, letra)) continue;
            base = base == 0x131 ? 'i' : base == 0x237 ? 'j' : base;
            uint32_t c = kv_uni_componer(base, marca);
            if (!c) { /* no existe hecho: letra y marca suelta detrás */
                kv_glifo s = *letra;
                g[i] = s;
                g[i + 1] = s;
                g[i + 1].u = marca;
                g[i + 1].x += s.dx * s.ancho;
                g[i + 1].y += s.dy * s.ancho;
                g[i + 1].ancho = 0;
                break;
            }
            letra->u = c;
            acento->u = 0;
            if (k == 1) { /* que el siguiente vea la letra a su lado */
                kv_glifo s = *acento;
                *acento = *letra;
                *letra = s;
            }
            break;
        }
    }
}

static int limpiar(kv_glifo *g, int n) {
    int k = 0;
    for (int i = 0; i < n; i++) {
        uint32_t u = g[i].u;
        if (u == 0) continue;
        if (u >= 0x80 || u < 0x20) {
            if (kv_uni_es_espacio(u)) u = ' ';
            else if (u < 0x20 || (u >= 0x200B && u <= 0x200F && u != 0x200C && u != 0x200D) || u == 0x2060 || u == 0xFEFF) continue;
            else if ((u >= 0x7F && u < 0xA0) || (u >= 0xD800 && u < 0xE000) || u > 0x10FFFF) u = 0xFFFD;
        }
        g[k] = g[i];
        g[k++].u = u;
    }
    return k;
}

/* ==================== Tramos ==================== */

typedef enum union_ { NO_SIGUE = 0, SIGUE, SIGUE_LEJOS, SIGUE_RTL } union_;

/* ¿Va `b` detrás de `a` en la misma línea? *hueco: lo que los separa, en puntos. */
static union_ relacion(const kv_glifo *a, const kv_glifo *b, float *hueco) {
    if (a->dx * b->dx + a->dy * b->dy < MISMA_DIR) return NO_SIGUE;
    float ex = b->x - a->x, ey = b->y - a->y;
    float u = ex * a->dx + ey * a->dy, v = -ex * a->dy + ey * a->dx;
    float arriba = fmaxf(-a->asc, v - b->asc), abajo = fminf(a->desc, v + b->desc);
    float t = fmaxf(a->tam, b->tam);
    *hueco = u - a->ancho - a->hueco;
    /* o se solapan en vertical, o es un índice o exponente pegado a lo que acompaña */
    if (abajo - arriba < 0.5f * fminf(a->asc + a->desc, b->asc + b->desc) &&
        !(fabsf(v) < 0.55f * t && *hueco > -0.3f * t && *hueco < 0.5f * t))
        return NO_SIGUE;
    if (*hueco > (kv_uni_es_cjk(a->u) ? -0.62f : -0.5f) * t) { /* la puntuación china y japonesa se monta medio cuerpo */
        /* un glifo sin ancho declarado no dice dónde acaba */
        if (a->ancho < 0.02f * a->tam && a->u != ' ' && !kv_uni_es_marca(a->u)) *hueco -= 0.5f * a->tam;
        return *hueco < HUECO_ANCHO * t ? SIGUE : SIGUE_LEJOS;
    }
    if ((kv_uni_es_rtl(a->u) || kv_uni_es_rtl(b->u)) && u < 0) {
        float h = -u - b->ancho;
        if (h > -0.5f * t && h < HUECO_ANCHO * t) {
            *hueco = h;
            return SIGUE_RTL;
        }
    }
    return NO_SIGUE;
}

static bool hacer_tramos(trabajo *w) {
    const kv_glifo *g = w->g;
    for (int i = 0; i < w->n;) {
        if (w->nt == w->ct) {
            int cap = w->ct ? w->ct * 2 : 256;
            tramo *t = realloc(w->t, (size_t)cap * sizeof(*t));
            if (!t) return false;
            w->t = t;
            w->ct = cap;
        }
        tramo *t = &w->t[w->nt++];
        *t = (tramo){.a = i, .dx = g[i].dx, .dy = g[i].dy, .tam = g[i].tam, .asc = g[i].asc, .desc = g[i].desc};
        t->v = -g[i].x * t->dy + g[i].y * t->dx;
        t->u0 = g[i].x * t->dx + g[i].y * t->dy;
        t->u1 = t->u0 + g[i].ancho;
        union_ modo = NO_SIGUE;
        int j = i + 1;
        for (; j < w->n; j++) {
            float h;
            union_ r = relacion(&g[j - 1], &g[j], &h);
            if (r != SIGUE && r != SIGUE_RTL) break;
            if (modo == NO_SIGUE) modo = r;
            else if (r != modo) break;
            float u = g[j].x * t->dx + g[j].y * t->dy;
            if (u < t->u0) t->u0 = u;
            if (u + g[j].ancho > t->u1) t->u1 = u + g[j].ancho;
            if (g[j].tam > t->tam) t->tam = g[j].tam;
            if (g[j].asc > t->asc) t->asc = g[j].asc;
            if (g[j].desc > t->desc) t->desc = g[j].desc;
        }
        t->rtl = modo == SIGUE_RTL;
        t->b = i = j;
    }
    return true;
}

/* ==================== Orden de lectura ==================== */

typedef struct pieza { float k; int i; } pieza; /* tramo `i`, con la clave por la que se ordena */
typedef struct fila { int a, b; } fila;         /* piezas [a, b), de izquierda a derecha */

typedef struct salida { trabajo *w; int *v; int n; } salida;

static int por_clave(const void *x, const void *y) {
    const pieza *a = x, *b = y;
    return a->k < b->k ? -1 : a->k > b->k ? 1 : a->i - b->i;
}

/* Pone las medidas del tramo en el marco (dx, dy) de la página, que apenas se aparta del suyo. */
static void alinear(const kv_glifo *g, tramo *t, float dx, float dy) {
    const kv_glifo *p = &g[t->a], *q = &g[t->rtl ? t->b - 1 : t->a];
    float ancho = t->u1 - t->u0;
    t->v = -p->x * dy + p->y * dx;
    t->u0 = q->x * dx + q->y * dy;
    t->u1 = t->u0 + ancho;
}

static bool misma_fila(const tramo *a, const tramo *b) {
    float arriba = fmaxf(a->v - a->asc, b->v - b->asc), abajo = fminf(a->v + a->desc, b->v + b->desc);
    return abajo - arriba > 0.5f * fminf(a->asc + a->desc, b->asc + b->desc);
}

static int hacer_filas(const tramo *t, pieza *p, int n, fila *f) {
    for (int i = 0; i < n; i++) p[i].k = t[p[i].i].v;
    qsort(p, (size_t)n, sizeof(*p), por_clave);
    int nf = 0;
    for (int i = 0; i < n;) {
        int j = i + 1, mayor = i, glifos = 0, rtl = 0;
        for (; j < n && misma_fila(&t[p[mayor].i], &t[p[j].i]); j++)
            if (t[p[j].i].b - t[p[j].i].a > t[p[mayor].i].b - t[p[mayor].i].a) mayor = j;
        for (int k = i; k < j; k++) {
            const tramo *q = &t[p[k].i];
            glifos += q->b - q->a;
            if (q->rtl) rtl += q->b - q->a;
        }
        for (int k = i; k < j; k++) p[k].k = rtl * 2 > glifos ? -t[p[k].i].u1 : t[p[k].i].u0;
        qsort(p + i, (size_t)(j - i), sizeof(*p), por_clave);
        f[nf++] = (fila){i, j};
        i = j;
    }
    return nf;
}

enum { CALLES = 8, FILAS_COLUMNA = 3, LETRAS_COLUMNA = 15 };

/* ¿Van las filas [f0, f1) a la par a los dos lados de x? En una tabla, una celda de la izquierda acompaña a varias líneas
 * de la derecha; en dos columnas de texto hay más o menos las mismas en el tramo que comparten. */
static bool a_la_par(const tramo *t, const pieza *p, const fila *f, int f0, int f1, float x) {
    int primera[2] = {-1, -1}, ultima[2] = {-1, -1}, n[2] = {0, 0};
    for (int vuelta = 0; vuelta < 2; vuelta++) {
        int a = f0, b = f1 - 1;
        if (vuelta) {
            a = primera[0] > primera[1] ? primera[0] : primera[1];
            b = ultima[0] < ultima[1] ? ultima[0] : ultima[1];
        }
        for (int i = a; i <= b; i++) {
            bool hay[2] = {false, false};
            for (int k = f[i].a; k < f[i].b; k++) hay[t[p[k].i].u0 >= x] = true;
            for (int l = 0; l < 2; l++) {
                if (!hay[l]) continue;
                if (vuelta) { n[l]++; continue; }
                if (primera[l] < 0) primera[l] = i;
                ultima[l] = i;
            }
        }
    }
    int menos = n[0] < n[1] ? n[0] : n[1], mas = n[0] < n[1] ? n[1] : n[0];
    return mas == 0 || menos * 10 >= mas * 6;
}

/* Busca la calle vertical que separa dos columnas de texto: su x y las filas [*f0, *f1) que parte. Una tabla no vale:
 * sus celdas son cortas. */
static bool buscar_calle(const tramo *t, const pieza *p, const fila *f, int nf, float *x, int *f0, int *f1) {
    enum { CUBOS = 512, PASO = 4 };
    int votos[CUBOS] = {0};
    float menor[CUBOS];
    float izq = INFINITY;
    for (int i = 0; i < nf; i++)
        for (int k = f[i].a; k < f[i].b; k++) izq = fminf(izq, t[p[k].i].u0);
    for (int i = 0; i < nf; i++) { /* candidatas: donde empiezan muchos trozos */
        for (int k = f[i].a; k < f[i].b; k++) {
            const tramo *q = &t[p[k].i];
            if (k > f[i].a && q->u0 - t[p[k - 1].i].u1 < 0.6f * q->tam) continue;
            float c = (q->u0 - izq) / PASO;
            if (!(c >= 1 && c < CUBOS)) continue;
            int j = (int)c;
            if (!votos[j] || q->u0 < menor[j]) menor[j] = q->u0;
            votos[j]++;
        }
    }
    int mejor = 0;
    for (int c = 0; c < CALLES; c++) {
        int j = 0;
        for (int i = 1; i < CUBOS; i++)
            if (votos[i] > votos[j]) j = i;
        if (votos[j] < FILAS_COLUMNA) break;
        votos[j] = 0;
        float z = menor[j] - 0.05f;
        int desde = 0, ni = 0, nd = 0, li = 0, ld = 0;
        for (int i = 0; i <= nf; i++) {
            bool cruza = i == nf;
            int a = 0, b = 0;
            for (int k = i < nf ? f[i].a : 0; i < nf && k < f[i].b; k++) {
                const tramo *q = &t[p[k].i];
                int l = q->b - q->a;
                if (q->u0 >= z) b += l;
                else if (q->u1 <= z - 0.4f * q->tam) a += l;
                else cruza = true;
            }
            if (cruza) {
                int nota = li < ld ? li : ld;
                if (ni >= FILAS_COLUMNA && nd >= FILAS_COLUMNA && li >= ni * LETRAS_COLUMNA && ld >= nd * LETRAS_COLUMNA && nota > mejor &&
                    a_la_par(t, p, f, desde, i, z)) {
                    mejor = nota;
                    *x = z;
                    *f0 = desde;
                    *f1 = i;
                }
                desde = i + 1;
                ni = nd = li = ld = 0;
                continue;
            }
            li += a;
            ld += b;
            ni += a > 0;
            nd += b > 0;
        }
    }
    return mejor > 0;
}

/* Añade a la salida las piezas p[0..n) en orden de lectura. `f` y `aux` son espacio para n. */
static void por_sitio(salida *s, pieza *p, int n, fila *f, pieza *aux, int nivel) {
    if (n <= 0) return;
    tramo *t = s->w->t;
    int nf = hacer_filas(t, p, n, f), f0, f1;
    float x;
    if (nivel >= 10 || nf < FILAS_COLUMNA || !buscar_calle(t, p, f, nf, &x, &f0, &f1)) {
        for (int i = 0; i < nf; i++) {
            t[p[f[i].a].i].corte = true;
            for (int k = f[i].a; k < f[i].b; k++) s->v[s->n++] = p[k].i;
        }
        return;
    }
    int a = f[f0].a, b = f[f1 - 1].b, k = a, m = 0;
    for (int i = a; i < b; i++) {
        if (t[p[i].i].u0 < x) p[k++] = p[i];
        else aux[m++] = p[i];
    }
    memcpy(p + k, aux, (size_t)m * sizeof(*p));
    por_sitio(s, p, a, f, aux, nivel + 1);
    por_sitio(s, p + a, k - a, f, aux, nivel + 1);
    por_sitio(s, p + k, b - k, f, aux, nivel + 1);
    por_sitio(s, p + b, n - b, f, aux, nivel + 1);
}

/* El orden del contenido suele ser el de lectura, y entonces manda. Se ordena por sitio solo si a menudo vuelve atrás
 * (sube, o retrocede en la misma fila) o si va saltando de una columna a otra en cada fila. */
static bool reordenar(trabajo *w) {
    tramo *t = w->t;
    if (w->nt < 6) return true;
    /* dirección en que va casi todo el texto */
    struct { float dx, dy; int n; } dir[8];
    int nd = 0, m = 0;
    for (int i = 0; i < w->nt; i++) {
        int j = 0;
        while (j < nd && dir[j].dx * t[i].dx + dir[j].dy * t[i].dy < MISMA_DIR) j++;
        if (j == 8) continue;
        if (j == nd) { dir[nd].dx = t[i].dx; dir[nd].dy = t[i].dy; dir[nd++].n = 0; }
        dir[j].n += t[i].b - t[i].a;
        if (dir[j].n > dir[m].n) m = j;
    }
    float dx = dir[m].dx, dy = dir[m].dy;
    int lineas = 0, atras = 0, anchos = 0, n = 0;
    const tramo *a = NULL;
    for (int i = 0; i < w->nt; i++) {
        tramo *b = &t[i];
        if (b->dx * dx + b->dy * dy < MISMA_DIR) continue;
        alinear(w->g, b, dx, dy);
        n++;
        if (a) {
            float hueco = b->rtl || a->rtl ? a->u0 - b->u1 : b->u0 - a->u1, alto = fmaxf(a->tam, b->tam);
            if (misma_fila(a, b)) {
                if (hueco < -0.5f * alto) { atras++; lineas++; }
                else if (hueco > HUECO_ANCHO * alto) anchos++;
            } else {
                float solape = fminf(a->u1, b->u1) - fmaxf(a->u0, b->u0);
                lineas++;
                if (b->v < a->v && solape > 0.5f * fminf(a->u1 - a->u0, b->u1 - b->u0)) atras++;
            }
        }
        a = b;
    }
    bool mal = atras >= 3 && atras * 5 > lineas;
    if (!mal && anchos < 4) return true;
    pieza *p = malloc((size_t)n * sizeof(*p)), *aux = malloc((size_t)n * sizeof(*aux));
    fila *f = malloc((size_t)n * sizeof(*f));
    int *v = malloc((size_t)w->nt * sizeof(*v));
    bool bien = p && aux && f && v;
    if (bien) {
        int k = 0;
        for (int i = 0; i < w->nt; i++)
            if (t[i].dx * dx + t[i].dy * dy >= MISMA_DIR) p[k++].i = i;
        if (!mal) { /* ¿columnas intercaladas? */
            int nf = hacer_filas(t, p, n, f), f0, f1, cambios = 0;
            float x;
            if (buscar_calle(t, p, f, nf, &x, &f0, &f1)) {
                bool antes = false, hay = false;
                for (int i = f[f0].a; i < f[f1 - 1].b; i++) aux[i - f[f0].a] = (pieza){(float)p[i].i, p[i].i};
                int q = f[f1 - 1].b - f[f0].a;
                qsort(aux, (size_t)q, sizeof(*aux), por_clave);
                for (int i = 0; i < q; i++) {
                    bool lado = t[aux[i].i].u0 >= x;
                    cambios += hay && lado != antes;
                    antes = lado;
                    hay = true;
                }
                mal = cambios >= 4 && cambios * 2 > f1 - f0;
            }
        }
        if (mal) {
            salida s = {w, v, 0};
            por_sitio(&s, p, n, f, aux, 0);
            for (int i = 0; i < w->nt; i++) /* lo que va en otras direcciones, detrás y como estaba */
                if (t[i].dx * dx + t[i].dy * dy < MISMA_DIR) v[s.n++] = i;
            memcpy(w->orden, v, (size_t)w->nt * sizeof(*v));
        }
    }
    free(p);
    free(aux);
    free(f);
    free(v);
    return bien;
}

/* ==================== Líneas ==================== */

static void hacer_lineas(trabajo *w) {
    for (int i = 0; i < w->nt;) {
        linea *l = &w->l[w->nl++];
        int j = i + 1, mayor = i;
        for (; j < w->nt; j++) {
            const tramo *a = &w->t[w->orden[j - 1]], *b = &w->t[w->orden[j]];
            float h;
            if (b->corte) break;
            /* de derecha a izquierda, los tramos se siguen hacia la izquierda aunque uno lleve cifras o latín */
            const kv_glifo *p = &w->g[a->b - 1], *q = &w->g[b->a];
            union_ r = relacion(p, q, &h);
            if (r == NO_SIGUE && (a->rtl || b->rtl) && p->dx * q->dx + p->dy * q->dy >= MISMA_DIR) {
                float v = -(q->x - p->x) * p->dy + (q->y - p->y) * p->dx;
                if (fabsf(v) < 0.5f * p->tam && (q->x - p->x) * p->dx + (q->y - p->y) * p->dy < 0) r = SIGUE_RTL;
            }
            if (r == NO_SIGUE) break;
            if (b->b - b->a > w->t[w->orden[mayor]].b - w->t[w->orden[mayor]].a) mayor = j;
        }
        *l = (linea){i, j, w->t[w->orden[mayor]].tam};
        i = j;
    }
}

static bool poner_car(trabajo *w, uint32_t u, uint32_t marcas, const kv_cuad *q) {
    if (w->nc == w->cc) {
        int cap = w->cc ? w->cc * 2 : w->n + w->n / 4 + 16;
        kv_car *c = realloc(w->c, (size_t)cap * sizeof(*c));
        if (!c) return false;
        w->c = c;
        w->cc = cap;
    }
    w->c[w->nc++] = (kv_car){u, marcas, *q};
    return true;
}

static kv_cuad cuad_de(const kv_glifo *g, float u0, float u1) {
    kv_cuad q;
    float ux = g->dy, uy = -g->dx; /* hacia arriba */
    float x0 = g->x + g->dx * u0, y0 = g->y + g->dy * u0, x1 = g->x + g->dx * u1, y1 = g->y + g->dy * u1;
    q.x[0] = x0 + ux * g->asc;  q.y[0] = y0 + uy * g->asc;
    q.x[1] = x1 + ux * g->asc;  q.y[1] = y1 + uy * g->asc;
    q.x[2] = x1 - ux * g->desc; q.y[2] = y1 - uy * g->desc;
    q.x[3] = x0 - ux * g->desc; q.y[3] = y0 - uy * g->desc;
    return q;
}

/* Hueco desde el que hay espacio en un tramo, en em: más si el texto va espaciado letra a letra. */
static float umbral(const kv_glifo *g, const tramo *t) {
    int anchos = 0, pares = 0;
    float h[64], x;
    for (int i = t->a + 1; i < t->b; i++) {
        if (g[i].u == ' ' || g[i - 1].u == ' ') continue;
        if (relacion(&g[i - 1], &g[i], &x) == NO_SIGUE) continue;
        x /= fmaxf(g[i].tam, 1e-6f);
        if (pares < 64) h[pares] = x;
        pares++;
        anchos += x > 0.08f;
        if (anchos * 10 + (t->b - 1 - i) * 4 < pares * 6) return ESPACIO; /* ni aunque los que quedan fueran anchos */
    }
    if (pares < 5 || anchos * 10 < pares * 6) return ESPACIO;
    int n = pares < 64 ? pares : 64;
    for (int i = 1; i < n; i++) /* hasta 64: por inserción */
        for (int j = i; j > 0 && h[j] < h[j - 1]; j--) { x = h[j]; h[j] = h[j - 1]; h[j - 1] = x; }
    return h[n / 2] < 0.45f ? h[n / 2] + ESPACIO : ESPACIO;
}

static void invertir(kv_car *c, int a, int b) {
    for (b--; a < b; a++, b--) {
        kv_car t = c[a];
        c[a] = c[b];
        c[b] = t;
    }
}

/* Hebreo y árabe pintados de izquierda a derecha: del orden que se ve al que se lee. */
static void ordenar_rtl(kv_car *c, int n) {
    int rtl = 0, ltr = 0, hacia = 0;
    for (int i = 0; i < n; i++) {
        bool r = kv_uni_es_rtl(c[i].u);
        rtl += r;
        ltr += !r && kv_uni_es_letra(c[i].u);
        if (r && i > 0 && kv_uni_es_rtl(c[i - 1].u)) {
            float ex = c[i].caja.x[0] - c[i - 1].caja.x[0], ey = c[i].caja.y[0] - c[i - 1].caja.y[0];
            float dx = c[i].caja.x[1] - c[i].caja.x[0], dy = c[i].caja.y[1] - c[i].caja.y[0];
            hacia += ex * dx + ey * dy > 0 ? 1 : -1;
        }
    }
    if (rtl == 0 || hacia <= 0) return;
    bool toda = rtl >= ltr;
    if (toda) invertir(c, 0, n);
    for (int i = 0; i < n;) { /* los trozos que van en el otro sentido, desde su primera letra a la última */
        bool es = toda ? !kv_uni_es_rtl(c[i].u) && kv_uni_es_letra(c[i].u) : kv_uni_es_rtl(c[i].u);
        int j = i + 1, fin = i + 1;
        if (es) {
            for (; j < n; j++) {
                bool r = kv_uni_es_rtl(c[j].u), l = kv_uni_es_letra(c[j].u) && !r;
                if (toda ? r : l) break;
                if (r || l) fin = j + 1;
            }
            invertir(c, i, fin);
        }
        i = fin;
    }
}

/* Escribe los caracteres de la línea; si no le queda nada que enseñar, no deja ninguno. */
static bool escribir_linea(trabajo *w, const linea *l, bool *espacio) {
    int desde = w->nc;
    const kv_glifo *a = NULL;
    bool rtl = false;
    for (int k = l->a; k < l->b; k++) {
        const tramo *t = &w->t[w->orden[k]];
        float limite = umbral(w->g, t);
        for (int i = t->a; i < t->b; i++) {
            const kv_glifo *b = &w->g[i];
            if (b->u == ' ' && w->nc == desde) continue;
            if (a && a->u != ' ' && b->u != ' ') {
                float h = 0;
                union_ r = relacion(a, b, &h);
                bool lejos = r == NO_SIGUE;
                if (lejos && i == t->a && k > l->a) { /* latín en una línea de hebreo o árabe: se tocan por el otro extremo */
                    const tramo *s = &w->t[w->orden[k - 1]];
                    if ((s->rtl || t->rtl) && fmaxf(t->u0 - s->u1, s->u0 - t->u1) < ESPACIO * fminf(s->tam, t->tam)) lejos = false;
                }
                if (lejos || h > (i == t->a ? ESPACIO : limite) * fminf(a->tam, b->tam)) {
                    kv_cuad q = r == SIGUE_RTL || r == NO_SIGUE ? cuad_de(b, b->ancho, b->ancho + fmaxf(h, 0))
                                                                 : cuad_de(a, a->ancho, a->ancho + a->hueco + fmaxf(h, 0));
                    if (!poner_car(w, ' ', KV_CAR_INVENTADO, &q)) return false;
                }
            }
            kv_cuad q = cuad_de(b, 0, b->ancho);
            if (!poner_car(w, b->u, 0, &q)) return false;
            if (b->u >= 0x590) rtl = rtl || kv_uni_es_rtl(b->u);
            a = b;
        }
    }
    for (*espacio = false; w->nc > desde && w->c[w->nc - 1].u == ' '; w->nc--) *espacio = true;
    if (rtl) ordenar_rtl(w->c + desde, w->nc - desde);
    return true;
}

/* ==================== Párrafos ==================== */

/* una: una sola palabra. espacio: el PDF pinta un espacio tras la última letra */
typedef struct medida { int desde, hasta; float dx, dy, u0, u1, v, tam, palabra; bool una, espacio; } medida;

static bool es_vineta(const kv_car *c, int n) {
    uint32_t u = c[0].u;
    if (u == 0x2022 || u == 0x25CF || u == 0x25AA || u == 0x25A0 || u == 0x2023 || u == 0x25E6 || u == 0xB7 || u == 0x2043) return true;
    if (n > 2 && (u == '-' || u == 0x2013 || u == '*') && c[1].u == ' ') return true;
    int i = 0; /* 1.  12)  a) */
    while (i < n && i < 3 && c[i].u < 0x80 && kv_uni_es_letra(c[i].u)) i++;
    return i > 0 && i + 1 < n && (c[i].u == ')' || (c[i].u == '.' && c[0].u <= '9')) && c[i + 1].u == ' ';
}

static void medir(const kv_car *c, medida *m) {
    const kv_cuad *p = &c[m->desde].caja;
    float dx = p->x[1] - p->x[0], dy = p->y[1] - p->y[0], l = hypotf(dx, dy);
    if (!(l > 0)) { /* carácter sin ancho: la dirección, de su altura */
        dx = -(p->y[0] - p->y[3]);
        dy = p->x[0] - p->x[3];
        l = hypotf(dx, dy);
    }
    m->dx = l > 0 ? dx / l : 1;
    m->dy = l > 0 ? dy / l : 0;
    m->u0 = INFINITY;
    m->u1 = -INFINITY;
    m->palabra = 0;
    bool primera = true;
    for (int i = m->desde; i < m->hasta; i++) {
        const kv_cuad *q = &c[i].caja;
        float a = q->x[3] * m->dx + q->y[3] * m->dy, b = q->x[2] * m->dx + q->y[2] * m->dy;
        if (c[i].u == ' ') primera = false;
        if (primera) m->palabra += b - a;
        m->u0 = fminf(m->u0, a);
        m->u1 = fmaxf(m->u1, b);
    }
    m->v = -p->x[3] * m->dy + p->y[3] * m->dx;
    m->una = primera;
}

/* ¿Está `b` justo debajo de `a`, con letra parecida? */
static bool contiguas(const medida *a, const medida *b) {
    float dv = b->v - a->v, t = fmaxf(a->tam, b->tam);
    return a->dx * b->dx + a->dy * b->dy > MISMA_DIR && dv > 0.3f * t && dv < 2.2f * t && b->u0 < a->u1 && a->u0 < b->u1 &&
           a->tam < b->tam * 1.2f && b->tam < a->tam * 1.2f;
}

/* Una línea acaba párrafo si la siguiente se separa más de lo normal, va sangrada, empieza una lista o si en su hueco
 * final habría cabido la primera palabra de la siguiente: quien compuso el texto la cortó a propósito. */
static void marcar_finales(kv_car *c, medida *m, int n) {
    for (int i = 0; i < n;) {
        int j = i + 1;
        float izq = m[i].u0, der = m[i].u1, paso = INFINITY;
        for (; j < n && contiguas(&m[j - 1], &m[j]); j++) {
            izq = fminf(izq, m[j].u0);
            der = fmaxf(der, m[j].u1);
            paso = fminf(paso, m[j].v - m[j - 1].v);
        }
        bool empieza = true;
        for (int k = i; k < j; k++) {
            const medida *a = &m[k], *b = k + 1 < n ? &m[k + 1] : NULL;
            uint32_t ultimo = c[a->hasta - 1].u;
            bool punto = ultimo == '.' || ultimo == ':' || ultimo == '!' || ultimo == '?' || ultimo == 0x3002;
            bool parrafo;
            if (!b) {
                parrafo = true;
            } else if (k + 1 == j) { /* salto de columna: el párrafo puede seguir en ella */
                uint32_t u = c[b->desde].u;
                parrafo = !(b->v < a->v && !punto && a->tam < b->tam * 1.05f && b->tam < a->tam * 1.05f && j - i > 1 &&
                            a->u1 > der - 3 * a->tam && kv_uni_es_letra(u) && kv_uni_minuscula(u) == u);
            } else {
                float t = a->tam, sangria = b->u0 - a->u0;
                parrafo = b->v - a->v > 1.25f * paso + 0.1f * t;
                if (a->u1 + 0.25f * t + b->palabra < der - 0.7f * t) parrafo = true;
                if (a->una && (b->una || der - izq < 12 * t) && !kv_uni_es_guion(ultimo) && !kv_uni_es_cjk(ultimo)) parrafo = true; /* una lista */
                if (es_vineta(c + b->desde, b->hasta - b->desde)) parrafo = true;
                if (sangria > 0.8f * t && k + 2 < j && m[k + 2].u0 < b->u0 - 0.8f * t) parrafo = true;
                if (sangria < -0.8f * t && !empieza) parrafo = true;
            }
            c[a->hasta - 1].marcas |= KV_CAR_FIN_LINEA | (parrafo ? KV_CAR_FIN_PARRAFO : 0u);
            empieza = parrafo;
        }
        i = j;
    }
}

/* ¿Empieza en c una partícula coreana suelta? Van pegadas a la palabra de delante. */
static bool particula(const kv_car *c, int n) {
    static const uint16_t p[][3] = {{0xC744}, {0xB97C}, {0xC740}, {0xB294}, {0xC758}, {0xC5D0}, {0xC640}, {0xACFC}, {0xB85C},
                                    {0xC5D0, 0xC11C}, {0xC73C, 0xB85C}, {0xC5D0, 0xAC8C}, {0xAE4C, 0xC9C0}, {0xBD80, 0xD130}};
    for (size_t i = 0; i < sizeof(p) / sizeof(p[0]); i++) {
        int k = 0;
        while (k < 3 && p[i][k] && k < n && c[k].u == p[i][k]) k++;
        if (k < 3 && !p[i][k] && (k == n || !kv_uni_es_hangul(c[k].u))) return true;
    }
    return false;
}

/* Palabras coreanas partidas entre dos líneas: lo son si el PDF pinta el espacio en los demás finales y aquí no, o si la
 * línea siguiente empieza por una partícula. */
static void unir_coreano(kv_car *c, const medida *m, int n) {
    bool pinta = false;
    for (int k = 0; k < n && !pinta; k++) pinta = m[k].espacio && kv_uni_es_hangul(c[m[k].hasta - 1].u);
    for (int k = 0; k + 1 < n; k++) {
        kv_car *u = &c[m[k].hasta - 1];
        if (!kv_uni_es_hangul(u->u) || m[k].espacio || (u->marcas & KV_CAR_FIN_PARRAFO) || !kv_uni_es_hangul(c[m[k + 1].desde].u)) continue;
        if (pinta || particula(c + m[k + 1].desde, m[k + 1].hasta - m[k + 1].desde)) u->marcas |= KV_CAR_SIGUE;
    }
}

/* ==================== Todo junto ==================== */

int kv_texto_ordenar(kv_glifos *g, kv_car **cars) {
    *cars = NULL;
    if (!quitar_repetidos(g->v, g->n)) g->falta = true;
    componer_acentos(g->v, g->n);
    g->n = limpiar(g->v, g->n);
    if (g->n == 0) return 0;
    trabajo w = {.g = g->v, .n = g->n};
    medida *m = NULL;
    int n = -1, k = 0;
    if (!hacer_tramos(&w)) goto fin;
    w.orden = malloc((size_t)w.nt * sizeof(*w.orden));
    w.l = malloc((size_t)w.nt * sizeof(*w.l));
    m = malloc((size_t)w.nt * sizeof(*m));
    if (!w.orden || !w.l || !m) goto fin;
    for (int i = 0; i < w.nt; i++) w.orden[i] = i;
    if (!reordenar(&w)) goto fin;
    hacer_lineas(&w);
    for (int i = 0; i < w.nl; i++) {
        int desde = w.nc;
        bool espacio;
        if (!escribir_linea(&w, &w.l[i], &espacio)) goto fin;
        if (w.nc == desde) continue;
        m[k] = (medida){.desde = desde, .hasta = w.nc, .tam = w.l[i].tam, .espacio = espacio};
        medir(w.c, &m[k++]);
    }
    marcar_finales(w.c, m, k);
    unir_coreano(w.c, m, k);
    n = w.nc;
    if (n > 0) {
        kv_car *c = realloc(w.c, (size_t)n * sizeof(*c));
        *cars = c ? c : w.c;
        w.c = NULL;
    }
fin:
    free(w.c);
    free(w.t);
    free(w.orden);
    free(w.l);
    free(m);
    return n;
}
