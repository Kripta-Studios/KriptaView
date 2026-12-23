/* SPDX-License-Identifier: AGPL-3.0-only */
#include "kv_cripto.h"

#include <string.h>

/* ==================== Resúmenes (FIPS 180-4) ==================== */

/* SHA-256 usa la mitad alta de las 64 primeras. */
static const uint64_t K[80] = {
    0x428a2f98d728ae22u, 0x7137449123ef65cdu, 0xb5c0fbcfec4d3b2fu, 0xe9b5dba58189dbbcu,
    0x3956c25bf348b538u, 0x59f111f1b605d019u, 0x923f82a4af194f9bu, 0xab1c5ed5da6d8118u,
    0xd807aa98a3030242u, 0x12835b0145706fbeu, 0x243185be4ee4b28cu, 0x550c7dc3d5ffb4e2u,
    0x72be5d74f27b896fu, 0x80deb1fe3b1696b1u, 0x9bdc06a725c71235u, 0xc19bf174cf692694u,
    0xe49b69c19ef14ad2u, 0xefbe4786384f25e3u, 0x0fc19dc68b8cd5b5u, 0x240ca1cc77ac9c65u,
    0x2de92c6f592b0275u, 0x4a7484aa6ea6e483u, 0x5cb0a9dcbd41fbd4u, 0x76f988da831153b5u,
    0x983e5152ee66dfabu, 0xa831c66d2db43210u, 0xb00327c898fb213fu, 0xbf597fc7beef0ee4u,
    0xc6e00bf33da88fc2u, 0xd5a79147930aa725u, 0x06ca6351e003826fu, 0x142929670a0e6e70u,
    0x27b70a8546d22ffcu, 0x2e1b21385c26c926u, 0x4d2c6dfc5ac42aedu, 0x53380d139d95b3dfu,
    0x650a73548baf63deu, 0x766a0abb3c77b2a8u, 0x81c2c92e47edaee6u, 0x92722c851482353bu,
    0xa2bfe8a14cf10364u, 0xa81a664bbc423001u, 0xc24b8b70d0f89791u, 0xc76c51a30654be30u,
    0xd192e819d6ef5218u, 0xd69906245565a910u, 0xf40e35855771202au, 0x106aa07032bbd1b8u,
    0x19a4c116b8d2d0c8u, 0x1e376c085141ab53u, 0x2748774cdf8eeb99u, 0x34b0bcb5e19b48a8u,
    0x391c0cb3c5c95a63u, 0x4ed8aa4ae3418acbu, 0x5b9cca4f7763e373u, 0x682e6ff3d6b2b8a3u,
    0x748f82ee5defb2fcu, 0x78a5636f43172f60u, 0x84c87814a1f0ab72u, 0x8cc702081a6439ecu,
    0x90befffa23631e28u, 0xa4506cebde82bde9u, 0xbef9a3f7b2c67915u, 0xc67178f2e372532bu,
    0xca273eceea26619cu, 0xd186b8c721c0c207u, 0xeada7dd6cde0eb1eu, 0xf57d4f7fee6ed178u,
    0x06f067aa72176fbau, 0x0a637dc5a2c898a6u, 0x113f9804bef90daeu, 0x1b710b35131c471bu,
    0x28db77f523047d84u, 0x32caab7b40c72493u, 0x3c9ebe0a15c9bebcu, 0x431d67c49c100d4cu,
    0x4cc5d4becb3e42b6u, 0x597f299cfc657e2au, 0x5fcb6fab3ad6faecu, 0x6c44198c4a475817u,
};

static uint32_t rd(uint32_t x, int n) { return x >> n | x << (32 - n); }
static uint64_t rq(uint64_t x, int n) { return x >> n | x << (64 - n); }
static uint32_t lee4(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void bloque_sha1(uint64_t h[8], const uint8_t *p) {
    uint32_t w[80], v[5];
    for (int i = 0; i < 16; i++) w[i] = lee4(p + 4 * i);
    for (int i = 16; i < 80; i++) w[i] = rd(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 31);
    for (int i = 0; i < 5; i++) v[i] = (uint32_t)h[i];
    for (int i = 0; i < 80; i++) {
        uint32_t f = i < 20 ? ((v[1] & v[2]) | (~v[1] & v[3])) + 0x5a827999u
                   : i < 40 ? (v[1] ^ v[2] ^ v[3]) + 0x6ed9eba1u
                   : i < 60 ? ((v[1] & v[2]) | (v[1] & v[3]) | (v[2] & v[3])) + 0x8f1bbcdcu
                            : (v[1] ^ v[2] ^ v[3]) + 0xca62c1d6u;
        uint32_t t = rd(v[0], 27) + f + v[4] + w[i];
        v[4] = v[3];
        v[3] = v[2];
        v[2] = rd(v[1], 2);
        v[1] = v[0];
        v[0] = t;
    }
    for (int i = 0; i < 5; i++) h[i] = (uint32_t)(h[i] + v[i]);
}

static void bloque_sha256(uint64_t h[8], const uint8_t *p) {
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = lee4(p + 4 * i);
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + w[i - 7] + (rd(w[i - 15], 7) ^ rd(w[i - 15], 18) ^ w[i - 15] >> 3) + (rd(w[i - 2], 17) ^ rd(w[i - 2], 19) ^ w[i - 2] >> 10);
    for (int i = 0; i < 8; i++) v[i] = (uint32_t)h[i];
    for (int i = 0; i < 64; i++) {
        uint32_t a = v[0], e = v[4];
        uint32_t t = v[7] + (rd(e, 6) ^ rd(e, 11) ^ rd(e, 25)) + ((e & v[5]) ^ (~e & v[6])) + (uint32_t)(K[i] >> 32) + w[i];
        uint32_t u = (rd(a, 2) ^ rd(a, 13) ^ rd(a, 22)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(*v));
        v[4] += t;
        v[0] = t + u;
    }
    for (int i = 0; i < 8; i++) h[i] = (uint32_t)(h[i] + v[i]);
}

static void bloque_sha512(uint64_t h[8], const uint8_t *p) {
    uint64_t w[80], v[8];
    for (int i = 0; i < 16; i++) w[i] = (uint64_t)lee4(p + 8 * i) << 32 | lee4(p + 8 * i + 4);
    for (int i = 16; i < 80; i++)
        w[i] = w[i - 16] + w[i - 7] + (rq(w[i - 15], 1) ^ rq(w[i - 15], 8) ^ w[i - 15] >> 7) + (rq(w[i - 2], 19) ^ rq(w[i - 2], 61) ^ w[i - 2] >> 6);
    memcpy(v, h, sizeof(v));
    for (int i = 0; i < 80; i++) {
        uint64_t a = v[0], e = v[4];
        uint64_t t = v[7] + (rq(e, 14) ^ rq(e, 18) ^ rq(e, 41)) + ((e & v[5]) ^ (~e & v[6])) + K[i] + w[i];
        uint64_t u = (rq(a, 28) ^ rq(a, 34) ^ rq(a, 39)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(*v));
        v[4] += t;
        v[0] = t + u;
    }
    for (int i = 0; i < 8; i++) h[i] += v[i];
}

static size_t n_bloque(kv_resumen r) { return r >= KV_SHA384 ? 128 : 64; }
static size_t n_resumen(kv_resumen r) { return r == KV_SHA1 ? 20 : r == KV_SHA256 ? 32 : r == KV_SHA384 ? 48 : r == KV_SHA512 ? 64 : 0; }

static void bloque(kv_hash *c, const uint8_t *p) {
    if (c->r == KV_SHA1) bloque_sha1(c->h, p);
    else if (c->r == KV_SHA256) bloque_sha256(c->h, p);
    else bloque_sha512(c->h, p);
}

void kv_hash_ini(kv_hash *c, kv_resumen r) {
    static const uint64_t ini[][8] = {
        [KV_SHA1] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u, 0, 0, 0},
        [KV_SHA384] = {0xcbbb9d5dc1059ed8u, 0x629a292a367cd507u, 0x9159015a3070dd17u, 0x152fecd8f70e5939u,
                       0x67332667ffc00b31u, 0x8eb44a8768581511u, 0xdb0c2e0d64f98fa7u, 0x47b5481dbefa4fa4u},
        [KV_SHA512] = {0x6a09e667f3bcc908u, 0xbb67ae8584caa73bu, 0x3c6ef372fe94f82bu, 0xa54ff53a5f1d36f1u,
                       0x510e527fade682d1u, 0x9b05688c2b3e6c1fu, 0x1f83d9abfb41bd6bu, 0x5be0cd19137e2179u},
    };
    memset(c, 0, sizeof(*c));
    c->r = r;
    memcpy(c->h, ini[r == KV_SHA256 ? KV_SHA512 : r], sizeof(c->h));
    for (int i = 0; r == KV_SHA256 && i < 8; i++) c->h[i] >>= 32;
}

void kv_hash_mas(kv_hash *c, const void *datos, size_t n) {
    const uint8_t *p = datos;
    size_t t = n_bloque(c->r);
    if (n == 0) return;
    c->total += n;
    if (c->n > 0) {
        size_t k = t - c->n < n ? t - c->n : n;
        memcpy(c->b + c->n, p, k);
        c->n += k;
        p += k;
        n -= k;
        if (c->n < t) return;
        bloque(c, c->b);
        c->n = 0;
    }
    for (; n >= t; p += t, n -= t) bloque(c, p);
    memcpy(c->b, p, n);
    c->n = n;
}

size_t kv_hash_fin(kv_hash *c, uint8_t sale[KV_RESUMEN_MAX]) {
    static const uint8_t relleno[128] = {0x80};
    size_t t = n_bloque(c->r), l = t / 8, n = n_resumen(c->r), ancho = t / 16;
    uint64_t bits = c->total * 8;
    uint8_t largo[16] = {0};
    for (int i = 0; i < 8; i++) largo[l - 1 - (size_t)i] = (uint8_t)(bits >> 8 * i);
    kv_hash_mas(c, relleno, c->n < t - l ? t - l - c->n : 2 * t - l - c->n);
    kv_hash_mas(c, largo, l);
    for (size_t i = 0; i < n; i++) sale[i] = (uint8_t)(c->h[i / ancho] >> 8 * (ancho - 1 - i % ancho));
    return n;
}

/* ==================== Números grandes ==================== */

enum { PALABRAS = 256 }; /* 8192 bits */

/* Aritmética de Montgomery con R = 2^(32 k). */
typedef struct modulo { uint32_t n[PALABRAS], r2[PALABRAS], inv; int k; } modulo;

static kv_bytes sin_ceros(kv_bytes x) {
    for (; x.n > 0 && *x.p == 0; x.n--) x.p++;
    return x;
}

int kv_bits(kv_bytes x) {
    x = sin_ceros(x);
    int b = 0;
    while (x.n > 0 && x.n < 1u << 24 && *x.p >> b) b++;
    return x.n > 0 ? (int)(x.n - 1) * 8 + b : 0;
}

static bool leer(uint32_t *a, int k, kv_bytes x) {
    x = sin_ceros(x);
    if (x.n > (size_t)k * 4) return false;
    memset(a, 0, (size_t)k * 4);
    for (size_t i = 0; i < x.n; i++) a[i / 4] |= (uint32_t)x.p[x.n - 1 - i] << 8 * (i % 4);
    return true;
}

static void escribir(const uint32_t *a, uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) p[n - 1 - i] = (uint8_t)(a[i / 4] >> 8 * (i % 4));
}

static int comparar(const uint32_t *a, const uint32_t *b, int k) {
    while (k-- > 0)
        if (a[k] != b[k]) return a[k] < b[k] ? -1 : 1;
    return 0;
}

static bool es_cero(const uint32_t *a, int k) {
    while (k-- > 0)
        if (a[k]) return false;
    return true;
}

static uint32_t restar(uint32_t *a, const uint32_t *b, int k) {
    uint64_t debe = 0;
    for (int i = 0; i < k; i++) {
        uint64_t x = (uint64_t)a[i] - b[i] - debe;
        a[i] = (uint32_t)x;
        debe = x >> 63;
    }
    return (uint32_t)debe;
}

static void mod_mas(uint32_t *r, const uint32_t *a, const uint32_t *b, const modulo *m) {
    uint64_t lleva = 0;
    for (int i = 0; i < m->k; i++) {
        lleva += (uint64_t)a[i] + b[i];
        r[i] = (uint32_t)lleva;
        lleva >>= 32;
    }
    if (lleva || comparar(r, m->n, m->k) >= 0) (void)restar(r, m->n, m->k);
}

static void mod_menos(uint32_t *r, const uint32_t *a, const uint32_t *b, const modulo *m) {
    if (r != a) memmove(r, a, (size_t)m->k * 4);
    if (!restar(r, b, m->k)) return;
    uint64_t lleva = 0;
    for (int i = 0; i < m->k; i++) {
        lleva += (uint64_t)r[i] + m->n[i];
        r[i] = (uint32_t)lleva;
        lleva >>= 32;
    }
}

/* a * b / R; basta con que uno de los dos sea menor que el módulo. */
static void mont(uint32_t *r, const uint32_t *a, const uint32_t *b, const modulo *m) {
    uint32_t t[PALABRAS + 2];
    int k = m->k;
    memset(t, 0, (size_t)(k + 2) * 4);
    for (int i = 0; i < k; i++) {
        uint64_t c = 0;
        for (int j = 0; j < k; j++) {
            c += (uint64_t)a[j] * b[i] + t[j];
            t[j] = (uint32_t)c;
            c >>= 32;
        }
        c += t[k];
        t[k] = (uint32_t)c;
        t[k + 1] = (uint32_t)(c >> 32);
        uint32_t q = t[0] * m->inv;
        c = ((uint64_t)q * m->n[0] + t[0]) >> 32;
        for (int j = 1; j < k; j++) {
            c += (uint64_t)q * m->n[j] + t[j];
            t[j - 1] = (uint32_t)c;
            c >>= 32;
        }
        c += t[k];
        t[k - 1] = (uint32_t)c;
        t[k] = t[k + 1] + (uint32_t)(c >> 32);
    }
    if (t[k] || comparar(t, m->n, k) >= 0) (void)restar(t, m->n, k);
    memcpy(r, t, (size_t)k * 4);
}

static bool modulo_ini(modulo *m, kv_bytes x) {
    x = sin_ceros(x);
    if (x.n == 0 || x.n > PALABRAS * 4 || !(x.p[x.n - 1] & 1) || (x.n == 1 && *x.p == 1)) return false;
    m->k = (int)((x.n + 3) / 4);
    (void)leer(m->n, m->k, x);
    uint32_t v = 1;
    for (int i = 0; i < 5; i++) v *= 2 - m->n[0] * v;
    m->inv = -v;
    memset(m->r2, 0, (size_t)m->k * 4);
    m->r2[0] = 1;
    for (int i = 0; i < 64 * m->k; i++) mod_mas(m->r2, m->r2, m->r2, m);
    return true;
}

/* a^e, con `a` y el resultado en forma de Montgomery. `e` no es cero. */
static void potencia(uint32_t *r, const uint32_t *a, const uint32_t *e, int k_e, const modulo *m) {
    uint32_t x[PALABRAS];
    int i = k_e * 32 - 1;
    while (i > 0 && !(e[i / 32] >> i % 32 & 1)) i--;
    memcpy(x, a, (size_t)m->k * 4);
    while (i-- > 0) {
        mont(x, x, x, m);
        if (e[i / 32] >> i % 32 & 1) mont(x, x, a, m);
    }
    memcpy(r, x, (size_t)m->k * 4);
}

static void salir(uint32_t *r, const uint32_t *a, const modulo *m) { /* de la forma de Montgomery */
    uint32_t uno[PALABRAS] = {1};
    mont(r, a, uno, m);
}

/* ==================== RSA (RFC 8017) ==================== */

/* firma^e mod n, en tantos bytes como el módulo. 0 si no se puede. */
static size_t rsa(kv_bytes n, kv_bytes e, kv_bytes firma, uint8_t sale[PALABRAS * 4]) {
    modulo m;
    uint32_t s[PALABRAS], x[2];
    n = sin_ceros(n);
    if (kv_bits(n) < 512 || kv_bits(e) > 64 || kv_bits(e) == 0 || !modulo_ini(&m, n) || !leer(x, 2, e) || !leer(s, m.k, firma) ||
        comparar(s, m.n, m.k) >= 0)
        return 0;
    mont(s, s, m.r2, &m);
    potencia(s, s, x, 2, &m);
    salir(s, s, &m);
    escribir(s, sale, n.n);
    return n.n;
}

bool kv_rsa_pkcs1(kv_bytes n, kv_bytes e, kv_bytes firma, kv_resumen r, const uint8_t *h) {
    static const uint8_t sha1[] = {6, 5, 0x2b, 0x0e, 3, 2, 0x1a}, sha2[] = {6, 9, 0x60, 0x86, 0x48, 1, 0x65, 3, 4, 2, 0};
    uint8_t m[PALABRAS * 4], q[PALABRAS * 4];
    size_t t = rsa(n, e, firma, m), nh = n_resumen(r), no = r == KV_SHA1 ? sizeof(sha1) : sizeof(sha2);
    /* se arma lo que tendría que salir y se compara entero; el NULL de los parámetros puede faltar */
    for (size_t nulo = 0; t > 0 && nh > 0 && nulo <= 2; nulo += 2) {
        size_t info = 2 + 2 + no + nulo + 2 + nh;
        if (t < info + 11) return false;
        memset(q, 0xff, t);
        q[0] = 0;
        q[1] = 1;
        uint8_t *p = q + t - info;
        p[-1] = 0;
        *p++ = 0x30;
        *p++ = (uint8_t)(info - 2);
        *p++ = 0x30;
        *p++ = (uint8_t)(no + nulo);
        memcpy(p, r == KV_SHA1 ? sha1 : sha2, no);
        p += no;
        if (r != KV_SHA1) p[-1] = r == KV_SHA256 ? 1 : r == KV_SHA384 ? 2 : 3;
        if (nulo) {
            *p++ = 5;
            *p++ = 0;
        }
        *p++ = 4;
        *p++ = (uint8_t)nh;
        memcpy(p, h, nh);
        if (memcmp(m, q, t) == 0) return true;
    }
    return false;
}

bool kv_rsa_pss(kv_bytes n, kv_bytes e, kv_bytes firma, kv_resumen r, kv_resumen mascara, size_t sal, const uint8_t *h) {
    uint8_t m[PALABRAS * 4], *em = m, x[KV_RESUMEN_MAX];
    size_t t = rsa(n, e, firma, m), nh = n_resumen(r);
    int bits = kv_bits(n) - 1; /* los que ocupa */
    if (t == 0 || nh == 0 || !n_resumen(mascara)) return false;
    if (bits % 8 == 0) {
        if (*em++) return false;
        t--;
    }
    if (sal > t || t < nh + sal + 2 || em[t - 1] != 0xbc) return false;
    size_t nd = t - nh - 1;
    const uint8_t *hh = em + nd;
    uint8_t sobra = (uint8_t)(0xff >> (8 * t - (size_t)bits));
    if (em[0] & ~sobra) return false;
    for (uint32_t i = 0, k = 0; k < nd; i++) {
        kv_hash c;
        kv_hash_ini(&c, mascara);
        kv_hash_mas(&c, hh, nh);
        kv_hash_mas(&c, (const uint8_t[]){(uint8_t)(i >> 24), (uint8_t)(i >> 16), (uint8_t)(i >> 8), (uint8_t)i}, 4);
        size_t nx = kv_hash_fin(&c, x);
        for (size_t j = 0; j < nx && k < nd; j++) em[k++] ^= x[j];
    }
    em[0] &= sobra;
    for (size_t i = 0; i < nd - sal - 1; i++)
        if (em[i]) return false;
    if (em[nd - sal - 1] != 1) return false;
    static const uint8_t ceros[8];
    kv_hash c;
    kv_hash_ini(&c, r);
    kv_hash_mas(&c, ceros, 8);
    kv_hash_mas(&c, h, nh);
    kv_hash_mas(&c, em + nd - sal, sal);
    (void)kv_hash_fin(&c, x);
    return memcmp(x, hh, nh) == 0;
}

/* ==================== ECDSA (SEC 1) ==================== */

enum { K_EC = 17 }; /* 521 bits */

/* y² = x³ + a x + b módulo p, con el punto (gx, gy) de orden n (SEC 2 y RFC 5639) */
static const struct { int bytes; const char *p, *a, *b, *gx, *gy, *n; } CURVAS[KV_CURVAS] = {
    [KV_P256] = {32,
                "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff",
                "ffffffff00000001000000000000000000000000fffffffffffffffffffffffc",
                "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b",
                "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296",
                "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5",
                "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551"},
    [KV_P384] = {48,
                "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff",
                "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000fffffffc",
                "b3312fa7e23ee7e4988e056be3f82d19181d9c6efe8141120314088f5013875ac656398d8a2ed19d2a85c8edd3ec2aef",
                "aa87ca22be8b05378eb1c71ef320ad746e1d3b628ba79b9859f741e082542a385502f25dbf55296c3a545e3872760ab7",
                "3617de4a96262c6f5d9e98bf9292dc29f8f41dbd289a147ce9da3113b5f0b8c00a60b1ce1d7e819d7a431d7c90ea0e5f",
                "ffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973"},
    [KV_P521] = {66,
                "01ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"
                "ffffffffffffffffffffffffffffffffffff",
                "01ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"
                "fffffffffffffffffffffffffffffffffffc",
                "0051953eb9618e1c9a1f929a21a0b68540eea2da725b99b315f3b8b489918ef109e156193951ec7e937b1652c0bd3bb1"
                "bf073573df883d2c34f1ef451fd46b503f00",
                "00c6858e06b70404e9cd9e3ecb662395b4429c648139053fb521f828af606b4d3dbaa14b5e77efe75928fe1dc127a2ff"
                "a8de3348b3c1856a429bf97e7e31c2e5bd66",
                "011839296a789a3bc0045c8a5fb42c7d1bd998f54449579b446817afbd17273e662c97ee72995ef42640c550b9013fad"
                "0761353c7086a272c24088be94769fd16650",
                "01fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffa51868783bf2f966b7fcc0148f709"
                "a5d03bb5c9b8899c47aebb6fb71e91386409"},
    [KV_BP256] = {32,
                "a9fb57dba1eea9bc3e660a909d838d726e3bf623d52620282013481d1f6e5377",
                "7d5a0975fc2c3057eef67530417affe7fb8055c126dc5c6ce94a4b44f330b5d9",
                "26dc5c6ce94a4b44f330b5d9bbd77cbf958416295cf7e1ce6bccdc18ff8c07b6",
                "8bd2aeb9cb7e57cb2c4b482ffc81b7afb9de27e1e3bd23c23a4453bd9ace3262",
                "547ef835c3dac4fd97f8461a14611dc9c27745132ded8e545c1d54c72f046997",
                "a9fb57dba1eea9bc3e660a909d838d718c397aa3b561a6f7901e0e82974856a7"},
    [KV_BP384] = {48,
                "8cb91e82a3386d280f5d6f7e50e641df152f7109ed5456b412b1da197fb71123acd3a729901d1a71874700133107ec53",
                "7bc382c63d8c150c3c72080ace05afa0c2bea28e4fb22787139165efba91f90f8aa5814a503ad4eb04a8c7dd22ce2826",
                "04a8c7dd22ce28268b39b55416f0447c2fb77de107dcd2a62e880ea53eeb62d57cb4390295dbc9943ab78696fa504c11",
                "1d1c64f068cf45ffa2a63a81b7c13f6b8847a3e77ef14fe3db7fcafe0cbd10e8e826e03436d646aaef87b2e247d4af1e",
                "8abe1d7520f9c2a45cb1eb8e95cfd55262b70b29feec5864e19c054ff99129280e4646217791811142820341263c5315",
                "8cb91e82a3386d280f5d6f7e50e641df152f7109ed5456b31f166e6cac0425a7cf3ab6af6b7fc3103b883202e9046565"},
    [KV_BP512] = {64,
                "aadd9db8dbe9c48b3fd4e6ae33c9fc07cb308db3b3c9d20ed6639cca703308717d4d9b009bc66842aecda12ae6a380e6"
                "2881ff2f2d82c68528aa6056583a48f3",
                "7830a3318b603b89e2327145ac234cc594cbdd8d3df91610a83441caea9863bc2ded5d5aa8253aa10a2ef1c98b9ac8b5"
                "7f1117a72bf2c7b9e7c1ac4d77fc94ca",
                "3df91610a83441caea9863bc2ded5d5aa8253aa10a2ef1c98b9ac8b57f1117a72bf2c7b9e7c1ac4d77fc94cadc083e67"
                "984050b75ebae5dd2809bd638016f723",
                "81aee4bdd82ed9645a21322e9c4c6a9385ed9f70b5d916c1b43b62eef4d0098eff3b1f78e2d0d48d50d1687b93b97d5f"
                "7c6d5047406a5e688b352209bcb9f822",
                "7dde385d566332ecc0eabfa9cf7822fdf209f70024a57b1aa000c55b881f8111b2dcde494a5f485e5bca4bd88a2763ae"
                "d1ca2b2fa8f0540678cd1e0f3ad80892",
                "aadd9db8dbe9c48b3fd4e6ae33c9fc07cb308db3b3c9d20ed6639cca70330870553e5c414ca92619418661197fac1047"
                "1db1d381085ddaddb58796829ca90069"},
};

/* Coordenadas jacobianas en forma de Montgomery; z = 0 es el infinito. */
typedef struct punto { uint32_t x[K_EC], y[K_EC], z[K_EC]; } punto;

static void doblar(punto *r, const punto *q, const uint32_t *a, const modulo *m) {
    uint32_t s[K_EC], t[K_EC], u[K_EC], yy[K_EC];
    punto w;
    mont(yy, q->y, q->y, m);
    mont(s, q->x, yy, m);
    mod_mas(s, s, s, m);
    mod_mas(s, s, s, m); /* s = 4 x y² */
    mont(t, q->x, q->x, m);
    mod_mas(u, t, t, m);
    mod_mas(t, u, t, m);
    mont(u, q->z, q->z, m);
    mont(u, u, u, m);
    mont(u, u, a, m);
    mod_mas(t, t, u, m); /* t = 3 x² + a z⁴ */
    mont(w.x, t, t, m);
    mod_menos(w.x, w.x, s, m);
    mod_menos(w.x, w.x, s, m);
    mont(w.z, q->y, q->z, m);
    mod_mas(w.z, w.z, w.z, m);
    mod_menos(s, s, w.x, m);
    mont(w.y, t, s, m);
    mont(yy, yy, yy, m);
    for (int i = 0; i < 3; i++) mod_mas(yy, yy, yy, m);
    mod_menos(w.y, w.y, yy, m);
    *r = w;
}

static void sumar(punto *r, const punto *q, const punto *o, const uint32_t *a, const modulo *m) {
    if (es_cero(q->z, m->k) || es_cero(o->z, m->k)) {
        *r = es_cero(q->z, m->k) ? *o : *q;
        return;
    }
    uint32_t zz[K_EC], u1[K_EC], s1[K_EC], h[K_EC], d[K_EC], hh[K_EC];
    punto w;
    mont(zz, o->z, o->z, m);
    mont(u1, q->x, zz, m);
    mont(s1, q->y, zz, m);
    mont(s1, s1, o->z, m);
    mont(zz, q->z, q->z, m);
    mont(h, o->x, zz, m);
    mont(d, o->y, zz, m);
    mont(d, d, q->z, m);
    mod_menos(h, h, u1, m);
    mod_menos(d, d, s1, m);
    if (es_cero(h, m->k)) {
        if (es_cero(d, m->k)) doblar(r, q, a, m);
        else memset(r, 0, sizeof(*r));
        return;
    }
    mont(w.z, q->z, o->z, m);
    mont(w.z, w.z, h, m);
    mont(hh, h, h, m);
    mont(u1, u1, hh, m);
    mont(hh, hh, h, m); /* h³ */
    mont(w.x, d, d, m);
    mod_menos(w.x, w.x, hh, m);
    mod_menos(w.x, w.x, u1, m);
    mod_menos(w.x, w.x, u1, m);
    mod_menos(u1, u1, w.x, m);
    mont(w.y, d, u1, m);
    mont(s1, s1, hh, m);
    mod_menos(w.y, w.y, s1, m);
    *r = w;
}

static kv_bytes de_hex(const char *s, uint8_t *b, int n) {
    for (int i = 0; i < n; i++) {
        int v = 0;
        for (int j = 0; j < 2; j++) v = v * 16 + (s[2 * i + j] <= '9' ? s[2 * i + j] - '0' : s[2 * i + j] - 'a' + 10);
        b[i] = (uint8_t)v;
    }
    return (kv_bytes){b, (size_t)n};
}

bool kv_ecdsa(kv_curva cual, kv_bytes clave, kv_bytes rr, kv_bytes ss, const uint8_t *h, size_t n_h) {
    if ((int)cual < 0 || cual >= KV_CURVAS) return false;
    int nb = CURVAS[cual].bytes, k;
    uint8_t b[66];
    modulo p, n;
    uint32_t a[K_EC], r[K_EC], s[K_EC], z[K_EC], u[K_EC], v[K_EC], dos[K_EC] = {2};
    punto g, q, gq, t = {{0}, {0}, {0}};
    if (clave.n != 1 + 2 * (size_t)nb || clave.p[0] != 4 || !modulo_ini(&p, de_hex(CURVAS[cual].p, b, nb)) ||
        !modulo_ini(&n, de_hex(CURVAS[cual].n, b, nb)) || p.k != n.k)
        return false;
    k = p.k;
    if (!leer(r, k, rr) || !leer(s, k, ss) || es_cero(r, k) || es_cero(s, k) || comparar(r, n.n, k) >= 0 || comparar(s, n.n, k) >= 0) return false;

    /* los puntos, y que el de la clave esté en la curva */
    (void)leer(a, k, de_hex(CURVAS[cual].a, b, nb));
    mont(a, a, p.r2, &p);
    (void)leer(g.x, k, de_hex(CURVAS[cual].gx, b, nb));
    (void)leer(g.y, k, de_hex(CURVAS[cual].gy, b, nb));
    (void)leer(q.x, k, (kv_bytes){clave.p + 1, (size_t)nb});
    (void)leer(q.y, k, (kv_bytes){clave.p + 1 + nb, (size_t)nb});
    if (comparar(q.x, p.n, k) >= 0 || comparar(q.y, p.n, k) >= 0) return false;
    uint32_t *co[] = {g.x, g.y, q.x, q.y};
    for (int i = 0; i < 4; i++) mont(co[i], co[i], p.r2, &p);
    salir(g.z, p.r2, &p); /* 1 */
    memcpy(q.z, g.z, sizeof(g.z));
    mont(u, q.x, q.x, &p);
    mod_mas(u, u, a, &p);
    mont(u, u, q.x, &p);
    (void)leer(v, k, de_hex(CURVAS[cual].b, b, nb));
    mont(v, v, p.r2, &p);
    mod_mas(u, u, v, &p);
    mont(v, q.y, q.y, &p);
    if (comparar(u, v, k) != 0) return false;

    /* u = z / s y v = r / s, módulo n */
    (void)leer(z, k, (kv_bytes){h, n_h < (size_t)nb ? n_h : (size_t)nb});
    memcpy(u, n.n, (size_t)k * 4);
    (void)restar(u, dos, k);
    mont(s, s, n.r2, &n);
    potencia(s, s, u, k, &n);
    mont(u, z, s, &n);
    mont(v, r, s, &n);

    sumar(&gq, &g, &q, a, &p);
    for (int i = k * 32 - 1; i >= 0; i--) {
        int x = (int)(u[i / 32] >> i % 32 & 1) | (int)(v[i / 32] >> i % 32 & 1) << 1;
        doblar(&t, &t, a, &p);
        if (x) sumar(&t, &t, x == 1 ? &g : x == 2 ? &q : &gq, a, &p);
    }
    if (es_cero(t.z, k)) return false;
    memcpy(u, p.n, (size_t)k * 4);
    (void)restar(u, dos, k);
    potencia(v, t.z, u, k, &p);
    mont(v, v, v, &p);
    mont(v, v, t.x, &p);
    salir(v, v, &p);
    if (comparar(v, n.n, k) >= 0) (void)restar(v, n.n, k);
    return comparar(v, r, k) == 0;
}
