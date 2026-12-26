/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar un documento con cambios.
 *
 * No se toca el fichero abierto: se escribe otro con los mismos bytes y, detrás, una sola actualización incremental
 * (ISO 32000-1, 7.5.6) con los objetos que cambian y los aspectos nuevos. */
#include "kv_escribir.h"
#include "kv_hilo.h"

#include <stdarg.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <sys/statvfs.h>
#endif
#include <unistd.h>
#if defined(__APPLE__)
#include <sys/clonefile.h>
#include <sys/mount.h>
#elif defined(__linux__)
#include <sys/vfs.h>
#endif

/* ==================== Sintaxis ==================== */

void kv_esc_nombre(kv_buf *b, const char *s) {
    kv_buf_car(b, '/');
    for (; *s; s++) {
        uint8_t c = (uint8_t)*s;
        if (c <= ' ' || c >= 0x7F || strchr("#()<>[]{}/%", c)) kv_buf_f(b, "#%02X", c);
        else kv_buf_car(b, c);
    }
}

void kv_esc_hex(kv_buf *b, const void *datos, size_t n) {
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
void kv_esc_num(kv_buf *b, double x) {
    if (!isfinite(x)) x = 0.0;
    if (fabs(x) >= 1e15) {
        kv_buf_f(b, "%.0f", x);
        return;
    }
    /* quince cifras, que es lo que un double guarda de lo que se escribió: ni pierde ni inventa */
    int dec = fabs(x) < 1e-3 ? 18 : 15;
    long long uno = dec == 18 ? 1000000000000000000 : 1000000000000000, m;
    for (double y = fabs(x); y >= 1.0; y /= 10.0) {
        uno /= 10;
        dec--;
    }
    m = llround(fabs(x) * (double)uno);
    if (x < 0.0 && m > 0) kv_buf_car(b, '-');
    kv_buf_f(b, "%lld", m / uno);
    if (m % uno == 0) return;
    char s[24];
    int n = snprintf(s, sizeof(s), "%0*lld", dec, m % uno);
    while (s[n - 1] == '0') n--;
    kv_buf_car(b, '.');
    kv_buf_mas(b, s, (size_t)n);
}

void kv_dibujar(kv_buf *b, const char *f, ...) {
    va_list v;
    va_start(v, f);
    for (; *f; f++) {
        if (*f == '#') kv_esc_num(b, round(va_arg(v, double) * 1000.0) / 1000.0);
        else kv_buf_car(b, (uint8_t)*f);
    }
    va_end(v);
}

void kv_esc_valor(kv_buf *b, const bp_val *v) {
    switch (v ? v->type : BP_VAL_NULL) {
    case BP_VAL_BOOL: kv_buf_f(b, "%s", v->u.b ? "true" : "false"); break;
    case BP_VAL_INT: kv_buf_f(b, "%lld", (long long)v->u.i); break;
    case BP_VAL_REAL: kv_esc_num(b, v->u.r); break;
    case BP_VAL_NAME: kv_esc_nombre(b, v->u.str.s); break;
    case BP_VAL_STR: kv_esc_hex(b, v->u.str.s, v->u.str.len); break;
    case BP_VAL_REF: kv_buf_f(b, "%d %d R", v->u.ref.num, v->u.ref.gen); break;
    case BP_VAL_ARRAY:
        kv_buf_car(b, '[');
        for (int i = 0; i < v->u.arr.len; i++) {
            if (i) kv_buf_car(b, ' ');
            kv_esc_valor(b, v->u.arr.items[i]);
        }
        kv_buf_car(b, ']');
        break;
    case BP_VAL_DICT:
        kv_buf_f(b, "<<");
        for (int i = 0; i < v->u.dict.len; i++) {
            kv_esc_nombre(b, v->u.dict.kvs[i].key);
            kv_buf_car(b, ' ');
            kv_esc_valor(b, v->u.dict.kvs[i].val);
        }
        kv_buf_f(b, ">>");
        break;
    default: kv_buf_f(b, "null"); break;
    }
}
void kv_esc_texto(kv_buf *b, const char *s) { /* ASCII tal cual y lo demás en UTF-16 */
    kv_buf t = {0};
    const uint8_t *p = (const uint8_t *)s, *fin = p + strlen(s);
    bool ascii = true;
    for (const uint8_t *q = p; q < fin; q++) ascii &= *q < 0x80;
    if (ascii) {
        kv_esc_hex(b, p, (size_t)(fin - p));
        return;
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
    kv_esc_hex(b, t.s, t.n);
    if (t.mal) b->mal = true;
    free(t.s);
}

char *kv_texto_limpio(const char *s, bool saltos) {
    char *t = s ? kv_cadena((const uint8_t *)s, strlen(s), KV_CRUDO) : NULL, *fin = t;
    if (!t) return calloc(1, 1);
    for (const char *p = t; *p; p++) {
        if (p[0] == '\r' && p[1] == '\n') continue;
        *fin++ = saltos && (*p == '\r' || *p == '\n') ? '\n' : (uint8_t)*p < ' ' ? ' ' : *p;
    }
    *fin = '\0';
    return t;
}

/* ==================== Letra ==================== */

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

static const uint16_t ALTO[32] = { /* WinAnsiEncoding, de 128 a 159 */
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178,
};

uint32_t kv_winansi_u(uint8_t c) { return c >= 128 && c < 160 ? ALTO[c - 128] : c; }

static uint8_t a_winansi(uint32_t u) { /* 0: no está */
    if ((u >= 32 && u < 127) || (u >= 160 && u < 256)) return (uint8_t)u;
    for (int i = 0; u && i < 32; i++)
        if (ALTO[i] == u) return (uint8_t)(128 + i);
    return 0;
}

uint8_t *kv_winansi(const char *s, size_t *n, int *faltan) {
    const uint8_t *p = (const uint8_t *)s, *fin = p + strlen(s);
    uint8_t *r = malloc((size_t)(fin - p) + 1);
    *n = 0;
    while (r && p < fin) {
        uint32_t u = kv_utf8_leer(&p, fin);
        uint8_t c = u == '\n' ? '\n' : a_winansi(u);
        if (!c) {
            c = '?';
            ++*faltan;
        }
        r[(*n)++] = c;
    }
    return r;
}

static int ancho_byte(uint8_t c, bool fija) { return fija ? 600 : c >= 32 ? ANCHOS[c - 32] : 0; }

int kv_letra_ancho(uint32_t unicode, bool fija) {
    uint8_t c = a_winansi(unicode);
    return ancho_byte(c ? c : '?', fija);
}

double kv_ancho(const kv_estilo *e, const uint8_t *s, size_t n) { /* a cuerpo 1 */
    double w = 0.0;
    for (size_t i = 0; i < n; i++) w += ancho_byte(s[i], e->fija);
    return w / 1000.0;
}

void kv_leer_da(kv_estilo *e, bp_arena *ar, const char *s, size_t n) {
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

int kv_leer_color(kv_lector *l, const bp_val *mk, const char *k, double c[4]) {
    const bp_val *v = kv_de(l, &l->t, mk, k);
    int n = kv_es(v, BP_VAL_ARRAY) ? v->u.arr.len : 0;
    if (n != 1 && n != 3 && n != 4) return 0;
    for (int i = 0; i < n; i++) c[i] = bp_clampd(bp_val_num(kv_res(l, &l->t, v->u.arr.items[i]), 0.0), 0.0, 1.0);
    return n;
}

void kv_poner_color(kv_buf *b, const double *c, int n, bool trazo) {
    static const char *const op[2][5] = {{"", "g", "", "rg", "k"}, {"", "G", "", "RG", "K"}};
    for (int i = 0; i < n; i++) {
        kv_esc_num(b, c[i]);
        kv_buf_car(b, ' ');
    }
    if (n) kv_buf_f(b, "%s\n", op[trazo][n]);
}

void kv_circulo(kv_buf *b, double x, double y, double r) {
    double k = r * 0.5523;
    kv_dibujar(b, "# # m # # # # # # c # # # # # # c ", x + r, y, x + r, y + k, x + k,
             y + r, x, y + r, x - k, y + r, x - r, y + k, x - r, y);
    kv_dibujar(b, "# # # # # # c # # # # # # c h\n", x - r, y - k, x - k, y - r, x, y - r,
             x + k, y - r, x + r, y - k, x + r, y);
}

void kv_fondo(kv_buf *b, const kv_estilo *e, bool redondo) {
    double m = e->borde / 2.0, r = fmin(e->w, e->h) / 2.0;
    if (e->n_fondo) {
        kv_poner_color(b, e->fondo, e->n_fondo, false);
        if (redondo) kv_circulo(b, e->w / 2, e->h / 2, r);
        else kv_dibujar(b, "0 0 # # re ", e->w, e->h);
        kv_buf_f(b, "f\n");
    }
    if (e->n_marco && e->borde > 0.0) {
        kv_poner_color(b, e->marco, e->n_marco, true);
        kv_dibujar(b, "# w ", e->borde);
        if (redondo) kv_circulo(b, e->w / 2, e->h / 2, r - m);
        else kv_dibujar(b, "# # # # re ", m, m, e->w - e->borde, e->h - e->borde);
        kv_buf_f(b, "S\n");
    }
}

int kv_partir(const kv_estilo *e, const uint8_t *s, size_t n, double tope, kv_renglon **v) {
    int k = 0, cap = 0;
    size_t i = 0;
    *v = NULL;
    do {
        size_t j = i, corte = 0;
        double w = 0.0;
        while (j < n && s[j] != '\n') {
            w += kv_ancho(e, s + j, 1);
            if (w > tope && j > i) break;
            if (s[j] == ' ') corte = j + 1;
            j++;
        }
        size_t fin = j;
        if (j < n && s[j] != '\n' && corte > i) fin = j = corte;
        kv_renglon *nv = kv_crecer(*v, k, &cap, sizeof(kv_renglon));
        if (!nv) return -1;
        *v = nv;
        while (fin > i && s[fin - 1] == ' ') fin--;
        nv[k++] = (kv_renglon){i, fin - i};
        i = j + (j < n && s[j] == '\n');
        if (j < n && s[j] == '\n' && i == n) { /* acaba en salto: un renglón vacío más */
            if (!(nv = kv_crecer(*v, k, &cap, sizeof(kv_renglon)))) return -1;
            *v = nv;
            nv[k++] = (kv_renglon){n, 0};
        }
    } while (i < n);
    return k;
}

void kv_escribir_renglon(kv_buf *b, const kv_estilo *e, const uint8_t *s, size_t n, double cuerpo, double margen, double y) {
    double sobra = e->w - 2.0 * margen - kv_ancho(e, s, n) * cuerpo;
    double x = margen + (e->q == 0 || sobra < 0.0 ? 0.0 : e->q == 1 ? sobra / 2.0 : sobra);
    kv_dibujar(b, "1 0 0 1 # # Tm ", x, y);
    kv_esc_hex(b, s, n);
    kv_buf_f(b, " Tj\n");
}

/* ==================== Obra ==================== */

static kv_obj *nuevo_objeto(kv_obra *o, int num) {
    kv_obj *w = kv_crecer(o->v, o->n, &o->cap, sizeof(kv_obj));
    if (!w) {
        o->mal = true;
        return NULL;
    }
    o->v = w;
    w[o->n] = (kv_obj){.num = num};
    return &w[o->n++];
}

void kv_obra_cambiar(kv_obra *o, int num, const char *k, char *txt, bool quitar) {
    kv_obj *b = NULL;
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
    b->c[i] = (kv_clave){k, txt};
}

int kv_obra_nuevo(kv_obra *o, kv_buf *b) {
    size_t largo = b->n;
    char *s = kv_buf_fin(b);
    kv_obj *n = s ? nuevo_objeto(o, o->sig) : NULL;
    if (n) {
        n->nuevo = s;
        n->n_nuevo = largo;
    } else {
        free(s);
    }
    if (!n) o->mal = true;
    *b = (kv_buf){0};
    return o->sig++;
}

int kv_obra_aspecto(kv_obra *o, kv_buf *claves, kv_buf *dibujo) {
    kv_buf b = {0};
    kv_buf_f(&b, "<</Type/XObject/Subtype/Form");
    kv_buf_mas(&b, claves->s, claves->n);
    kv_buf_f(&b, "/Length %zu>>\nstream\n", dibujo->n);
    kv_buf_mas(&b, dibujo->s, dibujo->n);
    kv_buf_f(&b, "\nendstream");
    b.mal |= claves->mal || dibujo->mal;
    free(claves->s);
    free(dibujo->s);
    return kv_obra_nuevo(o, &b);
}

int kv_obra_aspecto_caja(kv_obra *o, const kv_estilo *e, kv_buf *dibujo, bool letra, int imagen, double alfa) {
    static const int giros[4][4] = {{1, 0, 0, 1}, {0, 1, -1, 0}, {-1, 0, 0, -1}, {0, -1, 1, 0}};
    const int *g = giros[e->giro / 90 % 4];
    kv_buf b = {0};
    kv_buf_f(&b, "/Matrix[%d %d %d %d ", g[0], g[1], g[2], g[3]);
    kv_dibujar(&b, "# #]/BBox[0 0 # #]/Resources<<", e->giro == 90 || e->giro == 180 ? e->w_rect : 0.0,
               e->giro == 180 || e->giro == 270 ? e->h_rect : 0.0, e->w, e->h);
    if (letra)
        kv_buf_f(&b, "/Font<</KvF<</Type/Font/Subtype/Type1/BaseFont/%s/Encoding/WinAnsiEncoding>>>>",
                 e->fija ? "Courier" : "Helvetica");
    if (imagen) kv_buf_f(&b, "/XObject<</KvI %d 0 R>>", imagen);
    if (alfa < 1.0) kv_dibujar(&b, "/ExtGState<</G<</Type/ExtGState/ca #/CA #>>>>", alfa, alfa);
    kv_buf_f(&b, ">>");
    return kv_obra_aspecto(o, &b, dibujo);
}

/* ==================== Fichero ==================== */

static int cmp_objeto(const void *a, const void *b) { return ((const kv_obj *)a)->num - ((const kv_obj *)b)->num; }

size_t kv_posicion(const bp_doc *b, int num) {
    if (num <= 0 || num >= b->xref_cap) return 0;
    size_t p = b->xref32 ? (b->xref32[num] < 0x80000000u ? b->xref32[num] : 0)
             : b->xref && BP_XREF_TYPE(b->xref[num]) == 1 ? (size_t)BP_XREF_HIGH(b->xref[num]) : 0;
    return p < b->data_len ? p : 0;
}

int kv_generacion(const bp_doc *b, int num) {
    size_t p = kv_posicion(b, num);
    if (p == 0) return 0;
    bp_arena a;
    bp_arena_init(&a, 256);
    (void)bp_parse_obj_at(NULL, &a, b->data, b->data_len, &p);
    int64_t g = bp_val_int(bp_parse_obj_at(NULL, &a, b->data, b->data_len, &p), 0);
    bp_arena_free(&a);
    return g > 0 && g < 65536 ? (int)g : 0;
}

/* Lo que hace falta para añadir una actualización: la última tabla XRef, su tráiler y, si va cifrado, la clave. */
typedef struct final {
    bp_doc *b;            /* el fichero al que se añade; `otro` si hubo que abrirlo aparte */
    bp_doc *otro;
    size_t n;             /* sus bytes */
    uint8_t *copia;       /* de kv_abrir_tapado */
    void *mapa;
    const bp_val *tr, *cifrado, *id;
    kv_llave llave;
    int64_t prev;
    bool flujo;
    int libre;
} final;

/* La actualización entera: objetos, tabla XRef (del mismo tipo que la última del fichero) y tráiler. */
static void componer(kv_obra *o, const final *f, kv_buf *b) {
    static const char *const heredar[] = {"Root", "Info"};
    size_t base = f->n;
    kv_buf objeto = {0}, *w = f->cifrado ? &objeto : b;
    kv_buf_car(b, '\n');
    qsort(o->v, (size_t)o->n, sizeof(kv_obj), cmp_objeto);
    for (int i = 0; i < o->n; i++) {
        kv_obj *x = &o->v[i];
        if (!x->nuevo) x->gen = kv_generacion(o->b, x->num);
        x->pos = base + b->n;
        kv_buf_f(b, "%d %d obj\n", x->num, x->gen);
        if (x->nuevo) {
            kv_buf_mas(w, x->nuevo, x->n_nuevo);
        } else {
            kv_buf_f(w, "<<");
            for (int k = 0; k < x->dic->u.dict.len; k++) {
                const char *nombre = x->dic->u.dict.kvs[k].key;
                bool cambia = false;
                for (int j = 0; j < x->n; j++) cambia |= strcmp(x->c[j].k, nombre) == 0;
                if (cambia) continue;
                kv_esc_nombre(w, nombre);
                kv_buf_car(w, ' ');
                kv_esc_valor(w, x->dic->u.dict.kvs[k].val);
            }
            for (int j = 0; j < x->n; j++)
                if (x->c[j].txt) kv_buf_f(w, "/%s %s", x->c[j].k, x->c[j].txt);
            kv_buf_f(w, ">>");
        }
        if (f->cifrado) {
            if (objeto.mal || !kv_cifrar_objeto(&f->llave, f->llave.flujo, objeto.s, objeto.n, x->num, x->gen, b)) b->mal = true;
            objeto.n = 0;
        }
        kv_buf_f(b, "\nendobj\n");
    }
    free(objeto.s);
    size_t xref = base + b->n;
    int total = o->sig + (f->flujo ? 1 : 0), ancho = xref <= UINT32_MAX ? 4 : 8; /* de las posiciones, en bytes */
    if (f->flujo) {
        kv_buf_f(b, "%d 0 obj\n<</Type/XRef/W[1 %d 2]/Length %d/Index[", o->sig, ancho, (o->n + 1) * (3 + ancho));
        for (int i = 0; i < o->n; i++) kv_buf_f(b, "%d 1 ", o->v[i].num);
        kv_buf_f(b, "%d 1]", o->sig);
    } else {
        kv_buf_f(b, "xref\n");
        for (int i = 0; i < o->n; i++) kv_buf_f(b, "%d 1\n%010zu %05d n \n", o->v[i].num, o->v[i].pos, o->v[i].gen);
        kv_buf_f(b, "trailer\n<<");
    }
    kv_buf_f(b, "/Size %d/Prev %lld", total, (long long)f->prev);
    for (size_t i = 0; i < sizeof(heredar) / sizeof(*heredar); i++) {
        const bp_val *v = bp_dict_get(f->tr, heredar[i]);
        if (!v) continue;
        kv_buf_f(b, "/%s ", heredar[i]);
        kv_esc_valor(b, v);
    }
    if (f->cifrado) {
        kv_buf_f(b, "/Encrypt ");
        kv_esc_valor(b, f->cifrado);
    }
    if (f->id) {
        /* el primero identifica el documento; el segundo, esta versión */
        uint64_t h[2] = {14695981039346656037u, 1099511628211u};
        for (size_t i = 0; i < b->n; i++) h[i & 1] = (h[i & 1] ^ (uint8_t)b->s[i]) * 1099511628211u;
        kv_buf_f(b, "/ID[");
        kv_esc_valor(b, f->id);
        kv_buf_f(b, "<%016llX%016llX>]", (unsigned long long)h[0], (unsigned long long)h[1]);
    }
    kv_buf_f(b, ">>\n");
    if (f->flujo) {
        kv_buf_f(b, "stream\n");
        for (int i = 0; i <= o->n; i++) {
            uint64_t pos = i < o->n ? o->v[i].pos : xref;
            unsigned gen = i < o->n ? (unsigned)o->v[i].gen : 0;
            uint8_t e[11] = {1};
            for (int k = 0; k < ancho; k++) e[1 + k] = (uint8_t)(pos >> (8 * (ancho - 1 - k)));
            e[1 + ancho] = (uint8_t)(gen >> 8);
            e[2 + ancho] = (uint8_t)gen;
            kv_buf_mas(b, e, (size_t)ancho + 3);
        }
        kv_buf_f(b, "\nendstream\nendobj\n");
    }
    kv_buf_f(b, "startxref\n%zu\n%%%%EOF\n", xref);
}

bool kv_escribir_todo(int fd, const uint8_t *s, size_t n) {
    while (n > 0) {
        ssize_t k = write(fd, s, n < 1 << 30 ? n : 1 << 30);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        s += k;
        n -= (size_t)k;
    }
    return true;
}

/* Primer número de objeto libre. La tabla del motor crece doblándose: lo que sobra no cuenta, o cada vez que se guardara
 * el fichero diría tener el doble de objetos. 0 si no cabe. */
static int primer_libre(const bp_doc *b, const bp_val *tr) {
    int64_t n = bp_val_int(bp_dict_get(tr, "Size"), 0);
    int usado = b->xref_cap;
    while (usado > 0 && usado > n && (b->xref32 ? b->xref32[usado - 1] == 0 : BP_XREF_TYPE(b->xref[usado - 1]) == 0)) usado--;
    if (n < usado) n = usado;
    return n > 0 && n <= INT32_MAX / 2 ? (int)n : 0;
}

void kv_obra_liberar(kv_obra *o) {
    for (int i = 0; i < o->n; i++) {
        for (int k = 0; k < o->v[i].n; k++) free(o->v[i].c[k].txt);
        free(o->v[i].nuevo);
    }
    free(o->v);
}

/* Lo que lee el motor es una copia en claro, pero se añade al fichero cifrado, con sus posiciones y generaciones. */
static bool abrir_cifrado(const kv_doc *d, final *f) {
    const uint8_t *m = d->sellado;
    size_t n;
    f->n = d->n_archivo;
    if (!m) {
        if (!kv_archivo_intacto(d)) return false;
        void *p = mmap(NULL, f->n, PROT_READ, MAP_PRIVATE, d->fd, 0);
        if (p == MAP_FAILED) return false;
        kv_hueco_vigilar(p, f->n, (atomic_bool *)(uintptr_t)&d->con_ceros);
        m = f->mapa = p;
    }
    char error[128] = "";
    f->llave = d->llave;
    f->otro = bp_open_memory(m, f->n, error, sizeof(error));
    if (f->otro && error[0]) {
        bp_close(f->otro);
        f->otro = NULL;
    }
    if (!f->otro) f->otro = kv_abrir_tapado(m, f->n, &f->copia, &n);
    f->b = f->otro;
    return f->b != NULL;
}

static void cerrar_final(final *f) {
    if (f->otro) bp_close(f->otro);
    if (f->mapa) {
        kv_hueco_dejar(f->mapa);
        munmap(f->mapa, f->n);
    }
    free(f->copia);
}

static kv_err leer_final(kv_lector *l, final *f) {
    const kv_doc *d = l->d;
    /* De uno reparado (kv_reparar.c) se guarda la copia con su tabla nueva, que es lo que lo arregla; de la que está en
     * claro no: escribirla quitaría la protección. */
    if (d->a_su_manera || (d->en_claro && d->reparado)) return KV_E_FORMATO;
    f->b = l->b;
    f->n = l->b->data_len;
    if (d->en_claro && !abrir_cifrado(d, f)) return KV_E_FORMATO;
    const uint8_t *datos = f->b->data;
    f->prev = kv_ultimo_xref(datos, f->n, &l->t);
    f->tr = kv_trailer(datos, f->n, &l->a, f->prev, &f->flujo);
    if (!f->tr || !kv_es(bp_dict_get(f->tr, "Root"), BP_VAL_REF)) return KV_E_FORMATO;
    if (f->b->cifra_tr) {
        if (!d->en_claro && !kv_sacar_llave(f->b, "", &f->llave)) return KV_E_CONTRASENA;
        if (!(f->cifrado = kv_cifrado_de(f->b, &l->a, &f->id))) return KV_E_CONTRASENA;
    } else {
        if (bp_dict_get(f->tr, "Encrypt")) return KV_E_CONTRASENA;
        const bp_val *id = kv_res(l, &l->a, bp_dict_get(f->tr, "ID"));
        id = kv_es(id, BP_VAL_ARRAY) && id->u.arr.len == 2 ? kv_res(l, &l->a, id->u.arr.items[0]) : NULL;
        f->id = kv_es(id, BP_VAL_STR) ? id : NULL;
    }
    f->libre = primer_libre(f->b, f->tr);
    return f->libre ? KV_OK : KV_E_FORMATO;
}

/* Sin referencias dentro, que en otro documento serían a otras cosas. */
static bp_val *resuelto(bp_doc *d, bp_arena *a, bp_val *v, int hondo) {
    v = bp_resolve(d, a, v);
    if (hondo > 8) return NULL;
    for (int i = 0; kv_es(v, BP_VAL_ARRAY) && i < v->u.arr.len; i++) v->u.arr.items[i] = resuelto(d, a, v->u.arr.items[i], hondo + 1);
    for (int i = 0; kv_es(v, BP_VAL_DICT) && i < v->u.dict.len; i++) v->u.dict.kvs[i].val = resuelto(d, a, v->u.dict.kvs[i].val, hondo + 1);
    return v;
}

kv_err kv_proteccion(kv_lector *l, kv_llave *llave, kv_buf *cifrado, kv_buf *id) {
    if (!l->b->cifra_tr && !l->d->en_claro) return KV_OK;
    if (l->d->adjuntos_cifrados) return KV_E_CONTRASENA;
    final f = {0};
    kv_err err = leer_final(l, &f);
    if (err == KV_OK && f.cifrado) {
        *llave = f.llave;
        kv_esc_valor(cifrado, resuelto(f.b, &l->a, (bp_val *)(uintptr_t)f.cifrado, 0));
        if (f.id) kv_esc_valor(id, f.id);
    }
    cerrar_final(&f);
    return err;
}

kv_err kv_doc_guardable(kv_doc *d) {
    kv_lector l;
    final f = {0};
    if (!d) return KV_E_ARGUMENTO;
    if (!kv_lector_abrir(&l, d)) return KV_E_FORMATO;
    kv_err err = leer_final(&l, &f);
    cerrar_final(&f);
    kv_lector_cerrar(&l);
    return err;
}

#if defined(__APPLE__)
/* En APFS un clon del descriptor ahorra recorrer el fichero. Da el clon abierto al final, o -1. */
static int clonar(const kv_doc *d, const char *tmp, size_t largo) {
    struct stat st;
    if (d->fd < 0 || fclonefileat(d->fd, AT_FDCWD, tmp, CLONE_NOOWNERCOPY) != 0) return -1;
    int fd = open(tmp, O_WRONLY | O_APPEND | O_CLOEXEC);
    if (fd >= 0 && fstat(fd, &st) == 0 && (uint64_t)st.st_size == largo) return fd;
    if (fd >= 0) close(fd);
    unlink(tmp);
    return -1;
}
#endif

/* Si la fuente es el descriptor, pread no mueve la posición de quien lo abrió ni accede a una proyección truncada. */
static bool escribir_base(const kv_doc *d, int fd, const uint8_t *datos, size_t n) {
    if (datos) return kv_escribir_todo(fd, datos, n);
    enum { BLOQUE = 65536 };
    uint8_t *m = malloc(BLOQUE);
    if (!m) return false;
    size_t i = 0;
    while (i < n) {
        ssize_t k = pread(d->fd, m, n - i < BLOQUE ? n - i : BLOQUE, (off_t)i);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0 || !kv_escribir_todo(fd, m, (size_t)k)) break;
        i += (size_t)k;
    }
    free(m);
    return i == n;
}

bool kv_es_original(const kv_doc *d, int fd) {
    struct stat st;
    return d->fd >= 0 && fstat(fd, &st) == 0 && st.st_dev == d->dispositivo && st.st_ino == d->inodo;
}

/* Los datos del documento tal cual y algo detrás. */
typedef struct entero {
    const kv_doc *d;
    const uint8_t *datos; /* NULL: los del fichero */
    size_t n;
    const kv_buf *extra;
    struct timespec toque; /* al empezar */
    bool puestos;         /* los datos ya están */
} entero;

static bool escribir_entero(void *ctx, int fd) {
    const entero *e = ctx;
    return (e->puestos || escribir_base(e->d, fd, e->datos, e->n)) && (e->datos || kv_archivo_quieto(e->d, e->toque)) &&
           kv_escribir_todo(fd, (const uint8_t *)e->extra->s, e->extra->n);
}

/* A un temporal al lado y luego a su sitio, para no dejar nunca un fichero a medias. Con `e`, los datos se clonan si se puede. */
static kv_err por_temporal(const char *ruta, entero *e, bool (*fn)(void *ctx, int fd), void *ctx) {
    static const char nombre[] = ".kriptaview-XXXXXX"; /* no el suyo y algo más: podría no caber */
    const char *barra = strrchr(ruta, '/');
    size_t k = barra ? (size_t)(barra + 1 - ruta) : 0;
    char *tmp = malloc(k + sizeof(nombre));
    if (!tmp) return KV_E_MEMORIA;
    memcpy(tmp, ruta, k);
    memcpy(tmp + k, nombre, sizeof(nombre));
    struct stat de; /* si ya había uno en ese sitio, el nuevo conserva sus permisos */
    mode_t modo = stat(ruta, &de) == 0 ? de.st_mode & 0777 : 0644;
    int fd = mkstemp(tmp);
#if defined(__APPLE__)
    if (e && !e->datos && fd >= 0 && unlink(tmp) == 0) {
        close(fd);
        fd = clonar(e->d, tmp, e->n);
        e->puestos = fd >= 0;
        if (fd < 0) fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    }
#else
    (void)e;
#endif
    bool bien = fd >= 0 && fn(ctx, fd) && fchmod(fd, modo) == 0 && fsync(fd) == 0;
    if (fd >= 0) {
        bien &= close(fd) == 0;
        bien = bien && rename(tmp, ruta) == 0;
        if (!bien) unlink(tmp);
    }
    free(tmp);
    return bien ? KV_OK : KV_E_FICHERO;
}

typedef struct vigilado {
    const kv_doc *d;
    bool (*fn)(void *ctx, int fd);
    void *ctx;
    struct timespec toque;
} vigilado;

static bool escribir_vigilado(void *ctx, int fd) {
    const vigilado *v = ctx;
    return v->fn(v->ctx, fd) && (v->d->fd < 0 || kv_archivo_quieto(v->d, v->toque));
}

kv_err kv_fichero_nuevo(const kv_doc *d, const char *ruta, int fd, bool (*fn)(void *ctx, int fd), void *ctx) {
    vigilado v = {d, fn, ctx, kv_archivo_asentado(d)};
    if (!ruta && kv_es_original(d, fd)) return KV_E_ARGUMENTO;
    kv_err e = ruta ? por_temporal(ruta, NULL, escribir_vigilado, &v) : escribir_vigilado(&v, fd) ? KV_OK : KV_E_FICHERO;
    return e == KV_E_FICHERO && d->fd >= 0 && !kv_archivo_quieto(d, v.toque) ? KV_E_CAMBIADO : e;
}

/* ---------- una foto de lo abierto ---------- */

bool kv_solo_en_fichero(const kv_doc *d) {
    const uint8_t *m = d->conservar_cifrado || d->en_claro ? d->sellado : d->proyectado ? NULL : d->datos;
    return d->fd >= 0 && !m && !d->clonado;
}

/* Que después quede sitio para guardar, y de sobra: llenar el disco, sobre todo en un teléfono, es peor que no tener foto. */
static bool hay_sitio(const char *carpeta, size_t n) {
#ifdef _WIN32
    (void)carpeta;
    (void)n;
    return true;
#else
    struct statvfs s;
    return statvfs(carpeta, &s) == 0 && (double)s.f_bavail * (double)s.f_frsize > 3.0 * (double)n + (512 << 20);
#endif
}

/* ¿Queda siempre en el fichero que alguien lo ha tocado? FAT32, exFAT y muchos discos de red no llevan ctime, y se da en su lugar
 * la de modificación, que cualquiera puede poner. */
static bool fechas_de_fiar(const kv_doc *d) {
#if defined(__APPLE__)
    struct statfs s;
    return fstatfs(d->fd, &s) == 0 && (strcmp(s.f_fstypename, "apfs") == 0 || strcmp(s.f_fstypename, "hfs") == 0);
#elif defined(_WIN32)
    return kv_archivo_toque(d).tv_sec > 0;
#else
    static const unsigned long si[] = {0xEF53, 0x9123683E, 0x58465342, 0xF2F52010, 0x01021994, 0x794C7630, 0x2FC12FC1};
    struct statfs s; /* ext2 a ext4, Btrfs, XFS, F2FS, tmpfs, overlayfs y ZFS */
    if (fstatfs(d->fd, &s) != 0) return false;
    for (size_t i = 0; i < sizeof(si) / sizeof(*si); i++)
        if ((unsigned long)s.f_type == si[i]) return true;
    return false;
#endif
}

/* Copia el fichero en `a`; con `comparar`, mira si es lo que ya hay. KV_E_FICHERO si no se puede escribir. */
static kv_err pasar(const kv_doc *d, int a, bool comparar) {
    enum { TROZO = 1 << 20 };
    size_t n = d->n_archivo, i = 0;
    uint8_t *m = malloc(2 * (size_t)TROZO);
    kv_err e = m ? KV_OK : KV_E_MEMORIA;
    while (e == KV_OK && i < n && !atomic_load(&d->cerrando)) {
        ssize_t r = pread(d->fd, m, n - i < TROZO ? n - i : TROZO, (off_t)i);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) e = KV_E_CAMBIADO;
        else if (!comparar) e = kv_escribir_todo(a, m, (size_t)r) ? KV_OK : KV_E_FICHERO;
        else if (pread(a, m + TROZO, (size_t)r, (off_t)i) != r || memcmp(m, m + TROZO, (size_t)r) != 0) e = KV_E_CAMBIADO;
        if (e == KV_OK) i += (size_t)r;
    }
    free(m);
    return e == KV_OK && i < n ? KV_E_FICHERO : e; /* cerrando */
}

/* KV_E_CAMBIADO si lo han tocado mientras tanto; otro error, si no hay sitio o no se puede escribir. */
static kv_err hacer_foto(kv_doc *d, const char *carpeta) {
    static const char nombre[] = "/kriptaview-XXXXXX";
    pthread_mutex_lock(&d->mu_foto);
    size_t k = strlen(carpeta);
    const bool hecha = atomic_load(&d->foto) > 0;
    kv_err e = hecha ? KV_OK : KV_E_FICHERO;
    char *tmp = hecha ? NULL : malloc(k + sizeof(nombre));
    if (tmp && hay_sitio(carpeta, d->n_archivo)) {
        struct timespec toque = kv_archivo_asentado(d);
        memcpy(tmp, carpeta, k);
        memcpy(tmp + k, nombre, sizeof(nombre));
        int fd = mkstemp(tmp); /* solo del usuario */
        if (fd >= 0) unlink(tmp); /* sin nombre desde ya: se borra al cerrarlo, también si el programa se cae */
        if (fd >= 0) e = pasar(d, fd, false);
        if (e == KV_OK && !fechas_de_fiar(d)) e = pasar(d, fd, true);
        if (e == KV_OK && !kv_archivo_quieto(d, toque)) e = KV_E_CAMBIADO;
        if (e == KV_OK) atomic_store(&d->foto, fd + 1);
        else if (fd >= 0) close(fd);
    }
    free(tmp);
    pthread_mutex_unlock(&d->mu_foto);
    return e;
}

static void *hilo_foto(void *arg) {
    kv_doc *d = arg;
    (void)hacer_foto(d, d->carpeta_foto);
    return NULL;
}

bool kv_doc_asegurar(kv_doc *d, const char *carpeta) {
    if (!d || !carpeta) return false;
    bool pedida = atomic_exchange(&d->foto_pedida, true);
    if (!kv_solo_en_fichero(d) || atomic_load(&d->foto) > 0) return true;
    if (pedida) return false;
    d->carpeta_foto = strdup(carpeta);
    if (d->carpeta_foto) d->hay_hilo_foto = kv_hilo(&d->hilo_foto, hilo_foto, d);
    return false;
}

/* Sin que nadie la haya pedido, en la primera carpeta con sitio. KV_E_CAMBIADO si el fichero no para de cambiar. */
static kv_err foto_ahora(kv_doc *d) {
#ifdef _WIN32
    char c[1024];
    const char *en[] = {kv_w_temporal(c, sizeof(c)) ? c : NULL};
#else
    const char *en[] = {getenv("TMPDIR"), "/var/tmp", "/tmp"}; /* /tmp puede estar en memoria */
#endif
    kv_err e = KV_E_FICHERO;
    for (size_t i = 0; i < sizeof(en) / sizeof(*en) && e == KV_E_FICHERO; i++) {
        if (!en[i] || !*en[i]) continue;
        e = KV_E_CAMBIADO;
        for (int k = 0; k < 3 && e == KV_E_CAMBIADO; k++) e = hacer_foto(d, en[i]);
    }
    return e;
}

kv_err kv_de_la_foto(kv_doc *d, kv_doc **v) {
    *v = NULL;
    if (kv_archivo_a_medias(d)) return KV_E_CAMBIADO;
    if (!kv_solo_en_fichero(d)) return KV_OK;
    bool intacto = kv_archivo_intacto(d), fiar = fechas_de_fiar(d);
    if (intacto && fiar) return KV_OK;
    if (intacto && atomic_load(&d->foto) <= 0) {
        /* sin sitio para la foto se guarda desde el fichero; si no para de cambiar, no, que no habría forma de notarlo */
        if (foto_ahora(d) == KV_E_CAMBIADO) return KV_E_CAMBIADO;
    }
    int foto = atomic_load(&d->foto);
    if (foto > 0) *v = kv_doc_abrir_como(d, NULL, foto - 1, NULL);
    return *v || intacto ? KV_OK : KV_E_CAMBIADO;
}

kv_err kv_otra_vez(kv_doc *d, kv_doc **v) {
    kv_doc_soltar_memoria(d); /* el motor puede recordar ceros */
    int foto = atomic_load(&d->foto);
    if (foto > 0) {
        *v = kv_doc_abrir_como(d, NULL, foto - 1, NULL);
    } else if (kv_archivo_intacto(d)) {
        struct timespec toque = kv_archivo_asentado(d);
        *v = kv_doc_abrir_como(d, NULL, d->fd, NULL);
        if (*v && !kv_archivo_quieto(d, toque)) {
            kv_doc_cerrar(*v);
            *v = NULL;
        }
    }
    return *v ? KV_OK : KV_E_CAMBIADO;
}

/* Deja `fd` como al empezar. */
static bool rebobinar(const char *ruta, int fd, off_t desde) {
    return ruta || (desde >= 0 && ftruncate(fd, desde) == 0 && lseek(fd, desde, SEEK_SET) == desde);
}

/* Si falta sitio, el de la foto: el fichero sigue como estaba y no se necesita. */
static bool soltar_foto(kv_doc *d, const char *ruta, int fd, off_t desde) {
    if (atomic_load(&d->foto) <= 0 || !kv_archivo_intacto(d)) return false;
    if (!rebobinar(ruta, fd, desde)) return false;
    int foto = atomic_exchange(&d->foto, 0);
    if (foto > 0) close(foto - 1);
    return foto > 0;
}

/* `original`: el fichero que se abrió y no la versión que lee el motor. */
static kv_err escribir(const kv_doc *d, bool original, const char *ruta, int fd, const kv_buf *extra, struct timespec toque) {
    const uint8_t *datos = original ? d->sellado : d->proyectado ? NULL : d->datos;
    size_t n = original || !datos ? d->n_archivo : d->n_datos;
    if (!datos && !kv_archivo_quieto(d, toque)) return KV_E_CAMBIADO;
    entero e = {d, datos, n, extra, toque, false};
    if (ruta) return por_temporal(ruta, &e, escribir_entero, &e);
    if (kv_es_original(d, fd)) return KV_E_ARGUMENTO;
    return escribir_entero(&e, fd) ? KV_OK : KV_E_FICHERO;
}

/* Un fallo mientras otro programa toca el fichero es de eso, y no del destino ni del documento. */
static kv_err culpa(const kv_doc *d, struct timespec toque, kv_err err) {
    return err != KV_OK && kv_solo_en_fichero(d) && !kv_archivo_quieto(d, toque) ? KV_E_CAMBIADO : err;
}

static kv_err copiar(const kv_doc *d, const char *ruta, int fd) {
    struct timespec toque = kv_archivo_asentado(d);
    return culpa(d, toque, escribir(d, d->conservar_cifrado, ruta, fd, &(kv_buf){0}, toque));
}

kv_err kv_doc_copiar(kv_doc *d, const char *ruta, int fd) {
    if (!d || (!ruta && fd < 0) || (!ruta && kv_es_original(d, fd))) return KV_E_ARGUMENTO;
    kv_doc *v;
    kv_err err = kv_de_la_foto(d, &v);
    off_t desde = ruta ? 0 : lseek(fd, 0, SEEK_CUR);
    if (err == KV_OK && !v) {
        err = copiar(d, ruta, fd);
        if (err == KV_E_FICHERO && soltar_foto(d, ruta, fd, desde)) err = copiar(d, ruta, fd);
        if (err == KV_E_CAMBIADO && rebobinar(ruta, fd, desde)) err = kv_otra_vez(d, &v);
    }
    if (v) err = copiar(v, ruta, fd);
    kv_doc_cerrar(v);
    return err;
}

static kv_err guardar(kv_doc *d, const kv_edicion *c, const char *ruta, int fd) {
    struct timespec toque = kv_archivo_asentado(d);
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return culpa(d, toque, KV_E_FORMATO);
    kv_buf b = {0};
    final f = {0};
    kv_err err = leer_final(&l, &f);
    if (err == KV_OK) {
        kv_obra o = {.l = &l, .b = f.b, .sig = f.libre};
        o.acro = kv_dic(kv_de(&l, &l.a, l.catalogo, "AcroForm"));
        err = kv_rellenar(&o, c->campos, c->n_campos);
        if (err == KV_OK) err = kv_anotar(&o, c);
        /* agotado el presupuesto o sin memoria, lo que parecía un cambio imposible puede ser solo algo sin leer */
        if (o.raro || l.agotado) err = KV_E_FORMATO;
        else if (o.mal) err = KV_E_MEMORIA;
        if (err == KV_OK && o.n > 0) componer(&o, &f, &b);
        if (err == KV_OK && b.mal) err = KV_E_MEMORIA;
        kv_obra_liberar(&o);
    }
    cerrar_final(&f);
    kv_lector_cerrar(&l);

    /* Los datos del documento viven hasta que se cierre: escribirlos no necesita el cerrojo. */
    off_t desde = ruta ? 0 : lseek(fd, 0, SEEK_CUR);
    if (err == KV_OK) {
        err = escribir(d, d->en_claro, ruta, fd, &b, toque);
        /* si lo que pasa es que lo han tocado, la foto hace falta */
        if (err == KV_E_FICHERO && kv_archivo_quieto(d, toque) && soltar_foto(d, ruta, fd, desde)) err = escribir(d, d->en_claro, ruta, fd, &b, toque);
    }
    free(b.s);
    return culpa(d, toque, err);
}

kv_err kv_doc_guardar(kv_doc *d, const kv_edicion *c, const char *ruta, int fd) {
    static const kv_edicion nada;
    if (!c) c = &nada;
    if (!d || (!ruta && fd < 0) || c->n_campos < 0 || c->n_nuevas < 0 || c->n_notas < 0 || (!c->campos && c->n_campos > 0) ||
        (!c->nuevas && c->n_nuevas > 0) || (!c->notas && c->n_notas > 0) || (!ruta && kv_es_original(d, fd)))
        return KV_E_ARGUMENTO;
    kv_doc *v;
    kv_err e = kv_de_la_foto(d, &v);
    off_t desde = ruta ? 0 : lseek(fd, 0, SEEK_CUR);
    if (e == KV_OK && !v) {
        e = guardar(d, c, ruta, fd);
        if (e == KV_E_CAMBIADO && rebobinar(ruta, fd, desde)) e = kv_otra_vez(d, &v);
    }
    if (v) e = guardar(v, c, ruta, fd);
    kv_doc_cerrar(v);
    return e;
}

kv_err kv_doc_rellenar(kv_doc *d, const kv_cambio *campos, int n, const char *ruta, int fd) {
    return kv_doc_guardar(d, &(kv_edicion){.campos = campos, .n_campos = n}, ruta, fd);
}
