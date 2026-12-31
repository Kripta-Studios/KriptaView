/* SPDX-License-Identifier: AGPL-3.0-only */
/* Formularios (AcroForm): los campos de cada página y su relleno.
 *
 * Rellenar es poner el valor en el campo y rehacer el aspecto de sus widgets; lo escribe kv_escribir.c. No se ejecuta el
 * JavaScript del formulario, pero se entienden los formatos y cálculos corrientes (kv_calculo.c). */
#include "kv_calculo.h"
#include "kv_escribir.h"

enum { /* /Ff */
    F_LECTURA = 1, F_OBLIGATORIO = 2, F_LINEAS = 1 << 12, F_CONTRASENA = 1 << 13, F_RADIO = 1 << 15, F_BOTON = 1 << 16,
    F_COMBO = 1 << 17, F_EDITABLE = 1 << 18, F_VARIOS = 1 << 21, F_CASILLAS = 1 << 24, F_UNISON = 1 << 25
};
enum { A_IMPRIME = 4 }; /* /F */
enum { TOPE_CAMPOS = 1 << 16, TOPE_OPCIONES = 1 << 18, NIVELES = 32, CACHE = 64 };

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
    char *x = kv_texto_val(a, KV_CRUDO), *y = kv_texto_val(b, KV_CRUDO);
    bool r = x && y && strcmp(x, y) == 0;
    free(x);
    free(y);
    return r;
}

static char *texto_campo(kv_lector *l, const campo *c) {
    const bp_val *v = heredado(l, &l->t, c, "V");
    if (!kv_es(v, BP_VAL_STREAM)) return kv_texto_val(v, KV_PARRAFO);
    size_t n;
    uint8_t *x = kv_flujo(l, &l->t, v, 1 << 20, &n);
    char *s = x ? kv_cadena(x, n, KV_PARRAFO) : NULL;
    free(x);
    return s;
}

/* JavaScript del campo para dar formato («F») o calcular («C»). free(). */
static char *guion(kv_lector *l, const campo *c, const char *para) {
    for (int i = 0; i <= c->dueno && i < c->n; i++) {
        const bp_val *a = kv_de(l, &l->t, kv_de(l, &l->t, c->nivel[i], "AA"), para);
        if (!bp_val_is_name(kv_de(l, &l->t, a, "S"), "JavaScript")) continue;
        const bp_val *js = kv_de(l, &l->t, a, "JS");
        if (!kv_es(js, BP_VAL_STREAM)) return kv_texto_val(js, KV_CRUDO);
        size_t n;
        uint8_t *x = kv_flujo(l, &l->t, js, 1 << 16, &n);
        char *s = x ? kv_cadena(x, n, KV_CRUDO) : NULL;
        free(x);
        return s;
    }
    return NULL;
}

/* Lo que se verá en el campo con ese valor guardado. */
static char *visto(const char *formato, const char *guardado, bool *rojo) {
    if (formato) return kv_formato_ver(formato, guardado, rojo);
    if (rojo) *rojo = false;
    return strdup(guardado);
}

static void leer_opciones(kv_lector *l, const campo *c, kv_campo *r, int *quedan) {
    const bp_val *opt = heredado(l, &l->t, c, "Opt"), *v = heredado(l, &l->t, c, "V");
    if (kv_es(v, BP_VAL_ARRAY)) v = v->u.arr.len ? kv_res(l, &l->t, v->u.arr.items[0]) : NULL;
    int n = kv_es(opt, BP_VAL_ARRAY) ? opt->u.arr.len : 0;
    if (n > *quedan) n = *quedan;
    *quedan -= n;
    r->opciones = n > 0 ? calloc((size_t)n, sizeof(char *)) : NULL;
    for (int i = 0; r->opciones && i < n; i++) {
        const bp_val *g, *t;
        opcion(l, &l->t, opt, i, &g, &t);
        r->opciones[i] = vacia(kv_texto_val(t, KV_LINEA));
        if (!r->opciones[i]) break;
        r->n_opciones = i + 1;
        if (r->elegida < 0 && (mismas(v, g) || mismas(v, t))) r->elegida = i;
    }
    r->valor = r->elegida >= 0 ? strdup(r->opciones[r->elegida]) : kv_texto_val(v, KV_LINEA);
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

static bool leer_estilo(kv_lector *l, const campo *c, const bp_val *acro, kv_estilo *e) {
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
    e->n_fondo = kv_leer_color(l, mk, "BG", e->fondo);
    e->n_marco = kv_leer_color(l, mk, "BC", e->marco);
    e->borde = bp_clampd(bp_val_num(kv_de(l, &l->t, kv_de(l, &l->t, w, "BS"), "W"), 1.0), 0.0, fmin(e->w, e->h) / 4.0);
    e->n_color = 1;
    if (!kv_es(da, BP_VAL_STR)) da = kv_de(l, &l->t, acro, "DA");
    if (kv_es(da, BP_VAL_STR)) kv_leer_da(e, &l->t, da->u.str.s, da->u.str.len);
    e->q = (int)bp_clampd((double)bp_val_int(heredado(l, &l->t, c, "Q"), bp_val_int(kv_de(l, &l->t, acro, "Q"), 0)), 0.0, 2.0);
    return true;
}

#define CUERPO_LISTA 12.0

static double margen_de(const kv_estilo *e) { return fmax(2.0, 2.0 * e->borde); }

/* Tamaño de la letra para que quepa el texto, si no lo fija el campo. En los de varias líneas da también los renglones. */
static double cuerpo_para(const kv_estilo *e, const uint8_t *s, size_t n, bool lineas, bool casillas, kv_renglon **v, int *k) {
    enum { MIN = 4 };
    double util = fmax(e->w - 2.0 * margen_de(e), 1.0), alto = fmax(e->h - 2.0 * e->borde, 1.0), z = e->cuerpo;
    if (lineas) {
        for (z = z > 0.0 ? z : 12.0;; z -= 1.0) {
            free(*v);
            *k = kv_partir(e, s, n, util / z, v);
            if (*k < 0 || e->cuerpo > 0.0 || z <= MIN || *k * z * 1.15 <= alto) return z;
        }
    }
    if (z > 0.0) return z;
    double w = kv_ancho(e, s, n);
    z = alto / 1.35;
    if (!casillas && w * z > util) z = util / w;
    return fmax(z, MIN);
}

static void aspecto_texto(kv_buf *b, const kv_estilo *e, const uint8_t *s, size_t n, const campo *c, int casillas) {
    double margen = margen_de(e);
    kv_renglon *v = NULL;
    int k = 0;
    bool lineas = c->tipo == KV_CAMPO_TEXTO && c->ff & F_LINEAS;
    double cuerpo = cuerpo_para(e, s, n, lineas, casillas > 0, &v, &k);
    kv_dibujar(b, "/Tx BMC\nq # # # # re W n\nBT\n", e->borde, e->borde, e->w - 2 * e->borde, e->h - 2 * e->borde);
    kv_poner_color(b, e->color, e->n_color, false);
    kv_dibujar(b, "/KvF # Tf\n", cuerpo);
    if (lineas) {
        double y = e->h - margen - cuerpo * 0.8;
        for (int i = 0; i < k && y > -cuerpo; i++, y -= cuerpo * 1.15) kv_escribir_renglon(b, e, s + v[i].de, v[i].n, cuerpo, margen, y);
    } else {
        double y = (e->h - cuerpo * 0.7) / 2.0;
        if (casillas > 0) {
            double celda = e->w / casillas;
            for (size_t i = 0; i < n && i < (size_t)casillas; i++) {
                kv_dibujar(b, "1 0 0 1 # # Tm ", ((double)i + 0.5) * celda - kv_ancho(e, s + i, 1) * cuerpo / 2.0, y);
                kv_esc_hex(b, s + i, 1);
                kv_buf_f(b, " Tj\n");
            }
        } else {
            kv_escribir_renglon(b, e, s, n, cuerpo, margen, y);
        }
    }
    kv_buf_f(b, "ET\nQ\nEMC\n");
    free(v);
}

/* Lista desplegada: las opciones desde una altura a la que se vea la elegida. */
static void aspecto_lista(kv_lector *l, kv_buf *b, const kv_estilo *e, const bp_val *opt, int elegida, int *faltan) {
    double cuerpo = e->cuerpo > 0.0 ? e->cuerpo : CUERPO_LISTA, paso = cuerpo * 1.15, margen = fmax(2.0, 2.0 * e->borde);
    int caben = (int)fmax((e->h - 2.0 * e->borde) / paso, 1.0), n = opt->u.arr.len;
    int desde = elegida >= caben ? elegida - caben + 1 : 0;
    kv_dibujar(b, "/Tx BMC\nq # # # # re W n\n", e->borde, e->borde, e->w - 2 * e->borde, e->h - 2 * e->borde);
    if (elegida >= 0)
        kv_dibujar(b, "0.6 0.757 0.855 rg # # # # re f\n", e->borde, e->h - e->borde - paso * (elegida - desde + 1),
                 e->w - 2 * e->borde, paso);
    kv_buf_f(b, "BT\n");
    kv_poner_color(b, e->color, e->n_color, false);
    kv_dibujar(b, "/KvF # Tf\n", cuerpo);
    for (int i = desde; i < n && i <= desde + caben && i - desde < 500; i++) {
        const bp_val *g, *t;
        opcion(l, &l->t, opt, i, &g, &t);
        char *s = vacia(kv_texto_val(t, KV_LINEA));
        size_t k = 0;
        uint8_t *w = s ? kv_winansi(s, &k, faltan) : NULL;
        if (w) kv_escribir_renglon(b, e, w, k, cuerpo, margen, e->h - e->borde - paso * (i - desde) - cuerpo * 0.9);
        free(w);
        free(s);
    }
    kv_buf_f(b, "ET\nQ\nEMC\n");
}

static void aspecto_casilla(kv_buf *b, const kv_estilo *e, bool radio, bool marcada) {
    kv_fondo(b, e, radio);
    if (!marcada) return;
    double l = fmin(e->w, e->h) - 2.0 * e->borde, x = (e->w - l) / 2.0, y = (e->h - l) / 2.0;
    kv_poner_color(b, e->color, e->n_color, !radio);
    if (radio) {
        kv_circulo(b, e->w / 2, e->h / 2, l * 0.25);
        kv_buf_f(b, "f\n");
    } else {
        kv_dibujar(b, "# w 1 J 1 j # # m # # l # # l S\n", l * 0.12, x + l * 0.2, y + l * 0.5,
                 x + l * 0.42, y + l * 0.25, x + l * 0.8, y + l * 0.78);
    }
}

/* Un carácter por casilla: cuántas; 0 si no va así. */
static int casillas_de(kv_lector *l, const campo *c) {
    if (c->tipo != KV_CAMPO_TEXTO || !(c->ff & F_CASILLAS) || c->ff & F_LINEAS) return 0;
    int64_t m = bp_val_int(heredado(l, &l->t, c, "MaxLen"), 0);
    return m > 0 && m <= 1000 ? (int)m : 0;
}

/* Cómo se escribe el valor: lo mismo que hará el aspecto al guardar. */
static void leer_letra(kv_lector *l, const bp_page_resolved *p, const campo *c, const bp_val *acro, kv_campo *k) {
    kv_estilo e;
    bp_mat m = kv_matriz_pagina(p);
    double u = fabs(m.a) + fabs(m.b), r[3];
    if (!leer_estilo(l, c, acro, &e)) return;
    k->unidad = (float)u;
    k->giro = ((p->rotate - e.giro) % 360 + 360) % 360 / 90 * 90;
    k->alineacion = e.q;
    k->fija = e.fija;
    k->borde = (float)(e.borde * u);
    for (int i = 0; i < 3; i++) {
        r[i] = e.n_color == 1 ? e.color[0] : e.n_color == 3 ? e.color[i] : (1.0 - e.color[i]) * (1.0 - e.color[3]);
        k->color = k->color << 8 | (int)lround(r[i] * 255.0);
    }
    bool lineas = c->tipo == KV_CAMPO_TEXTO && c->ff & F_LINEAS;
    if (casillas_de(l, c)) k->marcas |= KV_CAMPO_CASILLAS;
    if (!(e.cuerpo > 0.0) && c->tipo != KV_CAMPO_LISTA) k->marcas |= KV_CAMPO_AUTOMATICO;
    k->cuerpo = (float)((e.cuerpo > 0.0 ? e.cuerpo : CUERPO_LISTA) * u);
    if (!(k->marcas & KV_CAMPO_AUTOMATICO)) return;
    size_t n;
    int faltan = 0;
    char *t = visto(k->formato, k->valor ? k->valor : "", NULL);
    uint8_t *s = t ? kv_winansi(t, &n, &faltan) : NULL;
    free(t);
    kv_renglon *v = NULL;
    int nada = 0;
    if (s) k->cuerpo = (float)(cuerpo_para(&e, s, n, lineas, (k->marcas & KV_CAMPO_CASILLAS) != 0, &v, &nada) * u);
    free(v);
    free(s);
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
    const bp_val *ans = kv_anotaciones_pagina(&l, pagina, &p);
    int total = kv_es(ans, BP_VAL_ARRAY) ? ans->u.arr.len : 0;
    const bp_val *acro = total ? kv_dic(kv_de(&l, &l.a, l.catalogo, "AcroForm")) : NULL;
    for (int i = 0; i < total && n < TOPE_CAMPOS && kv_paso(&l); i++) {
        campo c;
        double r[4];
        kv_rect caja;
        if (!leer_campo(&l, &pd, ans->u.arr.items[i], &c) || !kv_anotacion_visible(&l, &l.t, c.nivel[0]) ||
            !kv_rect_de(&l, &l.t, c.nivel[0], "Rect", r))
            continue;
        if (!kv_geometria_anotaciones(&l, pagina, &p)) break;
        if (!kv_caja(&p, r, &caja)) continue;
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
        bool boton = c.tipo == KV_CAMPO_CASILLA || c.tipo == KV_CAMPO_RADIO;
        const bp_val *normal = kv_de(&l, &l.t, kv_de(&l, &l.t, c.nivel[0], "AP"), "N");
        /* una casilla puede traer solo cómo se ve pulsada (/D), y eso no se dibuja */
        if (boton ? !normal || kv_es(normal, BP_VAL_NULL) || !estado(&l, &l.t, c.nivel[0]) : !kv_es(normal, BP_VAL_STREAM))
            k->marcas |= KV_CAMPO_SIN_ASPECTO;
        if (!(bp_val_int(kv_de(&l, &l.t, c.nivel[0], "F"), 0) & A_IMPRIME)) k->marcas |= KV_CAMPO_SOLO_PANTALLA;
        k->rotulo = kv_texto_val(heredado(&l, &l.t, &c, "TU"), KV_LINEA);
        switch (c.tipo) {
        case KV_CAMPO_TEXTO: {
            int64_t m = bp_val_int(heredado(&l, &l.t, &c, "MaxLen"), 0);
            k->largo = m > 0 && m < INT32_MAX ? (int)m : 0;
            k->marcas |= (c.ff & F_LINEAS ? KV_CAMPO_VARIAS_LINEAS : 0u) | (c.ff & F_CONTRASENA ? KV_CAMPO_CONTRASENA : 0u);
            k->valor = texto_campo(&l, &c);
            k->formato = guion(&l, &c, "F");
            if (k->formato && !kv_formato_conocido(k->formato)) {
                free(k->formato);
                k->formato = NULL;
            }
            if (k->valor && k->formato) {
                char *s = k->valor;
                k->valor = kv_formato_editar(k->formato, s);
                free(s);
            }
            char *cuenta = guion(&l, &c, "C"), *vale = kv_calcular(cuenta, NULL, NULL);
            if (cuenta) k->marcas |= vale ? KV_CAMPO_CALCULADO : KV_CAMPO_SIN_CALCULAR;
            free(cuenta);
            free(vale);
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
        if (c.tipo == KV_CAMPO_TEXTO || c.tipo == KV_CAMPO_DESPLEGABLE || c.tipo == KV_CAMPO_LISTA) leer_letra(&l, &p, &c, acro, k);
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
        free(lista[i].formato);
    }
    free(lista);
}

char *kv_campo_visto(const kv_campo *c, const char *valor, bool *rojo) {
    if (rojo) *rojo = false;
    char *g = kv_formato_guardar(c->formato, valor), *r = g ? visto(c->formato, g, rojo) : NULL;
    free(g);
    return r;
}

float kv_campo_cuerpo(const kv_campo *c, const char *valor) {
    if (!(c->marcas & KV_CAMPO_AUTOMATICO) || !(c->unidad > 0.0f)) return c->cuerpo;
    bool tumbado = c->giro % 180 != 0;
    double w = (double)(c->caja.x1 - c->caja.x0) / c->unidad, h = (double)(c->caja.y1 - c->caja.y0) / c->unidad;
    kv_estilo e = {.w = tumbado ? h : w, .h = tumbado ? w : h, .borde = c->borde / c->unidad, .fija = c->fija};
    char *t = kv_texto_limpio(valor, (c->marcas & KV_CAMPO_VARIAS_LINEAS) != 0);
    size_t n;
    int faltan = 0, k = 0;
    uint8_t *s = t ? kv_winansi(t, &n, &faltan) : NULL;
    kv_renglon *v = NULL;
    float z = c->cuerpo;
    if (s) z = (float)(cuerpo_para(&e, s, n, (c->marcas & KV_CAMPO_VARIAS_LINEAS) != 0, (c->marcas & KV_CAMPO_CASILLAS) != 0, &v, &k) * c->unidad);
    free(v);
    free(s);
    free(t);
    return z;
}

static char *con_numero(const char *antes, int n, const char *detras) {
    kv_buf b = {0};
    kv_buf_f(&b, "%s%d%s", antes, n, detras);
    return kv_buf_fin(&b);
}

static char *como_nombre(const char *s) {
    kv_buf b = {0};
    kv_esc_nombre(&b, s);
    return kv_buf_fin(&b);
}

/* Lo que se está rellenando: la obra y los padres ya leídos. */
typedef struct relleno {
    kv_obra *o;
    padres pd;
    int *tocados;                  /* campos cambiados por quien rellena: su valor manda sobre el calculado */
    int n_tocados, cap_tocados;
} relleno;

/* Los widgets del campo: él mismo o sus /Kids. Llama a `fn` con cada uno. */
typedef void (*por_widget)(kv_obra *o, const campo *c, void *ctx);

/* El valor va en el campo. El que algunos programas repiten en cada widget taparía al nuevo. */
static void quitar_propios(kv_obra *o, const campo *c) {
    static const char *const claves[] = {"V", "RV", "I"};
    for (int i = 0; i < c->dueno; i++)
        for (size_t k = 0; c->num[i] > 0 && k < sizeof(claves) / sizeof(*claves); k++)
            if (bp_dict_get(c->nivel[i], claves[k])) kv_obra_cambiar(o, c->num[i], claves[k], NULL, true);
}

static void widgets(relleno *f, const campo *c, por_widget fn, void *ctx) {
    kv_obra *o = f->o;
    if (c->dueno == 0) {
        fn(o, c, ctx);
        return;
    }
    const bp_val *kids = kv_de(o->l, &o->l->a, c->nivel[c->dueno], "Kids");
    bool visto = false;
    for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len && kv_paso(o->l); i++) {
        campo w;
        bp_val *r = kids->u.arr.items[i];
        if (!kv_es(r, BP_VAL_REF) || !leer_campo(o->l, &f->pd, r, &w)) continue;
        if (w.dueno == 0 || w.num[w.dueno] != c->num[c->dueno]) continue; /* un subcampo, o de otro */
        visto |= w.num[0] == c->num[0];
        quitar_propios(o, &w);
        fn(o, &w, ctx);
    }
    if (!visto) o->raro = true;
}

typedef struct marca { char on[256]; int id; bool marcar, unison; } marca;

static void marcar_widget(kv_obra *o, const campo *c, void *ctx) {
    const marca *m = ctx;
    kv_lector *l = o->l;
    const char *on = estado(l, &l->t, c->nivel[0]);
    bool si = m->marcar && (c->num[0] == m->id || (m->unison && on && strcmp(on, m->on) == 0));
    const char *nombre = on ? on : m->on;
    const bp_val *n = kv_de(l, &l->t, kv_de(l, &l->t, c->nivel[0], "AP"), "N");
    kv_estilo e;
    if ((!kv_es(n, BP_VAL_DICT) || !bp_dict_get(n, nombre)) && leer_estilo(l, c, o->acro, &e)) {
        kv_buf a = {0}, b = {0}, t = {0};
        aspecto_casilla(&a, &e, c->tipo == KV_CAMPO_RADIO, true);
        aspecto_casilla(&b, &e, c->tipo == KV_CAMPO_RADIO, false);
        int na = kv_obra_aspecto_caja(o, &e, &a, false, 0, 1.0), nb = kv_obra_aspecto_caja(o, &e, &b, false, 0, 1.0);
        kv_buf_f(&t, "<</N<<");
        kv_esc_nombre(&t, nombre);
        kv_buf_f(&t, " %d 0 R/Off %d 0 R>>>>", na, nb);
        kv_obra_cambiar(o, c->num[0], "AP", kv_buf_fin(&t), false);
    }
    kv_obra_cambiar(o, c->num[0], "AS", como_nombre(si ? nombre : "Off"), false);
}

typedef struct escrito { const char *texto; int elegida; bool rojo; } escrito;

/* ¿Lleva letras chinas, japonesas o coreanas de las que el motor escribe en un campo sin aspecto? (bp_campo_oriental) */
static bool oriental(const char *s) {
    const uint8_t *p = (const uint8_t *)s, *fin = p + strlen(s);
    while (p < fin) {
        const uint32_t u = kv_utf8_leer(&p, fin);
        if ((u >= 0x1100 && u < 0x1200) || (u >= 0x2E80 && u < 0xA000 && u != 0x3000) || (u >= 0xAC00 && u < 0xD7A4) || (u >= 0xF900 && u < 0xFB00) ||
            (u >= 0xFE30 && u < 0xFE50) || (u >= 0xFF01 && u < 0xFFE7))
            return true;
    }
    return false;
}

static void escribir_widget(kv_obra *o, const campo *c, void *ctx) {
    const escrito *x = ctx;
    kv_lector *l = o->l;
    kv_estilo e;
    if (!leer_estilo(l, c, o->acro, &e)) return; /* sin caja no hay nada que ver */
    if (c->tipo != KV_CAMPO_LISTA && oriental(x->texto)) { /* con Helvetica saldrían «?»: que lo dibuje quien lo abra, con sus letras */
        kv_obra_cambiar(o, c->num[0], "AP", NULL, true);
        o->faltan++;
        return;
    }
    if (x->rojo) {
        e.n_color = 3;
        e.color[0] = 1.0;
        e.color[1] = e.color[2] = 0.0;
    }
    kv_buf b = {0};
    kv_fondo(&b, &e, false);
    const bp_val *opt = c->tipo == KV_CAMPO_LISTA ? heredado(l, &l->t, c, "Opt") : NULL;
    if (kv_es(opt, BP_VAL_ARRAY)) {
        aspecto_lista(l, &b, &e, opt, x->elegida, &o->faltan);
    } else {
        size_t n;
        uint8_t *s = kv_winansi(x->texto, &n, &o->faltan);
        if (s) aspecto_texto(&b, &e, s, n, c, casillas_de(l, c));
        else o->mal = true;
        free(s);
    }
    int num = kv_obra_aspecto_caja(o, &e, &b, true, 0, 1.0);
    kv_obra_cambiar(o, c->num[0], "AP", con_numero("<</N ", num, " 0 R>>"), false);
}

/* `texto` pasa a ser de aquí. `tal_cual`: es lo que hay que guardar y no lo que ha escrito alguien, en el que «1.234»
 * pueden ser mil. */
static void escribir_texto(relleno *f, const campo *c, char *texto, bool tal_cual) {
    kv_obra *o = f->o;
    char *formato = c->tipo == KV_CAMPO_TEXTO ? guion(o->l, c, "F") : NULL;
    char *guardado = tal_cual ? strdup(texto) : kv_formato_guardar(formato, texto);
    escrito x = {.elegida = -1};
    char *ve = guardado ? visto(formato, guardado, &x.rojo) : NULL;
    kv_buf b = {0};
    if (ve) {
        kv_esc_texto(&b, guardado);
        kv_obra_cambiar(o, c->num[c->dueno], "V", kv_buf_fin(&b), false);
        kv_obra_cambiar(o, c->num[c->dueno], "RV", NULL, true); /* el texto con formato ya no vale */
        x.texto = ve;
        widgets(f, c, escribir_widget, &x);
    } else {
        o->mal = true;
    }
    free(ve);
    free(guardado);
    free(formato);
    free(texto);
}

static bool aplicar(relleno *f, const kv_cambio *q) {
    kv_obra *o = f->o;
    kv_lector *l = o->l;
    campo c;
    bp_val ref;
    memset(&ref, 0, sizeof(ref));
    ref.type = BP_VAL_REF;
    ref.u.ref.num = q->id;
    kv_paso(l);
    if (q->id <= 0 || q->id >= l->b->xref_cap || !leer_campo(l, &f->pd, &ref, &c)) return false;
    int dn = c.num[c.dueno];
    if (dn <= 0 || c.ff & F_LECTURA) return false;
    int *nt = kv_crecer(f->tocados, f->n_tocados, &f->cap_tocados, sizeof(int));
    if (!nt) {
        o->mal = true;
        return true;
    }
    f->tocados = nt;
    nt[f->n_tocados++] = dn;

    if (c.tipo == KV_CAMPO_CASILLA || c.tipo == KV_CAMPO_RADIO) {
        marca m = {.id = q->id, .marcar = q->valor && *q->valor, .unison = c.tipo == KV_CAMPO_CASILLA || c.ff & F_UNISON};
        const char *on = estado(l, &l->t, c.nivel[0]);
        snprintf(m.on, sizeof(m.on), "%s", on ? on : "Yes");
        if (on && strlen(on) >= sizeof(m.on)) return false;
        kv_obra_cambiar(o, dn, "V", como_nombre(m.marcar ? m.on : "Off"), false);
        widgets(f, &c, marcar_widget, &m);
        return true;
    }
    if (c.tipo != KV_CAMPO_TEXTO && c.tipo != KV_CAMPO_DESPLEGABLE && c.tipo != KV_CAMPO_LISTA) return false;
    if (c.tipo == KV_CAMPO_TEXTO && c.ff & F_CONTRASENA) return false; /* una contraseña no se guarda en el fichero */

    char *texto = kv_texto_limpio(q->valor, c.tipo == KV_CAMPO_TEXTO && c.ff & F_LINEAS);
    escrito x = {.elegida = -1};
    char *v = NULL;
    if (!texto) {
        o->mal = true;
        return true;
    }
    if (c.tipo == KV_CAMPO_TEXTO) {
        int64_t tope = bp_val_int(heredado(l, &l->t, &c, "MaxLen"), 0), n = 0;
        for (const char *p = texto; *p; p++) n += ((uint8_t)*p & 0xC0) != 0x80;
        if (tope > 0 && n > tope) {
            free(texto);
            return false;
        }
        escribir_texto(f, &c, texto, false);
        return true;
    } else {
        const bp_val *opt = heredado(l, &l->t, &c, "Opt");
        for (int i = 0; kv_es(opt, BP_VAL_ARRAY) && i < opt->u.arr.len && x.elegida < 0; i++) {
            const bp_val *g, *t;
            opcion(l, &l->t, opt, i, &g, &t);
            char *s = kv_texto_val(t, KV_LINEA);
            if (s && strcmp(s, texto) == 0 && kv_es(g, BP_VAL_STR)) {
                kv_buf b = {0};
                kv_esc_valor(&b, g);
                v = kv_buf_fin(&b);
                x.elegida = i;
            }
            free(s);
        }
        if (x.elegida < 0 && *texto && !(c.tipo == KV_CAMPO_DESPLEGABLE && c.ff & F_EDITABLE)) {
            free(texto);
            return false;
        }
        if (x.elegida >= 0) kv_obra_cambiar(o, dn, "I", con_numero("[", x.elegida, "]"), false);
        else kv_obra_cambiar(o, dn, "I", NULL, true);
    }
    if (!v) {
        kv_buf b = {0};
        kv_esc_texto(&b, texto);
        v = kv_buf_fin(&b);
    }
    kv_obra_cambiar(o, dn, "V", v, false);
    kv_obra_cambiar(o, dn, "RV", NULL, true); /* el texto con formato ya no vale */
    x.texto = texto;
    widgets(f, &c, escribir_widget, &x);
    free(texto);
    return true;
}

/* Los campos del formulario por su nombre completo. Los de un grupo («casa» de «casa.calle») no son hojas. */
typedef struct nombrado { char *nombre; int num; bool hoja; } nombrado;
typedef struct indice { nombrado *v; int n, cap, vistos; kv_obra *o; } indice;

static void nombrar(indice *x, const bp_val *ref, const char *de, int hondo) {
    kv_lector *l = x->o->l;
    if (!kv_es(ref, BP_VAL_REF) || hondo >= NIVELES || ++x->vistos > TOPE_CAMPOS) return;
    const bp_val *dic = kv_dic(kv_objeto(l, &l->a, ref->u.ref.num));
    char *t = kv_texto_de(l, &l->a, dic, "T", KV_LINEA);
    nombrado *v = t ? kv_crecer(x->v, x->n, &x->cap, sizeof(*v)) : NULL;
    if (v) {
        kv_buf b = {0};
        kv_buf_f(&b, "%s%s%s", de, *de ? "." : "", t);
        char *nombre = kv_buf_fin(&b);
        x->v = v;
        if (nombre) {
            int yo = x->n++;
            v[yo] = (nombrado){nombre, ref->u.ref.num, true};
            const bp_val *kids = kv_de(l, &l->a, dic, "Kids");
            for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len; i++) nombrar(x, kids->u.arr.items[i], nombre, hondo + 1);
            x->v[yo].hoja = x->n == yo + 1; /* los /Kids sin nombre son sus widgets */
        }
    }
    free(t);
}

static int cmp_nombre(const void *a, const void *b) {
    int r = strcmp(((const nombrado *)a)->nombre, ((const nombrado *)b)->nombre);
    return r ? r : ((const nombrado *)a)->num - ((const nombrado *)b)->num;
}

/* El valor de un campo tal como va a quedar: el de la obra o el que tenía. NULL si está vacío. free(). */
static char *valor_de(kv_obra *o, int num) {
    kv_lector *l = o->l;
    const bp_val *v = NULL;
    bool nuevo = false;
    for (int i = 0; i < o->n; i++)
        for (int k = 0; o->v[i].num == num && k < o->v[i].n; k++)
            if (strcmp(o->v[i].c[k].k, "V") == 0) {
                size_t p = 0;
                const char *t = o->v[i].c[k].txt;
                nuevo = true;
                if (t) v = bp_parse_obj_at(NULL, &l->a, (const uint8_t *)t, strlen(t), &p);
            }
    if (!nuevo) v = kv_de(l, &l->a, kv_dic(kv_objeto(l, &l->a, num)), "V");
    if (kv_es(v, BP_VAL_ARRAY)) v = v->u.arr.len ? kv_res(l, &l->a, v->u.arr.items[0]) : NULL;
    return bp_val_is_name(v, "Off") ? NULL : kv_texto_val(v, KV_LINEA);
}

static void cada_valor(void *ctx, const char *nombre, kv_uno *uno, void *acumulado) {
    const indice *x = ctx;
    size_t m = strlen(nombre);
    int a = 0, b = x->n;
    while (a < b) {
        int c = a + (b - a) / 2;
        if (strcmp(x->v[c].nombre, nombre) < 0) a = c + 1;
        else b = c;
    }
    bool justo = a < x->n && x->v[a].hoja && strcmp(x->v[a].nombre, nombre) == 0;
    for (; a < x->n && strncmp(x->v[a].nombre, nombre, m) == 0; a++) {
        if (!x->v[a].hoja || (!justo && x->v[a].nombre[m] != '.')) continue; /* un grupo vale por sus campos */
        char *s = valor_de(x->o, x->v[a].num);
        uno(acumulado, s);
        free(s);
        if (justo) break;
    }
}

/* El campo cuyo diccionario es `num`, por su primer widget. */
static bool campo_de(relleno *f, int num, campo *c) {
    kv_lector *l = f->o->l;
    for (int i = 0; i < NIVELES; i++) {
        const bp_val *kids = kv_de(l, &l->t, kv_dic(kv_objeto(l, &l->t, num)), "Kids");
        if (!kv_es(kids, BP_VAL_ARRAY) || kids->u.arr.len == 0) break;
        if (!kv_es(kids->u.arr.items[0], BP_VAL_REF)) return false;
        num = kids->u.arr.items[0]->u.ref.num;
    }
    bp_val ref;
    memset(&ref, 0, sizeof(ref));
    ref.type = BP_VAL_REF;
    ref.u.ref.num = num;
    return num > 0 && num < l->b->xref_cap && leer_campo(l, &f->pd, &ref, c) && c->num[c->dueno] > 0;
}

/* Tras rellenar, los totales y demás campos calculados, en el orden que dice /CO: cada uno ve los anteriores. */
static void calcular(relleno *f, kv_calculado **lista, int *n) {
    kv_obra *o = f->o;
    kv_lector *l = o->l;
    const bp_val *co = kv_de(l, &l->a, o->acro, "CO"), *raices = kv_de(l, &l->a, o->acro, "Fields");
    if (!kv_es(co, BP_VAL_ARRAY) || co->u.arr.len == 0 || !kv_es(raices, BP_VAL_ARRAY)) return;
    indice x = {.o = o};
    for (int i = 0; i < raices->u.arr.len; i++) nombrar(&x, raices->u.arr.items[i], "", 0);
    if (x.n) qsort(x.v, (size_t)x.n, sizeof(*x.v), cmp_nombre);
    int cap = 0;
    for (int i = 0; i < co->u.arr.len && i < TOPE_CAMPOS && !o->mal && kv_paso(l); i++) {
        campo c;
        if (!kv_es(co->u.arr.items[i], BP_VAL_REF) || !campo_de(f, co->u.arr.items[i]->u.ref.num, &c) || c.tipo != KV_CAMPO_TEXTO)
            continue;
        int dn = c.num[c.dueno];
        bool suyo = false;
        for (int k = 0; k < f->n_tocados; k++) suyo |= f->tocados[k] == dn;
        char *js = suyo ? NULL : guion(l, &c, "C"), *v = js ? kv_calcular(js, cada_valor, &x) : NULL, *antes = valor_de(o, dn);
        if (v && !l->agotado && strcmp(v, antes ? antes : "") != 0) {
            kv_calculado *w = lista ? kv_crecer(*lista, *n, &cap, sizeof(**lista)) : NULL;
            if (w) {
                char *formato = guion(l, &c, "F");
                *lista = w;
                w[*n] = (kv_calculado){nombre_completo(l, &c), kv_formato_editar(formato, v)};
                free(formato);
                if (w[*n].nombre && w[*n].valor) ++*n;
                else o->mal = true;
            }
            escribir_texto(f, &c, v, true);
            v = NULL;
        }
        free(antes);
        free(js);
        free(v);
    }
    for (int i = 0; i < x.n; i++) free(x.v[i].nombre);
    free(x.v);
}

/* Quita /XFA (Acrobat la prefiere a los campos y enseñaría lo de antes) y, si a los aspectos les faltan letras, pide a
 * los demás lectores que los rehagan con sus fuentes. */
static void retocar_acroform(kv_obra *o) {
    kv_lector *l = o->l;
    bool xfa = bp_dict_get(o->acro, "XFA") != NULL;
    if (!o->acro || (!xfa && !o->faltan)) return;
    const bp_val *r = bp_dict_get(l->catalogo, "AcroForm");
    if (kv_es(r, BP_VAL_REF)) {
        if (xfa) kv_obra_cambiar(o, r->u.ref.num, "XFA", NULL, true);
        if (o->faltan) kv_obra_cambiar(o, r->u.ref.num, "NeedAppearances", strdup("true"), false);
        return;
    }
    kv_buf b = {0};
    kv_buf_f(&b, "<<");
    for (int i = 0; i < o->acro->u.dict.len; i++) {
        const char *k = o->acro->u.dict.kvs[i].key;
        if (strcmp(k, "XFA") == 0 || (o->faltan && strcmp(k, "NeedAppearances") == 0)) continue;
        kv_esc_nombre(&b, k);
        kv_buf_car(&b, ' ');
        kv_esc_valor(&b, o->acro->u.dict.kvs[i].val);
    }
    if (o->faltan) kv_buf_f(&b, "/NeedAppearances true");
    kv_buf_f(&b, ">>");
    kv_obra_cambiar(o, l->b->root_obj_num, "AcroForm", kv_buf_fin(&b), false);
}

kv_err kv_rellenar(kv_obra *o, const kv_cambio *v, int n) {
    relleno *f = n > 0 ? calloc(1, sizeof(*f)) : NULL;
    if (!f) {
        o->mal |= n > 0;
        return KV_OK;
    }
    f->o = o;
    bool vale = true;
    for (int i = 0; i < n && vale && !o->mal; i++) vale = aplicar(f, &v[i]);
    if (vale) calcular(f, NULL, NULL);
    free(f->tocados);
    free(f);
    if (!vale) return KV_E_ARGUMENTO;
    if (o->n > 0) retocar_acroform(o);
    return KV_OK;
}

int kv_doc_calcular(kv_doc *d, const kv_cambio *campos, int n, kv_calculado **lista) {
    if (!lista) return 0;
    *lista = NULL;
    kv_lector l;
    relleno *f = campos && n > 0 ? calloc(1, sizeof(*f)) : NULL;
    int k = 0;
    if (f && kv_lector_abrir(&l, d)) {
        kv_obra o = {.l = &l, .b = l.b, .sig = l.b->xref_cap}; /* solo para ver cómo quedaría */
        o.acro = kv_dic(kv_de(&l, &l.a, l.catalogo, "AcroForm"));
        f->o = &o;
        if (kv_es(kv_de(&l, &l.a, o.acro, "CO"), BP_VAL_ARRAY)) {
            for (int i = 0; i < n && !o.mal; i++) (void)aplicar(f, &campos[i]);
            calcular(f, lista, &k);
        }
        kv_obra_liberar(&o);
        kv_lector_cerrar(&l);
        free(f->tocados);
    }
    free(f);
    return k;
}

void kv_calculados_liberar(kv_calculado *lista, int n) {
    for (int i = 0; lista && i < n; i++) {
        free(lista[i].nombre);
        free(lista[i].valor);
    }
    free(lista);
}
