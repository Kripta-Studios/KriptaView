/* SPDX-License-Identifier: AGPL-3.0-only */
/* Formularios (AcroForm): los campos de cada página y su relleno.
 *
 * Rellenar no toca el documento abierto: escribe otro fichero con los mismos bytes y, detrás, una actualización
 * incremental (ISO 32000-1, 7.5.6) con los objetos que cambian y el aspecto nuevo de cada campo. No se ejecuta el
 * JavaScript del formulario: ni validaciones ni cálculos. */
#include "kv_nav_interno.h"

#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>

enum { /* /Ff */
    F_LECTURA = 1, F_OBLIGATORIO = 2, F_LINEAS = 1 << 12, F_CONTRASENA = 1 << 13, F_RADIO = 1 << 15, F_BOTON = 1 << 16,
    F_COMBO = 1 << 17, F_EDITABLE = 1 << 18, F_VARIOS = 1 << 21, F_CASILLAS = 1 << 24, F_UNISON = 1 << 25
};
enum { TOPE_CAMPOS = 1 << 16, TOPE_OPCIONES = 1 << 18, NIVELES = 32, CACHE = 64 };

/* ==================== Campos ==================== */

/* Los padres se comparten entre los campos de una página: los últimos leídos se guardan en la arena de la consulta. */
typedef struct padres { int num[CACHE]; const bp_val *dic[CACHE]; } padres;

static const bp_val *padre(kv_lector *l, padres *c, const bp_val *ref) {
    if (!kv_es(ref, BP_VAL_REF)) return kv_dic(ref);
    int num = ref->u.ref.num, i = (int)((unsigned)num % CACHE);
    if (c->num[i] != num || !c->dic[i]) {
        c->num[i] = num;
        c->dic[i] = kv_dic(kv_objeto(l, &l->a, num));
    }
    return c->dic[i];
}

/* Un widget con sus antepasados: la posición 0 es él y los atributos se heredan de abajo arriba. */
typedef struct campo {
    const bp_val *nivel[NIVELES];
    int num[NIVELES];              /* 0: diccionario directo */
    int n;
    int dueno;                      /* nivel del campo: el primero con /T */
    kv_campo_tipo tipo;
    int64_t ff;
} campo;

static bp_val *heredado(kv_lector *l, bp_arena *ar, const campo *c, const char *k) {
    for (int i = 0; i < c->n; i++) {
        bp_val *v = kv_de(l, ar, c->nivel[i], k);
        if (v && v->type != BP_VAL_NULL) return v;
    }
    return NULL;
}

/* `ref`: el widget como está en /Annots o en /Kids. false si no es un campo. */
static bool leer_campo(kv_lector *l, padres *p, bp_val *ref, campo *c) {
    memset(c, 0, sizeof(*c));
    const bp_val *dic = kv_dic(kv_res(l, &l->t, ref));
    if (!bp_val_is_name(kv_de(l, &l->t, dic, "Subtype"), "Widget")) return false;
    const bp_val *r = ref;
    c->dueno = -1;
    while (dic && c->n < NIVELES) {
        if (kv_es(r, BP_VAL_REF)) c->num[c->n] = r->u.ref.num;
        if (c->dueno < 0 && bp_dict_get(dic, "T")) c->dueno = c->n;
        c->nivel[c->n++] = dic;
        r = bp_dict_get(dic, "Parent");
        dic = r ? padre(l, p, r) : NULL;
    }
    if (c->dueno < 0) c->dueno = 0;
    const bp_val *ft = heredado(l, &l->t, c, "FT");
    c->ff = bp_val_int(heredado(l, &l->t, c, "Ff"), 0);
    if (bp_val_is_name(ft, "Tx")) c->tipo = KV_CAMPO_TEXTO;
    else if (bp_val_is_name(ft, "Btn")) c->tipo = c->ff & F_BOTON ? KV_CAMPO_BOTON : c->ff & F_RADIO ? KV_CAMPO_RADIO : KV_CAMPO_CASILLA;
    else if (bp_val_is_name(ft, "Ch")) c->tipo = c->ff & F_COMBO ? KV_CAMPO_DESPLEGABLE : KV_CAMPO_LISTA;
    else if (bp_val_is_name(ft, "Sig")) c->tipo = KV_CAMPO_FIRMA;
    else return false;
    return true;
}

/* Nombre del estado marcado de una casilla: la clave de /AP /N (o /D) que no es /Off. NULL si no tiene aspectos. */
static const char *estado(kv_lector *l, bp_arena *ar, const bp_val *w) {
    static const char *const partes[] = {"N", "D"};
    const bp_val *ap = kv_de(l, ar, w, "AP");
    for (int i = 0; i < 2; i++) {
        const bp_val *n = kv_de(l, ar, ap, partes[i]);
        for (int k = 0; kv_es(n, BP_VAL_DICT) && k < n->u.dict.len; k++)
            if (strcmp(n->u.dict.kvs[k].key, "Off") != 0) return n->u.dict.kvs[k].key;
    }
    return NULL;
}

static char *cadena(const bp_val *v, kv_limpieza modo) {
    if (!kv_es(v, BP_VAL_STR) && !kv_es(v, BP_VAL_NAME)) return NULL;
    return kv_cadena((const uint8_t *)v->u.str.s, v->u.str.len, modo);
}

static char *vacia(char *s) { return s ? s : calloc(1, 1); }

/* Opción i de /Opt: lo que se guarda y lo que se lee. */
static void opcion(kv_lector *l, bp_arena *ar, const bp_val *opt, int i, const bp_val **guarda, const bp_val **lee) {
    *guarda = *lee = kv_res(l, ar, opt->u.arr.items[i]);
    if (kv_es(*lee, BP_VAL_ARRAY) && (*lee)->u.arr.len >= 1) {
        const bp_val *par = *lee;
        *guarda = kv_res(l, ar, par->u.arr.items[0]);
        *lee = par->u.arr.len > 1 ? kv_res(l, ar, par->u.arr.items[1]) : *guarda;
    }
}

static bool mismas(const bp_val *a, const bp_val *b) {
    if (!kv_es(a, BP_VAL_STR) || !kv_es(b, BP_VAL_STR)) return false;
    if (a->u.str.len == b->u.str.len && memcmp(a->u.str.s, b->u.str.s, a->u.str.len) == 0) return true;
    char *x = cadena(a, KV_CRUDO), *y = cadena(b, KV_CRUDO);
    bool r = x && y && strcmp(x, y) == 0;
    free(x);
    free(y);
    return r;
}

static char *texto_campo(kv_lector *l, const campo *c) {
    const bp_val *v = heredado(l, &l->t, c, "V");
    if (!kv_es(v, BP_VAL_STREAM)) return cadena(v, KV_PARRAFO);
    size_t n;
    uint8_t *x = kv_flujo(l, &l->t, v, 1 << 20, &n);
    char *s = x ? kv_cadena(x, n, KV_PARRAFO) : NULL;
    free(x);
    return s;
}

static void leer_opciones(kv_lector *l, const campo *c, kv_campo *r, int *quedan) {
    const bp_val *opt = heredado(l, &l->t, c, "Opt"), *v = heredado(l, &l->t, c, "V");
    if (kv_es(v, BP_VAL_ARRAY)) v = v->u.arr.len ? kv_res(l, &l->t, v->u.arr.items[0]) : NULL;
    int n = kv_es(opt, BP_VAL_ARRAY) ? opt->u.arr.len : 0;
    if (n > *quedan) n = *quedan;
    *quedan -= n;
    r->opciones = n ? calloc((size_t)n, sizeof(char *)) : NULL;
    for (int i = 0; r->opciones && i < n; i++) {
        const bp_val *g, *t;
        opcion(l, &l->t, opt, i, &g, &t);
        r->opciones[i] = vacia(cadena(t, KV_LINEA));
        if (!r->opciones[i]) break;
        r->n_opciones = i + 1;
        if (r->elegida < 0 && (mismas(v, g) || mismas(v, t))) r->elegida = i;
    }
    r->valor = r->elegida >= 0 ? strdup(r->opciones[r->elegida]) : cadena(v, KV_LINEA);
}

static char *nombre_completo(kv_lector *l, const campo *c) {
    kv_buf b = {0};
    for (int i = c->n - 1; i >= 0; i--) {
        char *t = kv_texto_de(l, &l->t, c->nivel[i], "T", KV_LINEA);
        if (t && b.n > 0) kv_buf_car(&b, '.');
        if (t) kv_buf_mas(&b, t, strlen(t));
        free(t);
    }
    return kv_buf_fin(&b);
}

int kv_doc_campos(kv_doc *d, int pagina, kv_campo **lista) {
    if (!lista) return 0;
    *lista = NULL;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return 0;
    kv_campo *v = NULL;
    int n = 0, cap = 0, quedan = TOPE_OPCIONES;
    padres pd = {0};
    bp_page_resolved p;
    const bp_val *ans = kv_pagina(&l, &l.a, pagina, &p) ? kv_de(&l, &l.a, p.page_dict, "Annots") : NULL;
    int total = kv_es(ans, BP_VAL_ARRAY) ? ans->u.arr.len : 0;
    for (int i = 0; i < total && n < TOPE_CAMPOS && kv_paso(&l); i++) {
        campo c;
        double r[4];
        kv_rect caja;
        if (!leer_campo(&l, &pd, ans->u.arr.items[i], &c) || !kv_anotacion_visible(&l, &l.t, c.nivel[0]) ||
            !kv_rect_de(&l, &l.t, c.nivel[0], "Rect", r) || !kv_caja(&p, r, &caja))
            continue;
        kv_campo *w = kv_crecer(v, n, &cap, sizeof(kv_campo));
        if (!w) break;
        v = w;
        kv_campo *k = &v[n];
        *k = (kv_campo){.caja = caja, .tipo = c.tipo, .elegida = -1};
        k->nombre = vacia(nombre_completo(&l, &c));
        if (!k->nombre) break;
        n++;
        /* para rellenarlo hay que poder sustituir el widget y su campo */
        k->id = c.num[0] > 0 && c.num[c.dueno] > 0 ? c.num[0] : 0;
        k->marcas = (c.ff & F_LECTURA ? KV_CAMPO_SOLO_LECTURA : 0u) | (c.ff & F_OBLIGATORIO ? KV_CAMPO_OBLIGATORIO : 0u);
        k->rotulo = cadena(heredado(&l, &l.t, &c, "TU"), KV_LINEA);
        switch (c.tipo) {
        case KV_CAMPO_TEXTO: {
            int64_t m = bp_val_int(heredado(&l, &l.t, &c, "MaxLen"), 0);
            k->largo = m > 0 && m < INT32_MAX ? (int)m : 0;
            k->marcas |= (c.ff & F_LINEAS ? KV_CAMPO_VARIAS_LINEAS : 0u) | (c.ff & F_CONTRASENA ? KV_CAMPO_CONTRASENA : 0u);
            k->valor = texto_campo(&l, &c);
            break;
        }
        case KV_CAMPO_DESPLEGABLE:
        case KV_CAMPO_LISTA:
            if (c.tipo == KV_CAMPO_DESPLEGABLE && c.ff & F_EDITABLE) k->marcas |= KV_CAMPO_EDITABLE;
            if (c.tipo == KV_CAMPO_LISTA && c.ff & F_VARIOS) k->marcas |= KV_CAMPO_VARIOS;
            leer_opciones(&l, &c, k, &quedan);
            break;
        case KV_CAMPO_CASILLA:
        case KV_CAMPO_RADIO: {
            const char *on = estado(&l, &l.t, c.nivel[0]);
            const bp_val *as = kv_de(&l, &l.t, c.nivel[0], "AS");
            if (!as) as = heredado(&l, &l.t, &c, "V");
            k->marcado = kv_es(as, BP_VAL_NAME) && (on ? strcmp(as->u.str.s, on) == 0 : strcmp(as->u.str.s, "Off") != 0);
            k->valor = on ? kv_cadena((const uint8_t *)on, strlen(on), KV_LINEA) : NULL;
            break;
        }
        case KV_CAMPO_FIRMA: k->marcado = kv_dic(heredado(&l, &l.t, &c, "V")) != NULL; break;
        case KV_CAMPO_BOTON: k->valor = kv_texto_de(&l, &l.t, kv_de(&l, &l.t, c.nivel[0], "MK"), "CA", KV_LINEA); break;
        }
    }
    kv_lector_cerrar(&l);
    *lista = v;
    return n;
}

void kv_campos_liberar(kv_campo *lista, int n) {
    for (int i = 0; lista && i < n; i++) {
        for (int k = 0; k < lista[i].n_opciones; k++) free(lista[i].opciones[k]);
        free(lista[i].opciones);
        free(lista[i].nombre);
        free(lista[i].rotulo);
        free(lista[i].valor);
    }
    free(lista);
}

/* ==================== Escritura de objetos ==================== */

static void escribir_nombre(kv_buf *b, const char *s) {
    kv_buf_car(b, '/');
    for (; *s; s++) {
        uint8_t c = (uint8_t)*s;
        if (c <= ' ' || c >= 0x7F || strchr("#()<>[]{}/%", c)) kv_buf_f(b, "#%02X", c);
        else kv_buf_car(b, c);
    }
}

static void escribir_hex(kv_buf *b, const void *datos, size_t n) {
    static const char h[] = "0123456789ABCDEF";
    const uint8_t *s = datos;
    kv_buf_car(b, '<');
    for (size_t i = 0; i < n; i++) {
        char d[2] = {h[s[i] >> 4], h[s[i] & 15]};
        kv_buf_mas(b, d, 2);
    }
    kv_buf_car(b, '>');
}

/* Números y dibujo sin printf("%f"): con el idioma del proceso puesto en español pondría comas. */
static void escribir_num(kv_buf *b, double x) {
    if (!isfinite(x)) x = 0.0;
    if (fabs(x) >= 1e12) {
        kv_buf_f(b, "%.0f", x);
        return;
    }
    long long m = llround(fabs(x) * 1e6);
    if (x < 0.0 && m > 0) kv_buf_car(b, '-');
    kv_buf_f(b, "%lld", m / 1000000);
    if (m % 1000000 == 0) return;
    char s[8];
    int n = snprintf(s, sizeof(s), "%06d", (int)(m % 1000000));
    while (s[n - 1] == '0') n--;
    kv_buf_car(b, '.');
    kv_buf_mas(b, s, (size_t)n);
}

/* `f` con cada # cambiado por el double que toque. */
static void pintar(kv_buf *b, const char *f, ...) {
    va_list v;
    va_start(v, f);
    for (; *f; f++) {
        if (*f == '#') escribir_num(b, round(va_arg(v, double) * 1000.0) / 1000.0);
        else kv_buf_car(b, (uint8_t)*f);
    }
    va_end(v);
}

static void escribir(kv_buf *b, const bp_val *v) {
    switch (v ? v->type : BP_VAL_NULL) {
    case BP_VAL_BOOL: kv_buf_f(b, "%s", v->u.b ? "true" : "false"); break;
    case BP_VAL_INT: kv_buf_f(b, "%lld", (long long)v->u.i); break;
    case BP_VAL_REAL: escribir_num(b, v->u.r); break;
    case BP_VAL_NAME: escribir_nombre(b, v->u.str.s); break;
    case BP_VAL_STR: escribir_hex(b, v->u.str.s, v->u.str.len); break;
    case BP_VAL_REF: kv_buf_f(b, "%d %d R", v->u.ref.num, v->u.ref.gen); break;
    case BP_VAL_ARRAY:
        kv_buf_car(b, '[');
        for (int i = 0; i < v->u.arr.len; i++) {
            if (i) kv_buf_car(b, ' ');
            escribir(b, v->u.arr.items[i]);
        }
        kv_buf_car(b, ']');
        break;
    case BP_VAL_DICT:
        kv_buf_f(b, "<<");
        for (int i = 0; i < v->u.dict.len; i++) {
            escribir_nombre(b, v->u.dict.kvs[i].key);
            kv_buf_car(b, ' ');
            escribir(b, v->u.dict.kvs[i].val);
        }
        kv_buf_f(b, ">>");
        break;
    default: kv_buf_f(b, "null"); break;
    }
}

/* ==================== Aspecto ==================== */

/* Anchos de Helvetica en WinAnsiEncoding, de 32 a 255 (métricas públicas de Adobe). */
static const uint16_t ANCHOS[224] = {
    278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556,
    556, 556, 278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,
    667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, 333, 556, 556, 500, 556, 556, 278, 556,
    556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584, 350,
    556, 350, 222, 556, 333, 1000, 556, 556, 333, 1000, 667, 333, 1000, 350, 611, 350, 350, 222, 222, 333, 333, 350, 556,
    1000, 333, 1000, 500, 333, 944, 350, 500, 667, 278, 333, 556, 556, 556, 556, 260, 556, 333, 737, 370, 556, 584, 333, 737,
    333, 400, 584, 333, 333, 333, 556, 537, 278, 333, 333, 365, 556, 834, 834, 834, 611, 667, 667, 667, 667, 667, 667, 1000,
    722, 667, 667, 667, 667, 278, 278, 278, 278, 722, 722, 778, 778, 778, 778, 778, 584, 778, 722, 722, 722, 722, 667, 667,
    611, 556, 556, 556, 556, 556, 556, 889, 500, 556, 556, 556, 556, 278, 278, 278, 278, 556, 556, 556, 556, 556, 556, 556,
    584, 611, 556, 556, 556, 556, 500, 556, 500,
};

/* UTF-8 a WinAnsiEncoding; lo que no tiene sitio pasa a «?» y lo cuenta en *faltan. free(). */
static uint8_t *a_winansi(const char *s, size_t *n, int *faltan) {
    static const uint16_t alto[32] = {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
        0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
    };
    const uint8_t *p = (const uint8_t *)s, *fin = p + strlen(s);
    uint8_t *r = malloc((size_t)(fin - p) + 1);
    *n = 0;
    while (r && p < fin) {
        uint32_t u = kv_utf8_leer(&p, fin);
        uint8_t c = 0;
        if (u == '\n' || (u >= 32 && u < 127) || (u >= 160 && u < 256)) c = (uint8_t)u;
        for (int i = 0; !c && i < 32; i++)
            if (alto[i] == u) c = (uint8_t)(128 + i);
        if (!c) {
            c = '?';
            ++*faltan;
        }
        r[(*n)++] = c;
    }
    return r;
}

/* Letra y color de /DA, y lo que hace falta saber de la caja. El aspecto se escribe siempre con números propios: nada de
 * /DA se copia tal cual. */
typedef struct estilo {
    double w, h;       /* caja del aspecto, ya con el giro de /MK */
    double w_rect, h_rect;
    int giro;
    double borde;
    double cuerpo;     /* 0: el que quepa */
    bool fija;         /* Courier */
    int n_color, n_fondo, n_marco;
    double color[4], fondo[4], marco[4];
    int q;
} estilo;

static double ancho(const estilo *e, const uint8_t *s, size_t n) { /* a cuerpo 1 */
    double w = 0.0;
    for (size_t i = 0; i < n; i++) w += e->fija ? 600 : s[i] >= 32 ? ANCHOS[s[i] - 32] : 0;
    return w / 1000.0;
}

static void leer_da(estilo *e, bp_arena *ar, const char *s, size_t n) {
    char pieza[64];
    double num[4] = {0};
    int nn = 0;
    bool fija = false;
    for (size_t i = 0; i < n;) {
        while (i < n && (uint8_t)s[i] <= ' ') i++;
        size_t j = i;
        while (j < n && (uint8_t)s[j] > ' ' && (j == i || s[j] != '/')) j++;
        if (j == i) break;
        size_t k = j - i < sizeof(pieza) - 1 ? j - i : sizeof(pieza) - 1;
        memcpy(pieza, s + i, k);
        pieza[k] = '\0';
        i = j;
        size_t q = 0;
        const bp_val *z = pieza[0] == '/' ? NULL : bp_parse_obj_at(NULL, ar, (const uint8_t *)pieza, k, &q);
        if (z && q == k && (z->type == BP_VAL_INT || z->type == BP_VAL_REAL) && isfinite(bp_val_num(z, 0.0))) {
            if (nn == 4) {
                memmove(num, num + 1, 3 * sizeof(double));
                nn = 3;
            }
            num[nn++] = bp_val_num(z, 0.0);
            continue;
        }
        int c = strcmp(pieza, "g") == 0 ? 1 : strcmp(pieza, "rg") == 0 ? 3 : strcmp(pieza, "k") == 0 ? 4 : 0;
        if (pieza[0] == '/') {
            fija = strncmp(pieza, "/Cour", 5) == 0;
        } else if (strcmp(pieza, "Tf") == 0 && nn > 0) {
            e->cuerpo = bp_clampd(fabs(num[nn - 1]), 0.0, 1000.0);
            e->fija = fija;
        } else if (c && nn >= c) {
            e->n_color = c;
            for (int t = 0; t < c; t++) e->color[t] = bp_clampd(num[nn - c + t], 0.0, 1.0);
        }
        nn = 0;
    }
}

static int leer_color(kv_lector *l, const bp_val *mk, const char *k, double c[4]) {
    const bp_val *v = kv_de(l, &l->t, mk, k);
    int n = kv_es(v, BP_VAL_ARRAY) ? v->u.arr.len : 0;
    if (n != 1 && n != 3 && n != 4) return 0;
    for (int i = 0; i < n; i++) c[i] = bp_clampd(bp_val_num(kv_res(l, &l->t, v->u.arr.items[i]), 0.0), 0.0, 1.0);
    return n;
}

static bool leer_estilo(kv_lector *l, const campo *c, const bp_val *acro, estilo *e) {
    double r[4];
    const bp_val *w = c->nivel[0];
    memset(e, 0, sizeof(*e));
    if (!kv_rect_de(l, &l->t, w, "Rect", r)) return false;
    e->w_rect = fabs(r[2] - r[0]);
    e->h_rect = fabs(r[3] - r[1]);
    if (!(e->w_rect > 0.0) || !(e->h_rect > 0.0) || e->w_rect > 1e5 || e->h_rect > 1e5) return false;
    const bp_val *mk = kv_de(l, &l->t, w, "MK"), *da = heredado(l, &l->t, c, "DA");
    int64_t giro = bp_val_int(kv_de(l, &l->t, mk, "R"), 0) % 360;
    e->giro = (int)(giro < 0 ? giro + 360 : giro);
    bool tumbado = e->giro == 90 || e->giro == 270;
    e->w = tumbado ? e->h_rect : e->w_rect;
    e->h = tumbado ? e->w_rect : e->h_rect;
    e->n_fondo = leer_color(l, mk, "BG", e->fondo);
    e->n_marco = leer_color(l, mk, "BC", e->marco);
    e->borde = bp_clampd(bp_val_num(kv_de(l, &l->t, kv_de(l, &l->t, w, "BS"), "W"), 1.0), 0.0, fmin(e->w, e->h) / 4.0);
    e->n_color = 1;
    if (!kv_es(da, BP_VAL_STR)) da = kv_de(l, &l->t, acro, "DA");
    if (kv_es(da, BP_VAL_STR)) leer_da(e, &l->t, da->u.str.s, da->u.str.len);
    e->q = (int)bp_clampd((double)bp_val_int(heredado(l, &l->t, c, "Q"), bp_val_int(kv_de(l, &l->t, acro, "Q"), 0)), 0.0, 2.0);
    return true;
}

static void poner_color(kv_buf *b, const double *c, int n, bool trazo) {
    static const char *const op[2][5] = {{"", "g", "", "rg", "k"}, {"", "G", "", "RG", "K"}};
    for (int i = 0; i < n; i++) {
        escribir_num(b, c[i]);
        kv_buf_car(b, ' ');
    }
    if (n) kv_buf_f(b, "%s\n", op[trazo][n]);
}

static void circulo(kv_buf *b, double x, double y, double r) {
    double k = r * 0.5523;
    pintar(b, "# # m # # # # # # c # # # # # # c ", x + r, y, x + r, y + k, x + k,
             y + r, x, y + r, x - k, y + r, x - r, y + k, x - r, y);
    pintar(b, "# # # # # # c # # # # # # c h\n", x - r, y - k, x - k, y - r, x, y - r,
             x + k, y - r, x + r, y - k, x + r, y);
}

static void fondo(kv_buf *b, const estilo *e, bool redondo) {
    double m = e->borde / 2.0, r = fmin(e->w, e->h) / 2.0;
    if (e->n_fondo) {
        poner_color(b, e->fondo, e->n_fondo, false);
        if (redondo) circulo(b, e->w / 2, e->h / 2, r);
        else pintar(b, "0 0 # # re ", e->w, e->h);
        kv_buf_f(b, "f\n");
    }
    if (e->n_marco && e->borde > 0.0) {
        poner_color(b, e->marco, e->n_marco, true);
        pintar(b, "# w ", e->borde);
        if (redondo) circulo(b, e->w / 2, e->h / 2, r - m);
        else pintar(b, "# # # # re ", m, m, e->w - e->borde, e->h - e->borde);
        kv_buf_f(b, "S\n");
    }
}

typedef struct renglon { size_t de, n; } renglon;

/* Parte el texto en renglones de como mucho `tope` (ancho a cuerpo 1), por espacios si se puede. -1 sin memoria. */
static int partir(const estilo *e, const uint8_t *s, size_t n, double tope, renglon **v) {
    int k = 0, cap = 0;
    size_t i = 0;
    *v = NULL;
    do {
        size_t j = i, corte = 0;
        double w = 0.0;
        while (j < n && s[j] != '\n') {
            w += ancho(e, s + j, 1);
            if (w > tope && j > i) break;
            if (s[j] == ' ') corte = j + 1;
            j++;
        }
        size_t fin = j;
        if (j < n && s[j] != '\n' && corte > i) fin = j = corte;
        renglon *nv = kv_crecer(*v, k, &cap, sizeof(renglon));
        if (!nv) return -1;
        *v = nv;
        while (fin > i && s[fin - 1] == ' ') fin--;
        nv[k++] = (renglon){i, fin - i};
        i = j + (j < n && s[j] == '\n');
        if (j < n && s[j] == '\n' && i == n) { /* acaba en salto: un renglón vacío más */
            if (!(nv = kv_crecer(*v, k, &cap, sizeof(renglon)))) return -1;
            *v = nv;
            nv[k++] = (renglon){n, 0};
        }
    } while (i < n);
    return k;
}

static void escribir_renglon(kv_buf *b, const estilo *e, const uint8_t *s, size_t n, double cuerpo, double margen, double y) {
    double sobra = e->w - 2.0 * margen - ancho(e, s, n) * cuerpo;
    double x = margen + (e->q == 0 || sobra < 0.0 ? 0.0 : e->q == 1 ? sobra / 2.0 : sobra);
    pintar(b, "1 0 0 1 # # Tm ", x, y);
    escribir_hex(b, s, n);
    kv_buf_f(b, " Tj\n");
}

static void aspecto_texto(kv_buf *b, const estilo *e, const uint8_t *s, size_t n, const campo *c, int casillas) {
    enum { MIN = 4 };
    double margen = fmax(2.0, 2.0 * e->borde), util = fmax(e->w - 2.0 * margen, 1.0), alto = fmax(e->h - 2.0 * e->borde, 1.0);
    double cuerpo = e->cuerpo;
    renglon *v = NULL;
    int k = 0;
    bool lineas = c->tipo == KV_CAMPO_TEXTO && c->ff & F_LINEAS;
    if (lineas) {
        double z = cuerpo > 0.0 ? cuerpo : 12.0;
        for (;; z -= 1.0) {
            free(v);
            k = partir(e, s, n, util / z, &v);
            if (k < 0) break;
            if (cuerpo > 0.0 || z <= MIN || k * z * 1.15 <= alto) break;
        }
        cuerpo = z;
    } else if (cuerpo <= 0.0) {
        cuerpo = alto / 1.35;
        double w = ancho(e, s, n);
        if (!casillas && w * cuerpo > util) cuerpo = util / w;
        if (cuerpo < MIN) cuerpo = MIN;
    }
    pintar(b, "/Tx BMC\nq # # # # re W n\nBT\n", e->borde, e->borde, e->w - 2 * e->borde, e->h - 2 * e->borde);
    poner_color(b, e->color, e->n_color, false);
    pintar(b, "/KvF # Tf\n", cuerpo);
    if (lineas) {
        double y = e->h - margen - cuerpo * 0.8;
        for (int i = 0; i < k && y > -cuerpo; i++, y -= cuerpo * 1.15) escribir_renglon(b, e, s + v[i].de, v[i].n, cuerpo, margen, y);
    } else {
        double y = (e->h - cuerpo * 0.7) / 2.0;
        if (casillas > 0) {
            double celda = e->w / casillas;
            for (size_t i = 0; i < n && i < (size_t)casillas; i++) {
                pintar(b, "1 0 0 1 # # Tm ", ((double)i + 0.5) * celda - ancho(e, s + i, 1) * cuerpo / 2.0, y);
                escribir_hex(b, s + i, 1);
                kv_buf_f(b, " Tj\n");
            }
        } else {
            escribir_renglon(b, e, s, n, cuerpo, margen, y);
        }
    }
    kv_buf_f(b, "ET\nQ\nEMC\n");
    free(v);
}

/* Lista desplegada: las opciones desde una altura a la que se vea la elegida. */
static void aspecto_lista(kv_lector *l, kv_buf *b, const estilo *e, const bp_val *opt, int elegida, int *faltan) {
    double cuerpo = e->cuerpo > 0.0 ? e->cuerpo : 12.0, paso = cuerpo * 1.15, margen = fmax(2.0, 2.0 * e->borde);
    int caben = (int)fmax((e->h - 2.0 * e->borde) / paso, 1.0), n = opt->u.arr.len;
    int desde = elegida >= caben ? elegida - caben + 1 : 0;
    pintar(b, "/Tx BMC\nq # # # # re W n\n", e->borde, e->borde, e->w - 2 * e->borde, e->h - 2 * e->borde);
    if (elegida >= 0)
        pintar(b, "0.6 0.757 0.855 rg # # # # re f\n", e->borde, e->h - e->borde - paso * (elegida - desde + 1),
                 e->w - 2 * e->borde, paso);
    kv_buf_f(b, "BT\n");
    poner_color(b, e->color, e->n_color, false);
    pintar(b, "/KvF # Tf\n", cuerpo);
    for (int i = desde; i < n && i <= desde + caben && i - desde < 500; i++) {
        const bp_val *g, *t;
        opcion(l, &l->t, opt, i, &g, &t);
        char *s = vacia(cadena(t, KV_LINEA));
        size_t k = 0;
        uint8_t *w = s ? a_winansi(s, &k, faltan) : NULL;
        if (w) escribir_renglon(b, e, w, k, cuerpo, margen, e->h - e->borde - paso * (i - desde) - cuerpo * 0.9);
        free(w);
        free(s);
    }
    kv_buf_f(b, "ET\nQ\nEMC\n");
}

static void aspecto_casilla(kv_buf *b, const estilo *e, bool radio, bool marcada) {
    fondo(b, e, radio);
    if (!marcada) return;
    double l = fmin(e->w, e->h) - 2.0 * e->borde, x = (e->w - l) / 2.0, y = (e->h - l) / 2.0;
    poner_color(b, e->color, e->n_color, !radio);
    if (radio) {
        circulo(b, e->w / 2, e->h / 2, l * 0.25);
        kv_buf_f(b, "f\n");
    } else {
        pintar(b, "# w 1 J 1 j # # m # # l # # l S\n", l * 0.12, x + l * 0.2, y + l * 0.5,
                 x + l * 0.42, y + l * 0.25, x + l * 0.8, y + l * 0.78);
    }
}

/* ==================== Relleno ==================== */

typedef struct clave { const char *k; char *txt; } clave; /* txt NULL: se quita */

/* Un objeto de la actualización: un diccionario de antes con unas claves cambiadas, o uno nuevo ya escrito. */
typedef struct objeto {
    int num, gen;
    const bp_val *dic;
    clave c[8];
    int n;
    char *nuevo;
    size_t pos;
} objeto;

typedef struct obra {
    kv_lector *l;
    padres pd;
    const bp_val *acro;
    objeto *v;
    int n, cap;
    int sig;        /* próximo número de objeto libre */
    int faltan;     /* caracteres que la letra de los aspectos no tiene */
    bool mal;       /* sin memoria */
    bool raro;      /* el árbol de campos no cuadra: mejor no escribir nada */
} obra;

static objeto *nuevo_objeto(obra *o, int num) {
    objeto *w = kv_crecer(o->v, o->n, &o->cap, sizeof(objeto));
    if (!w) {
        o->mal = true;
        return NULL;
    }
    o->v = w;
    w[o->n] = (objeto){.num = num};
    return &w[o->n++];
}

/* Cambia una clave de un objeto que ya existe; se queda con `txt`. */
static void cambiar(obra *o, int num, const char *k, char *txt, bool quitar) {
    objeto *b = NULL;
    if (!txt && !quitar) o->mal = true;
    for (int i = 0; i < o->n && !b; i++)
        if (o->v[i].num == num) b = &o->v[i];
    if (!b && (b = nuevo_objeto(o, num)) != NULL) b->dic = kv_objeto(o->l, &o->l->a, num);
    if (!b || !kv_es(b->dic, BP_VAL_DICT)) {
        o->raro = true;
        free(txt);
        return;
    }
    int i = 0;
    while (i < b->n && strcmp(b->c[i].k, k) != 0) i++;
    if (i == (int)(sizeof(b->c) / sizeof(*b->c))) {
        o->mal = true;
        free(txt);
        return;
    }
    if (i == b->n) b->n++;
    else free(b->c[i].txt);
    b->c[i] = (clave){k, txt};
}

/* Guarda un aspecto como formulario XObject. Devuelve su número. */
static int guardar_aspecto(obra *o, const estilo *e, kv_buf *dibujo, bool letra) {
    static const int giros[4][4] = {{1, 0, 0, 1}, {0, 1, -1, 0}, {-1, 0, 0, -1}, {0, -1, 1, 0}};
    const int *g = giros[e->giro / 90 % 4];
    kv_buf b = {0};
    kv_buf_f(&b, "<</Type/XObject/Subtype/Form/Matrix[%d %d %d %d ", g[0], g[1], g[2], g[3]);
    pintar(&b, "# #]/BBox[0 0 # #]/Resources<<", e->giro == 90 || e->giro == 180 ? e->w_rect : 0.0,
           e->giro == 180 || e->giro == 270 ? e->h_rect : 0.0, e->w, e->h);
    if (letra)
        kv_buf_f(&b, "/Font<</KvF<</Type/Font/Subtype/Type1/BaseFont/%s/Encoding/WinAnsiEncoding>>>>",
                 e->fija ? "Courier" : "Helvetica");
    kv_buf_f(&b, ">>/Length %zu>>\nstream\n", dibujo->n);
    kv_buf_mas(&b, dibujo->s, dibujo->n);
    kv_buf_f(&b, "\nendstream");
    if (dibujo->mal) b.mal = true;
    free(dibujo->s);
    char *s = kv_buf_fin(&b);
    objeto *n = nuevo_objeto(o, o->sig);
    if (n) n->nuevo = s;
    else free(s);
    if (!s) o->mal = true;
    return o->sig++;
}

static char *texto_de_valor(const char *s) { /* cadena de PDF: ASCII tal cual y lo demás en UTF-16 */
    kv_buf t = {0}, b = {0};
    const uint8_t *p = (const uint8_t *)s, *fin = p + strlen(s);
    bool ascii = true;
    for (const uint8_t *q = p; q < fin; q++) ascii &= *q < 0x80;
    if (ascii) {
        escribir_hex(&b, p, (size_t)(fin - p));
        return kv_buf_fin(&b);
    }
    kv_buf_mas(&t, "\xFE\xFF", 2);
    while (p < fin) {
        uint32_t u = kv_utf8_leer(&p, fin);
        uint16_t v[2] = {(uint16_t)u, 0};
        int n = 1;
        if (u >= 0x10000) {
            v[0] = (uint16_t)(0xD800 + ((u - 0x10000) >> 10));
            v[1] = (uint16_t)(0xDC00 + ((u - 0x10000) & 0x3FF));
            n = 2;
        }
        for (int i = 0; i < n; i++) kv_buf_mas(&t, (const uint8_t[2]){(uint8_t)(v[i] >> 8), (uint8_t)v[i]}, 2);
    }
    escribir_hex(&b, t.s, t.n);
    if (t.mal) b.mal = true;
    free(t.s);
    return kv_buf_fin(&b);
}

static char *con_formato(const char *f, int a) {
    kv_buf b = {0};
    kv_buf_f(&b, f, a);
    return kv_buf_fin(&b);
}

static char *como_nombre(const char *s) {
    kv_buf b = {0};
    escribir_nombre(&b, s);
    return kv_buf_fin(&b);
}

/* Los widgets del campo: él mismo o sus /Kids. Llama a `fn` con cada uno. */
typedef void (*por_widget)(obra *o, const campo *c, void *ctx);
static void widgets(obra *o, const campo *c, por_widget fn, void *ctx) {
    if (c->dueno == 0) {
        fn(o, c, ctx);
        return;
    }
    const bp_val *kids = kv_de(o->l, &o->l->a, c->nivel[c->dueno], "Kids");
    bool visto = false;
    for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len && kv_paso(o->l); i++) {
        campo w;
        bp_val *r = kids->u.arr.items[i];
        if (!kv_es(r, BP_VAL_REF) || !leer_campo(o->l, &o->pd, r, &w)) continue;
        if (w.dueno == 0 || w.num[w.dueno] != c->num[c->dueno]) continue; /* un subcampo, o de otro */
        visto |= w.num[0] == c->num[0];
        fn(o, &w, ctx);
    }
    if (!visto) o->raro = true;
}

typedef struct marca { char on[256]; int id; bool marcar, unison; } marca;

static void marcar_widget(obra *o, const campo *c, void *ctx) {
    const marca *m = ctx;
    kv_lector *l = o->l;
    const char *on = estado(l, &l->t, c->nivel[0]);
    bool si = m->marcar && (c->num[0] == m->id || (m->unison && on && strcmp(on, m->on) == 0));
    const char *nombre = on ? on : m->on;
    const bp_val *n = kv_de(l, &l->t, kv_de(l, &l->t, c->nivel[0], "AP"), "N");
    estilo e;
    if ((!kv_es(n, BP_VAL_DICT) || !bp_dict_get(n, nombre)) && leer_estilo(l, c, o->acro, &e)) {
        kv_buf a = {0}, b = {0}, t = {0};
        aspecto_casilla(&a, &e, c->tipo == KV_CAMPO_RADIO, true);
        aspecto_casilla(&b, &e, c->tipo == KV_CAMPO_RADIO, false);
        int na = guardar_aspecto(o, &e, &a, false), nb = guardar_aspecto(o, &e, &b, false);
        kv_buf_f(&t, "<</N<<");
        escribir_nombre(&t, nombre);
        kv_buf_f(&t, " %d 0 R/Off %d 0 R>>>>", na, nb);
        cambiar(o, c->num[0], "AP", kv_buf_fin(&t), false);
    }
    cambiar(o, c->num[0], "AS", como_nombre(si ? nombre : "Off"), false);
}

typedef struct escrito { const char *texto; int elegida; } escrito;

static void escribir_widget(obra *o, const campo *c, void *ctx) {
    const escrito *x = ctx;
    kv_lector *l = o->l;
    estilo e;
    if (!leer_estilo(l, c, o->acro, &e)) return; /* sin caja no hay nada que ver */
    kv_buf b = {0};
    fondo(&b, &e, false);
    const bp_val *opt = c->tipo == KV_CAMPO_LISTA ? heredado(l, &l->t, c, "Opt") : NULL;
    if (kv_es(opt, BP_VAL_ARRAY)) {
        aspecto_lista(l, &b, &e, opt, x->elegida, &o->faltan);
    } else {
        size_t n;
        uint8_t *s = a_winansi(x->texto, &n, &o->faltan);
        int64_t m = c->tipo == KV_CAMPO_TEXTO && c->ff & F_CASILLAS ? bp_val_int(heredado(l, &l->t, c, "MaxLen"), 0) : 0;
        if (s) aspecto_texto(&b, &e, s, n, c, m > 0 && m <= 1000 && !(c->ff & F_LINEAS) ? (int)m : 0);
        else o->mal = true;
        free(s);
    }
    int num = guardar_aspecto(o, &e, &b, true);
    cambiar(o, c->num[0], "AP", con_formato("<</N %d 0 R>>", num), false);
}

static bool aplicar(obra *o, const kv_cambio *q) {
    kv_lector *l = o->l;
    campo c;
    bp_val ref;
    memset(&ref, 0, sizeof(ref));
    ref.type = BP_VAL_REF;
    ref.u.ref.num = q->id;
    kv_paso(l);
    if (q->id <= 0 || q->id >= l->b->xref_cap || !leer_campo(l, &o->pd, &ref, &c)) return false;
    int dn = c.num[c.dueno];
    if (dn <= 0 || c.ff & F_LECTURA) return false;

    if (c.tipo == KV_CAMPO_CASILLA || c.tipo == KV_CAMPO_RADIO) {
        marca m = {.id = q->id, .marcar = q->valor && *q->valor, .unison = c.tipo == KV_CAMPO_CASILLA || c.ff & F_UNISON};
        const char *on = estado(l, &l->t, c.nivel[0]);
        snprintf(m.on, sizeof(m.on), "%s", on ? on : "Yes");
        if (on && strlen(on) >= sizeof(m.on)) return false;
        cambiar(o, dn, "V", como_nombre(m.marcar ? m.on : "Off"), false);
        widgets(o, &c, marcar_widget, &m);
        return true;
    }
    if (c.tipo != KV_CAMPO_TEXTO && c.tipo != KV_CAMPO_DESPLEGABLE && c.tipo != KV_CAMPO_LISTA) return false;
    if (c.tipo == KV_CAMPO_TEXTO && c.ff & F_CONTRASENA) return false; /* una contraseña no se guarda en el fichero */

    char *texto = vacia(q->valor ? kv_cadena((const uint8_t *)q->valor, strlen(q->valor), KV_CRUDO) : NULL);
    escrito x = {.elegida = -1};
    char *v = NULL;
    if (!texto) {
        o->mal = true;
        return true;
    }
    char *fin = texto;
    for (const char *p = texto; *p; p++) { /* saltos como \n, y solo si el campo es de varias líneas */
        if (p[0] == '\r' && p[1] == '\n') continue;
        bool salto = *p == '\r' || *p == '\n';
        *fin++ = salto && c.tipo == KV_CAMPO_TEXTO && c.ff & F_LINEAS ? '\n' : (uint8_t)*p < ' ' ? ' ' : *p;
    }
    *fin = '\0';
    if (c.tipo == KV_CAMPO_TEXTO) {
        int64_t tope = bp_val_int(heredado(l, &l->t, &c, "MaxLen"), 0), n = 0;
        for (const char *p = texto; *p; p++) n += ((uint8_t)*p & 0xC0) != 0x80;
        if (tope > 0 && n > tope) {
            free(texto);
            return false;
        }
    } else {
        const bp_val *opt = heredado(l, &l->t, &c, "Opt");
        for (int i = 0; kv_es(opt, BP_VAL_ARRAY) && i < opt->u.arr.len && x.elegida < 0; i++) {
            const bp_val *g, *t;
            opcion(l, &l->t, opt, i, &g, &t);
            char *s = cadena(t, KV_LINEA);
            if (s && strcmp(s, texto) == 0 && kv_es(g, BP_VAL_STR)) {
                kv_buf b = {0};
                escribir(&b, g);
                v = kv_buf_fin(&b);
                x.elegida = i;
            }
            free(s);
        }
        if (x.elegida < 0 && *texto && !(c.tipo == KV_CAMPO_DESPLEGABLE && c.ff & F_EDITABLE)) {
            free(texto);
            return false;
        }
        if (x.elegida >= 0) cambiar(o, dn, "I", con_formato("[%d]", x.elegida), false);
        else cambiar(o, dn, "I", NULL, true);
    }
    if (!v) v = *texto ? texto_de_valor(texto) : strdup("()");
    cambiar(o, dn, "V", v, false);
    cambiar(o, dn, "RV", NULL, true); /* el texto con formato ya no vale */
    x.texto = texto;
    widgets(o, &c, escribir_widget, &x);
    free(texto);
    return true;
}

/* Quita /XFA (Acrobat la prefiere a los campos y enseñaría lo de antes) y, si a los aspectos les faltan letras, pide a
 * los demás lectores que los rehagan con sus fuentes. */
static void retocar_acroform(obra *o) {
    kv_lector *l = o->l;
    bool xfa = bp_dict_get(o->acro, "XFA") != NULL;
    if (!o->acro || (!xfa && !o->faltan)) return;
    const bp_val *r = bp_dict_get(l->catalogo, "AcroForm");
    if (kv_es(r, BP_VAL_REF)) {
        if (xfa) cambiar(o, r->u.ref.num, "XFA", NULL, true);
        if (o->faltan) cambiar(o, r->u.ref.num, "NeedAppearances", strdup("true"), false);
        return;
    }
    kv_buf b = {0};
    kv_buf_f(&b, "<<");
    for (int i = 0; i < o->acro->u.dict.len; i++) {
        const char *k = o->acro->u.dict.kvs[i].key;
        if (strcmp(k, "XFA") == 0 || (o->faltan && strcmp(k, "NeedAppearances") == 0)) continue;
        escribir_nombre(&b, k);
        kv_buf_car(&b, ' ');
        escribir(&b, o->acro->u.dict.kvs[i].val);
    }
    if (o->faltan) kv_buf_f(&b, "/NeedAppearances true");
    kv_buf_f(&b, ">>");
    cambiar(o, l->b->root_obj_num, "AcroForm", kv_buf_fin(&b), false);
}

static int cmp_objeto(const void *a, const void *b) { return ((const objeto *)a)->num - ((const objeto *)b)->num; }

/* Generación con que está escrito un objeto suelto; 0 si va en un object stream. */
static int generacion(kv_lector *l, int num) {
    const bp_doc *b = l->b;
    size_t p = 0;
    if (b->xref32) p = b->xref32[num] < 0x80000000u ? b->xref32[num] : 0;
    else if (BP_XREF_TYPE(b->xref[num]) == 1) p = (size_t)BP_XREF_HIGH(b->xref[num]);
    if (p == 0 || p >= b->data_len) return 0;
    (void)bp_parse_obj_at(l->b, &l->t, b->data, b->data_len, &p);
    int64_t g = bp_val_int(bp_parse_obj_at(l->b, &l->t, b->data, b->data_len, &p), 0);
    return g > 0 && g < 65536 ? (int)g : 0;
}

/* La actualización entera: objetos, tabla XRef (del mismo tipo que la última del fichero) y tráiler. */
static void componer(obra *o, const bp_val *tr, int64_t prev, bool flujo, kv_buf *b) {
    static const char *const heredar[] = {"Root", "Info"};
    size_t base = o->l->b->data_len;
    kv_buf_car(b, '\n');
    qsort(o->v, (size_t)o->n, sizeof(objeto), cmp_objeto);
    for (int i = 0; i < o->n; i++) {
        objeto *x = &o->v[i];
        if (!x->nuevo) x->gen = generacion(o->l, x->num);
        x->pos = base + b->n;
        kv_buf_f(b, "%d %d obj\n", x->num, x->gen);
        if (x->nuevo) {
            kv_buf_mas(b, x->nuevo, strlen(x->nuevo));
        } else {
            kv_buf_f(b, "<<");
            for (int k = 0; k < x->dic->u.dict.len; k++) {
                const char *nombre = x->dic->u.dict.kvs[k].key;
                bool cambia = false;
                for (int j = 0; j < x->n; j++) cambia |= strcmp(x->c[j].k, nombre) == 0;
                if (cambia) continue;
                escribir_nombre(b, nombre);
                kv_buf_car(b, ' ');
                escribir(b, x->dic->u.dict.kvs[k].val);
            }
            for (int j = 0; j < x->n; j++)
                if (x->c[j].txt) kv_buf_f(b, "/%s %s", x->c[j].k, x->c[j].txt);
            kv_buf_f(b, ">>");
        }
        kv_buf_f(b, "\nendobj\n");
    }
    size_t xref = base + b->n;
    int total = o->sig + (flujo ? 1 : 0);
    if (flujo) {
        kv_buf_f(b, "%d 0 obj\n<</Type/XRef/W[1 8 2]/Length %d/Index[", o->sig, (o->n + 1) * 11);
        for (int i = 0; i < o->n; i++) kv_buf_f(b, "%d 1 ", o->v[i].num);
        kv_buf_f(b, "%d 1]", o->sig);
    } else {
        kv_buf_f(b, "xref\n");
        for (int i = 0; i < o->n; i++) kv_buf_f(b, "%d 1\n%010zu %05d n \n", o->v[i].num, o->v[i].pos, o->v[i].gen);
        kv_buf_f(b, "trailer\n<<");
    }
    kv_buf_f(b, "/Size %d/Prev %lld", total, (long long)prev);
    for (size_t i = 0; i < sizeof(heredar) / sizeof(*heredar); i++) {
        const bp_val *v = bp_dict_get(tr, heredar[i]);
        if (!v) continue;
        kv_buf_f(b, "/%s ", heredar[i]);
        escribir(b, v);
    }
    const bp_val *id = kv_res(o->l, &o->l->a, bp_dict_get(tr, "ID"));
    if (kv_es(id, BP_VAL_ARRAY) && id->u.arr.len == 2) {
        /* el primero identifica el documento; el segundo, esta versión */
        uint64_t h[2] = {14695981039346656037u, 1099511628211u};
        for (size_t i = 0; i < b->n; i++) h[i & 1] = (h[i & 1] ^ (uint8_t)b->s[i]) * 1099511628211u;
        kv_buf_f(b, "/ID[");
        escribir(b, kv_res(o->l, &o->l->a, id->u.arr.items[0]));
        kv_buf_f(b, "<%016llX%016llX>]", (unsigned long long)h[0], (unsigned long long)h[1]);
    }
    kv_buf_f(b, ">>\n");
    if (flujo) {
        kv_buf_f(b, "stream\n");
        for (int i = 0; i <= o->n; i++) {
            uint64_t pos = i < o->n ? o->v[i].pos : xref;
            unsigned gen = i < o->n ? (unsigned)o->v[i].gen : 0;
            uint8_t e[11] = {1};
            for (int k = 0; k < 8; k++) e[1 + k] = (uint8_t)(pos >> (56 - 8 * k));
            e[9] = (uint8_t)(gen >> 8);
            e[10] = (uint8_t)gen;
            kv_buf_mas(b, e, sizeof(e));
        }
        kv_buf_f(b, "\nendstream\nendobj\n");
    }
    kv_buf_f(b, "startxref\n%zu\n%%%%EOF\n", xref);
}

/* ¿Lo que lee el motor es el fichero tal cual? No lo es si va cifrado: entonces lee una copia en claro, y escribirla
 * quitaría la protección sin avisar. */
static bool es_el_fichero(const kv_doc *d, const bp_doc *b) {
    if (d->fd < 0) return true;
    struct stat st;
    if (fstat(d->fd, &st) != 0 || (uint64_t)st.st_size != b->data_len) return false;
    enum { TROZO = 1 << 16 };
    uint8_t *t = malloc(TROZO);
    size_t i = 0;
    while (t && i < b->data_len) {
        size_t n = b->data_len - i < TROZO ? b->data_len - i : TROZO;
        if (bp_pread_fd(d->fd, t, n, i) != (int64_t)n || memcmp(t, b->data + i, n) != 0) break;
        i += n;
    }
    free(t);
    return i == b->data_len;
}

static bool escribir_todo(int fd, const uint8_t *s, size_t n) {
    while (n > 0) {
        ssize_t k = write(fd, s, n < 1 << 30 ? n : 1 << 30);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        s += k;
        n -= (size_t)k;
    }
    return true;
}

kv_err kv_doc_rellenar(kv_doc *d, const kv_cambio *cambios, int n, const char *ruta, int fd) {
    if (!d || (!cambios && n > 0) || n < 0 || (!ruta && fd < 0)) return KV_E_ARGUMENTO;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return KV_E_FORMATO;
    const uint8_t *datos = l.b->data;
    size_t largo = l.b->data_len;
    kv_buf b = {0};
    kv_err err = KV_OK;
    bool flujo = false;
    int64_t prev = kv_ultimo_xref(&l);
    const bp_val *tr = kv_trailer(&l, &l.a, prev, &flujo);
    obra *o = calloc(1, sizeof(*o));
    if (!o) {
        err = KV_E_MEMORIA;
    } else if (!tr || !kv_es(bp_dict_get(tr, "Root"), BP_VAL_REF)) {
        err = KV_E_FORMATO;
    } else if (bp_dict_get(tr, "Encrypt") || !es_el_fichero(d, l.b)) {
        err = KV_E_CONTRASENA;
    } else {
        o->l = &l;
        o->acro = kv_dic(kv_de(&l, &l.a, l.catalogo, "AcroForm"));
        int64_t tam = bp_val_int(bp_dict_get(tr, "Size"), 0);
        if (tam < l.b->xref_cap) tam = l.b->xref_cap;
        /* cada cambio puede crear dos aspectos por widget */
        if (tam <= 0 || tam > INT32_MAX / 2) err = KV_E_FORMATO;
        o->sig = (int)(tam > INT32_MAX / 2 ? INT32_MAX / 2 : tam);
        for (int i = 0; i < n && err == KV_OK && !o->mal; i++)
            if (!aplicar(o, &cambios[i])) err = KV_E_ARGUMENTO;
        if (err == KV_OK && !o->mal && !o->raro && o->n > 0) {
            retocar_acroform(o);
            componer(o, tr, prev, flujo, &b);
        }
        if (err == KV_OK && (o->raro || l.agotado)) err = KV_E_FORMATO;
        if (err == KV_OK && (o->mal || b.mal)) err = KV_E_MEMORIA;
        for (int i = 0; i < o->n; i++) {
            for (int k = 0; k < o->v[i].n; k++) free(o->v[i].c[k].txt);
            free(o->v[i].nuevo);
        }
        free(o->v);
    }
    free(o);
    kv_lector_cerrar(&l);

    /* Los datos del documento viven hasta que se cierre: escribirlos no necesita el cerrojo. A un temporal al lado y
     * luego a su sitio, para no dejar nunca un fichero a medias. */
    if (err == KV_OK && ruta) {
        size_t k = strlen(ruta);
        char *tmp = malloc(k + 8);
        if (tmp) {
            memcpy(tmp, ruta, k);
            memcpy(tmp + k, ".XXXXXX", 8);
            fd = mkstemp(tmp);
        }
        struct stat de; /* si ya había uno en ese sitio, el nuevo conserva sus permisos */
        mode_t modo = stat(ruta, &de) == 0 ? de.st_mode & 0777 : 0644;
        bool bien = tmp && fd >= 0 && fchmod(fd, modo) == 0 && escribir_todo(fd, datos, largo) &&
                    escribir_todo(fd, (const uint8_t *)b.s, b.n) && fsync(fd) == 0;
        if (tmp && fd >= 0) {
            bien &= close(fd) == 0;
            bien = bien && rename(tmp, ruta) == 0;
            if (!bien) unlink(tmp);
        }
        free(tmp);
        if (!bien) err = KV_E_FICHERO;
    } else if (err == KV_OK) {
        if (!escribir_todo(fd, datos, largo) || !escribir_todo(fd, (const uint8_t *)b.s, b.n)) err = KV_E_FICHERO;
    }
    free(b.s);
    return err;
}
