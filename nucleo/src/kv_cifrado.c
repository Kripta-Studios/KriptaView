/* SPDX-License-Identifier: AGPL-3.0-only */
/* Documentos con contraseña. El motor solo prueba la vacía; aquí se saca la clave con la del usuario (o la del
 * propietario) y se escribe en memoria el mismo documento en claro, que el motor abre como cualquier otro.
 *
 * Manejador estándar de ISO 32000-2, 7.6.4: /V 1, 2 (RC4), 4 (RC4 o AES-128) y 5 (AES-256, /R 5 y 6). Las primitivas
 * (MD5, SHA-2, RC4, AES) son las del motor. Cada objeto suelto se reescribe con sus cadenas y su flujo descifrados; los
 * object streams se descifran como flujo y lo que llevan dentro queda como estaba, igual que sus entradas de la xref. */
#include "kv_interno.h"

#if defined(KV_MOTOR_CIFRA)

enum { M_NADA = 0, M_RC4, M_AES, M_RARO };

typedef struct clave {
    uint8_t k[32];
    int n, v, r;
    int flujo, cadena, adjunto; /* métodos de /StmF, /StrF y /EFF */
    bool metadatos;
} clave;

static const uint8_t RELLENO[32] = {0x28, 0xBF, 0x4E, 0x5E, 0x4E, 0x75, 0x8A, 0x41, 0x64, 0x00, 0x4E,
                                    0x56, 0xFF, 0xFA, 0x01, 0x08, 0x2E, 0x2E, 0x00, 0xB6, 0xD0, 0x68,
                                    0x3E, 0x80, 0x2F, 0x0C, 0xA9, 0xFE, 0x64, 0x53, 0x69, 0x7A};

/* ---------- clave del fichero ---------- */

/* Contraseña UTF-8 a los 32 bytes de /R 2 a 4: Latin-1 (lo que comparten PDFDocEncoding y los programas) y relleno. */
static void rellenar(const char *c, uint8_t out[32]) {
    size_t n = 0;
    const uint8_t *p = (const uint8_t *)c;
    while (*p && n < 32) {
        if (p[0] < 0x80) out[n++] = *p++;
        else if ((p[0] == 0xC2 || p[0] == 0xC3) && (p[1] & 0xC0) == 0x80) { out[n++] = (uint8_t)(p[0] << 6 | (p[1] & 0x3F)); p += 2; }
        else out[n++] = *p++;
    }
    memcpy(out + n, RELLENO, 32 - n);
}

static void alg2(const uint8_t pw[32], const uint8_t *o, uint32_t p, const uint8_t *id, size_t n_id, clave *c) {
    static const uint8_t ff[4] = {255, 255, 255, 255};
    const uint8_t pb[4] = {(uint8_t)p, (uint8_t)(p >> 8), (uint8_t)(p >> 16), (uint8_t)(p >> 24)};
    bp_cf_md5_ctx m;
    uint8_t h[16];
    bp_cf_md5_ini(&m);
    bp_cf_md5_mas(&m, pw, 32);
    bp_cf_md5_mas(&m, o, 32);
    bp_cf_md5_mas(&m, pb, 4);
    bp_cf_md5_mas(&m, id, n_id);
    if (c->r >= 4 && !c->metadatos) bp_cf_md5_mas(&m, ff, 4);
    bp_cf_md5_fin(&m, h);
    for (int i = 0; c->r >= 3 && i < 50; i++) bp_cf_md5(h, (size_t)c->n, h);
    memcpy(c->k, h, (size_t)c->n);
}

static void rc4_veces(const uint8_t *k, int n, int r, bool alreves, uint8_t *x, size_t nx) {
    for (int j = 0; j < (r == 2 ? 1 : 20); j++) {
        uint8_t kj[16];
        int i = r == 2 ? 0 : alreves ? 19 - j : j;
        for (int b = 0; b < n; b++) kj[b] = (uint8_t)(k[b] ^ i);
        bp_cf_rc4(kj, (size_t)n, x, nx);
    }
}

static bool usuario_ok(const clave *c, const uint8_t *u, const uint8_t *id, size_t n_id) {
    uint8_t x[32];
    if (c->r == 2) {
        memcpy(x, RELLENO, 32);
    } else {
        bp_cf_md5_ctx m;
        bp_cf_md5_ini(&m);
        bp_cf_md5_mas(&m, RELLENO, 32);
        bp_cf_md5_mas(&m, id, n_id);
        bp_cf_md5_fin(&m, x);
    }
    size_t n = c->r == 2 ? 32 : 16;
    rc4_veces(c->k, c->n, c->r, false, x, n);
    return memcmp(x, u, n) == 0;
}

/* Algoritmo 2.B, y el SHA-256 simple de /R 5. */
static void hash_r56(int r, const uint8_t *pw, size_t np, const uint8_t *sal, const uint8_t *u48, uint8_t out[32]) {
    uint8_t b[127 + 8 + 48], k[64];
    size_t nu = u48 ? 48 : 0, nk = 32;
    memcpy(b, pw, np);
    memcpy(b + np, sal, 8);
    if (u48) memcpy(b + np + 8, u48, 48);
    bp_cf_sha256(b, np + 8 + nu, k);
    uint8_t e[64 * (127 + 64 + 48)];
    for (int ronda = 1; r == 6; ronda++) {
        size_t l = np + nk + nu, ne = 64 * l;
        for (size_t i = 0; i < 64; i++) {
            memcpy(e + i * l, pw, np);
            memcpy(e + i * l + np, k, nk);
            if (u48) memcpy(e + i * l + np + nk, u48, 48);
        }
        bp_cf_aes a;
        (void)bp_cf_aes_clave(&a, k, 16);
        bp_cf_aes_cbc_cifra(&a, k + 16, e, ne);
        unsigned suma = 0;
        for (int i = 0; i < 16; i++) suma += e[i];
        if (suma % 3 == 0) { bp_cf_sha256(e, ne, k); nk = 32; }
        else if (suma % 3 == 1) { bp_cf_sha384(e, ne, k); nk = 48; }
        else { bp_cf_sha512(e, ne, k); nk = 64; }
        if (ronda >= 64 && (int)e[ne - 1] <= ronda - 32) break;
    }
    memcpy(out, k, 32);
}

static const uint8_t *cadena(const bp_val *v, size_t minimo) {
    return v && v->type == BP_VAL_STR && v->u.str.len >= minimo ? (const uint8_t *)v->u.str.s : NULL;
}

static int metodo(bp_doc *d, bp_arena *a, const bp_val *enc, int v, const bp_val *nombre) {
    if (v < 4) return M_RC4;
    if (!nombre || nombre->type != BP_VAL_NAME || bp_val_is_name(nombre, "Identity")) return M_NADA;
    const bp_val *cf = bp_dict_get_resolved(d, a, enc, "CF");
    const bp_val *f = cf && cf->type == BP_VAL_DICT ? bp_dict_get_resolved(d, a, cf, nombre->u.str.s) : NULL;
    if (!f || f->type != BP_VAL_DICT) return M_RARO;
    const bp_val *m = bp_dict_get_resolved(d, a, f, "CFM");
    if (!m || bp_val_is_name(m, "None")) return M_NADA;
    if (v == 4 && bp_val_is_name(m, "V2")) return M_RC4;
    if ((v == 4 && bp_val_is_name(m, "AESV2")) || (v == 5 && bp_val_is_name(m, "AESV3"))) return M_AES;
    return M_RARO;
}

static bool sacar_clave(bp_doc *d, bp_arena *a, const bp_val *enc, const bp_val *id, const char *contrasena, clave *c) {
    if (!bp_val_is_name(bp_dict_get_resolved(d, a, enc, "Filter"), "Standard")) return false;
    int64_t v = bp_val_int(bp_dict_get_resolved(d, a, enc, "V"), 0), r = bp_val_int(bp_dict_get_resolved(d, a, enc, "R"), 0);
    if (!((v == 1 || v == 2) && (r == 2 || r == 3)) && !(v == 4 && r == 4) && !(v == 5 && (r == 5 || r == 6))) return false;
    c->v = (int)v;
    c->r = (int)r;
    const bp_val *em = bp_dict_get_resolved(d, a, enc, "EncryptMetadata"), *stmf = bp_dict_get_resolved(d, a, enc, "StmF");
    c->metadatos = !(v >= 4 && em && em->type == BP_VAL_BOOL && !em->u.b);
    c->flujo = metodo(d, a, enc, c->v, stmf);
    c->cadena = metodo(d, a, enc, c->v, bp_dict_get_resolved(d, a, enc, "StrF"));
    if (c->flujo == M_RARO || c->cadena == M_RARO) return false;
    const bp_val *eff = bp_dict_get_resolved(d, a, enc, "EFF");
    c->adjunto = eff ? metodo(d, a, enc, c->v, eff) : c->flujo;
    if (!contrasena) return c->flujo == M_NADA && c->cadena == M_NADA; /* solo van cifrados los adjuntos */

    size_t lado = v == 5 ? 48 : 32;
    const uint8_t *o = cadena(bp_dict_get_resolved(d, a, enc, "O"), lado), *u = cadena(bp_dict_get_resolved(d, a, enc, "U"), lado);
    if (!o || !u) return false;

    if (v == 5) {
        const uint8_t *oe = cadena(bp_dict_get_resolved(d, a, enc, "OE"), 32), *ue = cadena(bp_dict_get_resolved(d, a, enc, "UE"), 32);
        const uint8_t *pw = (const uint8_t *)contrasena, *e = NULL, *prop = NULL;
        size_t np = strlen(contrasena);
        uint8_t h[32];
        if (np > 127) np = 127;
        hash_r56(c->r, pw, np, u + 32, NULL, h);
        if (ue && memcmp(h, u, 32) == 0) {
            e = ue;
        } else {
            hash_r56(c->r, pw, np, o + 32, u, h);
            if (!oe || memcmp(h, o, 32) != 0) return false;
            e = oe;
            prop = u;
        }
        hash_r56(c->r, pw, np, (prop ? o : u) + 40, prop, h);
        static const uint8_t cero[16];
        bp_cf_aes aes;
        (void)bp_cf_aes_clave(&aes, h, 32);
        memcpy(c->k, e, 32);
        bp_cf_aes_cbc_descifra(&aes, cero, c->k, 32);
        c->n = 32;
        return true;
    }

    int64_t bits = 0;
    if (v == 4 && stmf && stmf->type == BP_VAL_NAME) {
        const bp_val *cf = bp_dict_get_resolved(d, a, enc, "CF");
        const bp_val *f = cf && cf->type == BP_VAL_DICT ? bp_dict_get_resolved(d, a, cf, stmf->u.str.s) : NULL;
        if (f && f->type == BP_VAL_DICT) bits = bp_val_int(bp_dict_get_resolved(d, a, f, "Length"), 0);
        if (bits > 0 && bits < 40) bits *= 8; /* algunos la escriben en bytes */
    }
    if (bits < 40 || bits > 128 || bits % 8) bits = bp_val_int(bp_dict_get_resolved(d, a, enc, "Length"), 0);
    if (bits < 40 || bits > 128 || bits % 8) bits = v == 4 ? 128 : 40;
    if (v == 1 || r == 2) bits = 40;
    if (c->flujo == M_AES || c->cadena == M_AES || c->adjunto == M_AES) bits = 128;
    c->n = (int)(bits / 8);

    uint32_t p = (uint32_t)bp_val_int(bp_dict_get_resolved(d, a, enc, "P"), 0);
    const uint8_t *ib = id ? (const uint8_t *)id->u.str.s : (const uint8_t *)"";
    size_t ni = id ? id->u.str.len : 0;
    uint8_t pw[32], h[16], up[32];
    rellenar(contrasena, pw);
    alg2(pw, o, p, ib, ni, c);
    if (usuario_ok(c, u, ib, ni)) return true;
    /* la del propietario descifra /O, que guarda la de usuario */
    bp_cf_md5(pw, 32, h);
    for (int i = 0; r >= 3 && i < 50; i++) bp_cf_md5(h, 16, h);
    memcpy(up, o, 32);
    rc4_veces(h, c->n, c->r, true, up, 32);
    alg2(up, o, p, ib, ni, c);
    return usuario_ok(c, u, ib, ni);
}

/* ---------- descifrar ---------- */

static int clave_objeto(const clave *c, int m, int num, int gen, uint8_t out[32]) {
    if (c->v == 5) { memcpy(out, c->k, 32); return 32; }
    const uint8_t s[9] = {(uint8_t)num, (uint8_t)(num >> 8), (uint8_t)(num >> 16), (uint8_t)gen, (uint8_t)(gen >> 8),
                          's', 'A', 'l', 'T'};
    bp_cf_md5_ctx x;
    uint8_t h[16];
    bp_cf_md5_ini(&x);
    bp_cf_md5_mas(&x, c->k, (size_t)c->n);
    bp_cf_md5_mas(&x, s, m == M_AES ? 9 : 5);
    bp_cf_md5_fin(&x, h);
    int n = c->n + 5 < 16 ? c->n + 5 : 16;
    memcpy(out, h, (size_t)n);
    return n;
}

/* En su sitio; devuelve la longitud en claro. */
static size_t descifrar(int m, const uint8_t *k, int nk, uint8_t *d, size_t n) {
    if (m == M_RC4) bp_cf_rc4(k, (size_t)nk, d, n);
    if (m != M_AES) return n;
    bp_cf_aes a;
    if (n < 32 || !bp_cf_aes_clave(&a, k, (size_t)nk)) return 0;
    uint8_t iv[16];
    memcpy(iv, d, 16);
    size_t l = (n - 16) / 16 * 16;
    bp_cf_aes_cbc_descifra(&a, iv, d + 16, l);
    memmove(d, d + 16, l);
    uint8_t p = d[l - 1];
    return p >= 1 && p <= 16 ? l - p : l;
}

/* ---------- escribir ---------- */

typedef struct salida { uint8_t *b; size_t n, cap; bool mal; } salida;

static uint8_t *hueco(salida *s, size_t n) {
    if (s->mal) return NULL;
    if (n > s->cap - s->n) {
        size_t c = s->cap;
        while (c - s->n < n) {
            if (c > SIZE_MAX / 2) { s->mal = true; return NULL; }
            c *= 2;
        }
        uint8_t *b = realloc(s->b, c);
        if (!b) { s->mal = true; return NULL; }
        s->b = b;
        s->cap = c;
    }
    uint8_t *p = s->b + s->n;
    s->n += n;
    return p;
}

static void poner(salida *s, const void *d, size_t n) {
    uint8_t *p = hueco(s, n);
    if (p && n) memcpy(p, d, n);
}

static void texto(salida *s, const char *t) { poner(s, t, strlen(t)); }

static void entero(salida *s, long long x) {
    char t[32];
    poner(s, t, (size_t)snprintf(t, sizeof(t), "%lld", x));
}

static void nombre(salida *s, const char *t) {
    static const char hex[] = "0123456789ABCDEF";
    texto(s, "/");
    for (; *t; t++) {
        uint8_t c = (uint8_t)*t;
        if (c <= 32 || c >= 127 || strchr("#()<>[]{}/%", c)) {
            char e[3] = {'#', hex[c >> 4], hex[c & 15]};
            poner(s, e, 3);
        } else {
            poner(s, t, 1);
        }
    }
}

typedef struct obj_ctx { const clave *c; uint8_t k[32]; int nk; } obj_ctx;

static void valor(salida *s, const obj_ctx *o, const bp_val *v, int prof);

/* `sin`: una clave que se salta (/Length, que se escribe aparte). */
static void diccionario(salida *s, const obj_ctx *o, const bp_val *v, const char *sin, int prof) {
    texto(s, "<<");
    for (int i = 0; i < v->u.dict.len; i++) {
        if (sin && strcmp(v->u.dict.kvs[i].key, sin) == 0) continue;
        nombre(s, v->u.dict.kvs[i].key);
        texto(s, " ");
        valor(s, o, v->u.dict.kvs[i].val, prof + 1);
    }
}

static void valor(salida *s, const obj_ctx *o, const bp_val *v, int prof) {
    static const char hex[] = "0123456789ABCDEF";
    if (!v || prof > 64) { texto(s, "null"); return; }
    switch (v->type) {
    case BP_VAL_BOOL: texto(s, v->u.b ? "true" : "false"); break;
    case BP_VAL_INT: entero(s, (long long)v->u.i); break;
    case BP_VAL_REAL: {
        char t[340];
        double r = bp_finito(v->u.r) ? v->u.r : 0.0;
        poner(s, t, (size_t)snprintf(t, sizeof(t), "%.9f", r));
        break;
    }
    case BP_VAL_NAME: nombre(s, v->u.str.s); break;
    case BP_VAL_STR: {
        size_t n = v->u.str.len;
        uint8_t *t = malloc(n + 1);
        if (!t) { s->mal = true; return; }
        memcpy(t, v->u.str.s, n);
        if (o->c->cadena != M_NADA) n = descifrar(o->c->cadena, o->k, o->nk, t, n);
        texto(s, "<");
        uint8_t *p = hueco(s, n * 2);
        for (size_t i = 0; p && i < n; i++) { p[2 * i] = (uint8_t)hex[t[i] >> 4]; p[2 * i + 1] = (uint8_t)hex[t[i] & 15]; }
        texto(s, ">");
        free(t);
        break;
    }
    case BP_VAL_ARRAY:
        texto(s, "[");
        for (int i = 0; i < v->u.arr.len; i++) {
            if (i) texto(s, " ");
            valor(s, o, v->u.arr.items[i], prof + 1);
        }
        texto(s, "]");
        break;
    case BP_VAL_DICT:
        diccionario(s, o, v, NULL, prof);
        texto(s, ">>");
        break;
    case BP_VAL_REF:
        entero(s, v->u.ref.num);
        texto(s, " ");
        entero(s, v->u.ref.gen);
        texto(s, " R");
        break;
    default: texto(s, "null"); break;
    }
}

static int metodo_flujo(bp_doc *d, bp_arena *a, const bp_val *enc, const clave *c, const bp_val *dic) {
    const bp_val *t = bp_dict_get_resolved(d, a, dic, "Type");
    if (bp_val_is_name(t, "XRef") || (!c->metadatos && bp_val_is_name(t, "Metadata"))) return M_NADA;
    const bp_val *f = bp_dict_get_resolved(d, a, dic, "Filter"), *dp = bp_dict_get_resolved(d, a, dic, "DecodeParms");
    if (f && f->type == BP_VAL_ARRAY) {
        f = f->u.arr.len > 0 ? bp_resolve(d, a, f->u.arr.items[0]) : NULL;
        if (dp && dp->type == BP_VAL_ARRAY) dp = dp->u.arr.len > 0 ? bp_resolve(d, a, dp->u.arr.items[0]) : NULL;
    }
    if (c->v < 4 || !bp_val_is_name(f, "Crypt")) {
        int m = bp_val_is_name(t, "EmbeddedFile") ? c->adjunto : c->flujo;
        return m == M_RARO ? M_NADA : m;
    }
    int m = metodo(d, a, enc, c->v, dp && dp->type == BP_VAL_DICT ? bp_dict_get_resolved(d, a, dp, "Name") : NULL);
    return m == M_RARO ? M_NADA : m;
}

static bp_xref_entry entrada(const bp_doc *d, int num) {
    if (num <= 0 || num >= d->xref_cap) return 0;
    if (!d->xref32) return d->xref ? d->xref[num] : 0;
    uint32_t e = d->xref32[num];
    if (e == 0) return 0;
    if (!(e >> 31)) return BP_XREF_MAKE(1, e, 0);
    int hueco_stm = (int)((e & 0x7FFFFFFFu) >> 14);
    if (hueco_stm <= 0 || hueco_stm > d->xref32_n_stms) return 0;
    return BP_XREF_MAKE(2, d->xref32_stms[hueco_stm], e & 0x3FFFu);
}

/* «num gen obj» en `pos`: devuelve gen, o -1. */
static int generacion(const bp_doc *d, size_t pos) {
    unsigned long long x[2] = {0, 0};
    for (int i = 0; i < 2; i++) {
        while (pos < d->data_len && (d->data[pos] <= 32)) pos++;
        size_t ini = pos;
        while (pos < d->data_len && d->data[pos] >= '0' && d->data[pos] <= '9' && pos - ini < 12) x[i] = x[i] * 10 + (d->data[pos++] - '0');
        if (pos == ini) return -1;
    }
    return x[1] <= 65535 ? (int)x[1] : -1;
}

static void ref_trailer(salida *s, const char *clave_, const bp_val *tr, const char *de) {
    const bp_val *v = bp_dict_get(tr, de);
    if (!v || v->type != BP_VAL_REF) return;
    nombre(s, clave_);
    texto(s, " ");
    entero(s, v->u.ref.num);
    texto(s, " ");
    entero(s, v->u.ref.gen);
    texto(s, " R");
}

/* Sin contraseña (NULL) solo si basta para leer el documento: los adjuntos quedan como estaban. */
bool kv_descifrar(bp_doc *d, const char *contrasena, uint8_t **datos, size_t *n) {
    if (!d->cifra_tr || d->cifra_tr > d->data_len) return false;
    bp_arena a;
    bp_arena_init(&a, 8192);
    size_t pos = d->cifra_tr - 1;
    const bp_val *tr = bp_parse_obj_at(d, &a, d->data, d->data_len, &pos);
    if (tr && tr->type == BP_VAL_STREAM) tr = tr->u.stream.dict;
    const bp_val *er = tr && tr->type == BP_VAL_DICT ? bp_dict_get(tr, "Encrypt") : NULL;
    const bp_val *enc = er ? bp_resolve(d, &a, (bp_val *)(uintptr_t)er) : NULL;
    const bp_val *ids = er ? bp_dict_get_resolved(d, &a, tr, "ID") : NULL;
    const bp_val *id = ids && ids->type == BP_VAL_ARRAY && ids->u.arr.len > 0 ? bp_resolve(d, &a, ids->u.arr.items[0]) : NULL;
    if (id && id->type != BP_VAL_STR) id = NULL;
    clave c;
    memset(&c, 0, sizeof(c));
    if (!enc || enc->type != BP_VAL_DICT || !sacar_clave(d, &a, enc, id, contrasena, &c)) {
        bp_arena_free(&a);
        return false;
    }
    int obj_enc = er->type == BP_VAL_REF ? er->u.ref.num : 0;

    int cap = d->xref_cap > 0 ? d->xref_cap : 1;
    uint8_t *xr = calloc((size_t)cap + 1, 11); /* W [1 7 3] */
    salida s = {.cap = d->data_len + d->data_len / 4 + 4096};
    s.b = malloc(s.cap);
    if (!xr || !s.b) s.mal = true;
    texto(&s, "%PDF-1.7\n");
    for (int num = 1; num < cap && !s.mal; num++) {
        bp_xref_entry e = entrada(d, num);
        int tipo = BP_XREF_TYPE(e);
        uint64_t alto = BP_XREF_HIGH(e);
        uint32_t bajo = BP_XREF_LOW(e);
        if (num == obj_enc || (tipo != 1 && tipo != 2)) continue;
        if (tipo == 1) {
            bp_arena t;
            bp_arena_init(&t, 4096);
            int gen = alto < d->data_len ? generacion(d, (size_t)alto) : -1;
            const bp_val *v = gen >= 0 ? bp_load_obj(d, &t, num) : NULL;
            if (!v || (v->type == BP_VAL_STREAM && bp_val_is_name(bp_dict_get(v->u.stream.dict, "Type"), "XRef"))) {
                bp_arena_free(&t);
                continue;
            }
            obj_ctx o = {.c = &c};
            o.nk = clave_objeto(&c, c.cadena, num, gen, o.k);
            alto = s.n;
            bajo = 0; /* todo con generación 0 en la xref nueva */
            entero(&s, num);
            texto(&s, " 0 obj\n");
            if (v->type == BP_VAL_STREAM) {
                size_t off = v->u.stream.data_off, l = v->u.stream.data_len;
                if (off > d->data_len) off = d->data_len;
                if (l > d->data_len - off) l = d->data_len - off;
                uint8_t *f = malloc(l + 1), kf[32];
                if (!f) { s.mal = true; bp_arena_free(&t); break; }
                memcpy(f, d->data + off, l);
                int m = metodo_flujo(d, &t, enc, &c, v->u.stream.dict);
                if (m != M_NADA) l = descifrar(m, kf, clave_objeto(&c, m, num, gen, kf), f, l);
                diccionario(&s, &o, v->u.stream.dict, "Length", 0);
                texto(&s, "/Length ");
                entero(&s, (long long)l);
                texto(&s, ">>\nstream\n");
                poner(&s, f, l);
                texto(&s, "\nendstream");
                free(f);
            } else {
                valor(&s, &o, v, 0);
            }
            texto(&s, "\nendobj\n");
            bp_arena_free(&t);
        }
        uint8_t *x = xr + (size_t)num * 11;
        x[0] = (uint8_t)tipo;
        for (int i = 0; i < 7; i++) x[1 + i] = (uint8_t)(alto >> (8 * (6 - i)));
        for (int i = 0; i < 3; i++) x[8 + i] = (uint8_t)(bajo >> (8 * (2 - i)));
    }
    if (!s.mal) {
        size_t ini = s.n;
        uint8_t *x = xr + (size_t)cap * 11;
        x[0] = 1;
        for (int i = 0; i < 7; i++) x[1 + i] = (uint8_t)((uint64_t)ini >> (8 * (6 - i)));
        entero(&s, cap);
        texto(&s, " 0 obj\n<</Type /XRef /W [1 7 3] /Size ");
        entero(&s, (long long)cap + 1);
        ref_trailer(&s, "Root", tr, bp_dict_get(tr, "KvRoot") ? "KvRoot" : "Root"); /* kv_reparar.c */
        ref_trailer(&s, "Info", tr, "Info");
        texto(&s, "/Length ");
        entero(&s, ((long long)cap + 1) * 11);
        texto(&s, ">>\nstream\n");
        poner(&s, xr, ((size_t)cap + 1) * 11);
        texto(&s, "\nendstream\nendobj\nstartxref\n");
        entero(&s, (long long)ini);
        texto(&s, "\n%%EOF\n");
    }
    free(xr);
    bp_arena_free(&a);
    memset(&c, 0, sizeof(c));
    if (s.mal) { free(s.b); return false; }
    *datos = s.b;
    *n = s.n;
    return true;
}

#else

bool kv_descifrar(bp_doc *d, const char *contrasena, uint8_t **datos, size_t *n) {
    (void)d; (void)contrasena; (void)datos; (void)n;
    return false;
}

#endif
