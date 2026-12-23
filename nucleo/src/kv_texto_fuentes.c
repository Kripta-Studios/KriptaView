/* SPDX-License-Identifier: AGPL-3.0-only */
/* Fuentes, solo para leer: de cada código, su texto (/ToUnicode, /Encoding, CMap) y su avance (/Widths, /W). No abre el
 * programa de la fuente salvo que falte alguno de los dos. */
#include "kv_texto_motor.h"

#include "kv_cid.h"
#include "kv_unicode.h"

enum { MAX_RANGOS = 1 << 18, MAX_VARIOS = 1 << 20, MAX_CMAP = 8 << 20, MAX_PROGRAMA = 48 << 20 };

/* ==================== Utilidades ==================== */

static size_t hueco_de(const kvm_mapa *m, uint64_t k) {
    size_t i = (size_t)((k * 0x9E3779B97F4A7C15ull) >> 20) & (m->cap - 1);
    while (m->k[i] && m->k[i] != k) i = (i + 1) & (m->cap - 1);
    return i;
}

bool kvm_mapa_buscar(const kvm_mapa *m, uint64_t k, void **v) {
    if (!m->n) return false;
    size_t i = hueco_de(m, k);
    if (!m->k[i]) return false;
    if (v) *v = m->v[i];
    return true;
}

bool kvm_mapa_poner(kvm_mapa *m, uint64_t k, void *v) {
    if (m->n * 2 >= m->cap) {
        kvm_mapa g = {.cap = m->cap ? m->cap * 2 : 64, .n = m->n};
        g.k = calloc(g.cap, sizeof(*g.k));
        g.v = calloc(g.cap, sizeof(*g.v));
        if (!g.k || !g.v) {
            free(g.k);
            free(g.v);
            return false;
        }
        for (size_t i = 0; i < m->cap; i++) {
            if (!m->k[i]) continue;
            size_t j = hueco_de(&g, m->k[i]);
            g.k[j] = m->k[i];
            g.v[j] = m->v[i];
        }
        free(m->k);
        free(m->v);
        *m = g;
    }
    size_t i = hueco_de(m, k);
    if (!m->k[i]) m->n++;
    m->k[i] = k;
    m->v[i] = v;
    return true;
}

void kvm_mapa_vaciar(kvm_mapa *m) {
    free(m->k);
    free(m->v);
    memset(m, 0, sizeof(*m));
}

static bool es_flate(const bp_val *f) {
    return f && f->type == BP_VAL_NAME && (strcmp(f->u.str.s, "FlateDecode") == 0 || strcmp(f->u.str.s, "Fl") == 0);
}

uint8_t *kvm_leer_flujo(bp_doc *b, bp_arena *a, const bp_val *stm, size_t tope, size_t *n) {
    *n = 0;
    if (!stm || stm->type != BP_VAL_STREAM) return NULL;
    size_t pos = stm->u.stream.data_off, len = stm->u.stream.data_len;
    if (pos > b->data_len || len > b->data_len - pos || len == 0) return NULL;
    const bp_val *dic = stm->u.stream.dict;
    const bp_val *fil = bp_dict_get_resolved(b, a, dic, "Filter");
    const bp_val *par = bp_dict_get_resolved(b, a, dic, "DecodeParms");
    if (fil && fil->type == BP_VAL_ARRAY && fil->u.arr.len == 1) {
        fil = bp_resolve(b, a, fil->u.arr.items[0]);
        if (par && par->type == BP_VAL_ARRAY) par = par->u.arr.len ? bp_resolve(b, a, par->u.arr.items[0]) : NULL;
    }
    bool ninguno = !fil || (fil->type == BP_VAL_ARRAY && fil->u.arr.len == 0);
    bool pred = par && (par->type != BP_VAL_DICT || bp_val_int(bp_dict_get_resolved(b, a, par, "Predictor"), 1) > 1);
    uint8_t *d;
    if (ninguno) {
        if (len > tope) len = tope;
        if (!(d = malloc(len))) return NULL;
        int64_t r = bp_doc_read_bytes(b, d, len, pos);
        if (r > 0) *n = (size_t)r;
        return d;
    }
    bool flate = es_flate(fil) && !pred;
    /* De una vez, lo que no puede inflarse demasiado: es varias veces más rápido que a trozos. */
    if (flate ? len <= (64u << 10) : len <= (2u << 20)) {
#if defined(KV_MOTOR_CIFRA)
        bp_dec_pagina(b);
#endif
        if ((d = bp_decode_stream(b, a, stm, n)) != NULL) {
            if (*n > tope) *n = tope;
            return d;
        }
    }
    if (!flate) return NULL;
    bp_flate_stream *fs = bp_flate_stream_open(b, pos, len);
    if (!fs) return NULL;
    size_t cap = len < tope / 4 ? len * 4 : tope, k = 0;
    bool fin = false;
    d = malloc(cap);
    while (d && !fin && k < tope) {
        if (k == cap) {
            cap = cap > tope / 2 ? tope : cap * 2;
            uint8_t *g = realloc(d, cap);
            if (!g) break;
            d = g;
        }
        int64_t r = bp_flate_stream_read(fs, d + k, cap - k, &fin);
        if (r <= 0) break; /* roto o cortado: vale lo que haya salido */
        k += (size_t)r;
    }
    bp_flate_stream_close(fs);
    *n = k;
    return d;
}

/* ==================== CMap ==================== */

typedef enum lex_tipo { LEX_FIN, LEX_HEX, LEX_ENTERO, LEX_NOMBRE, LEX_PALABRA, LEX_OTRO } lex_tipo;
typedef struct lex {
    const uint8_t *p, *e;
    lex_tipo tipo;
    uint32_t v;       /* entero, o los últimos cuatro bytes del hexadecimal */
    int nb;           /* bytes del hexadecimal */
    const uint8_t *s; /* el texto; del hexadecimal, lo de dentro */
    size_t n;
} lex;

static int hexa(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
static bool blanco(int c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0; }
static bool delimita(int c) {
    return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%';
}

static void lex_sig(lex *l) {
    const uint8_t *p = l->p, *e = l->e;
    while (p < e && (blanco(*p) || *p == '%')) {
        if (*p == '%') while (p < e && *p != '\n' && *p != '\r') p++;
        else p++;
    }
    l->s = p;
    l->v = 0;
    l->tipo = LEX_FIN;
    if (p >= e) {
        l->p = e;
        return;
    }
    int c = *p;
    if (c == '<' && !(p + 1 < e && p[1] == '<')) {
        int nd = 0;
        l->s = ++p;
        for (; p < e && *p != '>'; p++) {
            int h = hexa(*p);
            if (h < 0) continue;
            l->v = l->v << 4 | (uint32_t)h;
            nd++;
        }
        if (nd & 1) l->v <<= 4;
        l->nb = (nd + 1) / 2;
        l->n = (size_t)(p - l->s);
        l->tipo = LEX_HEX;
        l->p = p < e ? p + 1 : e;
        return;
    }
    if (c == '/' || !delimita(c)) {
        bool num = c != '/';
        if (!num) l->s = ++p;
        for (; p < e && !blanco(*p) && !delimita(*p); p++) {
            if (*p < '0' || *p > '9' || p - l->s > 9) num = false;
            else l->v = l->v * 10 + (uint32_t)(*p - '0');
        }
        l->tipo = c == '/' ? LEX_NOMBRE : num ? LEX_ENTERO : LEX_PALABRA;
    } else {
        p++;
        l->tipo = LEX_OTRO;
    }
    l->n = (size_t)(p - l->s);
    l->p = p;
}

static bool lex_es(const lex *l, const char *s) { return l->n == strlen(s) && memcmp(l->s, s, l->n) == 0; }

static bool rango_mas(kvf_rangos *t, uint32_t a, uint32_t b, uint32_t v) {
    if (b < a) return true;
    if (t->n >= MAX_RANGOS) return false;
    if (t->n == t->cap) {
        int cap = t->cap ? t->cap * 2 : 64;
        kvf_rango *r = realloc(t->r, (size_t)cap * sizeof(*r));
        if (!r) return false;
        t->r = r;
        t->cap = cap;
    }
    t->r[t->n++] = (kvf_rango){a, b, v};
    return true;
}

static int cmp_rango(const void *x, const void *y) {
    const kvf_rango *a = x, *b = y;
    if (a->a != b->a) return a->a < b->a ? -1 : 1;
    return a->b > b->b ? -1 : a->b < b->b; /* el más corto, el último: gana en rango_buscar */
}

static const kvf_rango *rango_buscar(const kvf_rangos *t, uint32_t cod) {
    int lo = 0, hi = t->n;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (t->r[m].a <= cod) lo = m + 1;
        else hi = m;
    }
    for (int i = lo - 1; i >= 0 && i >= lo - 32; i--) /* pueden solaparse */
        if (cod <= t->r[i].b) return &t->r[i];
    return NULL;
}

static uint32_t varios_mas(kvf_fuente *f, const uint32_t *u, int n) {
    if (f->n_varios + n + 1 > f->cap_varios) {
        int cap = f->cap_varios ? f->cap_varios * 2 : 128;
        while (cap < f->n_varios + n + 1) cap *= 2;
        uint32_t *g = cap <= MAX_VARIOS ? realloc(f->varios, (size_t)cap * sizeof(*g)) : NULL;
        if (!g) return 0;
        f->varios = g;
        f->cap_varios = cap;
    }
    uint32_t pos = (uint32_t)f->n_varios;
    f->varios[pos] = (uint32_t)n;
    memcpy(f->varios + pos + 1, u, (size_t)n * sizeof(*u));
    f->n_varios += n + 1;
    return KVF_VARIOS | pos;
}

/* Destino de /ToUnicode, UTF-16BE en hexadecimal: hasta `tope` caracteres. */
static int destino(const lex *l, uint32_t *u, int tope) {
    int n = 0, nd = 0;
    uint32_t v = 0, alto = 0;
    int por = l->nb <= 1 ? 2 : 4; /* <41>: un byte suelto */
    for (size_t i = 0; i < l->n && n < tope; i++) {
        int h = hexa(l->s[i]);
        if (h < 0) continue;
        v = v << 4 | (uint32_t)h;
        if (++nd < por) continue;
        if (v >= 0xD800 && v < 0xDC00) {
            alto = v;
        } else {
            if (v >= 0xDC00 && v < 0xE000) v = alto ? 0x10000 + ((alto - 0xD800) << 10) + (v - 0xDC00) : 0xFFFD;
            if (v != 0xFEFF && v != 0) u[n++] = v;
            alto = 0;
        }
        nd = 0;
        v = 0;
    }
    return n;
}

static uint32_t valor_de(kvf_fuente *f, const lex *l, uint32_t suma) {
    uint32_t u[32];
    int n = destino(l, u, 32);
    if (n == 0) return l->nb == 0 ? KVF_NADA : 0;
    u[n - 1] += suma;
    return n == 1 ? u[0] : varios_mas(f, u, n);
}

/* /ToUnicode (bfchar, bfrange) si `uni`, o el CMap de /Encoding (codespacerange, cidchar, cidrange). */
static void cmap_leer(kvf_fuente *f, const uint8_t *d, size_t n, bool uni) {
    lex l = {.p = d, .e = d + n};
    kvf_rangos *t = uni ? &f->uni : &f->cid;
    bool wmode = false;
    for (lex_sig(&l); l.tipo != LEX_FIN; lex_sig(&l)) {
        if (l.tipo == LEX_ENTERO && wmode && !uni && l.v == 1) f->vertical = true;
        wmode = l.tipo == LEX_NOMBRE && lex_es(&l, "WMode");
        if (l.tipo != LEX_PALABRA || l.n < 9 || memcmp(l.s, "begin", 5) != 0) continue;
        if (lex_es(&l, "begincodespacerange")) {
            for (lex_sig(&l); l.tipo == LEX_HEX; lex_sig(&l)) {
                kvf_espacio s = {l.v, 0, l.nb};
                lex_sig(&l);
                if (l.tipo != LEX_HEX) break;
                s.b = l.v;
                if (!uni && f->n_esp < 32 && s.nb >= 1 && s.nb <= 4) f->esp[f->n_esp++] = s;
            }
        } else if (lex_es(&l, uni ? "beginbfchar" : "begincidchar")) {
            for (lex_sig(&l); l.tipo == LEX_HEX; lex_sig(&l)) {
                uint32_t a = l.v;
                lex_sig(&l);
                if (l.tipo != (uni ? LEX_HEX : LEX_ENTERO)) break;
                if (!rango_mas(t, a, a, uni ? valor_de(f, &l, 0) : l.v)) return;
            }
        } else if (lex_es(&l, uni ? "beginbfrange" : "begincidrange")) {
            for (lex_sig(&l); l.tipo == LEX_HEX; lex_sig(&l)) {
                uint32_t a = l.v;
                lex_sig(&l);
                if (l.tipo != LEX_HEX) break;
                uint32_t b = l.v;
                lex_sig(&l);
                if (uni && l.tipo == LEX_OTRO && l.s[0] == '[') {
                    uint32_t c = a;
                    for (lex_sig(&l); l.tipo == LEX_HEX; lex_sig(&l), c++)
                        if (c >= a && c <= b && !rango_mas(t, c, c, valor_de(f, &l, 0))) return;
                    continue;
                }
                if (l.tipo != (uni ? LEX_HEX : LEX_ENTERO)) break;
                uint32_t v = uni ? valor_de(f, &l, 0) : l.v;
                /* «<0000> <FFFF> <0000>», de mPDF y TCPDF: solo el primero se queda sin carácter */
                if (uni && v == 0 && l.v == 0 && b > a) {
                    if (!rango_mas(t, a, a, 0) || !rango_mas(t, a + 1, b, 1)) return;
                    continue;
                }
                if (uni && v >= KVF_VARIOS && v != KVF_NADA) { /* crece el último carácter de cada secuencia */
                    for (uint32_t i = 0; i < 256 && b >= a && i <= b - a; i++)
                        if (!rango_mas(t, a + i, a + i, i ? valor_de(f, &l, i) : v)) return;
                } else if (!rango_mas(t, a, b, v)) {
                    return;
                }
            }
        }
    }
}

static void rangos_ordenar(kvf_rangos *t) {
    if (t->n > 1) qsort(t->r, (size_t)t->n, sizeof(*t->r), cmp_rango);
}

static uint32_t uni_de(const kvf_fuente *f, uint32_t cod) {
    const kvf_rango *r = rango_buscar(&f->uni, cod);
    if (!r) return 0;
    if (r->v == 0 || r->v >= KVF_VARIOS) return r->v;
    uint32_t u = r->v + (cod - r->a);
    return u <= 0x10FFFF ? u : 0;
}

static void leer_tounicode(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *fd) {
    const bp_val *tu = bp_dict_get_resolved(b, a, fd, "ToUnicode");
    if (!tu) return;
    if (tu->type == BP_VAL_NAME) {
        if (strncmp(tu->u.str.s, "Identity", 8) == 0 && f->compuesta) f->codigo_es_unicode = true;
        return;
    }
    size_t n;
    uint8_t *d = kvm_leer_flujo(b, a, tu, MAX_CMAP, &n);
    if (d) cmap_leer(f, d, n, true);
    f->coste += n * 4;
    free(d);
    rangos_ordenar(&f->uni);
}

/* ==================== Fuentes simples ==================== */

/* Nombres de TeX que no están en la lista de Adobe. Los de tamaños crecientes (parenleftBig, radicalbigg...) se buscan
 * sin el sufijo. */
static const struct { const char *s; uint16_t u; } tex[] = {
    {"bardbl", 0x2225}, {"negationslash", 0x338}, {"mapsto", 0x21A6}, {"epsilon1", 0x3F5}, {"lscript", 0x2113},
    {"triangleq", 0x225C}, {"vector", 0x20D7}, {"tie", 0x2040}, {"follows", 0x227B}, {"precedes", 0x227A},
    {"followsequal", 0x2AB0}, {"precedesequal", 0x2AAF}, {"lessorequalslant", 0x2A7D}, {"greaterorequalslant", 0x2A7E},
    {"lessmuch", 0x226A}, {"greatermuch", 0x226B}, {"similarequal", 0x2243}, {"asymptequal", 0x224D},
    {"equalorsimilar", 0x2243}, {"turnstileleft", 0x22A2}, {"turnstileright", 0x22A3}, {"latticetop", 0x22A4},
    {"floorleft", 0x230A}, {"floorright", 0x230B}, {"ceilingleft", 0x2308}, {"ceilingright", 0x2309},
    {"angbracketleft", 0x27E8}, {"angbracketright", 0x27E9}, {"circlemultiply", 0x2297}, {"circleplus", 0x2295},
    {"circleminus", 0x2296}, {"circledot", 0x2299}, {"circledivide", 0x2298}, {"openbullet", 0x25E6},
    {"diamondmath", 0x22C4}, {"unionmulti", 0x228E}, {"intersectionsq", 0x2293}, {"unionsq", 0x2294},
    {"subsetsqequal", 0x2291}, {"supersetsqequal", 0x2292}, {"coproduct", 0x2A3F}, {"contintegral", 0x222E},
    {"arrowdblright", 0x21D2}, {"arrowdblleft", 0x21D0}, {"arrownortheast", 0x2197}, {"arrowsoutheast", 0x2198},
    {"arrownorthwest", 0x2196}, {"arrowsouthwest", 0x2199}, {"arrowbothv", 0x2195}, {"arrowdblboth", 0x21D4},
    {"planckover2pi1", 0x210F}, {"planckover2pi", 0x210F}, {"square", 0x25A1}, {"squaresolid", 0x25A0},
    {"triangle", 0x25B3}, {"triangleinv", 0x25BD}, {"triangleleft", 0x25C1}, {"triangleright", 0x25B7},
    {"star", 0x22C6}, {"vextendsingle", 0x7C}, {"vextenddouble", 0x2225}, {"visiblespace", 0x20}, {"hatwide", 0x302},
    {"tildewide", 0x303}, {"summation", 0x2211}, {"product", 0x220F}, {"integral", 0x222B}, {"union", 0x222A},
    {"intersection", 0x2229}, {"logicaland", 0x2227}, {"logicalor", 0x2228}};

static uint32_t de_nombre_tex(const char *s, size_t n) {
    for (size_t i = 0; i < sizeof(tex) / sizeof(tex[0]); i++)
        if (strlen(tex[i].s) == n && memcmp(tex[i].s, s, n) == 0) return tex[i].u;
    static const char *const sufijo[] = {"bigg", "Bigg", "big", "Big", "text", "display"};
    for (size_t i = 0; i < 6; i++) {
        size_t m = strlen(sufijo[i]);
        char r[64];
        if (n <= m || n - m >= sizeof(r) || memcmp(s + n - m, sufijo[i], m) != 0) continue;
        memcpy(r, s, n - m);
        r[n - m] = 0;
        uint32_t u = kfp_unicode_de_nombre(r);
        return u ? u : de_nombre_tex(r, n - m);
    }
    return 0;
}

/* Texto de un nombre de glifo; 0 si no dice nada. */
static uint32_t de_nombre(kvf_fuente *f, const char *s, int cod, bool zapf) {
    if (!s || !s[0] || strcmp(s, ".notdef") == 0) return 0;
    size_t n = strlen(s);
    if (n > 200) return 0;
    if (strncmp(s, "uni", 3) == 0 && n > 7 && s[7] != '.') { /* uniXXXXYYYY: varios */
        uint32_t u[16];
        int k = 0;
        for (const char *p = s + 3; k < 16; p += 4) {
            uint32_t v = 0;
            int i = 0;
            for (; i < 4 && hexa((uint8_t)p[i]) >= 0; i++) v = v << 4 | (uint32_t)hexa((uint8_t)p[i]);
            if (i < 4) break;
            u[k++] = v;
        }
        if (k > 1) return varios_mas(f, u, k);
    }
    uint32_t u = kfp_unicode_de_nombre(s);
    if (u >= 0xF720 && u <= 0xF7FF) u -= 0xF700; /* versalitas y cifras antiguas de Adobe */
    if (u || (u = de_nombre_tex(s, strcspn(s, ".")))) return u;
    if (strchr(s, '_') && s[0] != '_') { /* f_f_i */
        uint32_t v[8];
        int k = 0;
        char t[64];
        for (const char *p = s; *p && *p != '.' && k < 8;) {
            size_t m = strcspn(p, "_.");
            if (m == 0 || m >= sizeof(t)) return 0;
            memcpy(t, p, m);
            t[m] = 0;
            if (!(v[k] = kfp_unicode_de_nombre(t))) return 0;
            k++;
            p += m + (p[m] == '_');
        }
        return k == 1 ? v[0] : varios_mas(f, v, k);
    }
    /* a65, C0065, G41...: el número es el propio código */
    size_t i = 0;
    while (i < n && i < 3 && !(s[i] >= '0' && s[i] <= '9')) i++;
    if (i == 0 || i == n || n - i > 6) return 0;
    char *fin;
    long dec = strtol(s + i, &fin, 10);
    if (zapf && *fin == 0 && i == 1 && s[0] == 'a') return kv_uni_zapf_nombre((int)dec);
    if ((*fin == 0 && dec == cod) || (strtol(s + i, &fin, 16) == cod && *fin == 0)) return kfp_unicode_base(1, cod);
    return 0;
}

/* Códigos bajos de los mapas de bits de TeX: ligaduras de OT1 y T1, y rayas. */
static uint32_t de_tex(int64_t c) {
    if (c >= 0x0B && c <= 0x0F) return (uint32_t)(0xFB00 + c - 0x0B);
    if (c >= 0x1B && c <= 0x1F) return (uint32_t)(0xFB00 + c - 0x1B);
    return c == 0x15 ? 0x2013 : c == 0x16 ? 0x2014 : 0;
}

/* Codificación propia de una fuente incrustada: nombres del /Encoding de un Type 1, que va sin cifrar, o los
 * latinos que tenga un CFF. */
static void codificacion_propia(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *desc, uint32_t u[256]) {
    size_t n = 0;
    uint8_t *d = kvm_leer_flujo(b, a, bp_dict_get_resolved(b, a, desc, "FontFile"), MAX_PROGRAMA, &n);
    f->coste += n;
    if (d) {
        lex l = {.p = d, .e = d + n};
        bool dentro = false;
        for (lex_sig(&l); l.tipo != LEX_FIN && !(l.tipo == LEX_PALABRA && lex_es(&l, "eexec")); lex_sig(&l)) {
            if (l.tipo == LEX_NOMBRE && lex_es(&l, "Encoding")) dentro = true;
            else if (dentro && l.tipo == LEX_PALABRA && (lex_es(&l, "def") || lex_es(&l, "readonly"))) break;
            else if (dentro && l.tipo == LEX_PALABRA && lex_es(&l, "dup")) {
                lex_sig(&l);
                uint32_t c = l.v;
                if (l.tipo != LEX_ENTERO || c > 255) continue;
                lex_sig(&l);
                char s[64];
                if (l.tipo != LEX_NOMBRE || l.n >= sizeof(s)) continue;
                memcpy(s, l.s, l.n);
                s[l.n] = 0;
                u[c] = de_nombre(f, s, (int)c, false);
            }
        }
        free(d);
        return;
    }
    d = kvm_leer_flujo(b, a, bp_dict_get_resolved(b, a, desc, "FontFile3"), MAX_PROGRAMA, &n);
    f->coste += n;
    kfp_fuente *p = d ? kfp_abrir(d, n, KFP_PISTA_AUTO) : NULL;
    if (p && kfp_clase(p) == KFP_CFF && !kfp_es_cid(p)) {
        int gid[256];
        f->coste += (size_t)kfp_n_glifos(p) * 256; /* los nombres se buscan uno a uno */
        for (int c = 0; c < 256; c++) gid[c] = kfp_gid_propio(p, c);
        for (int t = 0; t < 3; t++) {
            for (int k = 0; k < 256; k++) {
                const char *s = kfp_nombre_base(t, k);
                int g = s[0] ? kfp_gid_nombre(p, s) : -1;
                if (g <= 0) continue;
                for (int c = 0; c < 256; c++)
                    if (gid[c] == g && !u[c]) u[c] = kfp_unicode_base(t, k);
            }
        }
        /* y los de TeX: ligaduras, griego y signos */
        static const char *const otros[] = {
            "ff", "ffi", "ffl", "dotlessj", "Gamma", "Delta", "Theta", "Lambda", "Xi", "Pi", "Sigma", "Upsilon", "Phi", "Psi",
            "Omega", "alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta", "iota", "kappa", "lambda", "mu",
            "nu", "xi", "pi", "rho", "sigma", "tau", "upsilon", "phi", "chi", "psi", "omega", "theta1", "phi1", "sigma1",
            "omega1", "arrowleft", "arrowright", "arrowup", "arrowdown", "arrowboth", "infinity", "element", "minus",
            "lessequal", "greaterequal", "equivalence", "approxequal", "similar", "propersubset", "propersuperset",
            "reflexsubset", "reflexsuperset", "universal", "existential", "emptyset", "partialdiff", "gradient", "radical",
            "proportional", "perpendicular", "asteriskmath", "prime", "aleph"};
        size_t n_otros = sizeof(otros) / sizeof(otros[0]), n_tex = sizeof(tex) / sizeof(tex[0]);
        for (size_t k = 0; k < n_otros + n_tex; k++) {
            const char *s = k < n_otros ? otros[k] : tex[k - n_otros].s;
            int g = kfp_gid_nombre(p, s);
            for (int c = 0; g > 0 && c < 256; c++)
                if (gid[c] == g && !u[c]) u[c] = k < n_otros ? kfp_unicode_de_nombre(s) : tex[k - n_otros].u;
        }
    }
    if (p) kfp_cerrar(p);
    free(d);
}

static double numero(const bp_val *v, double def) {
    double r = bp_val_num(v, def);
    return fabs(r) < 1e6 ? r : def; /* también descarta NaN */
}

/* Mapas de bits de Ghostscript: [0 /a0 /a1 /a2...], numerados según van saliendo. El número no dice qué letra es, al
 * contrario que en los de TeX, que solo llevan los códigos que usan. */
static bool numerados(bp_doc *b, bp_arena *a, const bp_val *dif) {
    if (!dif || dif->type != BP_VAL_ARRAY || dif->u.arr.len < 4) return false;
    const bp_val *v = bp_resolve(b, a, dif->u.arr.items[0]);
    if (!v || v->type != BP_VAL_INT || bp_val_int(v, -1) != 0) return false;
    for (int i = 1; i < dif->u.arr.len; i++) {
        char s[16];
        snprintf(s, sizeof(s), "a%d", i - 1);
        if (!bp_val_is_name(bp_resolve(b, a, dif->u.arr.items[i]), s)) return false;
    }
    return true;
}

static void cargar_simple(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *fd, const bp_val *desc, const bp_val *res,
                          const char *nombre, bool tipo3) {
    const bp_val *sub = bp_dict_get_resolved(b, a, fd, "Subtype");
    const bp_val *bf = bp_dict_get_resolved(b, a, fd, "BaseFont");
    const char *base = bf && bf->type == BP_VAL_NAME ? bf->u.str.s : "";
    const char *mas = strchr(base, '+');
    if (mas) base = mas + 1;
    bool zapf = strstr(base, "Dingbats") != NULL, symbol = strncmp(base, "Symbol", 6) == 0;

    const bp_val *enc = bp_dict_get_resolved(b, a, fd, "Encoding"), *be = enc;
    if (enc && enc->type == BP_VAL_DICT) be = bp_dict_get_resolved(b, a, enc, "BaseEncoding");
    int tabla = bp_val_is_name(be, "WinAnsiEncoding") ? 1 : bp_val_is_name(be, "MacRomanEncoding") ? 2
              : bp_val_is_name(be, "StandardEncoding") ? 0 : -1;
    uint32_t u[256] = {0};
    if (tabla >= 0 && !symbol && !zapf) {
        for (int c = 0; c < 256; c++) u[c] = kfp_unicode_base(tabla, c);
    } else if (symbol || zapf) {
        for (int c = 0; c < 256; c++) u[c] = symbol ? kv_uni_symbol(c) : kv_uni_zapf(c);
    } else if (!tipo3) {
        if (desc) codificacion_propia(f, b, a, desc, u);
        int t = bp_val_is_name(sub, "TrueType") ? 1 : 0;
        for (int c = 0; c < 256; c++) {
            if (!u[c]) u[c] = kfp_unicode_base(t, c);
            if (!u[c]) u[c] = kfp_unicode_base(1, c);
        }
    }
    const bp_val *dif = enc && enc->type == BP_VAL_DICT ? bp_dict_get_resolved(b, a, enc, "Differences") : NULL;
    if (dif && dif->type == BP_VAL_ARRAY) {
        int64_t c = 0;
        int n = dif->u.arr.len < 4096 ? dif->u.arr.len : 4096;
        for (int i = 0; i < n; i++) {
            const bp_val *v = bp_resolve(b, a, dif->u.arr.items[i]);
            if (!v) continue;
            if (v->type != BP_VAL_NAME) c = bp_val_int(v, 0);
            else if (c >= 0 && c < 256) {
                u[c] = de_nombre(f, v->u.str.s, (int)c, zapf);
                /* un nombre inventado: queda el código, que suele ser el del carácter */
                if (!u[c] && strcmp(v->u.str.s, ".notdef") != 0) u[c] = c < 0x20 ? (tipo3 ? de_tex(c) : 0) : kfp_unicode_base(1, (int)c);
                c++;
            }
        }
    }
    if (tipo3 && numerados(b, a, dif)) memset(u, 0, sizeof(u));
    leer_tounicode(f, b, a, fd);

    const bp_val *w = bp_dict_get_resolved(b, a, fd, "Widths");
    double escala = 0.001;
    if (tipo3) {
        bp_mat fm = {0.001, 0, 0, 0.001, 0, 0};
        (void)bp_read_matrix(b, a, bp_dict_get(fd, "FontMatrix"), &fm);
        escala = fabs(fm.a) < 1e3 ? fm.a : 0.001;
        double caja[4], suma = 0;
        int cuantos = 0;
        for (int i = 0; w && w->type == BP_VAL_ARRAY && i < w->u.arr.len && i < 256; i++) {
            double x = fabs(numero(bp_resolve(b, a, w->u.arr.items[i]), 0) * escala);
            if (x > 0) { suma += x; cuantos++; }
        }
        double medio = cuantos ? suma / cuantos : 0.5;
        f->asc = (float)(medio * 1.5);
        f->desc = (float)(medio * 0.4);
        if (bp_read_rect(b, a, bp_dict_get(fd, "FontBBox"), caja)) {
            double y0 = caja[1] * fm.d, y1 = caja[3] * fm.d, alto = fabs(y1 - y0);
            if (alto > medio * 0.5 && alto < medio * 8) { /* muchas llevan [0 0 0 0] o cualquier cosa */
                f->asc = (float)fmax(fmax(y0, y1), 0);
                f->desc = (float)fmax(-fmin(y0, y1), 0);
            }
        }
        f->em = (float)fmax(medio * 2, (f->asc + f->desc) / 1.3); /* su unidad es arbitraria: se deduce */
    }
    double falta = numero(bp_dict_get_resolved(b, a, desc, "MissingWidth"), 0);
    int64_t primero = bp_val_int(bp_dict_get_resolved(b, a, fd, "FirstChar"), 0);
    const bp_kf_fuente *kf = !tipo3 && !(w && w->type == BP_VAL_ARRAY) ? bp_kf_buscar(b, res, nombre) : NULL;
    if (kf && desc) f->coste += 1u << 19; /* el motor carga el programa entero para dar los anchos */
    for (int c = 0; c < 256; c++) {
        double x = tipo3 ? 0 : falta;
        if (w && w->type == BP_VAL_ARRAY) {
            if (primero <= c && primero > -65536 && c - primero < w->u.arr.len)
                x = numero(bp_resolve(b, a, w->u.arr.items[c - primero]), 0);
            x *= escala;
        } else if (kf) {
            bp_kf_estado e = {.tm = bp_mat_identity(), .ctm = bp_mat_identity(), .tam = 1, .th = 1};
            uint8_t s = (uint8_t)c;
            double y;
            bp_kf_trazar(kf, &s, 1, &e, NULL, &x, &y, NULL);
        } else {
            x = 0.5;
        }
        uint32_t t = f->uni.n ? uni_de(f, (uint32_t)c) : 0;
        if (symbol && t >= 0xF020 && t <= 0xF0FF) t = kv_uni_symbol((int)(t & 255));
        f->simple[c].u = t >= 0x20 && t != 0xFFFD ? t : u[c]; /* hay /ToUnicode con el número del glifo: 0D... */
        f->simple[c].ancho = (float)x;
    }
}

/* ==================== Fuentes compuestas ==================== */

static bool ancho_mas(kvf_anchos *t, kvf_ancho r) {
    if (t->n >= MAX_RANGOS) return false;
    if (t->n == t->cap) {
        int cap = t->cap ? t->cap * 2 : 64;
        kvf_ancho *g = realloc(t->r, (size_t)cap * sizeof(*g));
        if (!g) return false;
        t->r = g;
        t->cap = cap;
    }
    t->r[t->n++] = r;
    return true;
}

static int cmp_ancho(const void *x, const void *y) {
    uint32_t a = ((const kvf_ancho *)x)->a, b = ((const kvf_ancho *)y)->a;
    return a < b ? -1 : a > b;
}

/* /W: «c [w ...]» o «c0 c1 w»; /W2, igual con ternas (w1 vx vy). */
static void leer_anchos(kvf_anchos *t, bp_doc *b, bp_arena *a, const bp_val *w, int k) {
    if (!w || w->type != BP_VAL_ARRAY) return;
    int i = 0, n = w->u.arr.len;
    while (i + 1 < n) {
        const bp_val *x = bp_resolve(b, a, w->u.arr.items[i]), *y = bp_resolve(b, a, w->u.arr.items[i + 1]);
        if (!x || !y || (x->type != BP_VAL_INT && x->type != BP_VAL_REAL)) break;
        int64_t c0 = bp_val_int(x, 0), c1 = c0;
        const bp_val *lista = w;
        int desde = i + 2, cuantos = 1;
        if (y->type == BP_VAL_ARRAY) {
            lista = y;
            desde = 0;
            cuantos = y->u.arr.len / k;
            i += 2;
        } else {
            c1 = bp_val_int(y, 0);
            i += 2 + k;
            if (i > n) break;
        }
        if (c0 < 0 || c0 > 0xFFFFFF || c1 < c0) continue;
        if (c1 > 0xFFFFFF) c1 = 0xFFFFFF;
        for (int j = 0; j < cuantos; j++) {
            float v[3] = {0, 0, 0};
            for (int q = 0; q < k; q++) v[q] = (float)(numero(bp_resolve(b, a, lista->u.arr.items[desde + j * k + q]), 0) / 1000);
            uint32_t d = (uint32_t)c0 + (uint32_t)j;
            if (!ancho_mas(t, (kvf_ancho){d, lista == w ? (uint32_t)c1 : d, v[0], v[1], v[2]})) return;
        }
    }
    if (t->n > 1) qsort(t->r, (size_t)t->n, sizeof(*t->r), cmp_ancho);
}

static const kvf_ancho *ancho_buscar(const kvf_anchos *t, uint32_t cid) {
    int lo = 0, hi = t->n;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (t->r[m].a <= cid) lo = m + 1;
        else hi = m;
    }
    return lo > 0 && cid <= t->r[lo - 1].b ? &t->r[lo - 1] : NULL;
}

/* Sin /ToUnicode ni CMap que lo diga: CID -> glifo -> carácter, con el cmap de la TrueType incrustada al revés. */
static void unicode_del_programa(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *cidf, const bp_val *desc) {
    size_t n = 0, nm = 0;
    const bp_val *ff = bp_dict_get_resolved(b, a, desc, "FontFile2");
    if (!ff) ff = bp_dict_get_resolved(b, a, desc, "FontFile3");
    uint8_t *d = kvm_leer_flujo(b, a, ff, MAX_PROGRAMA, &n), *m = NULL;
    kfp_fuente *p = d ? kfp_abrir(d, n, KFP_PISTA_AUTO) : NULL;
    f->coste += n + (1u << 20);
    int plat = 3, cod = 1;
    if (p && kfp_cmap(p, 3, 1, ' ') < 0) { plat = 0; cod = 3; }
    if (p && kfp_cmap(p, plat, cod, ' ') >= 0) {
        int ng = kfp_n_glifos(p);
        if (ng > 65536) ng = 65536;
        uint16_t *g = ng > 0 ? calloc((size_t)ng, sizeof(*g)) : NULL;
        for (uint32_t u = 0xFFFD; g && u >= 0x20; u--) { /* hacia atrás: gana el carácter más bajo */
            int i = kfp_cmap(p, plat, cod, u);
            if (i > 0 && i < ng && !(u >= 0xD800 && u < 0xF900)) g[i] = (uint16_t)u;
        }
        m = kvm_leer_flujo(b, a, bp_dict_get_resolved(b, a, cidf, "CIDToGIDMap"), 131072, &nm);
        if (g && m && nm >= 2) {
            uint16_t *c = calloc(nm / 2, sizeof(*c));
            for (size_t i = 0; c && i < nm / 2; i++) {
                int j = m[2 * i] << 8 | m[2 * i + 1];
                if (j < ng) c[i] = g[j];
            }
            free(g);
            g = c;
            ng = (int)(nm / 2);
        }
        f->gid_uni = g;
        f->n_gid_uni = g ? ng : 0;
    }
    if (p) kfp_cerrar(p);
    free(m);
    free(d);
}

/* Carácter de un glifo en el orden con que Microsoft numera sus TrueType, que es el de Mac sin el espacio duro ni la
 * manzana. Con `arial`, además, los que comparten Arial, Times New Roman y Courier New: latino ampliado, griego, ruso y
 * hebreo. */
static uint32_t orden_de_mac(uint32_t g, bool arial) {
    static const uint16_t mac[] = { /* desde el 98 */
        0xC4, 0xC5, 0xC7, 0xC9, 0xD1, 0xD6, 0xDC, 0xE1, 0xE0, 0xE2, 0xE4, 0xE3, 0xE5, 0xE7, 0xE9, 0xE8, 0xEA, 0xEB,
        0xED, 0xEC, 0xEE, 0xEF, 0xF1, 0xF3, 0xF2, 0xF4, 0xF6, 0xF5, 0xFA, 0xF9, 0xFB, 0xFC, 0x2020, 0xB0, 0xA2, 0xA3,
        0xA7, 0x2022, 0xB6, 0xDF, 0xAE, 0xA9, 0x2122, 0xB4, 0xA8, 0x2260, 0xC6, 0xD8, 0x221E, 0xB1, 0x2264, 0x2265,
        0xA5, 0xB5, 0x2202, 0x2211, 0x220F, 0x3C0, 0x222B, 0xAA, 0xBA, 0x2126, 0xE6, 0xF8, 0xBF, 0xA1, 0xAC, 0x221A,
        0x192, 0x2248, 0x2206, 0xAB, 0xBB, 0x2026, 0xC0, 0xC3, 0xD5, 0x152, 0x153, 0x2013, 0x2014, 0x201C, 0x201D,
        0x2018, 0x2019, 0xF7, 0x25CA, 0xFF, 0x178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0xB7, 0x201A,
        0x201E, 0x2030, 0xC2, 0xCA, 0xC1, 0xCB, 0xC8, 0xCD, 0xCE, 0xCF, 0xCC, 0xD3, 0xD4, 0xD2, 0xDA, 0xDB, 0xD9, 0x131,
        0x2C6, 0x2DC, 0x2C9, 0x2D8, 0x2D9, 0x2DA, 0xB8, 0x2DD, 0x2DB, 0x2C7};
    static const struct { uint16_t a, b, u; } t[] = {
        {224, 225, 0x141}, {226, 227, 0x160}, {228, 229, 0x17D}, {230, 230, 0xA6}, {231, 231, 0xD0}, {232, 232, 0xF0},
        {233, 233, 0xDD}, {234, 234, 0xFD}, {235, 235, 0xDE}, {236, 236, 0xFE}, {237, 237, 0x2212}, {238, 238, 0xD7},
        {239, 239, 0xB9}, {240, 241, 0xB2}, {242, 242, 0xBD}, {243, 243, 0xBC}, {244, 244, 0xBE}, {245, 245, 0x20A3},
        {246, 247, 0x11E}, {248, 248, 0x130}, {249, 250, 0x15E}, {251, 252, 0x106}, {253, 254, 0x10C},
        {255, 255, 0x111}, {256, 256, 0xAF}, {257, 257, 0xB7}, {258, 261, 0x102}, {262, 264, 0x10E}, {265, 268, 0x118},
        {269, 270, 0x139}, {271, 274, 0x13D}, {275, 276, 0x143}, {277, 278, 0x147}, {279, 280, 0x150},
        {281, 282, 0x154}, {283, 286, 0x158}, {287, 290, 0x162}, {291, 294, 0x16E}, {295, 298, 0x179},
        {299, 299, 0x393}, {300, 300, 0x398}, {301, 301, 0x3A6}, {302, 302, 0x3B1}, {303, 304, 0x3B4},
        {305, 306, 0x3C3}, {307, 307, 0x3C6}, {308, 308, 0x2017}, {309, 309, 0x203C}, {310, 310, 0x207F},
        {311, 311, 0x20A7}, {312, 317, 0x2190}, {318, 318, 0x21A8}, {319, 319, 0x221F}, {320, 320, 0x2229},
        {321, 321, 0x2261}, {322, 322, 0x2302}, {323, 323, 0x2310}, {324, 325, 0x2320}, {326, 326, 0x2500},
        {327, 327, 0x2502}, {328, 328, 0x250C}, {329, 329, 0x2510}, {330, 330, 0x2514}, {331, 331, 0x2518},
        {332, 332, 0x251C}, {333, 333, 0x2524}, {334, 334, 0x252C}, {335, 335, 0x2534}, {336, 336, 0x253C},
        {337, 365, 0x2550}, {366, 366, 0x2580}, {367, 367, 0x2584}, {368, 368, 0x2588}, {369, 369, 0x258C},
        {370, 373, 0x2590}, {374, 374, 0x25A0}, {375, 375, 0x25AC}, {376, 376, 0x25B2}, {377, 377, 0x25BA},
        {378, 378, 0x25BC}, {379, 379, 0x25C4}, {380, 380, 0x25CB}, {381, 382, 0x25D8}, {383, 385, 0x263A},
        {386, 386, 0x2640}, {387, 387, 0x2642}, {388, 388, 0x2660}, {389, 389, 0x2663}, {390, 391, 0x2665},
        {392, 393, 0x266A}, {394, 395, 0x132}, {396, 396, 0x149}, {397, 398, 0x2032}, {399, 399, 0x2105},
        {400, 400, 0x2113}, {401, 401, 0x25A1}, {402, 403, 0x25AA}, {404, 404, 0x25CF}, {405, 405, 0x25E6},
        {406, 407, 0x100}, {408, 411, 0x108}, {412, 417, 0x112}, {418, 419, 0x11C}, {420, 435, 0x120},
        {436, 440, 0x134}, {441, 442, 0x13B}, {443, 444, 0x145}, {445, 450, 0x14A}, {451, 452, 0x156},
        {453, 454, 0x15C}, {455, 462, 0x166}, {463, 468, 0x172}, {469, 469, 0x17F}, {470, 475, 0x1FA},
        {476, 476, 0x387}, {477, 482, 0x1E80}, {483, 484, 0x1EF2}, {485, 485, 0x201B}, {486, 486, 0x203E},
        {487, 487, 0x20A4}, {488, 488, 0x212E}, {489, 492, 0x215B}, {495, 497, 0x384}, {498, 500, 0x388},
        {501, 501, 0x38C}, {502, 506, 0x38E}, {507, 510, 0x394}, {511, 519, 0x399}, {520, 522, 0x3A3},
        {523, 532, 0x3A7}, {533, 534, 0x3B2}, {535, 544, 0x3B6}, {545, 546, 0x3C1}, {547, 547, 0x3C5},
        {548, 555, 0x3C7}, {556, 567, 0x401}, {568, 633, 0x40E}, {634, 645, 0x451}, {646, 647, 0x45E},
        {648, 649, 0x490}, {650, 650, 0x2015}, {651, 651, 0x2116}, {652, 652, 0x3C0}, {653, 662, 0x5B0},
        {663, 671, 0x5BB}, {672, 698, 0x5D0}, {699, 703, 0x5F0}, {704, 704, 0x20AA}};
    if (g >= 3 && g < 98) return g + 29;
    if (g >= 98 && g < 98 + sizeof(mac) / sizeof(mac[0])) return mac[g - 98];
    if (g > 257 && !arial) return 0;
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (g >= t[i].a && g <= t[i].b) return t[i].u + (g - t[i].a);
    return 0;
}

/* Glifos que se quedan sin carácter: los que no salen en un /ToUnicode incompleto y los de una fuente sin incrustar que
 * no lo trae. Solo si consta que siguen el orden de Mac: por lo que sí dice el /ToUnicode, o por el nombre. */
static void mirar_orden(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *cidf, const bp_val *desc) {
    if (f->corte != KVF_DOS || f->codigo_es_unicode || f->coleccion >= 0 || f->gid_uni) return;
    if (!bp_val_is_name(bp_dict_get_resolved(b, a, cidf, "Subtype"), "CIDFontType2")) return;
    const bp_val *m = bp_dict_get_resolved(b, a, cidf, "CIDToGIDMap");
    if (m && m->type == BP_VAL_STREAM) return;
    if (f->uni.n > 0) {
        int si = 0, no = 0;
        for (uint32_t g = 4; g <= 225; g++) {
            uint32_t u = uni_de(f, g);
            if (u) *(u == orden_de_mac(g, false) ? &si : &no) += 1;
        }
        f->orden = si >= 8 && no * 10 <= si ? 1 : 0;
        return;
    }
    if (bp_dict_get_resolved(b, a, desc, "FontFile2") || bp_dict_get_resolved(b, a, desc, "FontFile3")) return;
    const bp_val *bf = bp_dict_get_resolved(b, a, cidf, "BaseFont");
    if (!bf || bf->type != BP_VAL_NAME) return;
    static const char *const arial[] = {"Arial", "TimesNewRoman", "CourierNew"};
    static const char *const otras[] = {"Verdana", "Tahoma", "Georgia"};
    char s[64];
    size_t n = 0;
    for (const char *p = bf->u.str.s; *p && n + 1 < sizeof(s); p++)
        if (*p != ' ') s[n++] = *p;
    s[n] = 0;
    for (int i = 0; i < 3 && !f->orden; i++) {
        size_t r = strlen(arial[i]), l = strlen(otras[i]);
        /* «ArialNarrow» o «ArialUnicodeMS» van por su cuenta */
        if (strncmp(s, arial[i], r) == 0 && (!s[r] || strchr(",-", s[r]) || !strncmp(s + r, "MT", 2) || !strncmp(s + r, "PS", 2)))
            f->orden = 2;
        else if (strncmp(s, otras[i], l) == 0 && (!s[l] || strchr(",-", s[l])))
            f->orden = 1;
    }
}

/* CMap predefinido y, antes, aquel en que se apoya. */
static void cmap_fijo_leer(kvf_fuente *f, int i) {
    kv_cmap_lector l;
    kv_cmap_espacio e[8];
    uint32_t a, b, cid;
    f->coleccion = kv_cmap_coleccion(i);
    if (kv_cmap_base(i) >= 0) {
        kv_cmap_abrir(&l, kv_cmap_base(i), e);
        while (kv_cmap_rango(&l, &a, &b, &cid) && rango_mas(&f->cid_base, a, b, cid)) {}
    }
    f->n_esp = kv_cmap_abrir(&l, i, e);
    for (int k = 0; k < f->n_esp; k++) f->esp[k] = (kvf_espacio){e[k].a, e[k].b, e[k].nb};
    while (kv_cmap_rango(&l, &a, &b, &cid) && rango_mas(&f->cid, a, b, cid)) {}
    f->corte = KVF_CMAP;
}

static void leer_encoding(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *enc) {
    if (!enc) return;
    if (enc->type == BP_VAL_NAME) {
        const char *s = enc->u.str.s;
        size_t n = strlen(s);
        f->vertical = n > 0 && s[n - 1] == 'V' && (n == 1 || s[n - 2] == '-');
        if (strncmp(s, "Uni", 3) == 0) {
            f->codigo_es_unicode = true;
            f->corte = strstr(s, "UTF16") ? KVF_UTF16 : strstr(s, "UTF8") ? KVF_UTF8 : strstr(s, "UTF32") ? KVF_UTF32 : KVF_DOS;
            f->coleccion = strncmp(s, "UniJIS", 6) == 0 ? kv_cid_coleccion("Japan1", 6) : strncmp(s, "UniGB", 5) == 0 ? kv_cid_coleccion("GB1", 3)
                         : strncmp(s, "UniCNS", 6) == 0 ? kv_cid_coleccion("CNS1", 4) : strncmp(s, "UniKS", 5) == 0 ? kv_cid_coleccion("Korea1", 6) : -1;
            f->cid_latino = strstr(s, "-HW-") ? 231 : 1;
        } else {
            int i = kv_cmap_de(s);
            if (i >= 0) cmap_fijo_leer(f, i);
        }
        return;
    }
    /* incrustado, con la cadena de /UseCMap de la más lejana a la propia */
    const bp_val *cadena[4];
    int n = 0;
    while (enc && enc->type == BP_VAL_STREAM && n < 4) {
        if (bp_val_int(bp_dict_get_resolved(b, a, enc->u.stream.dict, "WMode"), 0) == 1) f->vertical = true;
        cadena[n++] = enc;
        enc = bp_dict_get_resolved(b, a, enc->u.stream.dict, "UseCMap");
    }
    int fijo = enc && enc->type == BP_VAL_NAME ? kv_cmap_de(enc->u.str.s) : -1;
    if (fijo >= 0) { /* lo propio manda sobre lo predefinido */
        cmap_fijo_leer(f, fijo);
        if (f->cid_base.n == 0) {
            kvf_rangos t = f->cid_base;
            f->cid_base = f->cid;
            f->cid = t;
        }
    }
    while (n-- > 0) {
        size_t m;
        uint8_t *d = kvm_leer_flujo(b, a, cadena[n], MAX_CMAP, &m);
        if (d) cmap_leer(f, d, m, false);
        f->coste += m * 4;
        free(d);
    }
    rangos_ordenar(&f->cid);
    if (f->cid.n > 0) {
        f->corte = KVF_CMAP;
        if (f->n_esp == 0) f->esp[f->n_esp++] = (kvf_espacio){0, 0xFFFF, 2};
    }
}

static void cargar_compuesta(kvf_fuente *f, bp_doc *b, bp_arena *a, const bp_val *fd, const bp_val *cidf, const bp_val *desc) {
    leer_encoding(f, b, a, bp_dict_get_resolved(b, a, fd, "Encoding"));
    leer_tounicode(f, b, a, fd);
    const bp_val *info = bp_dict_get_resolved(b, a, cidf, "CIDSystemInfo");
    const bp_val *orden = bp_dict_get_resolved(b, a, info, "Ordering");
    if (f->coleccion < 0 && orden && orden->type == BP_VAL_STR) f->coleccion = kv_cid_coleccion(orden->u.str.s, orden->u.str.len);
    if (f->uni.n == 0 && !f->codigo_es_unicode && f->coleccion < 0) unicode_del_programa(f, b, a, cidf, desc);
    mirar_orden(f, b, a, cidf, desc);
    f->dw = (float)(numero(bp_dict_get_resolved(b, a, cidf, "DW"), 1000) / 1000);
    leer_anchos(&f->w, b, a, bp_dict_get_resolved(b, a, cidf, "W"), 1);
    f->dw2_vy = 0.88f;
    f->dw2_w1 = -1.0f;
    if (!f->vertical) return;
    const bp_val *dw2 = bp_dict_get_resolved(b, a, cidf, "DW2");
    if (dw2 && dw2->type == BP_VAL_ARRAY && dw2->u.arr.len >= 2) {
        f->dw2_vy = (float)(numero(bp_resolve(b, a, dw2->u.arr.items[0]), 880) / 1000);
        f->dw2_w1 = (float)(numero(bp_resolve(b, a, dw2->u.arr.items[1]), -1000) / 1000);
    }
    leer_anchos(&f->w2, b, a, bp_dict_get_resolved(b, a, cidf, "W2"), 3);
}

/* ==================== Interfaz ==================== */

kvf_fuente *kvf_cargar(bp_doc *b, bp_arena *a, const bp_val *fd, const bp_val *res, const char *nombre) {
    kvf_fuente *f = calloc(1, sizeof(*f));
    if (!f) return NULL;
    f->bytes = sizeof(*f);
    f->em = 1;
    f->coleccion = -1;
    if (fd && fd->type != BP_VAL_DICT) fd = NULL;
    const bp_val *sub = bp_dict_get_resolved(b, a, fd, "Subtype"), *cidf = NULL;
    f->compuesta = bp_val_is_name(sub, "Type0");
    if (f->compuesta) {
        const bp_val *v = bp_dict_get_resolved(b, a, fd, "DescendantFonts");
        cidf = v && v->type == BP_VAL_ARRAY && v->u.arr.len > 0 ? bp_resolve(b, a, v->u.arr.items[0]) : v;
        if (cidf && cidf->type != BP_VAL_DICT) cidf = NULL;
    }
    const bp_val *desc = bp_dict_get_resolved(b, a, f->compuesta ? cidf : fd, "FontDescriptor");
    if (desc && desc->type != BP_VAL_DICT) desc = NULL;
    double asc = numero(bp_dict_get_resolved(b, a, desc, "Ascent"), 0) / 1000;
    double des = fabs(numero(bp_dict_get_resolved(b, a, desc, "Descent"), 0)) / 1000;
    f->asc = (float)(asc >= 0.5 && asc <= 1.25 ? asc : 0.85);
    f->desc = (float)(des >= 0.05 && des <= 0.45 ? des : 0.22);
    if (f->compuesta) {
        cargar_compuesta(f, b, a, fd, cidf, desc);
        if (f->vertical) f->asc = f->desc = 0.5f;
    } else {
        cargar_simple(f, b, a, fd, desc, res, nombre, bp_val_is_name(sub, "Type3"));
    }
    f->bytes += (size_t)(f->cid.cap + f->cid_base.cap + f->uni.cap) * sizeof(kvf_rango) + (size_t)f->cap_varios * 4 +
                (size_t)f->n_gid_uni * 2 + (size_t)(f->w.cap + f->w2.cap) * sizeof(kvf_ancho);
    return f;
}

void kvf_liberar(kvf_fuente *f) {
    if (!f) return;
    for (int i = 0; i < 256; i++) free(f->pag[i]);
    free(f->cid.r);
    free(f->cid_base.r);
    free(f->uni.r);
    free(f->varios);
    free(f->gid_uni);
    free(f->w.r);
    free(f->w2.r);
    free(f);
}

/* Un código está en su espacio si lo está cada uno de sus bytes. */
static bool en_espacio(const kvf_espacio *e, uint32_t c) {
    for (int k = 0; k < e->nb; k++) {
        uint32_t x = c >> (8 * k) & 255;
        if (x < (e->a >> (8 * k) & 255) || x > (e->b >> (8 * k) & 255)) return false;
    }
    return true;
}

int kvf_siguiente(const kvf_fuente *f, const uint8_t *s, size_t n, uint32_t *cod) {
    int k = 2;
    switch (f->corte) {
    case KVF_DOS: break;
    case KVF_CMAP: {
        uint32_t c = 0;
        int menor = 4;
        for (int i = 1; i <= 4 && (size_t)i <= n; i++) {
            c = c << 8 | s[i - 1];
            for (int j = 0; j < f->n_esp; j++) {
                if (f->esp[j].nb == i && en_espacio(&f->esp[j], c)) {
                    *cod = c;
                    return i;
                }
            }
        }
        for (int j = 0; j < f->n_esp; j++)
            if (f->esp[j].nb < menor) menor = f->esp[j].nb;
        k = menor;
        break;
    }
    case KVF_UTF8: return kv_uni_de_utf8((const char *)s, n, cod);
    case KVF_UTF16:
        if (n >= 4 && (s[0] & 0xFC) == 0xD8 && (s[2] & 0xFC) == 0xDC) {
            *cod = 0x10000 + ((uint32_t)((s[0] & 3) << 8 | s[1]) << 10) + (uint32_t)((s[2] & 3) << 8 | s[3]);
            return 4;
        }
        break;
    case KVF_UTF32: k = 4; break;
    }
    *cod = 0;
    if ((size_t)k > n) k = (int)n;
    for (int i = 0; i < k; i++) *cod = *cod << 8 | s[i];
    return k;
}

static uint32_t cid_de(const kvf_fuente *f, uint32_t cod) {
    if (f->cid_latino) { /* de los CMap Unicode solo se sabe lo que no va a cuerpo entero, que es lo que sale en /W */
        if (cod >= 0x20 && cod < 0x7F) return cod - 0x20 + (uint32_t)f->cid_latino;
        return f->coleccion == 0 && cod >= 0xFF61 && cod <= 0xFF9F ? cod - 0xFF61 + 327 : UINT32_MAX;
    }
    if (f->corte != KVF_CMAP) return cod;
    const kvf_rango *r = rango_buscar(&f->cid, cod);
    if (!r) r = rango_buscar(&f->cid_base, cod);
    return r ? r->v + (cod - r->a) : 0;
}

static kvf_codigo resolver(kvf_fuente *f, uint32_t cod) {
    uint32_t cid = cid_de(f, cod);
    kvf_codigo c = {uni_de(f, cod), f->dw};
    const kvf_ancho *w = ancho_buscar(&f->w, cid);
    if (w) c.ancho = w->w;
    if (c.u != 0) return c;
    if (f->codigo_es_unicode) {
        c.u = cod;
    } else if (f->coleccion >= 0) {
        uint32_t u[KV_CID_VARIOS];
        int n = kv_cid_unicode(f->coleccion, cid, u);
        if (n > 0) c.u = n == 1 ? u[0] : varios_mas(f, u, n);
    } else if (f->gid_uni && cid < (uint32_t)f->n_gid_uni) {
        c.u = f->gid_uni[cid];
    } else if (f->orden && !rango_buscar(&f->uni, cod)) { /* lo que el /ToUnicode deja vacío a propósito, vacío queda */
        c.u = orden_de_mac(cid, f->orden == 2);
    }
    return c;
}

kvf_codigo kvf_buscar(kvf_fuente *f, uint32_t cod) {
    if (!f->compuesta) return f->simple[cod & 255];
    if (cod > 0xFFFF) return resolver(f, cod);
    kvf_codigo *p = f->pag[cod >> 8];
    if (!p) {
        if (!(p = malloc(256 * sizeof(*p)))) return resolver(f, cod);
        for (int i = 0; i < 256; i++) p[i].ancho = NAN; /* sin resolver */
        f->pag[cod >> 8] = p;
        f->bytes += 256 * sizeof(*p);
    }
    p += cod & 255;
    if (isnan(p->ancho)) *p = resolver(f, cod);
    return *p;
}

void kvf_origen_vertical(const kvf_fuente *f, uint32_t cod, float ancho, float *vx, float *vy, float *w1) {
    const kvf_ancho *r = f->w2.n ? ancho_buscar(&f->w2, cid_de(f, cod)) : NULL;
    *vx = r ? r->vx : ancho * 0.5f;
    *vy = r ? r->vy : f->dw2_vy;
    *w1 = r ? r->w : f->dw2_w1;
}
