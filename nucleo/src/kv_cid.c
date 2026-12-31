/* SPDX-License-Identifier: AGPL-3.0-only */
/* El formato de las tablas está explicado en nucleo/herramientas/generar_cid.py. */
#include "kv_cid.h"

#include <string.h>

enum { BLOQUE = 64, NADA = 18, PLANO = 19, SECUENCIA = 0xE000 };

typedef struct coleccion {
    const char *nombre;
    const uint8_t *datos;
    const uint16_t *indice, *sec, *donde;
    uint32_t n;
    uint8_t cuenta[20], orden[20]; /* código de Huffman canónico: cuántos hay de cada largo, y los símbolos por orden */
} coleccion;

typedef struct cmap_fijo { const char *nombre; int8_t coleccion, base; uint16_t pos; } cmap_fijo;

#define N(t) ((int)(sizeof(t) / sizeof((t)[0])))

#ifdef KV_CID_TABLAS
/* En la web, 140 KB que casi ningún documento necesita. No van dentro del programa: su sitio está a cero hasta que se lee su
 * fichero, la primera vez que hacen falta. */
#include <stdio.h>
#include KV_CID_TABLAS
static bool traer(int i) { /* una colección, o tras ellas los CMap */
    static uint8_t *const sitio[] = {cid_Japan1, cid_GB1, cid_CNS1, cid_Korea1, cmap_datos};
    static const size_t largo[] = {sizeof(cid_Japan1), sizeof(cid_GB1), sizeof(cid_CNS1), sizeof(cid_Korea1), sizeof(cmap_datos)};
    static bool esta[N(sitio)];
    char ruta[32];
    if (esta[i]) return true;
    snprintf(ruta, sizeof(ruta), "/letras/cid-%d.bin", i);
    FILE *f = fopen(ruta, "rb");
    if (!f) return false;
    esta[i] = fread(sitio[i], 1, largo[i], f) == largo[i];
    fclose(f);
    return esta[i];
}
#else
#include "kv_cid_tablas.inc"
#define traer(i) true
#endif

int kv_cid_coleccion(const char *orden, size_t n) {
    for (int i = 0; i < N(colecciones); i++)
        if (strlen(colecciones[i].nombre) == n && memcmp(colecciones[i].nombre, orden, n) == 0) return i;
    return -1;
}

static uint32_t un_bit(const uint8_t *d, uint32_t *pos) {
    uint32_t b = d[*pos >> 3] >> (7 - (*pos & 7)) & 1;
    ++*pos;
    return b;
}

static int simbolo(const coleccion *c, uint32_t *pos) {
    uint32_t cod = 0, primero = 0, antes = 0;
    for (int largo = 1; largo < 20; largo++) {
        cod = cod << 1 | un_bit(c->datos, pos);
        primero <<= 1;
        if (cod - primero < c->cuenta[largo]) return c->orden[antes + cod - primero];
        antes += c->cuenta[largo];
        primero += c->cuenta[largo];
    }
    return NADA; /* no llega: el código es completo */
}

int kv_cid_unicode(int col, uint32_t cid, uint32_t u[KV_CID_VARIOS]) {
    if (col < 0 || col >= N(colecciones) || cid >= colecciones[col].n || !traer(col)) return 0;
    const coleccion *c = &colecciones[col];
    uint32_t pos = (uint32_t)c->indice[cid / BLOQUE] * 8, v[2] = {0, 0x20000};
    int plano = 0;
    for (uint32_t i = cid % BLOQUE;; i--) {
        int s = simbolo(c, &pos);
        if (s == PLANO) {
            plano ^= 1;
            s = simbolo(c, &pos);
        }
        if (s != NADA) {
            uint32_t d = 0;
            if (s > 0) {
                uint32_t signo = un_bit(c->datos, &pos);
                d = 1;
                for (int k = 1; k < s; k++) d = d << 1 | un_bit(c->datos, &pos);
                if (signo) d = 0u - d;
            }
            v[plano] += d + 1;
        }
        if (i > 0) continue;
        if (s == NADA) return 0;
        break;
    }
    uint32_t r = v[plano];
    if (r < SECUENCIA || r >= 0xF900) {
        u[0] = r;
        return r != 0;
    }
    int n = 0;
    for (int k = c->donde[r - SECUENCIA]; k < c->donde[r - SECUENCIA + 1] && n < KV_CID_VARIOS; k++) u[n++] = c->sec[k];
    return n;
}

int kv_cmap_de(const char *nombre) {
    size_t n = strlen(nombre);
    if (n == 0 || (nombre[n - 1] != 'H' && nombre[n - 1] != 'V')) return -1;
    if (n == 1) nombre = "H"; /* V es H con otras formas, que son los mismos caracteres */
    else if (nombre[n - 2] != '-') return -1;
    else n -= 2;
    for (int i = 0; i < N(cmaps); i++)
        if (strlen(cmaps[i].nombre) == n && memcmp(cmaps[i].nombre, nombre, n) == 0) return traer(N(colecciones)) ? i : -1;
    return -1;
}

int kv_cmap_coleccion(int cmap) { return cmaps[cmap].coleccion; }
int kv_cmap_base(int cmap) { return cmaps[cmap].base; }

static uint32_t siete(const uint8_t **p) {
    uint32_t v = 0;
    uint8_t b;
    do {
        b = *(*p)++;
        v = v << 7 | (b & 127);
    } while (b & 128);
    return v;
}

static uint32_t cuatro(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int kv_cmap_abrir(kv_cmap_lector *l, int cmap, kv_cmap_espacio e[8]) {
    const uint8_t *p = cmap_datos + cmaps[cmap].pos;
    int n = *p++;
    for (int i = 0; i < n; i++, p += 9)
        if (i < 8) e[i] = (kv_cmap_espacio){cuatro(p + 1), cuatro(p + 5), p[0]};
    l->quedan = siete(&p);
    l->p = p;
    l->fin = l->cid = 0;
    return n < 8 ? n : 8;
}

bool kv_cmap_rango(kv_cmap_lector *l, uint32_t *a, uint32_t *b, uint32_t *cid) {
    if (l->quedan == 0) return false;
    l->quedan--;
    *a = l->fin + siete(&l->p);
    *b = l->fin = *a + siete(&l->p);
    uint32_t z = siete(&l->p);
    *cid = l->cid + (z & 1 ? 0u - (z + 1) / 2 : z / 2);
    l->cid = *cid + (*b - *a);
    return true;
}
