/* SPDX-License-Identifier: AGPL-3.0-only */
/* Anotaciones: las de cada página, y crear, cambiar y borrar las de marcar texto, escribir y dibujar.
 *
 * Cada una lleva su aspecto (/AP), para que se vea igual en cualquier lector. Se dibuja en el espacio de usuario de la
 * página; solo el texto y el icono van en una caja propia, que se gira con la página para que salgan derechos. */
#include "kv_escribir.h"
#include "kv_unicode.h"

#include <time.h>

enum { A_NO_GIRA = 16, A_LECTURA = 64, A_CERRADA = 128, A_TEXTO_CERRADO = 512 }; /* /F */
enum { LADO = 24 };         /* del icono: el que le da PDFKit a cualquiera */
#define TOPE_COORD 1e6
enum { TOPE_PUNTOS = 1 << 20 }; /* en un trazo, y en las notas de una página */
#define RENGLON 1.15        /* alto de un renglón a cuerpo 1 */
#define SUBE 0.8            /* de arriba del renglón a su línea base */
#define MARGEN 2.0          /* puntos de kv.h */

static const char *const SUBTIPOS[] = {
    [KV_NOTA_OTRA] = "", [KV_NOTA_RESALTADO] = "Highlight", [KV_NOTA_SUBRAYADO] = "Underline", [KV_NOTA_TACHADO] = "StrikeOut",
    [KV_NOTA_ICONO] = "Text", [KV_NOTA_TEXTO] = "FreeText", [KV_NOTA_TRAZO] = "Ink",
    [KV_NOTA_SELLO] = "Stamp",
};
enum { CLASES = sizeof(SUBTIPOS) / sizeof(*SUBTIPOS) };

/* ==================== Lectura ==================== */

static kv_nota_clase clase_de(kv_lector *l, const bp_val *an) {
    const bp_val *t = kv_de(l, &l->t, an, "Subtype");
    /* las de /StateModel son marcas de revisión («Aceptado») */
    if (!kv_es(t, BP_VAL_NAME) || bp_dict_get(an, "StateModel")) return KV_NOTA_OTRA;
    for (int i = 1; i < CLASES; i++)
        if (bp_val_is_name(t, SUBTIPOS[i])) return (kv_nota_clase)i;
    return KV_NOTA_OTRA;
}

static bool se_puede_cambiar(kv_lector *l, const bp_val *an) {
    return clase_de(l, an) != KV_NOTA_OTRA &&
           !(bp_val_int(kv_de(l, &l->t, an, "F"), 0) & (A_LECTURA | A_CERRADA | A_TEXTO_CERRADO));
}

static double opacidad(kv_lector *l, const bp_val *an) {
    double a = bp_val_num(kv_de(l, &l->t, an, "CA"), 1.0);
    return isfinite(a) ? bp_clampd(a, 0.0, 1.0) : 1.0;
}

static bool a_rgb(const double *c, int n, double r[3]) {
    for (int i = 0; i < 3; i++) r[i] = n == 1 ? c[0] : n == 3 ? c[i] : n == 4 ? (1.0 - c[i]) * (1.0 - c[3]) : 0.0;
    return n > 0;
}

/* Letra, color y alineación de una de texto. Sin /DA, negra de 12. */
static bool leer_letra(kv_lector *l, const bp_val *an, kv_estilo *e) {
    const bp_val *da = kv_de(l, &l->t, an, "DA");
    if (!kv_es(da, BP_VAL_STR)) da = kv_de(l, &l->t, kv_de(l, &l->t, l->catalogo, "AcroForm"), "DA");
    memset(e, 0, sizeof(*e));
    if (kv_es(da, BP_VAL_STR)) kv_leer_da(e, &l->t, da->u.str.s, da->u.str.len);
    if (!(e->cuerpo > 0.0)) e->cuerpo = 12.0;
    e->q = (int)bp_clampd((double)bp_val_int(kv_de(l, &l->t, an, "Q"), 0), 0.0, 2.0);
    return e->n_color > 0;
}

static char *texto_nota(kv_lector *l, const bp_val *an) {
    enum { TOPE = 1 << 20 };
    char *s = kv_texto_de(l, &l->t, an, "Contents", KV_PARRAFO);
    if (s) return s;
    const bp_val *rc = kv_de(l, &l->t, an, "RC");
    size_t n = 0;
    char *x = NULL;
    if (kv_es(rc, BP_VAL_STR)) x = kv_cadena((const uint8_t *)rc->u.str.s, rc->u.str.len, KV_CRUDO);
    else if (kv_es(rc, BP_VAL_STREAM)) x = (char *)kv_flujo(l, &l->t, rc, TOPE, &n);
    if (x) {
        s = kv_xml_texto((const uint8_t *)x, n ? n : strlen(x), KV_PARRAFO);
        free(x);
    }
    return s ? s : kv_texto_de(l, &l->t, kv_de(l, &l->t, an, "Popup"), "Contents", KV_PARRAFO);
}

static int color_nota(kv_lector *l, const bp_val *an, kv_nota_clase clase) {
    double c[4], r[3];
    kv_estilo e;
    int v = 0;
    bool hay = clase == KV_NOTA_TEXTO ? leer_letra(l, an, &e) && a_rgb(e.color, e.n_color, r) : a_rgb(c, kv_leer_color(l, an, "C", c), r);
    for (int i = 0; hay && i < 3; i++) v = v << 8 | (int)lround(r[i] * 255.0);
    return hay ? v : -1;
}

/* ==================== Aspecto ==================== */

/* Lo que hace falta para dibujar una anotación, en el espacio de usuario. */
typedef struct anot {
    kv_nota_clase clase;
    double rect[4];
    double color[3], alfa;
    int giro;               /* del texto y del icono, contra el reloj */
    double (*cuad)[8];      /* arriba-izquierda, arriba-derecha, abajo-derecha y abajo-izquierda del texto */
    int n_cuad;
    double (*pt)[2];
    int *tramo;
    int n_tramos;
    double grosor;
    char *texto;
    kv_estilo e;            /* letra, fondo y borde; la caja se calcula al dibujar */
    double margen;          /* del texto a su borde */
    double dentro[4];       /* /RD: del borde de /Rect a la caja del texto */
    double guia[6];         /* /CL: la línea que señala, desde la punta */
    int n_guia;             /* puntos */
    bool flecha;
    int imagen, orienta;    /* su objeto y cómo está guardada (Exif) */
} anot;

static void liberar_anot(anot *a) {
    free(a->cuad);
    free(a->pt);
    free(a->tramo);
    free(a->texto);
}

static void vaciar_rect(double r[4]) {
    r[0] = r[1] = INFINITY;
    r[2] = r[3] = -INFINITY;
}

static void sumar(double r[4], double x, double y, double m) {
    r[0] = fmin(r[0], x - m);
    r[1] = fmin(r[1], y - m);
    r[2] = fmax(r[2], x + m);
    r[3] = fmax(r[3], y + m);
}

static bool rect_posible(const double r[4]) {
    for (int i = 0; i < 4; i++)
        if (!(fabs(r[i]) <= TOPE_COORD)) return false;
    return r[2] - r[0] > 1e-3 && r[3] - r[1] > 1e-3;
}

/* Deja el cuadrilátero con el orden de siempre, sin reflejar. En un /QuadPoints ajeno que lo esté se cambian arriba y
 * abajo; en una selección (un texto que se lee de derecha a izquierda), el principio y el final. */
static void enderezar(double q[8], bool ajeno) {
    double c = (q[2] - q[0]) * (q[7] - q[1]) - (q[3] - q[1]) * (q[6] - q[0]);
    if (c <= 0.0) return;
    static const int par[2][2][2] = {{{0, 1}, {3, 2}}, {{0, 3}, {1, 2}}};
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < 2; k++) {
            int x = par[ajeno][i][0] * 2 + k, y = par[ajeno][i][1] * 2 + k;
            double t = q[x];
            q[x] = q[y];
            q[y] = t;
        }
}

static void dibujar_marcas(anot *a, kv_buf *b) {
    vaciar_rect(a->rect);
    for (int i = 0; i < a->n_cuad; i++) {
        const double *q = a->cuad[i];
        if (a->clase == KV_NOTA_RESALTADO) {
            /* todos en un trazado: donde se pisan no se funden dos veces */
            kv_dibujar(b, "# # m # # l # # l # # l h\n", q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]);
            for (int k = 0; k < 8; k += 2) sumar(a->rect, q[k], q[k + 1], 0.0);
            continue;
        }
        double alto = fmin(hypot(q[0] - q[6], q[1] - q[7]), hypot(q[2] - q[4], q[3] - q[5]));
        double w = fmax(alto * 0.06, 0.5), t = a->clase == KV_NOTA_TACHADO ? 0.42 : 0.08;
        double x0 = q[6] + t * (q[0] - q[6]), y0 = q[7] + t * (q[1] - q[7]);
        double x1 = q[4] + t * (q[2] - q[4]), y1 = q[5] + t * (q[3] - q[5]);
        kv_dibujar(b, "# w # # m # # l S\n", w, x0, y0, x1, y1);
        for (int k = 0; k < 8; k += 2) sumar(a->rect, q[k], q[k + 1], w);
    }
    if (a->clase == KV_NOTA_RESALTADO) kv_buf_f(b, "f\n");
}

/* Curva que pasa por todos los puntos (Catmull-Rom). */
static void dibujar_trazo(anot *a, kv_buf *b) {
    vaciar_rect(a->rect);
    kv_dibujar(b, "1 J 1 j # w\n", a->grosor);
    const double (*p)[2] = (const double (*)[2])a->pt;
    double m = a->grosor / 2.0 + 0.5;
    for (int t = 0; t < a->n_tramos; p += a->tramo[t++]) {
        int n = a->tramo[t];
        kv_dibujar(b, "# # m\n", p[0][0], p[0][1]);
        sumar(a->rect, p[0][0], p[0][1], m);
        if (n == 1) kv_dibujar(b, "# # l\n", p[0][0], p[0][1]); /* con los extremos redondos, un punto */
        if (n == 2) kv_dibujar(b, "# # l\n", p[1][0], p[1][1]);
        for (int i = 0; i + 1 < n; i++) {
            const double *q0 = p[i ? i - 1 : 0], *q1 = p[i], *q2 = p[i + 1], *q3 = p[i + 2 < n ? i + 2 : n - 1];
            double c[4] = {q1[0] + (q2[0] - q0[0]) / 6.0, q1[1] + (q2[1] - q0[1]) / 6.0,
                           q2[0] - (q3[0] - q1[0]) / 6.0, q2[1] - (q3[1] - q1[1]) / 6.0};
            sumar(a->rect, q2[0], q2[1], m);
            if (n == 2) break;
            kv_dibujar(b, "# # # # # # c\n", c[0], c[1], c[2], c[3], q2[0], q2[1]);
            sumar(a->rect, c[0], c[1], m);
            sumar(a->rect, c[2], c[3], m);
        }
    }
    kv_buf_f(b, "S\n");
}

/* Un bocadillo con tres renglones, dibujado en 20 x 20. */
static void dibujar_icono(const anot *a, kv_buf *b) {
    double s = fmin(a->e.w, a->e.h) / 20.0, borde[3];
    for (int i = 0; i < 3; i++) borde[i] = a->color[i] * 0.45;
    kv_dibujar(b, "# 0 0 # 0 # cm\n", s, s, a->e.h - 20.0 * s);
    kv_poner_color(b, a->color, 3, false);
    kv_poner_color(b, borde, 3, true);
    kv_buf_f(b, "1 w 1 j 4 19 m 16 19 l 17.7 19 19 17.7 19 16 c 19 9 l 19 7.3 17.7 6 16 6 c 10 6 l 5 1 l 5 6 l 4 6 l "
                "2.3 6 1 7.3 1 9 c 1 16 l 1 17.7 2.3 19 4 19 c h B\n1 J 5 15.3 m 15 15.3 l 5 12.5 m 15 12.5 l 5 9.7 m 11 9.7 l S\n");
}

/* Caja de la letra según /Rect: `e` queda con la de dentro. */
static void medir_caja(anot *a, kv_estilo *fuera) {
    kv_estilo *e = &a->e;
    e->giro = a->giro;
    e->w_rect = a->rect[2] - a->rect[0];
    e->h_rect = a->rect[3] - a->rect[1];
    bool tumbado = a->giro == 90 || a->giro == 270;
    e->w = tumbado ? e->h_rect : e->w_rect;
    e->h = tumbado ? e->w_rect : e->h_rect;
    *fuera = *e;
    e->w -= a->dentro[0] + a->dentro[2];
    e->h -= a->dentro[1] + a->dentro[3];
}

/* El texto en su caja, que crece hacia abajo si no cabe. false: hay letras que no se pueden dibujar. */
static bool dibujar_texto(kv_obra *o, anot *a, kv_buf *b, kv_estilo *fuera) {
    int faltan = 0;
    size_t n;
    uint8_t *s = kv_winansi(a->texto, &n, &faltan);
    kv_renglon *v = NULL;
    medir_caja(a, fuera);
    double z = a->e.cuerpo, m = a->margen + a->e.borde;
    int k = s ? kv_partir(&a->e, s, n, fmax(a->e.w - 2.0 * m, 1.0) / z, &v) : -1;
    double falta = k * z * RENGLON + 2.0 * m - a->e.h;
    if (falta > 1e-6 && falta < TOPE_COORD) {
        if (a->giro == 0) a->rect[1] -= falta;
        else if (a->giro == 90) a->rect[2] += falta;
        else if (a->giro == 180) a->rect[3] += falta;
        else a->rect[0] -= falta;
        medir_caja(a, fuera);
    }
    kv_dibujar(b, "q 1 0 0 1 # # cm\n", a->dentro[0], a->dentro[1]);
    kv_fondo(b, &a->e, false);
    kv_buf_f(b, "BT\n");
    kv_poner_color(b, a->color, 3, false);
    kv_dibujar(b, "/KvF # Tf\n", z);
    for (int i = 0; i < k; i++)
        kv_escribir_renglon(b, &a->e, s + v[i].de, v[i].n, z, m, a->e.h - m - z * (SUBE + i * RENGLON));
    kv_buf_f(b, "ET\nQ\n");
    if (k < 0) o->mal = true;
    free(v);
    free(s);
    if (a->n_guia >= 2) {
        double w = a->e.borde > 0.0 ? a->e.borde : 1.0, p[6];
        for (int i = 0; i < 6; i++) p[i] = a->guia[i] - a->rect[i & 1];
        kv_poner_color(b, a->color, 3, true);
        kv_dibujar(b, "# w # # m # # l ", w, p[0], p[1], p[2], p[3]);
        if (a->n_guia == 3) kv_dibujar(b, "# # l ", p[4], p[5]);
        kv_buf_f(b, "S\n");
        double x = p[2] - p[0], y = p[3] - p[1], r = hypot(x, y);
        if (a->flecha && r > 0.0) {
            x *= (6.0 + 2.0 * w) / r;
            y *= (6.0 + 2.0 * w) / r;
            kv_dibujar(b, "# # m # # l # # l S\n", p[0] + x - y * 0.5, p[1] + y + x * 0.5, p[0], p[1],
                       p[0] + x + y * 0.5, p[1] + y - x * 0.5);
        }
    }
    return faltan == 0;
}

/* La imagen, derecha y llenando su caja. Cada orientación, como la matriz que lleva el cuadrado de lado 1 a su sitio. */
static void dibujar_imagen(const anot *a, kv_buf *b) {
    static const int m[8][6] = {{1, 0, 0, 1, 0, 0}, {-1, 0, 0, 1, 1, 0}, {-1, 0, 0, -1, 1, 1}, {1, 0, 0, -1, 0, 1},
                                {0, -1, -1, 0, 1, 1}, {0, -1, 1, 0, 0, 1}, {0, 1, 1, 0, 0, 0}, {0, 1, -1, 0, 1, 0}};
    const int *g = m[a->orienta - 1];
    double w = a->e.w, h = a->e.h;
    kv_dibujar(b, "q # # # # # # cm /KvI Do Q\n", g[0] * w, g[1] * h, g[2] * w, g[3] * h, g[4] * w, g[5] * h);
}

/* Dibuja la anotación y ajusta su /Rect a lo dibujado. Devuelve el objeto del aspecto. */
static kv_err aspecto(kv_obra *o, anot *a, int *num) {
    kv_buf b = {0}, k = {0};
    kv_estilo fuera;
    bool funde = a->clase == KV_NOTA_RESALTADO;
    kv_err err = KV_OK;
    if (funde || a->alfa < 1.0) kv_buf_f(&b, "/G gs\n");
    switch (a->clase) {
    case KV_NOTA_TEXTO:
        if (!dibujar_texto(o, a, &b, &fuera)) err = KV_E_LETRA;
        break;
    case KV_NOTA_ICONO:
        medir_caja(a, &fuera);
        dibujar_icono(a, &b);
        break;
    case KV_NOTA_SELLO:
        medir_caja(a, &fuera);
        dibujar_imagen(a, &b);
        break;
    default:
        kv_poner_color(&b, a->color, 3, !funde);
        if (a->clase == KV_NOTA_TRAZO) dibujar_trazo(a, &b);
        else dibujar_marcas(a, &b);
        break;
    }
    if (err == KV_OK && !rect_posible(a->rect)) err = KV_E_ARGUMENTO;
    if (err != KV_OK) {
        free(b.s);
        return err;
    }
    if (a->clase == KV_NOTA_TEXTO || a->clase == KV_NOTA_ICONO || a->clase == KV_NOTA_SELLO) {
        *num = kv_obra_aspecto_caja(o, &fuera, &b, a->clase == KV_NOTA_TEXTO, a->imagen, a->alfa);
        return KV_OK;
    }
    kv_dibujar(&k, "/BBox[# # # #]", a->rect[0], a->rect[1], a->rect[2], a->rect[3]);
    /* El modo de fusión, dentro de un grupo no aislado: el fondo con el que se funde es la página (11.4.7). */
    if (funde) kv_buf_f(&k, "/Group<</S/Transparency/CS/DeviceRGB>>");
    kv_buf_f(&k, "/Resources<<");
    if (funde || a->alfa < 1.0) {
        kv_buf_f(&k, "/ExtGState<</G<</Type/ExtGState%s", funde ? "/BM/Multiply" : "");
        kv_dibujar(&k, "/ca #/CA #>>>>", a->alfa, a->alfa);
    }
    kv_buf_f(&k, ">>");
    *num = kv_obra_aspecto(o, &k, &b);
    return KV_OK;
}

/* ==================== Páginas que cambian ==================== */

typedef struct hoja {
    int pagina;
    bp_page_resolved p;
    int giro;
    double u;               /* puntos de kv.h por unidad de usuario */
    bp_mat m, inv;
    const bp_val *ans;
    int n;
    bool *fuera;            /* por anotación: se quita */
    bool borra;
    kv_buf mas;             /* las nuevas */
} hoja;

typedef struct puesta { const kv_imagen *im; int num, orienta; } puesta;

typedef struct taller {
    kv_obra *o;
    hoja *v;
    int n, cap;
    puesta *im;             /* las imágenes que ya están */
    int n_im, cap_im;
    char fecha[80];
    uint64_t sello;
} taller;

static hoja *hoja_de(taller *t, int pagina) {
    kv_lector *l = t->o->l;
    for (int i = t->n - 1; i >= 0; i--)
        if (t->v[i].pagina == pagina) return &t->v[i];
    if (pagina < 0 || pagina >= kv_doc_paginas(l->d)) return NULL;
    hoja h = {.pagina = pagina}, *v = kv_crecer(t->v, t->n, &t->cap, sizeof(hoja));
    if (!v) {
        t->o->mal = true;
        return NULL;
    }
    t->v = v;
    if (!kv_pagina(l, &l->a, pagina, &h.p) || h.p.page_obj_num <= 0) {
        t->o->raro = true;
        return NULL;
    }
    h.giro = (h.p.rotate % 360 + 360) % 360 / 90 * 90;
    h.m = kv_matriz_pagina(&h.p);
    h.u = fabs(h.m.a) + fabs(h.m.b);
    if (!bp_mat_invert(h.m, &h.inv) || !(h.u > 0.0)) return NULL;
    h.ans = kv_de(l, &l->a, h.p.page_dict, "Annots");
    h.n = kv_es(h.ans, BP_VAL_ARRAY) && h.ans->u.arr.len > 0 ? h.ans->u.arr.len : 0;
    h.fuera = calloc((size_t)h.n + 1, sizeof(bool));
    if (!h.fuera) {
        t->o->mal = true;
        return NULL;
    }
    v[t->n] = h;
    return &v[t->n++];
}

/* Con cada anotación borrada se van sus ventanas y las respuestas que cuelgan de ella. */
static void arrastrar(kv_obra *o, hoja *h) {
    enum { PASADAS = 32 }; /* respuestas de respuestas */
    kv_lector *l = o->l;
    int tope = l->b->xref_cap, *de = h->n > 0 ? calloc((size_t)h->n, sizeof(int)) : NULL;
    bool *borrada = calloc((size_t)tope, sizeof(bool)), sigue = true;
    if (!de || !borrada) {
        o->mal = true;
        sigue = false;
    }
    for (int i = 0; sigue && i < h->n && kv_paso(l); i++) {
        const bp_val *an = kv_dic(kv_res(l, &l->t, h->ans->u.arr.items[i]));
        if (bp_val_is_name(kv_de(l, &l->t, an, "Subtype"), "Popup")) de[i] = kv_num_ref(bp_dict_get(an, "Parent"));
        else if (!bp_val_is_name(kv_de(l, &l->t, an, "RT"), "Group")) de[i] = kv_num_ref(bp_dict_get(an, "IRT"));
        if (!h->fuera[i]) continue;
        int num = kv_num_ref(h->ans->u.arr.items[i]), v = kv_num_ref(bp_dict_get(an, "Popup"));
        if (num > 0 && num < tope) borrada[num] = true;
        if (v > 0 && v < tope) borrada[v] = true;
    }
    for (int k = 0; sigue && k < PASADAS; k++) {
        sigue = false;
        for (int i = 0; i < h->n; i++) {
            int num = kv_num_ref(h->ans->u.arr.items[i]);
            bool sobra = (de[i] > 0 && de[i] < tope && borrada[de[i]]) || (num > 0 && num < tope && borrada[num]);
            if (h->fuera[i] || !sobra) continue;
            h->fuera[i] = sigue = true;
            if (num > 0 && num < tope) borrada[num] = true;
        }
    }
    free(de);
    free(borrada);
}

/* La lista de anotaciones va dentro de la página aunque antes fuera un objeto aparte, que podría ser de varias. */
static void cerrar_hoja(kv_obra *o, hoja *h) {
    if (h->borra) arrastrar(o, h);
    if (!h->borra && h->mas.n == 0) return;
    kv_buf b = {0};
    kv_buf_car(&b, '[');
    for (int i = 0; i < h->n; i++) {
        if (h->fuera[i]) continue;
        kv_esc_valor(&b, h->ans->u.arr.items[i]);
        kv_buf_car(&b, ' ');
    }
    kv_buf_mas(&b, h->mas.s, h->mas.n);
    kv_buf_car(&b, ']');
    b.mal |= h->mas.mal;
    kv_obra_cambiar(o, h->p.page_obj_num, "Annots", kv_buf_fin(&b), false);
}

/* ==================== Crear ==================== */

static void color_de(int rgb, double c[3]) {
    for (int i = 0; i < 3; i++) c[i] = (rgb >> (16 - 8 * i) & 255) / 255.0;
}

static bool a_usuario(const hoja *h, double x, double y, double *p) {
    if (!(fabs(x) <= TOPE_COORD) || !(fabs(y) <= TOPE_COORD)) return false;
    bp_mat_apply(h->inv, x, y, &p[0], &p[1]);
    return fabs(p[0]) <= 1e9 && fabs(p[1]) <= 1e9;
}

/* De una caja de la página como se ve a /Rect. */
static bool caja_a_rect(const hoja *h, double x0, double y0, double x1, double y1, double r[4]) {
    double p[4];
    if (!a_usuario(h, x0, y0, p) || !a_usuario(h, x1, y1, p + 2)) return false;
    r[0] = fmin(p[0], p[2]);
    r[1] = fmin(p[1], p[3]);
    r[2] = fmax(p[0], p[2]);
    r[3] = fmax(p[1], p[3]);
    return true;
}

static bool nuevos_cuadros(const hoja *h, const kv_nota_nueva *q, anot *a) {
    if (!q->cuadros || q->n_cuadros <= 0) return false;
    for (int i = 0; i < q->n_cuadros; i++) {
        for (int k = 0; k < 4; k++)
            if (!a_usuario(h, q->cuadros[i].x[k], q->cuadros[i].y[k], &a->cuad[i][k * 2])) return false;
        enderezar(a->cuad[i], false);
    }
    a->n_cuad = q->n_cuadros;
    return true;
}

static bool nuevo_trazo(const hoja *h, const kv_nota_nueva *q, anot *a) {
    if (!q->puntos || q->n_puntos <= 0 || q->n_tramos < 0 || (q->n_tramos > 0 && !q->tramos)) return false;
    int64_t suma = q->n_tramos ? 0 : q->n_puntos;
    a->n_tramos = q->n_tramos ? q->n_tramos : 1;
    a->tramo[0] = q->n_puntos;
    for (int i = 0; i < q->n_tramos; i++) {
        if (q->tramos[i] <= 0) return false;
        a->tramo[i] = q->tramos[i];
        suma += q->tramos[i];
    }
    if (suma != q->n_puntos) return false;
    for (int i = 0; i < q->n_puntos; i++)
        if (!a_usuario(h, q->puntos[i].x, q->puntos[i].y, a->pt[i])) return false;
    a->grosor = (q->grosor > 0.0f ? q->grosor : 1.0) / h->u;
    return a->grosor < 1e4;
}

/* El ancho del renglón más largo, a cuerpo 1. -1 sin memoria. */
static double mas_largo(const kv_estilo *e, const uint8_t *s, size_t n) {
    kv_renglon *v = NULL;
    int k = kv_partir(e, s, n, INFINITY, &v);
    double w = k < 0 ? -1.0 : 0.0;
    for (int i = 0; i < k; i++) w = fmax(w, kv_ancho(e, s + v[i].de, v[i].n));
    free(v);
    return w;
}

/* El de una caja de texto sin ancho, en puntos de kv.h: el de su renglón más largo, sin salirse de la página. */
static double ancho_justo(double largo, double cuerpo, double x0, double ancho_pagina) {
    return fmin((largo + 0.01) * cuerpo + 2.0 * MARGEN, fmax(ancho_pagina - x0, 4.0 * cuerpo));
}

static bool nueva_caja_texto(kv_obra *o, const hoja *h, const kv_nota_nueva *q, anot *a) {
    if (!*a->texto || !(q->cuerpo >= 0.0f) || q->cuerpo > 1000.0f) return false;
    a->e.cuerpo = (q->cuerpo > 0.0f ? q->cuerpo : 12.0) / h->u;
    a->margen = MARGEN / h->u;
    double w = (double)q->caja.x1 - q->caja.x0, alto = (double)q->caja.y1 - q->caja.y0, pw, ph;
    if (!(w > 0.0)) {
        int nada = 0;
        size_t n;
        uint8_t *s = kv_winansi(a->texto, &n, &nada);
        double largo = s ? mas_largo(&a->e, s, n) : -1.0;
        o->mal |= largo < 0.0;
        free(s);
        kv_tamano(&h->p, &pw, &ph);
        w = ancho_justo(largo, a->e.cuerpo * h->u, q->caja.x0, pw);
    }
    if (!(alto > 0.0)) alto = h->u;
    return caja_a_rect(h, q->caja.x0, q->caja.y0, q->caja.x0 + w, q->caja.y0 + alto, a->rect);
}

/* Lo mismo que harán nueva_caja_texto y dibujar_texto, pero visto derecho y en puntos: ni el giro ni la escala de la
 * página cambian dónde se parte cada renglón. */
kv_err kv_nota_lineas(kv_doc *d, const kv_nota_nueva *q, kv_nota_renglones **r) {
    if (r) *r = NULL;
    if (!d || !q || !r || q->clase != KV_NOTA_TEXTO || q->pagina < 0 || q->pagina >= kv_doc_paginas(d) || !q->texto ||
        !(q->cuerpo >= 0.0f) || q->cuerpo > 1000.0f || !(fabsf(q->caja.x0) <= TOPE_COORD) || !(fabsf(q->caja.y0) <= TOPE_COORD) ||
        !(fabsf(q->caja.x1) <= TOPE_COORD) || !(fabsf(q->caja.y1) <= TOPE_COORD))
        return KV_E_ARGUMENTO;
    kv_estilo e = {0};
    kv_renglon *v = NULL;
    int faltan = 0, k = -1;
    size_t n = 0;
    char *t = kv_texto_limpio(q->texto, true);
    uint8_t *s = t ? kv_winansi(t, &n, &faltan) : NULL;
    double z = q->cuerpo > 0.0f ? q->cuerpo : 12.0, w = (double)q->caja.x1 - q->caja.x0, alto = (double)q->caja.y1 - q->caja.y0;
    kv_err err = !s ? KV_E_MEMORIA : n == 0 ? KV_E_ARGUMENTO : faltan ? KV_E_LETRA : KV_OK;
    if (err == KV_OK && !(w > 0.0)) {
        float pw, ph;
        kv_doc_tam(d, q->pagina, &pw, &ph);
        double largo = mas_largo(&e, s, n);
        if (largo < 0.0) err = KV_E_MEMORIA;
        w = ancho_justo(largo, z, q->caja.x0, pw);
    }
    if (err == KV_OK && (k = kv_partir(&e, s, n, fmax(w - 2.0 * MARGEN, 1.0) / z, &v)) < 0) err = KV_E_MEMORIA;
    /* cada letra ocupa como mucho tres bytes en UTF-8 */
    kv_nota_renglones *x = err == KV_OK ? malloc(sizeof(*x) + (size_t)k * (sizeof(kv_nota_linea) + 1) + 3 * n) : NULL;
    if (x) {
        kv_nota_linea *linea = (kv_nota_linea *)(x + 1);
        char *c = (char *)(linea + k);
        *x = (kv_nota_renglones){{q->caja.x0, q->caja.y0, (float)(q->caja.x0 + w),
                          (float)(q->caja.y0 + fmax(alto, k * z * RENGLON + 2.0 * MARGEN))}, linea, k};
        for (int i = 0; i < k; i++) {
            linea[i] = (kv_nota_linea){c, (float)(q->caja.x0 + MARGEN), (float)(q->caja.y0 + MARGEN + z * (SUBE + i * RENGLON)),
                                  (float)(kv_ancho(&e, s + v[i].de, v[i].n) * z)};
            for (size_t j = 0; j < v[i].n; j++) c += kv_uni_a_utf8(kv_winansi_u(s[v[i].de + j]), c);
            *c++ = 0;
        }
        *r = x;
    } else if (err == KV_OK) {
        err = KV_E_MEMORIA;
    }
    free(v);
    free(s);
    free(t);
    return err;
}

static bool nuevo_sello(taller *t, const hoja *h, const kv_nota_nueva *q, anot *a) {
    int w, alto;
    if (!kv_imagen_tam(q->imagen, &w, &alto)) return false;
    double x1 = q->caja.x1, y1 = q->caja.y1 > q->caja.y0 ? q->caja.y1 : q->caja.y0 + (x1 - q->caja.x0) * alto / w;
    if (!(x1 > q->caja.x0) || !caja_a_rect(h, q->caja.x0, q->caja.y0, x1, y1, a->rect) || !rect_posible(a->rect)) return false;
    int i = 0;
    while (i < t->n_im && t->im[i].im != q->imagen) i++;
    if (i == t->n_im) {
        puesta p = {.im = q->imagen};
        p.num = kv_obra_imagen(t->o, q->imagen, &p.orienta);
        puesta *v = p.num ? kv_crecer(t->im, i, &t->cap_im, sizeof(puesta)) : NULL;
        if (!v) {
            t->o->mal = true;
            return true;
        }
        t->im = v;
        v[t->n_im++] = p;
    }
    a->imagen = t->im[i].num;
    a->orienta = t->im[i].orienta;
    return true;
}

static void esc_da(kv_buf *b, const kv_estilo *e, const double c[3]) {
    kv_buf t = {0};
    kv_buf_f(&t, "/%s ", e->fija ? "Cour" : "Helv");
    kv_dibujar(&t, "# Tf # # # rg", e->cuerpo, c[0], c[1], c[2]);
    kv_buf_car(b, '(');
    kv_buf_mas(b, t.s, t.n);
    kv_buf_car(b, ')');
    b->mal |= t.mal;
    free(t.s);
}

static void esc_rect(kv_buf *b, const double r[4]) { kv_dibujar(b, "[# # # #]", r[0], r[1], r[2], r[3]); }

static void esc_tinta(kv_buf *b, const anot *a) {
    const double (*p)[2] = (const double (*)[2])a->pt;
    kv_buf_car(b, '[');
    for (int i = 0; i < a->n_tramos; i++) {
        kv_buf_car(b, '[');
        for (int k = 0; k < a->tramo[i]; k++, p++) kv_dibujar(b, "# # ", p[0][0], p[0][1]);
        kv_buf_car(b, ']');
    }
    kv_buf_car(b, ']');
}

static kv_err crear(taller *t, const kv_nota_nueva *q, int *id) {
    kv_obra *o = t->o;
    if (q->clase <= KV_NOTA_OTRA || (int)q->clase >= CLASES || q->color < 0 || q->color > 0xFFFFFF || !(q->opacidad >= 0.0f) ||
        q->opacidad > 1.0f)
        return KV_E_ARGUMENTO;
    kv_paso(o->l);
    hoja *h = hoja_de(t, q->pagina);
    if (!h) return KV_E_ARGUMENTO;
    anot a = {.clase = q->clase, .giro = h->giro, .alfa = q->opacidad > 0.0f ? q->opacidad : 1.0};
    color_de(q->color, a.color);
    a.texto = kv_texto_limpio(q->texto, true);
    bool marca = q->clase <= KV_NOTA_TACHADO, trazo = q->clase == KV_NOTA_TRAZO, vale;
    if (marca && q->n_cuadros > 0) a.cuad = malloc((size_t)q->n_cuadros * sizeof(*a.cuad));
    if (trazo && q->n_puntos > 0) a.pt = malloc((size_t)q->n_puntos * sizeof(*a.pt));
    if (trazo && q->n_tramos >= 0) a.tramo = malloc(((size_t)q->n_tramos + 1) * sizeof(*a.tramo));
    if (!a.texto || (marca && q->n_cuadros > 0 && !a.cuad) || (trazo && q->n_puntos > 0 && !a.pt) ||
        (trazo && q->n_tramos >= 0 && !a.tramo)) {
        o->mal = true;
        liberar_anot(&a);
        return KV_OK;
    }
    if (marca) vale = nuevos_cuadros(h, q, &a);
    else if (trazo) vale = nuevo_trazo(h, q, &a);
    else if (q->clase == KV_NOTA_TEXTO) vale = nueva_caja_texto(o, h, q, &a);
    else if (q->clase == KV_NOTA_SELLO) vale = nuevo_sello(t, h, q, &a);
    else vale = caja_a_rect(h, q->caja.x0, q->caja.y0, q->caja.x0 + (double)LADO, q->caja.y0 + (double)LADO, a.rect);
    int ap = 0;
    kv_err err = !vale ? KV_E_ARGUMENTO : o->mal ? KV_OK : aspecto(o, &a, &ap);
    if (err != KV_OK) {
        liberar_anot(&a);
        return err;
    }

    kv_buf b = {0};
    kv_buf_f(&b, "<</Type/Annot/Subtype/%s/F 4/Rect", SUBTIPOS[q->clase]);
    esc_rect(&b, a.rect);
    kv_buf_f(&b, "/P %d %d R/AP<</N %d 0 R>>/M(%s)/CreationDate(%s)", h->p.page_obj_num,
             kv_generacion(o->b, h->p.page_obj_num), ap, t->fecha, t->fecha);
    t->sello = (t->sello ^ (uint64_t)o->sig) * 1099511628211u;
    kv_buf_f(&b, "/NM(kv-%016llx-%d)", (unsigned long long)t->sello, o->sig);
    if (a.alfa < 1.0) kv_dibujar(&b, "/CA #", a.alfa);
    char *autor = q->autor ? kv_texto_limpio(q->autor, false) : NULL;
    if (autor && *autor) {
        kv_buf_f(&b, "/T");
        kv_esc_texto(&b, autor);
    }
    o->mal |= q->autor && !autor;
    free(autor);
    if (*a.texto) {
        kv_buf_f(&b, "/Contents");
        kv_esc_texto(&b, a.texto);
    }
    if (q->clase == KV_NOTA_TEXTO) {
        kv_buf_f(&b, "/Border[0 0 0]/DA");
        esc_da(&b, &a.e, a.color);
        if (a.giro) kv_buf_f(&b, "/Rotate %d", a.giro);
    } else if (q->clase != KV_NOTA_SELLO) {
        kv_dibujar(&b, "/C[# # #]", a.color[0], a.color[1], a.color[2]);
    }
    if (marca) {
        kv_buf_f(&b, "/QuadPoints[");
        for (int i = 0; i < a.n_cuad; i++) {
            const double *c = a.cuad[i]; /* en Z, como todos los programas, y no como dice la norma */
            kv_dibujar(&b, "# # # # # # # # ", c[0], c[1], c[2], c[3], c[6], c[7], c[4], c[5]);
        }
        kv_buf_car(&b, ']');
    } else if (trazo) {
        kv_dibujar(&b, "/BS<</W #>>/InkList", a.grosor);
        esc_tinta(&b, &a);
    } else if (q->clase == KV_NOTA_ICONO) {
        kv_buf_f(&b, "/Name/Comment");
    }
    kv_buf_f(&b, ">>");
    liberar_anot(&a);
    *id = kv_obra_nuevo(o, &b);
    kv_buf_f(&h->mas, "%d 0 R ", *id);
    return KV_OK;
}

/* ==================== Cambiar y borrar ==================== */

static double borde_de(kv_lector *l, const bp_val *an, double si_no) {
    const bp_val *bs = kv_de(l, &l->t, an, "BS"), *bo = kv_de(l, &l->t, an, "Border");
    double w = si_no;
    if (bs) w = bp_val_num(kv_de(l, &l->t, bs, "W"), 1.0);
    else if (kv_es(bo, BP_VAL_ARRAY) && bo->u.arr.len >= 3) w = bp_val_num(kv_res(l, &l->t, bo->u.arr.items[2]), si_no);
    return isfinite(w) ? bp_clampd(w, 0.0, 1000.0) : si_no;
}

static bool leer_cuadros(kv_obra *o, const bp_val *an, anot *a) {
    kv_lector *l = o->l;
    const bp_val *q = kv_de(l, &l->t, an, "QuadPoints");
    int n = kv_es(q, BP_VAL_ARRAY) && q->u.arr.len > 0 ? q->u.arr.len / 8 : 0;
    if (n > TOPE_PUNTOS / 4) return false;
    a->cuad = malloc((size_t)(n > 0 ? n : 1) * sizeof(*a->cuad));
    if (!a->cuad) {
        o->mal = true;
        return true;
    }
    for (int i = 0; i < n; i++) {
        double p[8], *c = a->cuad[i];
        if (!kv_numeros(l, &l->t, q, i * 8, 8, p)) return false;
        /* en Z si los dos primeros lados van en el mismo sentido; si no, dando la vuelta desde abajo a la izquierda */
        bool zeta = (p[2] - p[0]) * (p[6] - p[4]) + (p[3] - p[1]) * (p[7] - p[5]) >= 0.0;
        static const int orden[2][4] = {{3, 2, 1, 0}, {0, 1, 3, 2}};
        for (int k = 0; k < 4; k++) memcpy(&c[k * 2], &p[orden[zeta][k] * 2], 2 * sizeof(double));
        enderezar(c, true);
    }
    a->n_cuad = n;
    if (n == 0) { /* sin /QuadPoints vale /Rect */
        const double *r = a->rect;
        memcpy(a->cuad[0], (double[8]){r[0], r[3], r[2], r[3], r[2], r[1], r[0], r[1]}, sizeof(*a->cuad));
        a->n_cuad = 1;
    }
    return true;
}

static bool leer_trazo(kv_obra *o, const bp_val *an, anot *a) {
    kv_lector *l = o->l;
    const bp_val *v = kv_de(l, &l->t, an, "InkList");
    int n = kv_es(v, BP_VAL_ARRAY) && v->u.arr.len > 0 ? v->u.arr.len : 0;
    size_t puntos = 0, cap = 0;
    a->grosor = borde_de(l, an, 1.0);
    a->tramo = malloc(((size_t)n + 1) * sizeof(int));
    o->mal |= !a->tramo;
    for (int i = 0; a->tramo && i < n; i++) {
        const bp_val *t = kv_res(l, &l->t, v->u.arr.items[i]);
        int k = kv_es(t, BP_VAL_ARRAY) ? t->u.arr.len / 2 : 0;
        if (k == 0) continue;
        if (puntos + (size_t)k > TOPE_PUNTOS) return false;
        if (puntos + (size_t)k > cap) {
            cap = (puntos + (size_t)k) * 2;
            void *w = realloc(a->pt, cap * sizeof(*a->pt));
            if (!w) {
                o->mal = true;
                return true;
            }
            a->pt = w;
        }
        if (!kv_numeros(l, &l->t, t, 0, k * 2, a->pt[puntos])) return false;
        a->tramo[a->n_tramos++] = k;
        puntos += (size_t)k;
    }
    return o->mal || a->n_tramos > 0;
}

static void leer_texto_libre(kv_lector *l, const bp_val *an, anot *a) {
    double r, m[6], v[4];
    kv_estilo e;
    leer_letra(l, an, &e);
    a->e = e;
    (void)a_rgb(e.color, e.n_color, a->color);
    a->e.n_fondo = kv_leer_color(l, an, "C", a->e.fondo);
    a->e.borde = fmin(borde_de(l, an, 0.0), fmin(a->rect[2] - a->rect[0], a->rect[3] - a->rect[1]) / 4.0);
    a->e.n_marco = a->e.borde > 0.0 ? 3 : 0;
    /* cómo estaba girado lo dice su aspecto */
    const bp_val *n = kv_de(l, &l->t, kv_de(l, &l->t, an, "AP"), "N"), *giro = kv_de(l, &l->t, an, "Rotate");
    a->giro = 0;
    if (kv_numeros(l, &l->t, kv_de(l, &l->t, n, "Matrix"), 0, 6, m)) {
        r = atan2(m[1], m[0]) * 2.0 / 3.14159265358979323846;
        if (fabs(r - round(r)) < 0.02) a->giro = ((int)lround(r) % 4 + 4) % 4 * 90;
    } else if (giro) {
        a->giro = (int)((bp_val_int(giro, 0) % 360 + 360) % 360 / 90 * 90);
    }
    if (a->giro) return;
    if (kv_rect_de(l, &l->t, an, "RD", v) && v[0] >= 0.0 && v[1] >= 0.0 && v[2] >= 0.0 && v[3] >= 0.0 &&
        v[0] + v[2] < a->rect[2] - a->rect[0] && v[1] + v[3] < a->rect[3] - a->rect[1])
        memcpy(a->dentro, v, sizeof(v));
    const bp_val *cl = kv_de(l, &l->t, an, "CL");
    int k = kv_es(cl, BP_VAL_ARRAY) ? cl->u.arr.len / 2 : 0;
    if (k >= 2 && k <= 3 && kv_numeros(l, &l->t, cl, 0, k * 2, a->guia)) a->n_guia = k;
    const bp_val *fin = kv_de(l, &l->t, an, "LE");
    a->flecha = kv_es(fin, BP_VAL_NAME) && strstr(fin->u.str.s, "Arrow");
}

static void poner(kv_obra *o, int num, const char *k, kv_buf *b) {
    kv_obra_cambiar(o, num, k, kv_buf_fin(b), false);
    *b = (kv_buf){0};
}

/* Lleva la anotación a `caja`: pone su /Rect y mueve lo que se dibuja con números propios. */
static bool mover(const hoja *h, const kv_rect *caja, anot *a) {
    double v[4], r[4], *viejo = a->rect;
    bp_mat_apply(h->m, viejo[0], viejo[1], &v[0], &v[1]);
    bp_mat_apply(h->m, viejo[2], viejo[3], &v[2], &v[3]);
    double w = (double)caja->x1 - caja->x0, alto = (double)caja->y1 - caja->y0;
    if (!(w > 0.0) || !(alto > 0.0) || a->clase == KV_NOTA_ICONO || a->n_guia > 0) {
        w = fabs(v[2] - v[0]);
        alto = fabs(v[3] - v[1]);
    }
    if (!caja_a_rect(h, caja->x0, caja->y0, caja->x0 + w, caja->y0 + alto, r) || !rect_posible(r)) return false;
    for (int i = 0; i < a->n_guia * 2; i++) a->guia[i] += r[i & 1] - viejo[i & 1];
    if (a->clase == KV_NOTA_TEXTO && (a->dentro[0] + a->dentro[2] >= r[2] - r[0] || a->dentro[1] + a->dentro[3] >= r[3] - r[1])) return false;
    if (a->clase == KV_NOTA_TRAZO) { /* de donde están los puntos a la caja nueva sin el margen del grosor */
        double p[4], m = a->grosor / 2.0 + 0.5, k[2];
        int n = 0;
        vaciar_rect(p);
        for (int i = 0; i < a->n_tramos; i++) n += a->tramo[i];
        for (int i = 0; i < n; i++) sumar(p, a->pt[i][0], a->pt[i][1], 0.0);
        for (int i = 0; i < 2; i++) {
            double antes = p[i + 2] - p[i], cambia = (r[i + 2] - r[i]) - (viejo[i + 2] - viejo[i]);
            k[i] = antes > 1e-3 && fabs(cambia) > 0.01 ? fmax(r[i + 2] - r[i] - 2.0 * m, 1e-3) / antes : 1.0;
        }
        for (int i = 0; i < n; i++)
            for (int c = 0; c < 2; c++)
                a->pt[i][c] = k[c] == 1.0 ? a->pt[i][c] + r[c] - viejo[c] : r[c] + m + (a->pt[i][c] - p[c]) * k[c];
    }
    memcpy(viejo, r, sizeof(r));
    return true;
}

/* Un cambio con lo de todos los que hay a la misma. */
static kv_err cambiar(taller *t, const hoja *h, const kv_nota_cambio *q) {
    int id = q->id, color = q->color;
    const char *texto = q->texto;
    kv_obra *o = t->o;
    kv_lector *l = o->l;
    const bp_val *an = kv_dic(kv_objeto(l, &l->t, id));
    kv_buf b = {0};
    double viejo[4];
    anot a = {.clase = clase_de(l, an), .giro = h->giro, .alfa = opacidad(l, an)};
    kv_err err = KV_OK;
    bool libre = a.clase == KV_NOTA_TEXTO, trazo = a.clase == KV_NOTA_TRAZO;
    if (a.clase == KV_NOTA_SELLO) color = -1; /* no tiene */
    /* moverlas no cambia su dibujo, que se estira hasta /Rect */
    bool dibuja = color >= 0 || libre || (trazo && q->caja);
    if (a.clase <= KV_NOTA_TACHADO && q->caja) return KV_E_ARGUMENTO;
    a.margen = MARGEN / h->u;
    a.texto = texto ? kv_texto_limpio(texto, true) : libre ? texto_nota(l, an) : NULL;
    if (libre && !a.texto && !texto) a.texto = calloc(1, 1); /* una caja vacía */
    if ((texto || libre) && !a.texto) o->mal = true;
    if (libre && !o->mal && texto && !*a.texto) err = KV_E_ARGUMENTO;
    if (!o->mal && err == KV_OK && (dibuja || q->caja)) {
        if (!kv_rect_de(l, &l->t, an, "Rect", viejo)) err = KV_E_ARGUMENTO;
        else memcpy(a.rect, (double[4]){fmin(viejo[0], viejo[2]), fmin(viejo[1], viejo[3]), fmax(viejo[0], viejo[2]),
                                        fmax(viejo[1], viejo[3])}, sizeof(a.rect));
        if (err == KV_OK && a.clase == KV_NOTA_ICONO) {
            if (bp_val_int(kv_de(l, &l->t, an, "F"), 0) & A_NO_GIRA) a.giro = 0;
            if (a.rect[2] - a.rect[0] < 1.0 || a.rect[3] - a.rect[1] < 1.0) {
                a.rect[2] = a.rect[0] + LADO / h->u;
                a.rect[1] = a.rect[3] - LADO / h->u;
            }
        } else if (err == KV_OK && libre) {
            leer_texto_libre(l, an, &a);
        } else if (err == KV_OK && dibuja && !(trazo ? leer_trazo(o, an, &a) : leer_cuadros(o, an, &a))) {
            err = KV_E_ARGUMENTO;
        }
        if (err == KV_OK && !o->mal && q->caja && !mover(h, q->caja, &a)) err = KV_E_ARGUMENTO;
        double c[4];
        if (color >= 0) color_de(color, a.color);
        else if (trazo) (void)a_rgb(c, kv_leer_color(l, an, "C", c), a.color);
        memcpy(a.e.marco, a.color, sizeof(a.color));
        int ap = 0;
        if (err == KV_OK && !o->mal && dibuja) err = aspecto(o, &a, &ap);
        if (err == KV_OK && !o->mal) {
            esc_rect(&b, a.rect);
            poner(o, id, "Rect", &b);
        }
        if (err == KV_OK && !o->mal && q->caja && trazo) {
            esc_tinta(&b, &a);
            poner(o, id, "InkList", &b);
        }
        if (err == KV_OK && !o->mal && q->caja && a.n_guia > 0) {
            kv_buf_car(&b, '[');
            for (int i = 0; i < a.n_guia; i++) kv_dibujar(&b, "# # ", a.guia[i * 2], a.guia[i * 2 + 1]);
            kv_buf_car(&b, ']');
            poner(o, id, "CL", &b);
        }
        if (err == KV_OK && !o->mal && dibuja) {
            kv_buf_f(&b, "<</N %d 0 R>>", ap);
            poner(o, id, "AP", &b);
            kv_obra_cambiar(o, id, "AS", NULL, true);
            if (libre) {
                esc_da(&b, &a.e, a.color);
                poner(o, id, "DA", &b);
                kv_obra_cambiar(o, id, "DS", NULL, true);
                kv_obra_cambiar(o, id, "RC", NULL, true);
                if (!texto && *a.texto) { /* podía estar solo en /RC */
                    kv_esc_texto(&b, a.texto);
                    poner(o, id, "Contents", &b);
                }
            } else if (color >= 0) {
                kv_dibujar(&b, "[# # #]", a.color[0], a.color[1], a.color[2]);
                poner(o, id, "C", &b);
            }
        }
    }
    if (err == KV_OK && !o->mal && texto) {
        kv_obra_cambiar(o, id, "RC", NULL, true);
        if (*a.texto) {
            kv_esc_texto(&b, a.texto);
            poner(o, id, "Contents", &b);
        } else {
            kv_obra_cambiar(o, id, "Contents", NULL, true);
        }
        int v = kv_num_ref(bp_dict_get(an, "Popup"));
        if (v > 0 && bp_dict_get(kv_dic(kv_objeto(l, &l->t, v)), "Contents")) kv_obra_cambiar(o, v, "Contents", NULL, true);
    }
    if (err == KV_OK && !o->mal) {
        kv_buf_f(&b, "(%s)", t->fecha);
        poner(o, id, "M", &b);
    }
    liberar_anot(&a);
    return err;
}

/* El cambio `i`, que puede ser uno de varios a la misma anotación: se hacen todos con el último. */
static kv_err un_cambio(taller *t, const kv_nota_cambio *v, int n, int i) {
    const kv_nota_cambio *q = &v[i];
    kv_lector *l = t->o->l;
    if (q->color < -1 || q->color > 0xFFFFFF || q->id <= 0 || q->id >= l->b->xref_cap) return KV_E_ARGUMENTO;
    kv_paso(l);
    hoja *h = hoja_de(t, q->pagina);
    if (!h) return KV_E_ARGUMENTO;
    int esta = -1;
    for (int k = 0; k < h->n && esta < 0; k++)
        if (kv_num_ref(h->ans->u.arr.items[k]) == q->id) esta = k;
    if (esta < 0 || !se_puede_cambiar(l, kv_dic(kv_objeto(l, &l->t, q->id)))) return KV_E_ARGUMENTO;
    if (q->borrar) {
        for (int k = esta; k < h->n; k++) h->fuera[k] |= kv_num_ref(h->ans->u.arr.items[k]) == q->id;
        h->borra = true;
        return KV_OK;
    }
    for (int k = i + 1; k < n; k++)
        if (v[k].id == q->id) return KV_OK;
    kv_nota_cambio todo = {.pagina = q->pagina, .id = q->id, .color = -1};
    for (int k = 0; k <= i; k++) {
        if (v[k].id != q->id) continue;
        if (v[k].borrar) return KV_OK;
        if (v[k].color >= 0) todo.color = v[k].color;
        if (v[k].texto) todo.texto = v[k].texto;
        if (v[k].caja) todo.caja = v[k].caja;
    }
    return todo.color < 0 && !todo.texto && !todo.caja ? KV_OK : cambiar(t, h, &todo);
}

static void poner_fecha(taller *t) {
    struct timespec z;
    struct tm m;
    clock_gettime(CLOCK_REALTIME, &z);
    localtime_r(&z.tv_sec, &m);
    int k = (int)((timegm(&(struct tm){.tm_year = m.tm_year, .tm_mon = m.tm_mon, .tm_mday = m.tm_mday, .tm_hour = m.tm_hour,
                                       .tm_min = m.tm_min, .tm_sec = m.tm_sec}) - z.tv_sec) / 60), s = k < 0 ? -k : k;
    snprintf(t->fecha, sizeof(t->fecha), "D:%04d%02d%02d%02d%02d%02d%c%02d'%02d'", (m.tm_year + 1900) % 10000, m.tm_mon + 1,
             m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec, k < 0 ? '-' : '+', s / 60 % 24, s % 60);
    t->sello = ((uint64_t)z.tv_sec * 1000000007u ^ (uint64_t)z.tv_nsec) * 1099511628211u ^ t->o->l->b->data_len;
}

kv_err kv_anotar(kv_obra *o, const kv_edicion *c) {
    taller t = {.o = o};
    kv_err err = KV_OK;
    poner_fecha(&t);
    for (int i = 0; i < c->n_notas && err == KV_OK && !o->mal && !o->raro; i++) err = un_cambio(&t, c->notas, c->n_notas, i);
    for (int i = 0; i < c->n_nuevas && err == KV_OK && !o->mal && !o->raro; i++) {
        int id = 0;
        err = crear(&t, &c->nuevas[i], &id);
        if (c->ids) c->ids[i] = id;
    }
    for (int i = 0; i < t.n; i++) {
        if (err == KV_OK && !o->mal && !o->raro) cerrar_hoja(o, &t.v[i]);
        free(t.v[i].fuera);
        free(t.v[i].mas.s);
    }
    free(t.v);
    free(t.im);
    return err;
}

/* ==================== Las de una página ==================== */

static bool a_la_vista(bp_mat m, const double p[2], float *x, float *y) {
    double a, b;
    bp_mat_apply(m, p[0], p[1], &a, &b);
    if (!(fabs(a) <= TOPE_COORD) || !(fabs(b) <= TOPE_COORD)) return false;
    *x = (float)a;
    *y = (float)b;
    return true;
}

/* Los cuadros de una marca o los tramos de un trazo, para poder dibujarlos encima de la página. Si algo no cuadra, la
 * nota se queda solo con su caja. Da cuántos puntos ha leído. */
static int geometria(kv_lector *l, const bp_page_resolved *p, const bp_val *an, const double r[4], kv_nota *v) {
    bool trazo = v->clase == KV_NOTA_TRAZO;
    if (!trazo && v->clase != KV_NOTA_RESALTADO && v->clase != KV_NOTA_SUBRAYADO && v->clase != KV_NOTA_TACHADO) return 0;
    kv_obra o = {.l = l};
    anot a = {.clase = v->clase};
    memcpy(a.rect, r, sizeof(a.rect));
    bool bien = (trazo ? leer_trazo(&o, an, &a) : leer_cuadros(&o, an, &a)) && !o.mal;
    bp_mat m = kv_matriz_pagina(p);
    int n = a.n_cuad * 4;
    if (trazo) {
        for (int i = n = 0; i < a.n_tramos; i++) n += a.tramo[i];
        kv_punto *q = bien ? malloc((size_t)n * sizeof(*q)) : NULL;
        bien = q != NULL;
        for (int i = 0; bien && i < n; i++) bien = a_la_vista(m, a.pt[i], &q[i].x, &q[i].y);
        if (bien) {
            v->puntos = q;
            v->n_puntos = n;
            v->tramos = a.tramo;
            v->n_tramos = a.n_tramos;
            v->grosor = (float)(a.grosor * hypot(m.a, m.b));
            a.tramo = NULL;
        } else {
            free(q);
        }
    } else {
        kv_cuad *q = bien ? malloc((size_t)a.n_cuad * sizeof(*q)) : NULL;
        bien = q != NULL;
        for (int i = 0; bien && i < n; i++) bien = a_la_vista(m, &a.cuad[i / 4][i % 4 * 2], &q[i / 4].x[i % 4], &q[i / 4].y[i % 4]);
        if (bien) {
            v->cuadros = q;
            v->n_cuadros = a.n_cuad;
        } else {
            free(q);
        }
    }
    liberar_anot(&a);
    return n;
}

static bool hay_letra(const char *texto) {
    size_t n;
    int faltan = 0;
    uint8_t *s = texto ? kv_winansi(texto, &n, &faltan) : NULL;
    bool bien = !texto || (s && !faltan);
    free(s);
    return bien;
}

int kv_doc_notas(kv_doc *d, int pagina, kv_nota **lista) {
    static const char *const sin_nota[] = {"Link", "Widget", "PrinterMark", "TrapNet", "Watermark"};
    if (!lista) return 0;
    *lista = NULL;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return 0;
    kv_nota *v = NULL;
    int n = 0, cap = 0, puntos = 0;
    bp_page_resolved p;
    const bp_val *ans = kv_anotaciones_pagina(&l, pagina, &p);
    int total = kv_es(ans, BP_VAL_ARRAY) ? ans->u.arr.len : 0;
    for (int i = 0; i < total && n < TOPE_ANOTACIONES && kv_paso(&l); i++) {
        const bp_val *ref = ans->u.arr.items[i], *an = kv_dic(kv_res(&l, &l.t, ans->u.arr.items[i]));
        const bp_val *tipo = kv_de(&l, &l.t, an, "Subtype");
        if (!kv_es(tipo, BP_VAL_NAME)) continue;
        bool vale = true;
        for (size_t k = 0; k < sizeof(sin_nota) / sizeof(*sin_nota); k++) vale &= !bp_val_is_name(tipo, sin_nota[k]);
        /* el texto de una ventana es el de su anotación */
        if (bp_val_is_name(tipo, "Popup") && bp_dict_get(an, "Parent")) vale = false;
        if (!vale || bp_dict_get(an, "StateModel") || !kv_anotacion_visible(&l, &l.t, an)) continue;
        kv_nota_clase clase = clase_de(&l, an);
        char *texto = texto_nota(&l, an);
        if (!texto && clase == KV_NOTA_OTRA) continue;
        if (!kv_geometria_anotaciones(&l, pagina, &p)) {
            free(texto);
            break;
        }
        kv_nota *w = kv_crecer(v, n, &cap, sizeof(kv_nota));
        if (!w) {
            free(texto);
            break;
        }
        v = w;
        double r[4];
        v[n] = (kv_nota){.tipo = kv_texto_de(&l, &l.t, an, "Subtype", KV_LINEA),
                         .autor = kv_texto_de(&l, &l.t, an, "T", KV_LINEA), .texto = texto,
                         .fecha = kv_fecha(kv_texto_de(&l, &l.t, an, "M", KV_LINEA)), .clase = clase,
                         .color = color_nota(&l, an, clase), .opacidad = (float)opacidad(&l, an)};
        if (kv_es(ref, BP_VAL_REF) && se_puede_cambiar(&l, an)) v[n].id = ref->u.ref.num;
        if (kv_rect_de(&l, &l.t, an, "Rect", r)) {
            (void)kv_caja(&p, r, &v[n].caja);
            if (clase != KV_NOTA_OTRA && puntos < TOPE_PUNTOS) puntos += geometria(&l, &p, an, r, &v[n]);
            v[n].recolorea = v[n].id && clase != KV_NOTA_SELLO && (clase == KV_NOTA_TRAZO ? v[n].n_puntos > 0 : clase != KV_NOTA_TEXTO || hay_letra(texto));
        }
        n++;
    }
    kv_lector_cerrar(&l);
    *lista = v;
    return n;
}

void kv_notas_liberar(kv_nota *lista, int n) {
    for (int i = 0; lista && i < n; i++) {
        free(lista[i].tipo);
        free(lista[i].autor);
        free(lista[i].texto);
        free(lista[i].fecha);
        free(lista[i].cuadros);
        free(lista[i].puntos);
        free(lista[i].tramos);
    }
    free(lista);
}
