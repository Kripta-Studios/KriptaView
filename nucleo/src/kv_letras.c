/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las letras que da el sistema (kv_fuentes_pedir). El motor lee fuentes TrueType y OpenType con CFF; con las variables con CFF2, que son
 * las de chino, japonés y coreano de Android 15 y de Fedora, no puede: de esas se le hace una corriente con un bloque de letras, al peso que
 * se pida. kv_pluma sirve también para hacerla con los contornos que dé el sistema (mac/fuente/KVLetras.c). */
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef _WIN32
#include <sys/mman.h>
#endif

#include "kret_pdf_engine.h"
#include "kv.h"

/* ---------- una fuente a partir de contornos ---------- */

typedef struct serie { uint8_t *b; size_t n, cap; bool mal; } serie;

static void bytes(serie *s, const void *v, size_t n) {
    if (s->mal || n == 0) return;
    if (s->n + n > s->cap) {
        const size_t cap = 2 * (s->n + n) + 256;
        uint8_t *b = realloc(s->b, cap);
        if (!b) {
            s->mal = true;
            return;
        }
        s->b = b;
        s->cap = cap;
    }
    memcpy(s->b + s->n, v, n);
    s->n += n;
}
static void u8(serie *s, unsigned v) { bytes(s, &(uint8_t){(uint8_t)v}, 1); }
static void u16(serie *s, unsigned v) { bytes(s, (uint8_t[]){(uint8_t)(v >> 8), (uint8_t)v}, 2); }
static void u32(serie *s, uint32_t v) { bytes(s, (uint8_t[]){(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}, 4); }
#define U16(s, ...) lista16(s, (const unsigned[]){__VA_ARGS__}, sizeof((const unsigned[]){__VA_ARGS__}) / sizeof(unsigned))
static void lista16(serie *s, const unsigned *v, size_t n) { for (size_t i = 0; i < n; i++) u16(s, v[i]); }
static void numero(serie *s, int v) { /* en un contorno de CFF */
    if (v >= -107 && v <= 107) u8(s, (unsigned)(v + 139));
    else if (v >= 108 && v <= 1131) u16(s, (unsigned)(0xF700 + v - 108));
    else if (v <= -108 && v >= -1131) u16(s, (unsigned)(0xFB00 - v - 108));
    else u8(s, 28), u16(s, (unsigned)v & 0xFFFF);
}

enum { KV_BLOQUE = 256 }; /* letras de cada fuente que se hace */

typedef struct glifo { uint32_t u; unsigned avance; bool girado; uint32_t desde; } glifo;
struct kv_pluma { serie trazos, glifos; int x, y; };

static kv_pluma *pluma_nueva(void) {
    kv_pluma *p = calloc(1, sizeof(*p));
    if (p) kv_pluma_letra(p, 0, 1000.0, false); /* el glifo 0 */
    return p;
}
static int redondo(double v) { return isfinite(v) ? (int)lround(fmin(fmax(v, -16000.0), 16000.0)) : 0; }
void kv_pluma_letra(kv_pluma *p, uint32_t u, double avance, bool girada) {
    if (p->glifos.n) u8(&p->trazos, 14); /* endchar */
    const glifo g = {u, (unsigned)redondo(fabs(avance)), girada, (uint32_t)p->trazos.n};
    bytes(&p->glifos, &g, sizeof(g));
    numero(&p->trazos, (int)g.avance); /* delante de la primera orden (nota técnica 5177, 3.1) */
    p->x = p->y = 0;
}
static void punto(kv_pluma *p, double x, double y) {
    const int a = redondo(x), b = redondo(y);
    numero(&p->trazos, a - p->x);
    numero(&p->trazos, b - p->y);
    p->x = a;
    p->y = b;
}
void kv_pluma_mover(kv_pluma *p, double x, double y) { punto(p, x, y); u8(&p->trazos, 21); }
void kv_pluma_linea(kv_pluma *p, double x, double y) { punto(p, x, y); u8(&p->trazos, 5); }
void kv_pluma_curva(kv_pluma *p, double x1, double y1, double x2, double y2, double x, double y) {
    punto(p, x1, y1);
    punto(p, x2, y2);
    punto(p, x, y);
    u8(&p->trazos, 8);
}

/* La fuente con todas, y suelta la pluma. NULL si no hay ninguna o ha faltado memoria. */
static uint8_t *fuente(kv_pluma *p, size_t *largo) {
    enum { TABLAS = 7 };
    static const char *const nombre[TABLAS] = {"CFF ", "GSUB", "cmap", "head", "hhea", "hmtx", "maxp"};
    serie t[TABLAS] = {{0}}, f = {0};
    u8(&p->trazos, 14);
    const glifo *g = (const glifo *)(const void *)p->glifos.b;
    const unsigned n = (unsigned)(p->glifos.n / sizeof(glifo));
    unsigned letras = 0, giros = 0;
    bool mal = p->trazos.mal || p->glifos.mal || n >= 0xFFFF;
    for (unsigned i = 1; !mal && i < n; i++) letras += !g[i].girado, giros += g[i].girado;
    if (!mal && letras) {
        /* cabecera, nombre, un diccionario con el sitio de los contornos (17), sin textos ni subrutinas, y los contornos */
        static const uint8_t cabeza[] = {1, 0, 4, 4, 0, 1, 1, 1, 2, 75, 0, 1, 1, 1, 7, 29, 0, 0, 0, 25, 17, 0, 0, 0, 0};
        bytes(&t[0], cabeza, sizeof(cabeza));
        u16(&t[0], n);
        u8(&t[0], 4);
        for (unsigned i = 0; i < n; i++) u32(&t[0], g[i].desde + 1);
        u32(&t[0], (uint32_t)p->trazos.n + 1);
        bytes(&t[0], p->trazos.b, p->trazos.n);
        if (giros) { /* un solo rasgo, «vert», que cambia un glifo por el siguiente */
            U16(&t[1], 1, 0, 10, 30, 44, 1, 0x4446, 0x4C54, 8, 4, 0, 0, 0xFFFF, 1, 0, 1, 0x7665, 0x7274, 8, 0, 1, 0, 1, 4, 1, 0, 1, 8, 2, 6 + 2 * giros, giros);
            for (unsigned i = 1; i < n; i++) if (g[i].girado) u16(&t[1], i);
            U16(&t[1], 1, giros);
            for (unsigned i = 1; i < n; i++) if (g[i].girado) u16(&t[1], i - 1);
        }
        U16(&t[2], 0, 1, 3, 10, 0, 12, 12, 0);
        u32(&t[2], 16 + 12 * letras);
        u32(&t[2], 0);
        u32(&t[2], letras);
        for (unsigned i = 1; i < n; i++)
            if (!g[i].girado) u32(&t[2], g[i].u), u32(&t[2], g[i].u), u32(&t[2], i);
        U16(&t[3], 1, 0, 1, 0, 0, 0, 0x5F0F, 0x3CF5, 0, 1000, 0, 0, 0, 0, 0, 0, 0, 0, 0, (unsigned)-200, 1000, 900, 0, 8, 2, 0, 0);
        U16(&t[4], 1, 0, 880, (unsigned)-120, 0, 1000, 0, 0, 1000, 1, 0, 0, 0, 0, 0, 0, 0, n);
        for (unsigned i = 0; i < n; i++) u16(&t[5], g[i].avance), u16(&t[5], 0);
        U16(&t[6], 0, 0x5000, n);
        bytes(&f, "OTTO", 4);
        const unsigned k = giros ? TABLAS : TABLAS - 1;
        U16(&f, k, 0, 0, 0);
        uint32_t sitio = 12 + 16 * k;
        for (int i = 0; i < TABLAS; i++) {
            mal |= t[i].mal;
            if (!t[i].n) continue;
            bytes(&f, nombre[i], 4);
            u32(&f, 0);
            u32(&f, sitio);
            u32(&f, (uint32_t)t[i].n);
            sitio += ((uint32_t)t[i].n + 3) & ~3u;
        }
        for (int i = 0; i < TABLAS; i++) {
            bytes(&f, t[i].b, t[i].n);
            while (f.n % 4) u8(&f, 0);
            free(t[i].b);
        }
    }
    free(p->trazos.b);
    free(p->glifos.b);
    free(p);
    if (mal || f.mal || !f.n) {
        free(f.b);
        return NULL;
    }
    *largo = f.n;
    return f.b;
}

/* ---------- las variables con CFF2 (OpenType 1.9: CFF2, Item Variation Store, fvar y avar) ---------- */

/* Todo se lee con comprobación: fuera de la fuente hay ceros. */
typedef struct variable {
    const uint8_t *b;
    size_t n;
    size_t cff2, cmap, gsub, hmtx, fvar, avar; /* 0, si no está */
    unsigned avances;
    double escala;             /* a 1000 por eme */
    size_t letras, gsubrs, fds, fdsel, vstore;
    double peso;               /* normalizado */
} variable;
static unsigned l8(const variable *v, size_t p) { return p < v->n ? v->b[p] : 0; }
static unsigned l16(const variable *v, size_t p) { return l8(v, p) << 8 | l8(v, p + 1); }
static uint32_t l32(const variable *v, size_t p) { return (uint32_t)l16(v, p) << 16 | l16(v, p + 2); }
static int s16(const variable *v, size_t p) { return (int16_t)l16(v, p); }
static double f2(const variable *v, size_t p) { return s16(v, p) / 16384.0; }
static double f16(const variable *v, size_t p) { return (int32_t)l32(v, p) / 65536.0; }

typedef struct tramo { size_t de, a; } tramo;
/* El elemento i de un INDEX de CFF2, o vacío. */
static tramo elemento(const variable *v, size_t p, uint32_t i) {
    const uint32_t n = p ? l32(v, p) : 0;
    const unsigned t = l8(v, p + 4);
    if (i >= n || t < 1 || t > 4) return (tramo){0, 0};
    uint32_t e[2] = {0, 0};
    for (int k = 0; k < 2; k++)
        for (unsigned j = 0; j < t; j++) e[k] = e[k] << 8 | l8(v, p + 5 + ((size_t)i + (size_t)k) * t + j);
    const size_t base = p + 5 + ((size_t)n + 1) * t - 1;
    const tramo r = {base + e[0], base + e[1]};
    return e[0] >= 1 && r.de <= r.a && r.a <= v->n ? r : (tramo){0, 0};
}
/* El primer operando de `op` en un DICT, o `si_no`; con `cual`, el segundo. */
static double de_dic(const variable *v, tramo d, unsigned op, int cual, double si_no) {
    double st[2] = {0, 0};
    int k = 0;
    for (size_t p = d.de; p < d.a && p < v->n;) {
        const unsigned c = l8(v, p++);
        double x = 0;
        if (c >= 32 && c <= 246) x = (int)c - 139;
        else if (c >= 247 && c <= 250) x = ((int)c - 247) * 256 + (int)l8(v, p++) + 108;
        else if (c >= 251 && c <= 254) x = -((int)c - 251) * 256 - (int)l8(v, p++) - 108;
        else if (c == 28) x = s16(v, p), p += 2;
        else if (c == 29) x = (int32_t)l32(v, p), p += 4;
        else if (c == 30) { while (p < d.a && (l8(v, p) & 15) != 15 && l8(v, p) >> 4 != 15) p++; p++; }
        else {
            const unsigned o = c == 12 ? 1200 + l8(v, p++) : c;
            if (o == op && k > cual) return st[cual];
            if (o != 23) k = 0; /* blend deja sus valores en la pila; aquí basta con los primeros */
            continue;
        }
        if (k < 2) st[k] = x;
        k++;
    }
    return si_no;
}

/* Un número de la fuente que tiene que ser un sitio, un tamaño o un índice: 0, si no puede serlo. */
static size_t entero(double x) { return x > 0.0 && x < 2147483648.0 ? (size_t)x : 0; }

static size_t tabla(const variable *v, size_t base, const char *t) {
    for (unsigned i = 0, n = l16(v, base + 4); i < n; i++) {
        const size_t e = base + 12 + 16u * (size_t)i;
        if (e + 16 <= v->n && memcmp(v->b + e, t, 4) == 0) return l32(v, e + 8);
    }
    return 0;
}

/* false si no es una fuente con CFF2. */
static bool abrir(variable *v, int cara, double peso) {
    size_t base = 0;
    if (v->n > 12 && memcmp(v->b, "ttcf", 4) == 0) {
        if (cara < 0 || (uint32_t)cara >= l32(v, 8)) return false;
        base = l32(v, 12 + 4 * (size_t)cara);
    }
    if (!(v->cff2 = tabla(v, base, "CFF2"))) return false;
    v->cmap = tabla(v, base, "cmap");
    v->gsub = tabla(v, base, "GSUB");
    v->hmtx = tabla(v, base, "hmtx");
    const size_t hhea = tabla(v, base, "hhea"), head = tabla(v, base, "head");
    v->avances = hhea ? l16(v, hhea + 34) : 0;
    v->escala = head && l16(v, head + 18) ? 1000.0 / l16(v, head + 18) : 1.0;
    const size_t dic = v->cff2 + l8(v, v->cff2 + 2);
    const tramo top = {dic, dic + l16(v, v->cff2 + 3)};
    v->gsubrs = top.a;
    v->letras = v->cff2 + entero(de_dic(v, top, 17, 0, 0));
    v->fds = v->cff2 + entero(de_dic(v, top, 1236, 0, 0));
    const double s = de_dic(v, top, 1237, 0, 0), vs = de_dic(v, top, 24, 0, 0);
    v->fdsel = entero(s) ? v->cff2 + entero(s) : 0;
    v->vstore = entero(vs) ? v->cff2 + entero(vs) + 2 : 0;

    const size_t fvar = tabla(v, base, "fvar"), avar = tabla(v, base, "avar");
    v->peso = 0;
    for (unsigned i = 0, n = fvar ? l16(v, fvar + 8) : 0; i < n && i < 16; i++) {
        const size_t e = fvar + l16(v, fvar + 4) + (size_t)i * l16(v, fvar + 10);
        if (l32(v, e) != 0x77676874) { v->fvar += (size_t)(v->fvar == i); continue; } /* 'wght'; fvar, qué eje es */
        const double a = f16(v, e + 4), d = f16(v, e + 8), z = f16(v, e + 12), w = fmin(fmax(peso, a), z);
        double x = w < d ? -(d - w) / (d - a) : w > d ? (w - d) / (z - d) : 0.0;
        size_t m = avar ? avar + 8 : 0;
        for (unsigned j = 0; m && j < i; j++) m += 2 + 4u * (size_t)l16(v, m);
        for (unsigned j = 1, k = m ? l16(v, m) : 0; j < k; j++) {
            const double x0 = f2(v, m + 4 * (size_t)j - 2), y0 = f2(v, m + 4 * (size_t)j), x1 = f2(v, m + 4 * (size_t)j + 2), y1 = f2(v, m + 4 * (size_t)j + 4);
            if (x < x0 || x > x1 || x1 <= x0) continue;
            x = y0 + (y1 - y0) * (x - x0) / (x1 - x0);
            break;
        }
        v->peso = x;
        break;
    }
    return v->cmap && v->letras > v->cff2 && v->fds > v->cff2;
}

/* Cuánto cuenta cada región de ese grupo de variaciones, con este peso y los demás ejes en su sitio. Devuelve cuántas hay. */
enum { REGIONES = 64 };
static int regiones(const variable *v, unsigned grupo, double *r) {
    if (!v->vstore || grupo >= l16(v, v->vstore + 6)) return 0;
    const size_t lista = v->vstore + l32(v, v->vstore + 2), d = v->vstore + l32(v, v->vstore + 8 + 4 * (size_t)grupo);
    const unsigned ejes = l16(v, lista), n = l16(v, d + 4);
    if (n > REGIONES) return 0;
    for (unsigned i = 0; i < n; i++) {
        const size_t e = lista + 4 + (size_t)l16(v, d + 6 + 2 * (size_t)i) * ejes * 6;
        r[i] = 1.0;
        for (unsigned j = 0; j < ejes; j++) {
            const double a = f2(v, e + 6 * (size_t)j), c = f2(v, e + 6 * (size_t)j + 2), z = f2(v, e + 6 * (size_t)j + 4), x = j == v->fvar ? v->peso : 0.0;
            if (c == 0.0 || a > c || c > z || (a < 0.0 && z > 0.0)) continue;
            r[i] *= x < a || x > z ? 0.0 : x == c ? 1.0 : x < c ? (x - a) / (c - a) : (z - x) / (z - c);
        }
    }
    return (int)n;
}

static unsigned glifo_de(const variable *v, uint32_t u) {
    for (unsigned i = 0, n = l16(v, v->cmap + 2); i < n; i++) {
        const size_t s = v->cmap + l32(v, v->cmap + 8 + 8 * (size_t)i);
        if (l16(v, s) != 12) continue;
        for (uint32_t a = 0, z = l32(v, s + 12); a < z;) {
            const uint32_t m = a + (z - a) / 2;
            const size_t g = s + 16 + 12 * (size_t)m;
            if (g + 12 > v->n) return 0;
            if (u < l32(v, g)) z = m;
            else if (u > l32(v, g + 4)) a = m + 1;
            else return l32(v, g + 8) + (u - l32(v, g));
        }
        return 0;
    }
    return 0;
}

/* El puesto de g en una tabla de cobertura, o -1. */
static int cobertura(const variable *v, size_t c, unsigned g) {
    const unsigned n = l16(v, c + 2);
    if (l16(v, c) == 1) {
        for (unsigned i = 0; i < n; i++) if (l16(v, c + 4 + 2 * (size_t)i) == g) return (int)i;
        return -1;
    }
    for (unsigned i = 0; i < n; i++) {
        const size_t r = c + 4 + 6 * (size_t)i;
        if (g >= l16(v, r) && g <= l16(v, r + 2)) return (int)(l16(v, r + 4) + g - l16(v, r));
    }
    return -1;
}
/* Su forma vertical (GSUB, «vert»), o el mismo. */
static unsigned vertical(const variable *v, unsigned g) {
    if (!v->gsub) return g;
    const size_t rasgos = v->gsub + l16(v, v->gsub + 6), listas = v->gsub + l16(v, v->gsub + 8);
    for (unsigned i = 0, n = l16(v, rasgos); i < n; i++) {
        if (l32(v, rasgos + 2 + 6 * (size_t)i) != 0x76657274) continue;
        const size_t r = rasgos + l16(v, rasgos + 6 + 6 * (size_t)i);
        for (unsigned k = 0, nk = l16(v, r + 2); k < nk; k++) {
            const size_t l = listas + l16(v, listas + 2 + 2 * (size_t)l16(v, r + 4 + 2 * (size_t)k));
            for (unsigned s = 0, ns = l16(v, l + 4); s < ns; s++) {
                size_t t = l + l16(v, l + 6 + 2 * (size_t)s);
                unsigned tipo = l16(v, l);
                if (tipo == 7) tipo = l16(v, t + 2), t += l32(v, t + 4);
                const int c = tipo == 1 ? cobertura(v, t + l16(v, t + 2), g) : -1;
                if (c >= 0) return l16(v, t) == 1 ? (g + l16(v, t + 4)) & 0xFFFF : l16(v, t + 6 + 2 * (size_t)c);
            }
        }
        break;
    }
    return g;
}

typedef struct trazador {
    const variable *v;
    kv_pluma *p;
    size_t subrs;
    double st[513], r[REGIONES], x, y;
    int n, nr, guias, pasos;
    bool abierto, mal;
} trazador;
static void ir(trazador *t, double dx, double dy) { t->x += dx; t->y += dy; }
static void mover(trazador *t, double dx, double dy) { ir(t, dx, dy); kv_pluma_mover(t->p, t->x * t->v->escala, t->y * t->v->escala); t->abierto = true; }
static void linea(trazador *t, double dx, double dy) { ir(t, dx, dy); if (t->abierto) kv_pluma_linea(t->p, t->x * t->v->escala, t->y * t->v->escala); }
static void curva(trazador *t, double a, double b, double c, double d, double e, double f) {
    const double z = t->v->escala, x1 = t->x + a, y1 = t->y + b, x2 = x1 + c, y2 = y1 + d;
    ir(t, a + c + e, b + d + f);
    if (t->abierto) kv_pluma_curva(t->p, x1 * z, y1 * z, x2 * z, y2 * z, t->x * z, t->y * z);
}
static void correr(trazador *t, tramo d, int prof) {
    const variable *v = t->v;
    double *s = t->st;
    if (prof > 10) t->mal = true;
    for (size_t p = d.de; p < d.a && !t->mal;) {
        const unsigned c = l8(v, p++);
        double x;
        if (c >= 32 || c == 28) {
            if (c == 28) x = s16(v, p), p += 2;
            else if (c <= 246) x = (int)c - 139;
            else if (c <= 250) x = ((int)c - 247) * 256 + (int)l8(v, p++) + 108;
            else if (c <= 254) x = -((int)c - 251) * 256 - (int)l8(v, p++) - 108;
            else x = f16(v, p), p += 4;
            if (t->n < 513) s[t->n++] = x;
            else t->mal = true;
            continue;
        }
        if (++t->pasos > 200000) t->mal = true;
        int n = t->n, i = 0;
        if (c == 10 || c == 29) { /* subrutinas */
            const size_t de = c == 10 ? t->subrs : v->gsubrs;
            const uint32_t k = de ? l32(v, de) : 0;
            const double cual = n > 0 ? s[--t->n] + (k < 1240 ? 107 : k < 33900 ? 1131 : 32768) : -1.0;
            if (cual < 0 || cual >= k) t->mal = true;
            else correr(t, elemento(v, de, (uint32_t)cual), prof + 1);
            continue;
        }
        if (c == 16) { /* blend: los n valores y, detrás, lo que le suma a cada uno cada región */
            const int k = n > 0 && fabs(s[n - 1]) < 514 ? (int)s[--t->n] : -1, desde = k >= 0 ? t->n - k * (t->nr + 1) : -1;
            if (k < 0 || desde < 0) { t->mal = true; continue; }
            for (int a = 0; a < k; a++)
                for (int b = 0; b < t->nr; b++) s[desde + a] += t->r[b] * s[desde + k + a * t->nr + b];
            t->n = desde + k;
            continue;
        }
        switch (c) {
        case 15: if (n > 0) t->nr = regiones(v, (unsigned)entero(s[n - 1]), t->r); break;
        case 1: case 3: case 18: case 23: t->guias += n / 2; break;
        case 19: case 20: t->guias += n / 2; p += (size_t)(t->guias + 7) / 8; break;
        case 21: if (n > 1) mover(t, s[n - 2], s[n - 1]); break;
        case 22: if (n > 0) mover(t, s[n - 1], 0); break;
        case 4: if (n > 0) mover(t, 0, s[n - 1]); break;
        case 5: for (; i + 2 <= n; i += 2) linea(t, s[i], s[i + 1]); break;
        case 6: case 7: for (; i < n; i++) { if ((c == 6) == !(i & 1)) linea(t, s[i], 0); else linea(t, 0, s[i]); } break;
        case 8: case 24: case 25:
            if (c == 25) for (; i + 8 <= n; i += 2) linea(t, s[i], s[i + 1]);
            for (; i + 6 <= n; i += 6) curva(t, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
            if (c == 24 && i + 2 <= n) linea(t, s[i], s[i + 1]);
            break;
        case 26: x = n & 1 ? s[i++] : 0; for (; i + 4 <= n; i += 4, x = 0) curva(t, x, s[i], s[i + 1], s[i + 2], 0, s[i + 3]); break;
        case 27: x = n & 1 ? s[i++] : 0; for (; i + 4 <= n; i += 4, x = 0) curva(t, s[i], x, s[i + 1], s[i + 2], s[i + 3], 0); break;
        case 30: case 31:
            for (bool h = c == 31; i + 4 <= n; i += 4, h = !h) {
                x = n - i == 5 ? s[i + 4] : 0;
                if (h) curva(t, s[i], 0, s[i + 1], s[i + 2], x, s[i + 3]);
                else curva(t, 0, s[i], s[i + 1], s[i + 2], s[i + 3], x);
            }
            break;
        case 12: { /* flex */
            const unsigned o = l8(v, p++);
            if (o == 35 && n >= 12) { curva(t, s[0], s[1], s[2], s[3], s[4], s[5]); curva(t, s[6], s[7], s[8], s[9], s[10], s[11]); }
            else if (o == 34 && n >= 7) { curva(t, s[0], 0, s[1], s[2], s[3], 0); curva(t, s[4], 0, s[5], -s[2], s[6], 0); }
            else if (o == 36 && n >= 9) { curva(t, s[0], s[1], s[2], s[3], s[4], 0); curva(t, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7])); }
            else if (o == 37 && n >= 11) {
                const double a = s[0] + s[2] + s[4] + s[6] + s[8], b = s[1] + s[3] + s[5] + s[7] + s[9];
                const bool h = fabs(a) > fabs(b);
                curva(t, s[0], s[1], s[2], s[3], s[4], s[5]);
                curva(t, s[6], s[7], s[8], s[9], h ? s[10] : -a, h ? -b : s[10]);
            }
            break;
        }
        default: t->mal = true;
        }
        t->n = 0;
    }
}

static void trazar(const variable *v, kv_pluma *pluma, uint32_t u, unsigned g, bool girada) {
    unsigned fd = 0;
    if (v->fdsel && l8(v, v->fdsel) == 0) fd = l8(v, v->fdsel + 1 + (size_t)g);
    else if (v->fdsel) {
        const bool ancho = l8(v, v->fdsel) == 4; /* rangos con números de 32 bits */
        const size_t paso = ancho ? 6 : 3, uno = v->fdsel + (ancho ? 5 : 3);
        for (uint32_t i = 0, n = ancho ? l32(v, v->fdsel + 1) : l16(v, v->fdsel + 1); i < n && uno + (size_t)i * paso < v->n; i++) {
            const size_t e = uno + (size_t)i * paso;
            if (g < (ancho ? l32(v, e) : l16(v, e))) break;
            fd = ancho ? l16(v, e + 4) : l8(v, e + 2);
        }
    }
    trazador *t = calloc(1, sizeof(*t));
    if (!t) return;
    const tramo f = elemento(v, v->fds, fd);
    const size_t priv = v->cff2 + entero(de_dic(v, f, 18, 1, 0));
    const tramo pr = {priv, priv + entero(de_dic(v, f, 18, 0, 0))};
    const double sub = de_dic(v, pr, 19, 0, 0);
    t->v = v;
    t->p = pluma;
    t->subrs = entero(sub) ? priv + entero(sub) : 0;
    t->nr = regiones(v, (unsigned)entero(de_dic(v, pr, 22, 0, 0)), t->r);
    const unsigned k = v->avances ? (g < v->avances ? g : v->avances - 1) : 0;
    kv_pluma_letra(pluma, u, v->hmtx && v->avances ? l16(v, v->hmtx + 4 * (size_t)k) * v->escala : 1000.0, girada);
    correr(t, elemento(v, v->letras, g), 0);
    free(t);
}

/* Las letras de esa fuente, desde una hasta antes de otra. */
static void trazar_variable(const variable *v, kv_pluma *p, uint32_t desde, uint32_t hasta) {
    for (uint32_t c = desde; c < hasta; c++) {
        const unsigned g = glifo_de(v, c), w = g ? vertical(v, g) : 0;
        if (!g) continue;
        trazar(v, p, c, g, false);
        if (w && w != g) trazar(v, p, c, w, true);
    }
}

/* ---------- lo que se le da al motor ---------- */

/* Los últimos bloques hechos, por fuente, cara, peso y bloque. */
enum { BLOQUES = 48 };
typedef struct bloque { char *ruta; int cara; bool negrita; uint32_t cual; uint8_t *b; size_t n; unsigned long uso; } bloque;
static struct { pthread_mutex_t mu; bloque v[BLOQUES]; unsigned long uso; char *corriente; } hechos = {.mu = PTHREAD_MUTEX_INITIALIZER};

static char *copia(const char *s) {
    const size_t n = strlen(s) + 1;
    char *c = malloc(n);
    return c ? memcpy(c, s, n) : NULL;
}

static bool proyectar(const char *ruta, variable *v) {
    struct stat s;
    const int fd = open(ruta, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    void *m = fstat(fd, &s) == 0 && s.st_size > 12 && s.st_size < INT_MAX ? mmap(NULL, (size_t)s.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (m == MAP_FAILED) return false;
    *v = (variable){.b = m, .n = (size_t)s.st_size};
    return true;
}

/* Con hechos.mu: el bloque de esa letra, si no es un fichero que el motor sepa leer; si lo es, NULL. */
static const bloque *bloque_hecho(const kv_letra *l, bool negrita, uint32_t u) {
    if (!l->trazar && hechos.corriente && strcmp(hechos.corriente, l->ruta) == 0) return NULL;
    bloque *viejo = &hechos.v[0];
    for (int i = 0; i < BLOQUES; i++) {
        bloque *b = &hechos.v[i];
        if (b->ruta && b->cara == l->cara && b->negrita == negrita && b->cual == u / KV_BLOQUE && strcmp(b->ruta, l->ruta) == 0) {
            b->uso = ++hechos.uso;
            return b;
        }
        if (b->uso < viejo->uso) viejo = b;
    }
    const uint32_t desde = u / KV_BLOQUE * KV_BLOQUE;
    variable v = {0};
    if (!l->trazar) {
        if (!proyectar(l->ruta, &v)) return NULL;
        if (!abrir(&v, l->cara, negrita ? 700.0 : 400.0)) {
            munmap((void *)(uintptr_t)v.b, v.n);
            free(hechos.corriente);
            hechos.corriente = copia(l->ruta);
            return NULL;
        }
    }
    kv_pluma *p = pluma_nueva();
    if (p && l->trazar) l->trazar(p, l, desde, desde + KV_BLOQUE);
    else if (p) trazar_variable(&v, p, desde, desde + KV_BLOQUE);
    if (v.b) munmap((void *)(uintptr_t)v.b, v.n);
    size_t n = 0;
    uint8_t *b = p ? fuente(p, &n) : NULL;
    char *ruta = b ? copia(l->ruta) : NULL;
    if (!ruta) {
        free(b);
        return NULL;
    }
    free(viejo->ruta);
    free(viejo->b);
    *viejo = (bloque){ruta, l->cara, negrita, u / KV_BLOQUE, b, n, ++hechos.uso};
    return viejo;
}

static int dar_letra(void *f, int escritura, int estilo, uint32_t u, bp_font_source *s) {
    _Static_assert(BP_SCRIPT_KOREAN == (int)KV_LETRA_COREANA && BP_FONT_SERIF == (int)KV_LETRA_CON_SERIFA, "los mismos números");
    kv_letra l;
    memset(&l, 0, sizeof(l));
    if ((*(const kv_dar_letra *)f)(escritura, estilo, u, &l) <= 0) return 0;
    if (!l.datos) {
        pthread_mutex_lock(&hechos.mu);
        const bloque *b = bloque_hecho(&l, (estilo & KV_LETRA_NEGRITA) != 0, u);
        uint8_t *suya = b ? malloc(b->n) : NULL; /* la suelta el motor */
        if (suya) {
            l.datos = memcpy(suya, b->b, b->n);
            l.n = b->n;
            s->owned = 1;
        }
        pthread_mutex_unlock(&hechos.mu);
        if (!suya && l.trazar) return 0;
    }
    if (l.datos) {
        s->data = l.datos;
        s->len = l.n;
    } else {
        memcpy(s->path, l.ruta, sizeof(s->path));
        s->face = l.cara;
    }
    return 1;
}

void kv_fuentes_pedir(kv_dar_letra f) {
    static kv_dar_letra la_funcion; /* ISO C no deja pasar una función como void * */
    la_funcion = f;
    bp_set_font_source(f ? dar_letra : NULL, &la_funcion);
}
