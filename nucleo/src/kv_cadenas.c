/* SPDX-License-Identifier: AGPL-3.0-only */
/* Cadenas de los PDF: codificaciones, limpieza, XMP, fechas, URI y números de página. No toca el documento. */
#include "kv_nav_interno.h"

#include <stdarg.h>

/* ==================== Memoria que crece ==================== */

static bool caber(kv_buf *b, size_t n) {
    if (b->mal) return false;
    if (n < b->cap - b->n) return true; /* siempre queda sitio para el 0 final */
    if (n > SIZE_MAX / 4 - b->n) { b->mal = true; return false; }
    size_t cap = b->cap ? b->cap * 2 : 64;
    while (cap <= b->n + n) cap *= 2;
    char *s = realloc(b->s, cap);
    if (!s) { b->mal = true; return false; }
    b->s = s;
    b->cap = cap;
    return true;
}

void kv_buf_mas(kv_buf *b, const void *s, size_t n) {
    if (n == 0 || !caber(b, n)) return;
    memcpy(b->s + b->n, s, n);
    b->n += n;
}

void kv_buf_car(kv_buf *b, uint32_t u) {
    uint8_t c[4];
    size_t n;
    if (u > 0x10FFFF || (u >= 0xD800 && u <= 0xDFFF)) u = 0xFFFD;
    if (u < 0x80) {
        c[0] = (uint8_t)u;
        n = 1;
    } else if (u < 0x800) {
        c[0] = (uint8_t)(0xC0 | u >> 6);
        c[1] = (uint8_t)(0x80 | (u & 63));
        n = 2;
    } else if (u < 0x10000) {
        c[0] = (uint8_t)(0xE0 | u >> 12);
        c[1] = (uint8_t)(0x80 | (u >> 6 & 63));
        c[2] = (uint8_t)(0x80 | (u & 63));
        n = 3;
    } else {
        c[0] = (uint8_t)(0xF0 | u >> 18);
        c[1] = (uint8_t)(0x80 | (u >> 12 & 63));
        c[2] = (uint8_t)(0x80 | (u >> 6 & 63));
        c[3] = (uint8_t)(0x80 | (u & 63));
        n = 4;
    }
    kv_buf_mas(b, c, n);
}

void kv_buf_f(kv_buf *b, const char *formato, ...) {
    va_list v;
    va_start(v, formato);
    int n = vsnprintf(NULL, 0, formato, v);
    va_end(v);
    if (n <= 0 || !caber(b, (size_t)n)) return;
    va_start(v, formato);
    vsnprintf(b->s + b->n, (size_t)n + 1, formato, v);
    va_end(v);
    b->n += (size_t)n;
}

char *kv_buf_fin(kv_buf *b) {
    char *s = b->s;
    if (b->mal || b->n == 0) {
        free(s);
        s = NULL;
    } else {
        s[b->n] = '\0';
    }
    memset(b, 0, sizeof(*b));
    return s;
}

/* ==================== Codificaciones ==================== */

/* Largo del carácter UTF-8 que empieza en p, o 0 si no es válido (tampoco los alargados ni los sustitutos). */
static size_t utf8_uno(const uint8_t *p, const uint8_t *fin, uint32_t *u) {
    uint8_t c = p[0];
    if (c < 0x80) { *u = c; return 1; }
    size_t n = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    if (n == 0 || (size_t)(fin - p) < n) return 0;
    uint32_t v = c & (0x7Fu >> n);
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) return 0;
        v = v << 6 | (p[i] & 0x3Fu);
    }
    if ((n == 3 && (v < 0x800 || (v >= 0xD800 && v <= 0xDFFF))) || (n == 4 && (v < 0x10000 || v > 0x10FFFF))) return 0;
    *u = v;
    return n;
}

uint32_t kv_utf8_leer(const uint8_t **p, const uint8_t *fin) {
    uint32_t u;
    size_t n = utf8_uno(*p, fin, &u);
    *p += n ? n : 1;
    return n ? u : 0xFFFD;
}

/* Válida y con algo que no sea ASCII. */
static bool parece_utf8(const uint8_t *s, size_t n) {
    bool alto = false;
    for (const uint8_t *p = s, *fin = s + n; p < fin;) {
        uint32_t u;
        size_t k = utf8_uno(p, fin, &u);
        if (k == 0) return false;
        alto |= k > 1;
        p += k;
    }
    return alto;
}

/* PDFDocEncoding (ISO 32000-1, D.3): lo que no coincide con Latin-1. */
static uint32_t pdfdoc(uint8_t c) {
    static const uint16_t bajo[8] = {0x02D8, 0x02C7, 0x02C6, 0x02D9, 0x02DD, 0x02DB, 0x02DA, 0x02DC}; /* 18..1F */
    static const uint16_t alto[33] = { /* 80..A0 */
        0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x0192, 0x2044, 0x2039, 0x203A, 0x2212,
        0x2030, 0x201E, 0x201C, 0x201D, 0x2018, 0x2019, 0x201A, 0x2122, 0xFB01, 0xFB02, 0x0141,
        0x0152, 0x0160, 0x0178, 0x017D, 0x0131, 0x0142, 0x0153, 0x0161, 0x017E, 0xFFFD, 0x20AC,
    };
    if (c >= 0x18 && c < 0x20) return bajo[c - 0x18];
    if (c >= 0x80 && c <= 0xA0) return alto[c - 0x80];
    return c;
}

/* ==================== Limpieza ==================== */

enum { TOPE_LINEA = 4096 };

typedef struct limpio {
    kv_buf b;
    kv_limpieza modo;
    bool blanco;  /* KV_LINEA: hay un espacio pendiente */
    bool cr;      /* lo último fue \r */
    bool lleno;
} limpio;

static void echar(limpio *l, uint32_t u) {
    if (l->lleno || u == 0) return;
    if (l->modo == KV_CRUDO) { kv_buf_car(&l->b, u); return; }
    if (u == '\n' && l->cr) { l->cr = false; return; }
    l->cr = u == '\r';
    bool salto = (u >= '\n' && u <= '\r') || u == 0x85 || u == 0x2028 || u == 0x2029;
    bool control = !salto && u != '\t' && (u < 0x20 || (u >= 0x7F && u < 0xA0));
    if (control && l->modo == KV_PARRAFO) return;
    /* marcas de orden, no caracteres y los que fuerzan el sentido de la escritura (sirven para disfrazar nombres) */
    if (u == 0xFEFF || u == 0x202D || u == 0x202E || (u >= 0xFFF9 && u <= 0xFFFB) || (u & 0xFFFE) == 0xFFFE) return;
    if (l->modo == KV_PARRAFO) {
        kv_buf_car(&l->b, salto ? '\n' : u);
        return;
    }
    if (salto || control || u == '\t' || u == ' ' || u == 0xA0) {
        l->blanco = l->b.n > 0;
        return;
    }
    if (l->b.n > TOPE_LINEA) {
        kv_buf_car(&l->b, 0x2026);
        l->lleno = true;
        return;
    }
    if (l->blanco) kv_buf_car(&l->b, ' ');
    l->blanco = false;
    kv_buf_car(&l->b, u);
}

static char *limpio_fin(limpio *l) {
    if (l->modo == KV_PARRAFO)
        while (l->b.n > 0 && strchr(" \t\n", l->b.s[l->b.n - 1])) l->b.n--;
    return kv_buf_fin(&l->b);
}

/* Las cadenas Unicode pueden llevar el idioma entre dos U+001B (7.9.2.2): cuántas unidades hay que saltar en `i`. */
static size_t idioma(const uint8_t *s, size_t n, size_t i, size_t ancho, size_t byte) {
    for (size_t k = 1; k <= 8 && i + k * ancho + ancho <= n; k++) {
        uint8_t c = s[i + k * ancho + byte];
        if (ancho == 2 && s[i + k * ancho + 1 - byte] != 0) break;
        if (c == 0x1B) return k + 1;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-')) break;
    }
    return 0;
}

static void echar_cadena(limpio *l, const uint8_t *s, size_t n) {
    bool be = n >= 2 && s[0] == 0xFE && s[1] == 0xFF, le = n >= 2 && s[0] == 0xFF && s[1] == 0xFE;
    if (be || le) {
        size_t bajo = be ? 1 : 0; /* sitio del byte bajo */
        for (size_t i = 2; i + 2 <= n;) {
            uint32_t u = (uint32_t)s[i + 1 - bajo] << 8 | s[i + bajo];
            size_t salto = u == 0x1B ? idioma(s, n, i, 2, bajo) : 0;
            if (salto) { i += 2 * salto; continue; }
            i += 2;
            if (u >= 0xD800 && u < 0xDC00 && i + 2 <= n) {
                uint32_t v = (uint32_t)s[i + 1 - bajo] << 8 | s[i + bajo];
                if (v >= 0xDC00 && v < 0xE000) {
                    u = 0x10000 + ((u - 0xD800) << 10 | (v - 0xDC00));
                    i += 2;
                }
            }
            echar(l, u >= 0xD800 && u < 0xE000 ? 0xFFFD : u);
        }
        return;
    }
    bool bom = n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF;
    /* Hay programas que escriben UTF-8 sin BOM. Que un texto en PDFDocEncoding con acentos sea por azar UTF-8 válido no
     * pasa en la práctica. */
    if (bom || parece_utf8(s, n)) {
        const uint8_t *p = s + (bom ? 3 : 0), *fin = s + n;
        while (p < fin) {
            size_t salto = *p == 0x1B ? idioma(s, n, (size_t)(p - s), 1, 0) : 0;
            if (salto) p += salto;
            else echar(l, kv_utf8_leer(&p, fin));
        }
        return;
    }
    for (size_t i = 0; i < n; i++) echar(l, pdfdoc(s[i]));
}

char *kv_cadena(const uint8_t *s, size_t n, kv_limpieza modo) {
    limpio l = {.modo = modo};
    if (s) echar_cadena(&l, s, n);
    return limpio_fin(&l);
}

/* ==================== XML ==================== */

static const uint8_t *buscar(const uint8_t *s, const uint8_t *fin, const char *que) {
    size_t n = strlen(que);
    return s < fin ? memmem(s, (size_t)(fin - s), que, n) : NULL;
}

static bool empieza(const uint8_t *s, const uint8_t *fin, const char *que) {
    size_t n = strlen(que);
    return (size_t)(fin - s) >= n && memcmp(s, que, n) == 0;
}

/* Entidad en p ('&'). Devuelve su largo, o 0 si no lo es. */
static size_t entidad(const uint8_t *p, const uint8_t *fin, uint32_t *u) {
    static const struct { const char *s; uint32_t u; } fijas[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&nbsp;", ' '},
    };
    for (size_t i = 0; i < sizeof(fijas) / sizeof(*fijas); i++)
        if (empieza(p, fin, fijas[i].s)) { *u = fijas[i].u; return strlen(fijas[i].s); }
    if (!empieza(p, fin, "&#")) return 0;
    const uint8_t *q = p + 2;
    uint32_t base = 10, v = 0;
    if (q < fin && (*q == 'x' || *q == 'X')) { base = 16; q++; }
    const uint8_t *cifras = q;
    for (; q < fin && q - cifras < 8; q++) {
        uint32_t c = *q >= '0' && *q <= '9' ? *q - '0' : (*q | 32) >= 'a' && (*q | 32) <= 'f' ? (*q | 32) - 'a' + 10u : 99u;
        if (c >= base) break;
        v = v * base + c;
        if (v > 0x10FFFF) v = 0xFFFD;
    }
    if (q == cifras || q >= fin || *q != ';') return 0;
    *u = v;
    return (size_t)(q + 1 - p);
}

static void echar_xml(limpio *l, const uint8_t *p, const uint8_t *fin) {
    while (p < fin) {
        uint32_t u;
        size_t n;
        if (*p == '<') {
            if (empieza(p, fin, "<![CDATA[")) {
                const uint8_t *q = buscar(p, fin, "]]>");
                const uint8_t *tope = q ? q : fin;
                for (p += 9; p < tope;) echar(l, kv_utf8_leer(&p, tope));
                p = q ? q + 3 : fin;
                continue;
            }
            const uint8_t *q = memchr(p, '>', (size_t)(fin - p));
            if (empieza(p, fin, "</p>") || empieza(p, fin, "<br") || empieza(p, fin, "</div>")) echar(l, '\n');
            p = q ? q + 1 : fin;
        } else if (*p == '&' && (n = entidad(p, fin, &u)) != 0) {
            echar(l, u);
            p += n;
        } else {
            echar(l, kv_utf8_leer(&p, fin));
        }
    }
}

char *kv_xml_texto(const uint8_t *s, size_t n, kv_limpieza modo) {
    limpio l = {.modo = modo};
    if (s) echar_xml(&l, s, s + n);
    return limpio_fin(&l);
}

static bool blanco(uint8_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* Contenido del primer elemento no vacío con ese nombre en [p, fin). `atributos`: su etiqueta de apertura. */
static bool elemento(const uint8_t *p, const uint8_t *fin, const char *nombre, const uint8_t **ini, const uint8_t **tope,
                     const uint8_t **atributos) {
    char abre[32], cierra[32];
    snprintf(abre, sizeof(abre), "<%s", nombre);
    snprintf(cierra, sizeof(cierra), "</%s", nombre);
    size_t n = strlen(abre);
    while ((p = buscar(p, fin, abre)) != NULL) {
        const uint8_t *a = p;
        p += n;
        if (p >= fin || !(blanco(*p) || *p == '>')) continue;
        const uint8_t *q = memchr(p, '>', (size_t)(fin - p));
        if (!q) return false;
        if (q[-1] == '/') { p = q; continue; }
        const uint8_t *c = buscar(q + 1, fin, cierra);
        if (!c) return false;
        *ini = q + 1;
        *tope = c;
        if (atributos) *atributos = a;
        return true;
    }
    return false;
}

static char *xmp_campo(const uint8_t *x, const uint8_t *fin, const char *nombre, bool lista) {
    limpio l = {.modo = KV_LINEA};
    const uint8_t *a, *b, *i, *f, *etq;
    if (elemento(x, fin, nombre, &a, &b, NULL)) {
        const uint8_t *p = a, *mejor = NULL, *mejor_f = NULL;
        bool hay = false;
        while (elemento(p, b, "rdf:li", &i, &f, &etq)) {
            if (lista) {
                if (hay) { echar(&l, ','); echar(&l, ' '); }
                echar_xml(&l, i, f);
            } else if (!mejor || buscar(etq, i, "x-default")) {
                mejor = i;
                mejor_f = f;
            }
            hay = true;
            p = f;
        }
        if (mejor) echar_xml(&l, mejor, mejor_f);
        else if (!hay) echar_xml(&l, a, b);
        return limpio_fin(&l);
    }
    /* forma abreviada: atributo de rdf:Description */
    size_t n = strlen(nombre);
    for (const uint8_t *p = x; (p = buscar(p, fin, nombre)) != NULL;) {
        const uint8_t *q = p + n;
        bool suelto = p > x && blanco(p[-1]);
        p = q;
        while (q < fin && blanco(*q)) q++;
        if (!suelto || q >= fin || *q != '=') continue;
        do q++; while (q < fin && blanco(*q));
        if (q >= fin || (*q != '"' && *q != '\'')) continue;
        const uint8_t *c = memchr(q + 1, *q, (size_t)(fin - q - 1));
        if (!c) break;
        echar_xml(&l, q + 1, c);
        break;
    }
    return limpio_fin(&l);
}

char *kv_xmp(const uint8_t *x, size_t n, const char *clave) {
    static const struct { const char *clave, *campo; bool lista; } tabla[] = {
        {"Title", "dc:title", false},           {"Author", "dc:creator", true},
        {"Subject", "dc:description", false},   {"Keywords", "pdf:Keywords", false},
        {"Keywords", "dc:subject", true},       {"Creator", "xmp:CreatorTool", false},
        {"Producer", "pdf:Producer", false},    {"CreationDate", "xmp:CreateDate", false},
        {"ModDate", "xmp:ModifyDate", false},
    };
    char *otro = NULL, *r = NULL;
    if (n >= 2 && ((x[0] == 0xFE && x[1] == 0xFF) || (x[0] == 0xFF && x[1] == 0xFE))) {
        otro = kv_cadena(x, n, KV_CRUDO);
        if (!otro) return NULL;
        x = (const uint8_t *)otro;
        n = strlen(otro);
    }
    for (size_t i = 0; i < sizeof(tabla) / sizeof(*tabla) && !r; i++)
        if (strcmp(tabla[i].clave, clave) == 0) r = xmp_campo(x, x + n, tabla[i].campo, tabla[i].lista);
    free(otro);
    return r;
}

/* ==================== Fechas ==================== */

/* Dos cifras entre `lo` y `hi`; -1 si no las hay. */
static int dos(const char **p, int lo, int hi) {
    const char *s = *p;
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') return -1;
    int v = (s[0] - '0') * 10 + s[1] - '0';
    if (v < lo || v > hi) return -1;
    *p += 2;
    return v;
}

char *kv_fecha(char *s) {
    if (!s) return NULL;
    const char *p = strncmp(s, "D:", 2) == 0 ? s + 2 : s;
    for (int i = 0; i < 4; i++)
        if (p[i] < '0' || p[i] > '9') return s;
    if (p == s && p[4] == '-') return s; /* ya venía en ISO 8601 */
    kv_buf b = {0};
    kv_buf_mas(&b, p, 4);
    p += 4;
    int mes = dos(&p, 1, 12), dia = mes < 0 ? -1 : dos(&p, 1, 31), h = dia < 0 ? -1 : dos(&p, 0, 23);
    if (mes >= 0) kv_buf_f(&b, "-%02d", mes);
    if (dia >= 0) kv_buf_f(&b, "-%02d", dia);
    if (h >= 0) {
        int m = dos(&p, 0, 59), seg = m < 0 ? -1 : dos(&p, 0, 59);
        kv_buf_f(&b, "T%02d:%02d:%02d", h, m < 0 ? 0 : m, seg < 0 ? 0 : seg);
        if (*p == 'Z') {
            p += strlen(p);
            kv_buf_car(&b, 'Z');
        } else if (*p == '+' || *p == '-') {
            char signo = *p++;
            int zh = dos(&p, 0, 23);
            if (*p == '\'') p++;
            int zm = zh < 0 ? -1 : dos(&p, 0, 59);
            if (*p == '\'') p++;
            if (zh >= 0) kv_buf_f(&b, "%c%02d:%02d", signo, zh, zm < 0 ? 0 : zm);
        }
    }
    char *r = *p == '\0' ? kv_buf_fin(&b) : NULL;
    free(b.s);
    if (!r) return s;
    free(s);
    return r;
}

/* ==================== URI ==================== */

static size_t esquema(const char *s) {
    size_t n = 0;
    while ((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') ||
           (n > 0 && ((s[n] >= '0' && s[n] <= '9') || s[n] == '+' || s[n] == '-' || s[n] == '.')))
        n++;
    return s[n] == ':' ? n : 0;
}

/* Esquema permitido y con algo detrás. Lo deja en minúsculas. */
static bool permitida(char *s) {
    static const char *const con_servidor[] = {"http", "https", "ftp"}, *const sueltos[] = {"mailto", "tel"};
    size_t n = esquema(s);
    for (size_t i = 0; i < n; i++)
        if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] + 32);
    for (size_t i = 0; n && i < 3; i++)
        if (strlen(con_servidor[i]) == n && memcmp(s, con_servidor[i], n) == 0)
            return s[n + 1] == '/' && s[n + 2] == '/' && s[n + 3] && !strchr("/?#", s[n + 3]);
    for (size_t i = 0; n && i < 2; i++)
        if (strlen(sueltos[i]) == n && memcmp(s, sueltos[i], n) == 0) return s[n + 1] != '\0';
    return false;
}

/* Resuelve `rel` contra `base` (RFC 3986, 5.2). `base` ya ha pasado por permitida(). */
static char *unir(const char *base, const char *rel) {
    size_t e = esquema(base);
    if (base[e + 1] != '/') return NULL; /* mailto y tel no sirven de base */
    size_t aut = e + 3 + strcspn(base + e + 3, "/?#");
    size_t cam = aut + strcspn(base + aut, "?#"), con = cam + strcspn(base + cam, "#");
    kv_buf b = {0};
    if (rel[0] == '/' && rel[1] == '/') {
        kv_buf_mas(&b, base, e + 1);
        kv_buf_mas(&b, rel, strlen(rel));
        return kv_buf_fin(&b);
    }
    kv_buf_mas(&b, base, rel[0] == '/' ? aut : rel[0] == '?' ? cam : rel[0] == '#' ? con : aut);
    if (strchr("/?#", rel[0]) == NULL) {
        while (cam > aut && base[cam - 1] != '/') cam--;
        if (cam == aut) kv_buf_car(&b, '/');
        else kv_buf_mas(&b, base + aut, cam - aut);
    }
    kv_buf_mas(&b, rel, strlen(rel));
    char *s = kv_buf_fin(&b);
    if (!s || rel[0] == '?' || rel[0] == '#') return s;
    /* fuera los segmentos «.» y «..» del camino */
    char *o = s + aut, *p = o;
    while (*p && !strchr("?#", *p)) { /* en p hay una barra */
        size_t n = 1 + strcspn(p + 1, "/?#");
        bool uno = n == 2 && p[1] == '.', dos_ = n == 3 && p[1] == '.' && p[2] == '.';
        if (dos_)
            while (o > s + aut && *--o != '/') {}
        if (!uno && !dos_) {
            memmove(o, p, n);
            o += n;
        } else if (p[n] != '/') {
            *o++ = '/';
        }
        p += n;
    }
    memmove(o, p, strlen(p) + 1);
    return s;
}

char *kv_uri(const uint8_t *s, size_t n, const char *base) {
    enum { TOPE = 1 << 15 };
    if (!s || n > TOPE) return NULL;
    char *t = kv_cadena(s, n, KV_CRUDO);
    if (!t) return NULL;
    kv_buf b = {0};
    size_t largo = strlen(t);
    while (largo > 0 && (uint8_t)t[largo - 1] <= ' ') largo--;
    for (size_t i = 0; i < largo; i++) {
        uint8_t c = (uint8_t)t[i];
        if (c < ' ' || c == 0x7F || (c == ' ' && b.n == 0)) continue;
        if (c >= 0x80 || strchr(" \"<>\\^`{|}", c)) kv_buf_f(&b, "%%%02X", c);
        else kv_buf_car(&b, c);
    }
    free(t);
    t = kv_buf_fin(&b);
    if (t && esquema(t) == 0) {
        char *r = NULL;
        if (strncmp(t, "www.", 4) == 0) {
            kv_buf_f(&b, "http://%s", t);
            r = kv_buf_fin(&b);
        } else if (base) {
            r = unir(base, t);
        }
        free(t);
        t = r;
    }
    if (t && permitida(t)) return t;
    free(t);
    return NULL;
}

/* ==================== Números de página ==================== */

void kv_numero(kv_buf *b, int64_t n, char estilo) {
    enum { TOPE_ROMANO = 20000, TOPE_LETRAS = 26 * 40 }; /* más allá, en cifras */
    if ((estilo == 'R' || estilo == 'r') && n > 0 && n < TOPE_ROMANO) {
        static const struct { int v; const char *s; } t[] = {
            {1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"}, {90, "xc"}, {50, "l"},
            {40, "xl"},  {10, "x"},   {9, "ix"},  {5, "v"},    {4, "iv"},  {1, "i"},
        };
        for (size_t i = 0; i < sizeof(t) / sizeof(*t); i++)
            for (; n >= t[i].v; n -= t[i].v)
                for (const char *s = t[i].s; *s; s++) kv_buf_car(b, (uint32_t)(estilo == 'R' ? *s - 32 : *s));
    } else if ((estilo == 'A' || estilo == 'a') && n > 0 && n <= TOPE_LETRAS) {
        for (int64_t i = (n - 1) / 26; i >= 0; i--) kv_buf_car(b, (uint32_t)(estilo + (n - 1) % 26));
    } else {
        kv_buf_f(b, "%lld", (long long)n);
    }
}
