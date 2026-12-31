/* SPDX-License-Identifier: AGPL-3.0-only */
/* Comprobación de firmas digitales: si lo firmado sigue tal cual, de quién es el certificado y qué se añadió después.
 * Lo que se da por firmado son siempre los bytes del fichero de entrada, no lo que lee el motor. */
#include "kv_cripto.h"
#include "kv_escribir.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { TOPE_FIRMAS = 256, TOPE_CERTIFICADOS = 32, TOPE_CONTENIDO = 32 << 20, HONDO = 32 };
#define TOPE_LEIDO ((int64_t)16 << 30) /* bytes resumidos entre todas las firmas de un documento */

/* ==================== Bytes del fichero ==================== */

static const uint8_t *en_memoria(const kv_doc *d) { return d->conservar_cifrado ? d->sellado : d->datos; }

static bool leer_archivo(const kv_doc *d, int64_t de, uint8_t *b, size_t n) {
    const uint8_t *m = en_memoria(d);
    size_t total = m && m == d->datos && d->n_datos < d->n_archivo ? d->n_datos : d->n_archivo;
    if (de < 0 || (uint64_t)de > total || n > total - (size_t)de) return false;
    if (m) {
        memcpy(b, m + de, n);
        return true;
    }
    while (n > 0) {
        ssize_t r = pread(d->fd, b, n, (off_t)de);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        b += r;
        de += r;
        n -= (size_t)r;
    }
    return true;
}

/* Lo que se firma: dos trozos del fichero, o unos bytes sueltos. */
typedef struct mensaje { const kv_doc *d; int64_t r[4]; kv_bytes m; int64_t *queda; bool *falta; } mensaje; /* `falta`: no se ha podido leer entero */

static size_t resumir(const mensaje *m, kv_resumen r, uint8_t h[KV_RESUMEN_MAX]) {
    kv_hash c;
    kv_hash_ini(&c, r);
    if (!m->d) {
        kv_hash_mas(&c, m->m.p, m->m.n);
        return kv_hash_fin(&c, h);
    }
    enum { TROZO = 1 << 16 };
    uint8_t *b = malloc(TROZO);
    bool bien = b && (*m->queda -= m->r[1] + m->r[3]) >= 0;
    for (int i = 0; i < 4; i += 2)
        for (int64_t p = m->r[i], fin = p + m->r[i + 1]; bien && p < fin;) {
            size_t n = fin - p < TROZO ? (size_t)(fin - p) : TROZO;
            if ((bien = leer_archivo(m->d, p, b, n))) kv_hash_mas(&c, b, n);
            p += (int64_t)n;
        }
    free(b);
    if (!bien) *m->falta = true;
    return bien ? kv_hash_fin(&c, h) : 0;
}

/* ==================== ASN.1 ==================== */

typedef struct tlv { int t; kv_bytes v, todo; } tlv; /* etiqueta, contenido y el elemento entero */

/* El siguiente elemento de `c`, en DER o en BER, que también puede ir sin largo. */
static bool elemento(kv_bytes *c, tlv *x, int hondo) {
    if (c->n < 2 || (c->p[0] & 0x1f) == 0x1f || hondo > HONDO) return false;
    size_t n = c->p[1], cab = 2;
    x->t = c->p[0];
    if (n == 0x80) {
        if (!(x->t & 0x20)) return false;
        kv_bytes r = {c->p + 2, c->n - 2};
        for (tlv y;;) {
            if (r.n < 2) return false;
            if (r.p[0] == 0 && r.p[1] == 0) break;
            if (!elemento(&r, &y, hondo + 1)) return false;
        }
        x->v = (kv_bytes){c->p + 2, (size_t)(r.p - c->p) - 2};
        x->todo = (kv_bytes){c->p, x->v.n + 4};
    } else {
        if (n > 0x80) {
            size_t k = n & 0x7f;
            if (k > 4 || c->n < 2 + k) return false;
            for (n = 0; k > 0; k--) n = n << 8 | c->p[cab++];
        }
        if (n > c->n - cab) return false;
        x->v = (kv_bytes){c->p + cab, n};
        x->todo = (kv_bytes){c->p, cab + n};
    }
    c->p += x->todo.n;
    c->n -= x->todo.n;
    return true;
}

/* El siguiente si es de esa clase; si no, no avanza. */
static bool toma(kv_bytes *c, int t, tlv *x) {
    kv_bytes r = *c;
    if (r.n == 0 || r.p[0] != t || !elemento(&r, x, 0)) return false;
    *c = r;
    return true;
}

static bool iguales(kv_bytes a, kv_bytes b) { return a.n == b.n && (a.n == 0 || memcmp(a.p, b.p, a.n) == 0); }
#define ES(x, s) iguales((x), (kv_bytes){(const uint8_t *)(s), sizeof(s) - 1})

#define PKCS "\x2a\x86\x48\x86\xf7\x0d\x01"
#define SHA2 "\x60\x86\x48\x01\x65\x03\x04\x02"
#define X962 "\x2a\x86\x48\xce\x3d"
#define BRAINPOOL "\x2b\x24\x03\x03\x02\x08\x01\x01"

/* AlgorithmIdentifier: el código y lo que lleva detrás. */
static bool algoritmo(kv_bytes *c, kv_bytes *oid, kv_bytes *mas) {
    tlv s, o;
    if (!toma(c, 0x30, &s) || !toma(&s.v, 0x06, &o)) return false;
    *oid = o.v;
    if (mas) *mas = s.v;
    return true;
}

static kv_resumen resumen_de(kv_bytes oid) {
    return ES(oid, SHA2 "\1") ? KV_SHA256 : ES(oid, SHA2 "\2") ? KV_SHA384 : ES(oid, SHA2 "\3") ? KV_SHA512
         : ES(oid, "\x2b\x0e\x03\x02\x1a") ? KV_SHA1 : KV_SIN_RESUMEN;
}

/* UTCTime o GeneralizedTime, siempre en hora universal, como «2026-12-23T08:30:00Z». */
static bool instante(const tlv *x, char s[24]) {
    char d[14];
    size_t n = 0, de = x->t == 0x17 ? 2 : 0;
    if ((x->t != 0x17 && x->t != 0x18) || x->v.n == 0 || x->v.p[x->v.n - 1] != 'Z') return false;
    for (; n < 14 - de && n < x->v.n && x->v.p[n] >= '0' && x->v.p[n] <= '9'; n++) d[de + n] = (char)x->v.p[n];
    if (n != 14 - de || (x->v.p[n] != 'Z' && x->v.p[n] != '.')) return false;
    if (de) memcpy(d, d[2] >= '5' ? "19" : "20", 2);
    snprintf(s, 24, "%.4s-%.2s-%.2sT%.2s:%.2s:%.2sZ", d, d + 4, d + 6, d + 8, d + 10, d + 12);
    return true;
}

/* Segundos desde 1970 de una fecha ISO 8601; sin zona, como si fuera universal. INT64_MIN si no se entiende. */
static int64_t segundos(const char *s) {
    int a, m, d, h = 0, mi = 0, se = 0, zh = 0, zm = 0, n = 0;
    char signo = 'Z';
    if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &a, &m, &d, &h, &mi, &se, &n) < 3 || m < 1 || m > 12) return INT64_MIN;
    if (n > 0) (void)sscanf(s + n, "%c%2d:%2d", &signo, &zh, &zm);
    if (signo != '+' && signo != '-') zh = zm = 0;
    a -= m <= 2;
    int64_t era = a / 400, ya = a % 400, dia = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t dias = era * 146097 + ya * 365 + ya / 4 - ya / 100 + dia - 719468;
    return dias * 86400 + h * 3600 + mi * 60 + se - (signo == '-' ? -1 : 1) * (zh * 3600 + zm * 60);
}

/* ==================== Certificados (RFC 5280) ==================== */

typedef struct cert {
    kv_bytes todo, serie, emisor, sujeto, alg, mas, clave, ski;
    char desde[24], hasta[24];
} cert;

static bool leer_cert(kv_bytes todo, cert *c) {
    tlv x, t, y;
    memset(c, 0, sizeof(*c));
    c->todo = todo;
    if (!toma(&todo, 0x30, &x) || !toma(&x.v, 0x30, &t)) return false;
    (void)toma(&t.v, 0xa0, &y);
    if (!toma(&t.v, 0x02, &y)) return false;
    c->serie = y.v;
    if (!toma(&t.v, 0x30, &y) || !toma(&t.v, 0x30, &x)) return false;
    c->emisor = x.todo;
    if (!toma(&t.v, 0x30, &x)) return false;
    if (elemento(&x.v, &y, 0)) (void)instante(&y, c->desde);
    if (elemento(&x.v, &y, 0)) (void)instante(&y, c->hasta);
    if (!toma(&t.v, 0x30, &x)) return false;
    c->sujeto = x.todo;
    if (!toma(&t.v, 0x30, &x) || !algoritmo(&x.v, &c->alg, &c->mas) || !toma(&x.v, 0x03, &y) || y.v.n < 2 || y.v.p[0] != 0) return false;
    c->clave = (kv_bytes){y.v.p + 1, y.v.n - 1};
    while (elemento(&t.v, &x, 0)) {
        tlv exts, e, o, v;
        if (x.t != 0xa3 || !toma(&x.v, 0x30, &exts)) continue;
        while (toma(&exts.v, 0x30, &e)) {
            if (!toma(&e.v, 0x06, &o) || !ES(o.v, "\x55\x1d\x0e")) continue;
            (void)toma(&e.v, 0x01, &v);
            if (toma(&e.v, 0x04, &o) && toma(&o.v, 0x04, &v)) c->ski = v.v;
        }
    }
    return true;
}

/* Un dato de un nombre X.500: `cual` es 3 (CN), 10 (O) u 11 (OU). NULL si no está. */
static char *dato(kv_bytes nombre, uint8_t cual) {
    tlv s, r, a, o, v;
    if (!toma(&nombre, 0x30, &s)) return NULL;
    while (toma(&s.v, 0x31, &r))
        while (toma(&r.v, 0x30, &a)) {
            if (!toma(&a.v, 0x06, &o) || o.v.n != 3 || o.v.p[0] != 0x55 || o.v.p[1] != 4 || o.v.p[2] != cual || !elemento(&a.v, &v, 0)) continue;
            kv_buf b = {0};
            kv_buf_car(&b, 0xfeff); /* para kv_cadena: es UTF-8 */
            const uint8_t *p = v.v.p, *fin = p + v.v.n;
            int ancho = v.t == 0x1e ? 2 : v.t == 0x1c ? 4 : 1;
            if (v.t == 0x0c) kv_buf_mas(&b, p, v.v.n);
            else
                for (; fin - p >= ancho; p += ancho) {
                    uint32_t u = 0;
                    for (int i = 0; i < ancho; i++) u = u << 8 | p[i];
                    kv_buf_car(&b, u);
                }
            char *t = b.mal ? NULL : kv_cadena((const uint8_t *)b.s, b.n, KV_LINEA);
            free(b.s);
            return t;
        }
    return NULL;
}

static char *nombre_de(kv_bytes n) {
    char *s = dato(n, 3);
    if (!s) s = dato(n, 11);
    return s ? s : dato(n, 10);
}

/* ==================== La firma ==================== */

/* ¿Es `firma` la de `m` con la clave del certificado? 1 sí, 0 no, -1 no se sabe hacer. `r`: el resumen que dice el
 * firmante, si el algoritmo no lo dice; sale con el que se ha usado. */
static int vale(const cert *c, kv_bytes alg, kv_bytes mas, kv_resumen *r, kv_bytes firma, const mensaje *m, bool *debil) {
    uint8_t h[KV_RESUMEN_MAX];
    tlv s, x, y;
    bool ec = ES(c->alg, X962 "\2\1"), pss = ES(alg, PKCS "\1\x0a");
    if (ES(alg, PKCS "\1\5") || ES(alg, X962 "\4\1")) *r = KV_SHA1;
    else if (ES(alg, PKCS "\1\x0b") || ES(alg, X962 "\4\3\2")) *r = KV_SHA256;
    else if (ES(alg, PKCS "\1\x0c") || ES(alg, X962 "\4\3\3")) *r = KV_SHA384;
    else if (ES(alg, PKCS "\1\x0d") || ES(alg, X962 "\4\3\4")) *r = KV_SHA512;
    else if (!pss && !ES(alg, PKCS "\1\1") && !ES(alg, X962 "\2\1")) return -1;
    kv_resumen mascara = KV_SHA1;
    size_t sal = 20;
    if (pss) {
        kv_bytes o, p;
        *r = KV_SHA1;
        if (!toma(&mas, 0x30, &s)) return -1;
        if (toma(&s.v, 0xa0, &x)) *r = algoritmo(&x.v, &o, NULL) ? resumen_de(o) : KV_SIN_RESUMEN;
        if (toma(&s.v, 0xa1, &x)) mascara = algoritmo(&x.v, &o, &p) && ES(o, PKCS "\1\x08") && algoritmo(&p, &o, NULL) ? resumen_de(o) : KV_SIN_RESUMEN;
        if (toma(&s.v, 0xa2, &x)) {
            if (!toma(&x.v, 0x02, &y) || y.v.n == 0 || y.v.n > 2) return -1;
            sal = y.v.n == 1 ? y.v.p[0] : (size_t)y.v.p[0] << 8 | y.v.p[1];
        }
    }
    if (*r == KV_SIN_RESUMEN || mascara == KV_SIN_RESUMEN) return -1;
    if (*r == KV_SHA1) *debil = true;
    kv_bytes k = c->clave;
    if (ec) {
        static const struct { kv_bytes oid; kv_curva c; } curvas[] = {
#define CURVA(s, c) {{(const uint8_t *)(s), sizeof(s) - 1}, c}
            CURVA(X962 "\3\1\7", KV_P256), CURVA("\x2b\x81\4\0\x22", KV_P384), CURVA("\x2b\x81\4\0\x23", KV_P521),
            CURVA(BRAINPOOL "\7", KV_BP256), CURVA(BRAINPOOL "\x0b", KV_BP384), CURVA(BRAINPOOL "\x0d", KV_BP512)
        };
        kv_bytes p = c->mas;
        if (pss || alg.p[0] != X962[0] || alg.p[2] != (uint8_t)X962[2] || alg.p[3] != (uint8_t)X962[3] || !toma(&p, 0x06, &x)) return -1;
        size_t i = 0;
        while (i < sizeof(curvas) / sizeof(*curvas) && !iguales(curvas[i].oid, x.v)) i++;
        if (i == sizeof(curvas) / sizeof(*curvas)) return -1;
        if (!toma(&firma, 0x30, &s) || !toma(&s.v, 0x02, &x) || !toma(&s.v, 0x02, &y)) return 0;
        size_t n = resumir(m, *r, h);
        return n == 0 ? -1 : kv_ecdsa(curvas[i].c, k, x.v, y.v, h, n);
    }
    if (!ES(c->alg, PKCS "\1\1") && !ES(c->alg, PKCS "\1\x0a")) return -1;
    if (ES(alg, X962 "\2\1") || ES(alg, X962 "\4\1") || (alg.n > 5 && memcmp(alg.p, X962 "\4", 6) == 0)) return 0;
    if (!toma(&k, 0x30, &s) || !toma(&s.v, 0x02, &x) || !toma(&s.v, 0x02, &y)) return -1;
    int bits = kv_bits(x.v);
    if (bits > 8192 || kv_bits(y.v) > 64) return -1;
    if (bits < 2048) *debil = true;
    if (resumir(m, *r, h) == 0) return -1;
    return pss ? kv_rsa_pss(x.v, y.v, firma, *r, mascara, sal, h) : kv_rsa_pkcs1(x.v, y.v, firma, *r, h);
}

/* Lo que se saca de un SignedData (RFC 5652). */
typedef struct hallado {
    kv_firma_estado estado;
    cert c;                /* el de quien firma; todo.n es 0 si no viene */
    kv_bytes certs;        /* todos, uno detrás de otro */
    kv_bytes contenido;    /* si lo lleva dentro */
    uint8_t *propio;       /* memoria de `contenido`, si venía a trozos */
    char fecha[24];
    bool sellada, debil;
    char *sellador;
    kv_bytes c_sello, certs_sello; /* el certificado del sellador, y los que trae el sello */
} hallado;

static bool atributo(kv_bytes attrs, const char *oid, size_t n, tlv *valor) {
    tlv a, o, s;
    while (toma(&attrs, 0x30, &a))
        if (toma(&a.v, 0x06, &o) && iguales(o.v, (kv_bytes){(const uint8_t *)oid, n})) return toma(&a.v, 0x31, &s) && elemento(&s.v, valor, 0);
    return false;
}
#define ATRIBUTO(attrs, oid, valor) atributo((attrs), (oid), sizeof(oid) - 1, (valor))

/* Si los atributos dicen el resumen del certificado (ESS, RFC 5035), tiene que ser ese. */
static bool certificado_dicho(kv_bytes attrs, const cert *c) {
    tlv v, certs, uno, h;
    kv_resumen r = KV_SHA1;
    if (ATRIBUTO(attrs, PKCS "\x09\x10\x02\x2f", &v)) r = KV_SHA256;
    else if (!ATRIBUTO(attrs, PKCS "\x09\x10\x02\x0c", &v)) return true;
    if (v.t != 0x30 || !toma(&v.v, 0x30, &certs) || !toma(&certs.v, 0x30, &uno)) return false;
    kv_bytes oid;
    if (r == KV_SHA256 && algoritmo(&uno.v, &oid, NULL) && !(r = resumen_de(oid))) return true; /* no se sabe hacer */
    uint8_t k[KV_RESUMEN_MAX];
    return toma(&uno.v, 0x04, &h) && iguales(h.v, (kv_bytes){k, resumir(&(mensaje){.m = c->todo}, r, k)});
}

static bool juntar(const tlv *x, kv_buf *b, int hondo) { /* un OCTET STRING, quizá a trozos */
    if (x->t == 0x04) kv_buf_mas(b, x->v.p, x->v.n);
    if (x->t != 0x24) return x->t == 0x04;
    kv_bytes c = x->v;
    for (tlv y; c.n > 0;)
        if (hondo > HONDO || !elemento(&c, &y, 0) || !juntar(&y, b, hondo + 1)) return false;
    return !b->mal;
}

/* TSTInfo (RFC 3161): la fecha, si lo sellado es `m`. */
static bool sello(kv_bytes info, const mensaje *m, char fecha[24], bool *debil) {
    tlv s, x, imp, h;
    kv_bytes oid;
    uint8_t k[KV_RESUMEN_MAX];
    if (!toma(&info, 0x30, &s) || !toma(&s.v, 0x02, &x) || !toma(&s.v, 0x06, &x) || !toma(&s.v, 0x30, &imp) || !algoritmo(&imp.v, &oid, NULL) ||
        !toma(&imp.v, 0x04, &h) || !toma(&s.v, 0x02, &x) || !toma(&s.v, 0x18, &x))
        return false;
    kv_resumen r = resumen_de(oid);
    if (r == KV_SHA1) *debil = true;
    return r != KV_SIN_RESUMEN && iguales(h.v, (kv_bytes){k, resumir(m, r, k)}) && instante(&x, fecha);
}

/* `fuera`: lo firmado, si no va dentro. `hondo`: 1 en el sello de tiempo de otra firma. */
static void comprobar(kv_bytes cms, const mensaje *fuera, hallado *r, int hondo) {
    tlv x, sd, enc, si, sid = {0}, attrs = {0}, sin = {0}, firma, v;
    kv_bytes oid, alg, mas;
    *r = (hallado){.estado = KV_FIRMA_NO_CUADRA};
    if (!toma(&cms, 0x30, &x) || !toma(&x.v, 0x06, &v) || !ES(v.v, PKCS "\7\2") || !toma(&x.v, 0xa0, &v) || !toma(&v.v, 0x30, &sd) ||
        !toma(&sd.v, 0x02, &v) || !toma(&sd.v, 0x31, &v) || !toma(&sd.v, 0x30, &enc) || !toma(&enc.v, 0x06, &v))
        return;
    bool dentro = toma(&enc.v, 0xa0, &x);
    if (dentro) {
        kv_buf b = {0};
        if (!elemento(&x.v, &v, 0)) return;
        bool bien = v.t == 0x04 || juntar(&v, &b, 0);
        r->contenido = v.t == 0x04 ? v.v : (kv_bytes){(uint8_t *)b.s, b.n};
        r->propio = (uint8_t *)b.s;
        if (b.mal && fuera->falta) *fuera->falta = true;
        if (!bien) return;
    }
    if (toma(&sd.v, 0xa0, &v)) r->certs = v.v;
    (void)toma(&sd.v, 0xa1, &v);
    if (!toma(&sd.v, 0x31, &x) || !toma(&x.v, 0x30, &si) || !toma(&si.v, 0x02, &v) || !elemento(&si.v, &sid, 0) || !algoritmo(&si.v, &oid, NULL)) return;
    (void)toma(&si.v, 0xa0, &attrs);
    if (!algoritmo(&si.v, &alg, &mas) || !toma(&si.v, 0x04, &firma)) return;
    (void)toma(&si.v, 0xa1, &sin);

    /* quién firma: por emisor y número de serie, o por el identificador de su clave */
    kv_bytes cs = r->certs;
    bool hay = false;
    for (int i = 0; !hay && i < TOPE_CERTIFICADOS && elemento(&cs, &x, 0); i++) {
        if (x.t != 0x30 || !leer_cert(x.todo, &r->c)) continue;
        if (sid.t == 0x30) {
            kv_bytes q = sid.v;
            tlv e, n;
            hay = toma(&q, 0x30, &e) && toma(&q, 0x02, &n) && iguales(e.todo, r->c.emisor) && iguales(n.v, r->c.serie);
        } else {
            hay = sid.t == 0x80 && r->c.ski.n > 0 && iguales(sid.v, r->c.ski);
        }
    }
    if (!hay) r->c = (cert){0};
    if (ATRIBUTO(attrs.v, PKCS "\x09\5", &v)) (void)instante(&v, r->fecha);

    mensaje m = dentro ? (mensaje){.m = r->contenido} : *fuera;
    kv_resumen dicho = resumen_de(oid);
    uint8_t h[KV_RESUMEN_MAX];
    uint8_t *copia = NULL;
    int bien = hay ? 1 : -1;
    if (attrs.t) {
        if (dicho == KV_SIN_RESUMEN || attrs.todo.p[1] == 0x80) {
            bien = -1;
        } else {
            size_t n = resumir(&m, dicho, h);
            if (n == 0) bien = -1;
            else if (!ATRIBUTO(attrs.v, PKCS "\x09\4", &v) || v.t != 0x04 || !iguales(v.v, (kv_bytes){h, n})) return;
        }
        if (dicho == KV_SHA1) r->debil = true;
        if (hay && !certificado_dicho(attrs.v, &r->c)) return;
        /* lo que se firma son los atributos, con la etiqueta de un SET */
        copia = malloc(attrs.todo.n);
        if (copia) {
            memcpy(copia, attrs.todo.p, attrs.todo.n);
            copia[0] = 0x31;
        } else {
            bien = -1;
        }
        m = (mensaje){.m = {copia, attrs.todo.n}};
    }
    if (bien == 1) bien = vale(&r->c, alg, mas, &dicho, firma.v, &m, &r->debil);
    free(copia);
    r->estado = bien == 1 ? KV_FIRMA_CUADRA : bien == 0 ? KV_FIRMA_NO_CUADRA : KV_FIRMA_SIN_COMPROBAR;

    if (hondo == 0 && ATRIBUTO(sin.v, PKCS "\x09\x10\x02\x0e", &v)) {
        hallado t;
        char fecha[24];
        bool debil = false;
        comprobar(v.todo, &(mensaje){.m = {0}}, &t, 1);
        if (t.estado == KV_FIRMA_CUADRA && t.contenido.n > 0 && sello(t.contenido, &(mensaje){.m = firma.v}, fecha, &debil)) {
            memcpy(r->fecha, fecha, sizeof(fecha));
            r->sellada = !t.debil && !debil;
            r->sellador = nombre_de(t.c.sujeto);
            r->c_sello = t.c.todo;
            r->certs_sello = t.certs;
        }
        free(t.propio);
    }
}

/* ==================== En el documento ==================== */

/* Lo que dice el PDF de una firma, leído con el cerrojo puesto; las cuentas se hacen después. */
typedef struct puesta {
    kv_firma f;
    int64_t r[4];
    bool rango, sha1, suelta, sello, lejos; /* `lejos`: su diccionario está fuera de lo firmado */
    kv_buf certs;                           /* /Cert, los de adbe.x509.rsa_sha1 */
} puesta;

typedef struct recorrido { kv_lector *l; puesta *v; int n, cap, visitas; bool falta; } recorrido;

static int en_pagina(kv_lector *l, const bp_val *w, int num) {
    double r[4];
    if (!w || !kv_rect_de(l, &l->t, w, "Rect", r) || fabs(r[2] - r[0]) < 1.0 || fabs(r[3] - r[1]) < 1.0) return -1;
    const bp_val *p = bp_dict_get(w, "P");
    int i = kv_es(p, BP_VAL_REF) ? kv_pagina_de(l, p->u.ref.num) : -1;
    for (int j = 0, total = kv_doc_paginas(l->d); i < 0 && num > 0 && j < total && kv_paso(l); j++) {
        bp_page_resolved q;
        const bp_val *a = kv_anotaciones_pagina(l, j, &q);
        for (int k = 0; i < 0 && kv_es(a, BP_VAL_ARRAY) && k < a->u.arr.len; k++)
            if (kv_es(a->u.arr.items[k], BP_VAL_REF) && a->u.arr.items[k]->u.ref.num == num) i = j;
    }
    return i;
}

static void apuntar(recorrido *x, const bp_val *campo, int num, const char *nombre) {
    kv_lector *l = x->l;
    bp_arena *a = &l->a;
    const bp_val *v = bp_dict_get(campo, "V"), *s = kv_dic(kv_res(l, a, v));
    if (!s || x->n >= TOPE_FIRMAS) return;
    puesta *w = kv_crecer(x->v, x->n, &x->cap, sizeof(*w));
    if (!w) {
        x->falta = true;
        return;
    }
    x->v = w;
    w += x->n++;
    memset(w, 0, sizeof(*w));
    const bp_val *kids = kv_de(l, a, campo, "Kids"), *caja = campo;
    if (kv_es(kids, BP_VAL_ARRAY) && kids->u.arr.len > 0 && kv_es(kids->u.arr.items[0], BP_VAL_REF)) {
        num = kids->u.arr.items[0]->u.ref.num;
        caja = kv_dic(kv_objeto(l, a, num));
    }
    kv_firma *f = &w->f;
    f->campo = num;
    f->nombre = nombre ? strdup(nombre) : NULL;
    f->firmante = kv_texto_de(l, a, s, "Name", KV_LINEA);
    f->motivo = kv_texto_de(l, a, s, "Reason", KV_LINEA);
    f->lugar = kv_texto_de(l, a, s, "Location", KV_LINEA);
    f->contacto = kv_texto_de(l, a, s, "ContactInfo", KV_LINEA);
    f->fecha = kv_fecha(kv_texto_de(l, a, s, "M", KV_LINEA));
    const bp_val *sf = kv_de(l, a, s, "SubFilter"), *cs = kv_de(l, a, s, "Cert"), *refs = kv_de(l, a, s, "Reference");
    w->sha1 = bp_val_is_name(sf, "adbe.pkcs7.sha1");
    w->suelta = bp_val_is_name(sf, "adbe.x509.rsa_sha1");
    w->sello = bp_val_is_name(sf, "ETSI.RFC3161");
    if (kv_es(cs, BP_VAL_STR)) kv_buf_mas(&w->certs, cs->u.str.s, cs->u.str.len);
    for (int i = 0; kv_es(cs, BP_VAL_ARRAY) && i < cs->u.arr.len && i < TOPE_CERTIFICADOS; i++) {
        const bp_val *c = kv_res(l, a, cs->u.arr.items[i]);
        if (kv_es(c, BP_VAL_STR)) kv_buf_mas(&w->certs, c->u.str.s, c->u.str.len);
    }
    for (int i = 0; kv_es(refs, BP_VAL_ARRAY) && i < refs->u.arr.len && i < 16; i++) {
        const bp_val *q = kv_dic(kv_res(l, a, refs->u.arr.items[i]));
        if (!bp_val_is_name(kv_de(l, a, q, "TransformMethod"), "DocMDP")) continue;
        const bp_val *p = kv_de(l, a, kv_dic(kv_de(l, a, q, "TransformParams")), "P");
        f->marcas |= KV_FIRMA_CERTIFICA;
        f->permite = kv_es(p, BP_VAL_INT) && p->u.i >= 1 && p->u.i <= 3 ? (int)p->u.i : 2;
    }
    const bp_val *br = kv_de(l, a, s, "ByteRange");
    double r[4];
    w->rango = kv_es(br, BP_VAL_ARRAY) && br->u.arr.len == 4 && kv_numeros(l, a, br, 0, 4, r);
    for (int i = 0; w->rango && i < 4; i++) {
        if (!(r[i] >= 0.0 && r[i] < 9e15)) w->rango = false;
        else w->r[i] = (int64_t)r[i];
    }
    /* un diccionario añadido después no puede hacer suya la firma de otro */
    int donde = kv_es(v, BP_VAL_REF) ? v->u.ref.num : num;
    w->lejos = !l->d->en_claro && w->rango && (int64_t)kv_posicion(l->b, donde) >= w->r[1];
    f->pagina = en_pagina(l, caja, num);
}

static void recorrer(recorrido *x, const bp_val *ref, const bp_val *tipo, const char *padre, int hondo) {
    kv_lector *l = x->l;
    int num = kv_num_ref(ref);
    if (num <= 0 || hondo > HONDO || x->n >= TOPE_FIRMAS || ++x->visitas > 1 << 20) return;
    kv_sin_prisa(l);
    bp_arena a;
    bp_arena_init(&a, 4096);
    const bp_val *d = kv_dic(kv_objeto(l, &a, num)), *t = kv_de(l, &a, d, "FT"), *kids = kv_de(l, &a, d, "Kids");
    char *parte = kv_texto_de(l, &a, d, "T", KV_LINEA), *nombre = NULL;
    if (parte) {
        kv_buf b = {0};
        kv_buf_f(&b, "%s%s%s", padre ? padre : "", padre ? "." : "", parte);
        nombre = kv_buf_fin(&b);
        free(parte);
    }
    if (!t) t = tipo;
    if (bp_val_is_name(t, "Sig") && bp_dict_get(d, "V")) apuntar(x, d, num, nombre ? nombre : padre);
    else
        for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len; i++) recorrer(x, kids->u.arr.items[i], t, nombre ? nombre : padre, hondo + 1);
    free(nombre);
    bp_arena_free(&a);
}

/* /Contents tal como está en el fichero, en el hueco de lo firmado: es lo único que no se firma. Los ángulos que lo encierran
 * suelen quedar en el hueco, pero algunos programas los firman. */
static uint8_t *hueco(const kv_doc *d, const puesta *w, size_t *n, bool *falta) {
    const int64_t *r = w->r;
    int64_t total = (int64_t)d->n_archivo, largo = r[2] - r[1];
    if (!w->rango || r[0] != 0 || r[1] <= 0 || largo < 2 || largo > TOPE_CONTENIDO || r[2] > total || r[3] > total - r[2]) return NULL;
    uint8_t *b = malloc((size_t)largo);
    if (!b) {
        *falta = true;
        return NULL;
    }
    size_t k = 0;
    int medio = -1;
    bool bien = leer_archivo(d, r[1], b, (size_t)largo), dentro = bien && b[0] == '<' && b[largo - 1] == '>';
    uint8_t antes = 0, luego = 0;
    if (bien && !dentro) bien = leer_archivo(d, r[1] - 1, &antes, 1) && leer_archivo(d, r[2], &luego, 1);
    if (!bien && r[2] < total) *falta = true; /* si no hay nada detrás, es que está mal hecha */
    bien = dentro || (bien && antes == '<' && luego == '>');
    for (int64_t i = dentro; bien && i < largo - dentro; i++) {
        uint8_t c = b[i];
        int x = kv_hexa(c);
        if (x < 0) bien = c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == 0;
        else if (medio < 0) medio = x;
        else b[k++] = (uint8_t)(medio << 4 | x), medio = -1;
    }
    if (!bien) {
        free(b);
        return NULL;
    }
    *n = k;
    return b;
}

static bool nada_detras(const kv_doc *d, int64_t de) { /* a lo sumo, algún salto de línea */
    uint8_t b[16];
    size_t n = d->n_archivo - (size_t)de;
    if (n > sizeof(b) || !leer_archivo(d, de, b, n)) return false;
    while (n > 0 && (b[n - 1] == '\n' || b[n - 1] == '\r' || b[n - 1] == ' ' || b[n - 1] == 0)) n--;
    return n == 0;
}

static void poner(char **s, char *nuevo) {
    if (!nuevo) return;
    free(*s);
    *s = nuevo;
}

/* Los certificados, empezando por `uno`, en un solo bloque. Cuántos, y NULL si ninguno. */
static int guardar_certificados(kv_certificado **sale, kv_bytes todos, kv_bytes uno) {
    size_t largo = todos.n + uno.n;
    kv_certificado *v = largo ? malloc(TOPE_CERTIFICADOS * sizeof(*v) + largo) : NULL;
    if (!v) return 0;
    uint8_t *p = (uint8_t *)(v + TOPE_CERTIFICADOS);
    int n = 0;
    tlv x = {.todo = uno};
    for (bool primero = true; n < TOPE_CERTIFICADOS && (primero || elemento(&todos, &x, 0)); primero = false) {
        if (x.todo.n == 0 || (!primero && (x.t != 0x30 || iguales(x.todo, uno)))) continue;
        memcpy(p, x.todo.p, x.todo.n);
        v[n++] = (kv_certificado){p, x.todo.n};
        p += x.todo.n;
    }
    if (n == 0) {
        free(v);
        v = NULL;
    }
    *sale = v;
    return n;
}

static void mirar(const kv_doc *d, puesta *w, int64_t *queda) {
    kv_firma *f = &w->f;
    bool falta = w->certs.mal;
    mensaje m = {.d = d, .queda = queda, .falta = &falta};
    memcpy(m.r, w->r, sizeof(m.r));
    size_t n = 0;
    uint8_t *cms = hueco(d, w, &n, &falta), h[KV_RESUMEN_MAX];
    hallado r = {.estado = KV_FIRMA_NO_CUADRA};
    if (cms) {
        f->largo = w->r[2] + w->r[3];
        if (nada_detras(d, f->largo)) f->marcas |= KV_FIRMA_ENTERO;
    }
    if (cms && w->suelta) {
        kv_bytes c = {cms, n}, cs = {(const uint8_t *)w->certs.s, w->certs.n};
        tlv firma, x;
        r.certs = cs;
        if (toma(&cs, 0x30, &x) && leer_cert(x.todo, &r.c) && toma(&c, 0x04, &firma)) {
            int bien = 0;
            for (int i = KV_SHA1; i <= KV_SHA512 && bien == 0; i++) {
                kv_resumen q = (kv_resumen)i;
                bool debil = false;
                static const uint8_t rsa[] = PKCS "\1\1";
                bien = vale(&r.c, (kv_bytes){rsa, sizeof(rsa) - 1}, (kv_bytes){0}, &q, firma.v, &m, &debil);
                r.debil = debil;
            }
            r.estado = bien == 1 ? KV_FIRMA_CUADRA : bien == 0 ? KV_FIRMA_NO_CUADRA : KV_FIRMA_SIN_COMPROBAR;
        }
    } else if (cms) {
        comprobar((kv_bytes){cms, n}, &m, &r, 0);
        if (w->sello) {
            f->marcas |= KV_FIRMA_SOLO_FECHA;
            if (r.estado != KV_FIRMA_NO_CUADRA) {
                if (!r.contenido.n || !sello(r.contenido, &m, r.fecha, &r.debil)) r.estado = KV_FIRMA_NO_CUADRA;
                else r.sellada = r.estado == KV_FIRMA_CUADRA && !r.debil;
            }
        } else if (w->sha1) {
            r.debil = true;
            if (r.estado != KV_FIRMA_NO_CUADRA && !iguales(r.contenido, (kv_bytes){h, resumir(&m, KV_SHA1, h)})) r.estado = KV_FIRMA_NO_CUADRA;
        } else if (r.contenido.p) {
            r.estado = KV_FIRMA_NO_CUADRA; /* lo firmado tiene que ser el fichero, no lo que traiga dentro */
        }
    }
    if (falta) r.estado = KV_FIRMA_SIN_COMPROBAR;
    if (w->lejos) r.estado = KV_FIRMA_NO_CUADRA;
    f->estado = r.estado;
    if (r.c.todo.n > 0) {
        poner(&f->firmante, nombre_de(r.c.sujeto));
        poner(&f->organizacion, dato(r.c.sujeto, 10));
        poner(&f->emisor, nombre_de(r.c.emisor));
        if (r.c.desde[0]) poner(&f->desde, strdup(r.c.desde));
        if (r.c.hasta[0]) poner(&f->hasta, strdup(r.c.hasta));
        if (iguales(r.c.emisor, r.c.sujeto)) f->marcas |= KV_FIRMA_AUTOFIRMADA;
    }
    if (r.fecha[0]) poner(&f->fecha, strdup(r.fecha));
    f->sellador = r.sellador;
    if (r.sellada) f->marcas |= KV_FIRMA_SELLO_TIEMPO;
    if (r.debil) f->marcas |= KV_FIRMA_DEBIL;
    int64_t t = segundos(f->fecha), de = segundos(f->desde), a = segundos(f->hasta);
    if (t != INT64_MIN && ((de != INT64_MIN && t < de) || (a != INT64_MIN && t > a))) f->marcas |= KV_FIRMA_FUERA_DE_FECHA;
    f->n_certificados = guardar_certificados(&f->certificados, r.certs, r.c.todo);
    f->n_certificados_sello = guardar_certificados(&f->certificados_sello, r.certs_sello, r.c_sello);
    free(r.propio);
    free(cms);
}

static int por_largo(const void *a, const void *b) {
    const kv_firma *x = a, *y = b;
    return x->largo != y->largo ? (x->largo < y->largo ? -1 : 1) : (x->campo > y->campo) - (x->campo < y->campo);
}

static void vaciar(kv_firma *f) {
    char *s[] = {f->nombre, f->firmante, f->organizacion, f->emisor, f->fecha, f->sellador, f->motivo, f->lugar, f->contacto, f->desde, f->hasta};
    for (size_t i = 0; i < sizeof(s) / sizeof(*s); i++) free(s[i]);
    free(f->certificados);
    free(f->certificados_sello);
}

int kv_doc_firmas(kv_doc *d, kv_firma **lista) {
    if (!lista) return -1;
    *lista = NULL;
    kv_lector l;
    if (!d || !kv_lector_abrir(&l, d)) return -1;
    recorrido x = {.l = &l};
    const bp_val *f = kv_de(&l, &l.a, kv_de(&l, &l.a, l.catalogo, "AcroForm"), "Fields");
    for (int i = 0; kv_es(f, BP_VAL_ARRAY) && i < f->u.arr.len; i++) recorrer(&x, f->u.arr.items[i], NULL, NULL, 0);
    const bool falta = x.falta || kv_lectura_falta(d); /* puede haber otras */
    kv_lector_cerrar(&l);

    /* Los bytes del fichero viven hasta que se cierre el documento: resumirlos no necesita el cerrojo. */
    kv_firma *v = x.n > 0 && !falta ? calloc((size_t)x.n, sizeof(*v)) : NULL;
    int64_t queda = TOPE_LEIDO;
    for (int i = 0; i < x.n; i++) {
        if (v) {
            mirar(d, &x.v[i], &queda);
            v[i] = x.v[i].f;
        } else {
            vaciar(&x.v[i].f);
        }
        free(x.v[i].certs.s);
    }
    free(x.v);
    if (!v) return x.n > 0 || falta ? -1 : 0;
    if (d->fd >= 0 && !en_memoria(d) && !kv_archivo_intacto(d))
        for (int i = 0; i < x.n; i++) v[i].estado = KV_FIRMA_SIN_COMPROBAR;
    qsort(v, (size_t)x.n, sizeof(*v), por_largo);
    *lista = v;
    return x.n;
}

void kv_firmas_liberar(kv_firma *lista, int n) {
    for (int i = 0; lista && i < n; i++) vaciar(&lista[i]);
    free(lista);
}

/* ==================== Lo que se firmó ==================== */

typedef struct tramo { const kv_doc *d; int64_t n; } tramo;

static bool escribir_tramo(void *ctx, int fd) {
    const tramo *t = ctx;
    enum { TROZO = 1 << 16 };
    uint8_t *b = malloc(TROZO);
    bool bien = b != NULL;
    for (int64_t p = 0; bien && p < t->n;) {
        size_t n = t->n - p < TROZO ? (size_t)(t->n - p) : TROZO;
        bien = leer_archivo(t->d, p, b, n) && kv_escribir_todo(fd, b, n);
        p += (int64_t)n;
    }
    free(b);
    return bien;
}

int kv_doc_comparar(kv_doc *a, int pa, kv_doc *b, int pb, kv_rect *caja) {
    float w = 0.0f, h = 0.0f, w2 = 0.0f, h2 = 0.0f;
    bool hay_a = a && pa >= 0 && pa < kv_doc_paginas(a), hay_b = b && pb >= 0 && pb < kv_doc_paginas(b);
    if (hay_a) kv_doc_tam(a, pa, &w, &h);
    if (hay_b) kv_doc_tam(b, pb, &w2, &h2);
    if (caja) *caja = (kv_rect){0.0f, 0.0f, hay_b ? w2 : w, hay_b ? h2 : h};
    if (!hay_a || !hay_b || fabsf(w - w2) > 0.01f || fabsf(h - h2) > 0.01f) return hay_a || hay_b ? 1 : 0;
    /* dos píxeles por punto, sin pasar de unos cuatro millones */
    double e = fmin(2.0, sqrt(4e6 / fmax(1.0, (double)w * h)));
    int pw = (int)fmax(1.0, fmin(4000.0, ceil(w * e))), ph = (int)fmax(1.0, fmin(4000.0, ceil(h * e)));
    size_t fila = (size_t)pw * 4;
    uint8_t *x = malloc(fila * (size_t)ph), *y = malloc(fila * (size_t)ph);
    kv_pintar qa = {.pagina = pa, .ancho = pw, .alto = ph, .w = pw, .h = ph}, qb = qa;
    qb.pagina = pb;
    int x0 = pw, y0 = ph, x1 = -1, y1 = -1;
    /* KV_SIMPLE no vale: con menos detalle en una sola de las dos, saldrían cambios que no hay */
    bool bien = x && y && kv_doc_pintar(a, &qa, x, fila) == 0 && kv_doc_pintar(b, &qb, y, fila) == 0;
    for (int j = 0; bien && j < ph; j++) {
        const uint8_t *p = x + fila * (size_t)j, *q = y + fila * (size_t)j;
        if (memcmp(p, q, fila) == 0) continue;
        int de = 0, hasta = pw - 1;
        while (memcmp(p + 4 * de, q + 4 * de, 4) == 0) de++;
        while (memcmp(p + 4 * hasta, q + 4 * hasta, 4) == 0) hasta--;
        if (de < x0) x0 = de;
        if (hasta > x1) x1 = hasta;
        if (j < y0) y0 = j;
        y1 = j;
    }
    free(x);
    free(y);
    if (!bien) return -1;
    if (y1 < 0) return 0;
    if (caja) *caja = (kv_rect){(float)x0 * w / (float)pw, (float)y0 * h / (float)ph, (float)(x1 + 1) * w / (float)pw, (float)(y1 + 1) * h / (float)ph};
    return 1;
}

kv_err kv_doc_copiar_firmado(kv_doc *d, int64_t largo, const char *ruta, int fd) {
    if (!d || (!ruta && fd < 0) || largo <= 0 || (uint64_t)largo > d->n_archivo) return KV_E_ARGUMENTO;
    return kv_fichero_nuevo(d, ruta, fd, escribir_tramo, &(tramo){d, largo});
}
