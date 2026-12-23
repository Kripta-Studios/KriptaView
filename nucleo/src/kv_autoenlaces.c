/* SPDX-License-Identifier: AGPL-3.0-only */
/* Direcciones y correos escritos en el texto que no son enlaces del PDF. Solo mira el kv_texto: ni motor ni cerrojos. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "kv_nav_interno.h"
#include "kv_texto.h"
#include "kv_unicode.h"

enum { MAX_ENLACES = 1024, MAX_LARGO = 2048, MAX_LINEAS = 8 };

static bool cifra(uint32_t u) { return u >= '0' && u <= '9'; }
static bool latina(uint32_t u) { return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z'); }
static bool alnum(uint32_t u) { return cifra(u) || latina(u); }
static uint32_t menor(uint32_t u) { return u >= 'A' && u <= 'Z' ? u + 32 : u; }

/* Como va en la dirección: TeX pinta la virgulilla y el guion con otros signos. 0 si no puede ir en una. */
static uint32_t en_direccion(uint32_t u) {
    if (u == 0x223C || u == 0x2DC) return '~';
    if (u == 0x2010 || u == 0x2011 || u == 0x2212) return '-';
    if (u < 0x80) return u > ' ' && u < 0x7F && !strchr("\"<>\\^`{|}", (int)u) ? u : 0;
    return u != 0xFFFD && kv_uni_es_letra(u) && !kv_uni_es_cjk(u) && !kv_uni_es_hangul(u) ? u : 0;
}

/* ==================== De una línea a otra ==================== */

static bool empieza(const kv_texto *t, int i, const char *s) {
    for (; *s; s++, i++)
        if (i >= t->n || menor(t->cars[i].u) != (uint32_t)*s || (s[1] && (t->cars[i].marcas & KV_CAR_FIN_LINEA))) return false;
    return true;
}

/* Lo que empieza en i, hasta un blanco o el final de la línea. */
typedef enum trozo { PALABRA, CORTA, URL } trozo; /* CORTA: palabra de hasta cuatro letras; URL: no puede ser una palabra */
static trozo clase_trozo(const kv_texto *t, int i) {
    int barras = 0, letras = 0, cifras = 0;
    for (int k = 0; i < t->n && k < MAX_LARGO; i++, k++) {
        const kv_car *c = &t->cars[i];
        bool fin = (c->marcas & KV_CAR_FIN_LINEA) != 0;
        uint32_t u = en_direccion(c->u), v = i + 1 < t->n && !fin ? en_direccion(c[1].u) : 0;
        if (!u) break;
        letras += latina(u);
        cifras += cifra(u);
        barras += u == '/';
        if (strchr("_=?&%#~", (int)(u < 0x80 ? u : 'a')) || (cifras && (letras || barras)) || barras > 1) return URL;
        if (u == '.' && letras && (alnum(v) || v == '/')) return URL;
        if (fin) break;
    }
    return letras <= 4 && !cifras ? CORTA : PALABRA;
}

/* ¿Llega la línea al margen derecho? Se mira en las de alrededor: en el bloque puede haber un título más ancho. */
static bool llena(const kv_texto *t, const kv_linea *l) {
    float der = l->u1;
    for (int k = -4; k <= 4; k++) {
        const kv_linea *q = l + k;
        if (q >= t->lineas && q < t->lineas + t->n_lineas && q->bloque == l->bloque && q->u0 < l->u1) der = fmaxf(der, q->u1);
    }
    return l->u1 > der - 0.15f * (der - l->u0);
}

/* cars[i] acaba una línea dentro de una dirección: ¿sigue en la siguiente? `completa`: lo que va ya vale por sí solo. */
static bool sigue_abajo(const kv_texto *t, int i, bool completa) {
    if (i + 1 >= t->n) return false;
    const kv_linea *l = kv_texto_linea_de(t, i);
    if (l + 1 >= t->lineas + t->n_lineas || l[1].bloque != l->bloque) return false;
    uint32_t u = en_direccion(t->cars[i].u), v = en_direccion(t->cars[i + 1].u);
    if (!v || empieza(t, i + 1, "http://") || empieza(t, i + 1, "https://") || empieza(t, i + 1, "www.")) return false;
    if (!completa && alnum(v) && !alnum(u)) return true; /* «www.» */
    if (!llena(t, l)) return false; /* se acabó antes del margen: no la ha partido nadie */
    if (strchr("-_=?&%#~+", (int)(u < 0x80 ? u : 'a'))) return true;
    uint32_t w = i + 2 < t->n && !(t->cars[i + 1].marcas & KV_CAR_FIN_LINEA) ? en_direccion(t->cars[i + 2].u) : 0;
    if (strchr("/?#&=_%", (int)(v < 0x80 ? v : 'a')) || (v == '.' && alnum(w))) return true;
    trozo q = clase_trozo(t, i + 1);
    return q == URL || (!completa && alnum(v)) || (u == '/' && q == PALABRA && alnum(v) && menor(v) == v);
}

/* ==================== Una dirección ==================== */

typedef struct tramo { int desde, hasta; } tramo; /* caracteres [desde, hasta) */

/* ¿Hay un servidor en [a, b)? Dos etiquetas al menos, o una con puerto o ruta detrás si no es `estricto`. */
static bool servidor(const kv_texto *t, int a, int b, bool estricto) {
    bool ok = false;
    int i = a;
    if (a >= b || !(alnum(t->cars[a].u) || (t->cars[a].u >= 0x80 && en_direccion(t->cars[a].u)))) return a < b && t->cars[a].u == '[';
    for (; i < b && !strchr("/?#:", (int)(t->cars[i].u < 0x80 ? t->cars[i].u : 'a')); i++)
        if (t->cars[i].u == '.' && i + 1 < b && en_direccion(t->cars[i + 1].u) && (alnum(t->cars[i + 1].u) || t->cars[i + 1].u >= 0x80)) ok = true;
    return ok || (!estricto && i < b);
}

/* Quita del final la puntuación de la frase y los cierres que no se han abierto dentro. */
static int podar(const kv_texto *t, int a, int b) {
    while (b > a) {
        uint32_t u = t->cars[b - 1].u, abre = u == ')' ? '(' : u == ']' ? '[' : 0;
        if (abre) {
            int saldo = 0;
            for (int i = a; i < b; i++) saldo += t->cars[i].u == abre ? 1 : t->cars[i].u == u ? -1 : 0;
            if (saldo >= 0) break;
        } else if (!(u < 0x80 && strchr(".,;:!?'*([", (int)u)) && u != 0xAD && !(kv_uni_es_guion(u) && (t->cars[b - 1].marcas & KV_CAR_FIN_LINEA))) {
            break;
        }
        b--;
    }
    return b;
}

/* Dirección que empieza en i con `prefijo` caracteres de «http://» o de «www.»; false si no vale. *sigue: por dónde seguir
 * mirando. */
static bool direccion(const kv_texto *t, int i, int prefijo, bool www, tramo *r, int *sigue) {
    int j = i + prefijo, lineas = 1;
    *sigue = j;
    if ((t->cars[j - 1].marcas & KV_CAR_FIN_LINEA) && !sigue_abajo(t, j - 1, false)) return false;
    for (; j < t->n && j - i < MAX_LARGO; j++) {
        if (t->cars[j].u != 0xAD && !en_direccion(t->cars[j].u)) break;
        if (!(t->cars[j].marcas & KV_CAR_FIN_LINEA)) continue;
        if (lineas++ >= MAX_LINEAS || !sigue_abajo(t, j, servidor(t, i + prefijo, j + 1, true))) {
            j++;
            break;
        }
    }
    *sigue = j;
    *r = (tramo){i, podar(t, i, j)};
    if (r->hasta <= i + prefijo) return false;
    return servidor(t, i + prefijo, r->hasta, www);
}

/* Correo alrededor de la arroba i. */
static bool correo(const kv_texto *t, int i, int minimo, tramo *r) {
    const kv_car *c = t->cars;
    int a = i, b = i + 1, punto = -1;
    while (a > minimo && i - a < 128) {
        uint32_t u = en_direccion(c[a - 1].u);
        if (!alnum(u) && !(u && strchr("._%+-", (int)(u < 0x80 ? u : 'a')))) break;
        if ((c[a - 1].marcas & KV_CAR_FIN_LINEA) && !(a == i && sigue_abajo(t, a - 1, false))) break;
        a--;
    }
    while (a < i && !alnum(c[a].u)) a++;
    if (a == i || (a > minimo && strchr("/@\\", (int)(c[a - 1].u < 0x80 ? c[a - 1].u : 'a')) /* \pgf@x: una macro de TeX */ && !(c[a - 1].marcas & KV_CAR_FIN_LINEA))) return false;
    if ((c[i].marcas & KV_CAR_FIN_LINEA) && !sigue_abajo(t, i, false)) return false;
    for (; b < t->n && b - i < 256; b++) {
        uint32_t u = en_direccion(c[b].u);
        if (!alnum(u) && u != '-' && !(u == '.' && c[b - 1].u != '.')) break;
        if (u == '.') punto = b;
        if ((c[b].marcas & KV_CAR_FIN_LINEA) && !((u == '-' || u == '.') && punto != b && sigue_abajo(t, b, true)) &&
            !(u == '.' && !servidor(t, i + 1, b, true) && sigue_abajo(t, b, false))) {
            b++;
            break;
        }
    }
    while (b > i + 1 && !alnum(c[b - 1].u)) b--;
    if (!servidor(t, i + 1, b, true)) return false;
    int k = b; /* el dominio superior: dos letras o más */
    while (k > i && latina(c[k - 1].u)) k--;
    if (b - k < 2 || c[k - 1].u != '.') return false;
    for (int j = k + 2; j < b; j++) /* «.com» o «.COM», pero no «.The» */
        if ((c[j].u >= 'a') != (c[k + 1].u >= 'a')) return false;
    if (c[k].u < 'a' && c[k + 1].u >= 'a') return false;
    *r = (tramo){a, b};
    return true;
}

/* ==================== La página ==================== */

static char *uri_de(const kv_texto *t, tramo r, const char *delante) {
    kv_buf b = {0};
    bool web = delante[0] != 'm';
    kv_buf_f(&b, "%s", delante);
    for (int i = r.desde; i < r.hasta; i++) {
        uint32_t u = en_direccion(t->cars[i].u);
        if (!u) continue; /* guion opcional */
        char s[4];
        int n = kv_uni_a_utf8(u, s);
        if (n == 1) kv_buf_car(&b, web && i < r.desde + 4 ? menor(u) : u); /* «WWW.», «Http» */
        else for (int k = 0; k < n; k++) kv_buf_f(&b, "%%%02X", (uint8_t)s[k]);
    }
    char *s = kv_buf_fin(&b), *u = s ? kv_uri((const uint8_t *)s, strlen(s), NULL) : NULL;
    free(s);
    return u;
}

/* ¿Tapa alguno de los enlaces del PDF una parte apreciable de la caja? */
static bool tapada(const kv_rect *r, const kv_enlace *ya, int n) {
    float area = (r->x1 - r->x0) * (r->y1 - r->y0);
    for (int i = 0; i < n; i++) {
        const kv_rect *q = &ya[i].caja;
        float w = fminf(r->x1, q->x1) - fmaxf(r->x0, q->x0), h = fminf(r->y1, q->y1) - fmaxf(r->y0, q->y0);
        if (w > 0 && h > 0 && w * h > 0.2f * fminf(area, (q->x1 - q->x0) * (q->y1 - q->y0))) return true;
    }
    return false;
}

typedef struct lista { kv_enlace *v; int n, cap; } lista;

static void poner(lista *l, const kv_texto *t, tramo r, const char *delante, const kv_enlace *ya, int n_ya) {
    kv_cuad q[MAX_LINEAS + 1];
    kv_rect c[MAX_LINEAS + 1];
    int n = kv_texto_cajas(t, r.desde, r.hasta, q, MAX_LINEAS + 1);
    if (n > MAX_LINEAS + 1) n = MAX_LINEAS + 1;
    for (int i = 0; i < n; i++) {
        c[i] = (kv_rect){INFINITY, INFINITY, -INFINITY, -INFINITY};
        for (int k = 0; k < 4; k++) {
            c[i].x0 = fminf(c[i].x0, q[i].x[k]);
            c[i].y0 = fminf(c[i].y0, q[i].y[k]);
            c[i].x1 = fmaxf(c[i].x1, q[i].x[k]);
            c[i].y1 = fmaxf(c[i].y1, q[i].y[k]);
        }
        if (tapada(&c[i], ya, n_ya)) return;
    }
    char *uri = uri_de(t, r, delante);
    for (int i = 0; uri && i < n; i++) {
        if (l->n == l->cap) {
            int cap = l->cap ? l->cap * 2 : 8;
            kv_enlace *v = realloc(l->v, (size_t)cap * sizeof(*v));
            if (!v) break;
            l->v = v;
            l->cap = cap;
        }
        char *copia = strdup(uri);
        if (!copia) break;
        l->v[l->n++] = (kv_enlace){c[i], {.pagina = -1, .x = NAN, .y = NAN}, copia};
    }
    free(uri);
}

int kv_texto_enlaces(const kv_texto *t, const kv_enlace *ya, int n_ya, kv_enlace **salida) {
    if (!salida) return 0;
    *salida = NULL;
    if (!t) return 0;
    lista l = {0};
    int libre = 0, cuantos = 0; /* libre: hasta dónde está ya en un enlace */
    for (int i = 0; i < t->n && cuantos < MAX_ENLACES; i++) {
        uint32_t u = t->cars[i].u;
        tramo r;
        if (u == '@') {
            if (!correo(t, i, libre, &r)) continue;
            poner(&l, t, r, "mailto:", ya, n_ya);
            libre = r.hasta;
            i = r.hasta - 1;
            cuantos++;
            continue;
        }
        if (u != 'h' && u != 'w' && u != 'H' && u != 'W') continue;
        if (i > libre && !(t->cars[i - 1].marcas & KV_CAR_FIN_LINEA) && kv_uni_es_letra(t->cars[i - 1].u) && !kv_uni_es_cjk(t->cars[i - 1].u)) continue;
        bool www = empieza(t, i, "www.");
        int prefijo = www ? 4 : empieza(t, i, "http://") ? 7 : empieza(t, i, "https://") ? 8 : 0, sigue;
        if (!prefijo) continue;
        bool vale = direccion(t, i, prefijo, www, &r, &sigue);
        if (vale) {
            poner(&l, t, r, www ? "http://" : "", ya, n_ya);
            cuantos++;
            sigue = r.hasta;
        }
        libre = sigue;
        i = sigue - 1;
    }
    *salida = l.v;
    return l.n;
}
