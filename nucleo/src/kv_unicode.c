/* SPDX-License-Identifier: AGPL-3.0-only */
#include "kv_unicode.h"

#include <stddef.h>

#include "kv.h"

#include "kv_unicode_tablas.inc"

#define N_DE(t) ((int)(sizeof(t) / sizeof((t)[0])))

uint32_t kv_uni_minuscula(uint32_t u) {
    if (u < 0x80) return u - 0x41u < 26u ? u + 32u : u;
    int lo = 0, hi = N_DE(kvu_minusculas) - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (u < kvu_minusculas[m].a) hi = m - 1;
        else if (u > kvu_minusculas[m].b) lo = m + 1;
        else return (u - kvu_minusculas[m].a) % kvu_minusculas[m].paso == 0 ? (uint32_t)((int32_t)u + kvu_minusculas[m].dif) : u;
    }
    return u;
}

int kv_uni_descomponer(uint32_t u, uint32_t t[4]) {
    uint32_t marcas[4];
    int n = 0;
    while (u >= 0xC0 && u < 0xFB00 && n < 3) { /* cada paso separa la última marca */
        int lo = 0, hi = N_DE(kvu_descomposicion) - 1, r = -1;
        while (lo <= hi) {
            int m = (lo + hi) / 2;
            if (u < kvu_descomposicion[m].u) hi = m - 1;
            else if (u > kvu_descomposicion[m].u) lo = m + 1;
            else { r = m; break; }
        }
        if (r < 0) break;
        u = kvu_descomposicion[r].base;
        if (kvu_descomposicion[r].marca) marcas[n++] = kvu_descomposicion[r].marca;
    }
    t[0] = u;
    for (int i = 0; i < n; i++) t[1 + i] = marcas[n - 1 - i];
    return n + 1;
}

uint32_t kv_uni_componer(uint32_t base, uint32_t marca) {
    if (base > 0xFFFF || !marca) return 0;
    for (int i = 0; i < N_DE(kvu_descomposicion); i++)
        if (kvu_descomposicion[i].base == base && kvu_descomposicion[i].marca == marca) return kvu_descomposicion[i].u;
    return 0;
}

int kv_uni_compat(uint32_t u, uint32_t t[4]) {
    t[0] = u;
    if (u < 0xFB00 || u > 0xFFEF) return 1;
    if (u >= 0xFF01 && u <= 0xFF5E) { /* anchura completa */
        t[0] = u - 0xFEE0;
        return 1;
    }
    int lo = 0, hi = N_DE(kvu_compat) - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (u < kvu_compat[m].u) hi = m - 1;
        else if (u > kvu_compat[m].u) lo = m + 1;
        else {
            int n = 0;
            while (n < 4 && kvu_compat[m].t[n]) {
                t[n] = kvu_compat[m].t[n];
                n++;
            }
            return n;
        }
    }
    return 1;
}

bool kv_uni_es_marca(uint32_t u) {
    if (u < 0x300) return false;
    int lo = 0, hi = N_DE(kvu_marcas) - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (u < kvu_marcas[m].a) hi = m - 1;
        else if (u > kvu_marcas[m].b) lo = m + 1;
        else return true;
    }
    return false;
}

bool kv_uni_es_letra(uint32_t u) {
    if (u < 0x80) return (u | 32u) - 0x61u < 26u || u - 0x30u < 10u;
    int lo = 0, hi = N_DE(kvu_letras) - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (u < kvu_letras[m].a) hi = m - 1;
        else if (u > kvu_letras[m].b) lo = m + 1;
        else return true;
    }
    return false;
}

bool kv_uni_es_espacio(uint32_t u) {
    return u == 0x20 || (u >= 9 && u <= 13) || u == 0xA0 || u == 0x1680 || (u >= 0x2000 && u <= 0x200A) || u == 0x2028 ||
           u == 0x2029 || u == 0x202F || u == 0x205F || u == 0x3000;
}

bool kv_uni_es_rtl(uint32_t u) {
    if (u < 0x590) return false;
    if (u <= 0x8FF) return !(u >= 0x660 && u <= 0x669) && !(u >= 0x6F0 && u <= 0x6F9) && !(u >= 0x300 && kv_uni_es_marca(u));
    return (u >= 0xFB1D && u <= 0xFDFF) || (u >= 0xFE70 && u <= 0xFEFE) || (u >= 0x10800 && u <= 0x10FFF) ||
           (u >= 0x1E800 && u <= 0x1EFFF);
}

bool kv_uni_es_cjk(uint32_t u) {
    return (u >= 0x2E80 && u <= 0x9FFF && u != 0x3000) || (u >= 0xF900 && u <= 0xFAFF) || (u >= 0xFF01 && u <= 0xFF9F) ||
           (u >= 0x20000 && u <= 0x3FFFF);
}

bool kv_uni_es_hangul(uint32_t u) { return u >= 0xAC00 && u <= 0xD7A3; }

bool kv_uni_es_guion(uint32_t u) { return u == 0x2D || u == 0xAD || u == 0x2010 || u == 0x2011; }

uint32_t kv_uni_marca_de_acento(uint32_t u) {
    switch (u) {
    case 0x60: return 0x300;
    case 0xB4: case 0x2CA: return 0x301;
    case 0x5E: case 0x2C6: return 0x302;
    case 0x7E: case 0x2DC: return 0x303;
    case 0xAF: case 0x2C9: return 0x304;
    case 0x2D8: return 0x306;
    case 0x2D9: return 0x307;
    case 0xA8: return 0x308;
    case 0x2DA: case 0xB0: return 0x30A;
    case 0x2DD: return 0x30B;
    case 0x2C7: return 0x30C;
    case 0xB8: return 0x327;
    case 0x2DB: return 0x328;
    default: return u >= 0x300 && u <= 0x345 ? u : 0;
    }
}

uint32_t kv_uni_symbol(int codigo) { return kvu_symbol[codigo & 255]; }
uint32_t kv_uni_zapf(int codigo) { return kvu_zapf[codigo & 255]; }
uint32_t kv_uni_zapf_nombre(int numero) {
    for (int c = 33; c < 255 && numero > 0; c++)
        if (kvu_zapf_nombre[c] == numero) return kvu_zapf[c];
    return 0;
}

int kv_uni_a_utf8(uint32_t u, char t[4]) {
    if (u > 0x10FFFF || (u >= 0xD800 && u < 0xE000)) u = 0xFFFD;
    if (u < 0x80) { t[0] = (char)u; return 1; }
    if (u < 0x800) { t[0] = (char)(0xC0 | u >> 6); t[1] = (char)(0x80 | (u & 63)); return 2; }
    if (u < 0x10000) {
        t[0] = (char)(0xE0 | u >> 12);
        t[1] = (char)(0x80 | (u >> 6 & 63));
        t[2] = (char)(0x80 | (u & 63));
        return 3;
    }
    t[0] = (char)(0xF0 | u >> 18);
    t[1] = (char)(0x80 | (u >> 12 & 63));
    t[2] = (char)(0x80 | (u >> 6 & 63));
    t[3] = (char)(0x80 | (u & 63));
    return 4;
}

int kv_uni_de_utf8(const char *s, size_t n, uint32_t *u) {
    const uint8_t *b = (const uint8_t *)s;
    static const uint32_t minimo[5] = {0, 0, 0x80, 0x800, 0x10000};
    int k = b[0] < 0x80 ? 1 : b[0] >= 0xC2 && b[0] < 0xE0 ? 2 : (b[0] & 0xF0) == 0xE0 ? 3 : b[0] >= 0xF0 && b[0] < 0xF5 ? 4 : 0;
    *u = 0xFFFD;
    if (k == 0 || (size_t)k > n) return 1;
    uint32_t v = k == 1 ? b[0] : (uint32_t)(b[0] & (0x7F >> k));
    for (int i = 1; i < k; i++) {
        if ((b[i] & 0xC0) != 0x80) return 1;
        v = v << 6 | (b[i] & 63u);
    }
    if (v < minimo[k] || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000)) return 1;
    *u = v;
    return k;
}
