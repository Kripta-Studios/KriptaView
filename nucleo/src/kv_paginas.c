/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF nuevo con las páginas que se quieran de otro o de varios, en el orden que se quiera y giradas.
 *
 * No es una actualización incremental: solo se copia lo que se alcanza desde lo que queda, con números nuevos, así que de
 * una página quitada no queda nada dentro. Los flujos pasan tal cual, sin volver a comprimirlos, y lo demás va en object
 * streams (ISO 32000-1, 7.5.7). Si el original está protegido, la copia también, con las mismas contraseñas.
 *
 * De varios, manda el primero: sus propiedades, su protección y lo que solo puede haber uno. De los demás se añaden las
 * páginas con sus notas y enlaces, los campos (con otro nombre si ya está cogido), el índice, las capas y los adjuntos. */
#include "kv_escribir.h"

#include <zlib.h>

enum { HONDO = 64, RAMA = 64, POR_GRUPO = 200, TOPE_GRUPO = 1 << 20, TOPE_SALIDA = 1 << 20 };

typedef struct sitio { uint64_t pos; int stm, orden; } sitio; /* `stm`: el object stream en que va; 0 si va suelto */

typedef struct fuente {
    kv_lector l;
    struct timespec toque; /* al empezar */
    bool abierta;
    bool *queda, *hecha, *repe; /* por página: si pasa, si ya ha salido y si sale más de una vez */
    bool quita;            /* falta alguna */
    int *nuevo;            /* por objeto: su número en la copia; 0 si aún no ha salido y -1 si no pasa */
    int *recuadros;        /* por campo: su primer `recuadro`, desde 1; NULL si no hay */
    uint8_t *clase;        /* por objeto que hace de campo, lo que se sabe de él (`clase_campo`) */
    uint8_t *firmas;       /* por objeto: visto, y si es un widget del que solo pasa su dibujo; NULL si no hay firmas */
} fuente;

/* Al repetir una página, sus campos se ven también en la otra, con el mismo valor: son otro widget del mismo campo. Si el
 * campo y su widget eran un solo objeto, hay que separarlos (`parte`). */
typedef struct recuadro { fuente *f; int viejo, campo, num, sig; bool parte; } recuadro;

typedef struct copia {
    fuente *fs, *f;        /* todas y la que se está copiando; la primera es la principal */
    int n_f;
    const kv_unida *v;
    int n;
    struct pendiente { fuente *f; int num; } *cola; /* objetos por copiar */
    int de, hasta, cap_cola;
    recuadro *r;
    int n_r, cap_r, *r_pagina; /* por página de la copia: el primero de los suyos; NULL si no se repite ninguna */
    enum { ENTERO, DEL_CAMPO, DEL_RECUADRO, DIBUJO } solo; /* qué copia la próxima `claves` */
    bool sin_kids;
    kv_buf formulario;     /* /AcroForm */
    sitio *x;              /* por número nuevo */
    int sig, cap_x;
    kv_buf grupo, indice;
    int num_grupo, n_grupo;
    bool protegido;
    kv_llave llave;
    const bp_val *cifrado; /* el diccionario */
    int fd;
    kv_buf s;              /* lo que falta por escribir en fd */
    uint64_t pos;          /* bytes hasta el principio de `s` */
    bool mal, disco;       /* sin memoria; no se pudo escribir */
} copia;

/* ==================== Salida ==================== */

static int numero_nuevo(copia *c) {
    sitio *x = kv_crecer(c->x, c->sig, &c->cap_x, sizeof(*x));
    if (!x) {
        c->mal = true;
        return 0;
    }
    c->x = x;
    x[c->sig] = (sitio){0, 0, 0};
    return c->sig++;
}

static void vaciar(copia *c) {
    c->mal |= c->s.mal;
    if (!c->mal && !c->disco && !kv_escribir_todo(c->fd, (const uint8_t *)c->s.s, c->s.n)) c->disco = true;
    c->pos += c->s.n;
    c->s.n = 0;
}

/* Un objeto suelto: `cabeza` entera, o hasta «stream» si lleva datos detrás. `metodo`: con qué se cifran; -1 si nada. */
static void suelto(copia *c, int num, const kv_buf *cabeza, const uint8_t *datos, size_t n, int metodo) {
    static const char FIN[] = "\nendstream";
    c->x[num].pos = c->pos + c->s.n;
    kv_buf_f(&c->s, "%d 0 obj\n", num);
    if (metodo >= 0 && c->protegido) {
        kv_buf b = {0};
        kv_buf_mas(&b, cabeza->s, cabeza->n);
        kv_buf_mas(&b, datos, n);
        if (datos) kv_buf_mas(&b, FIN, sizeof(FIN) - 1);
        if (b.mal || cabeza->mal || !kv_cifrar_objeto(&c->llave, metodo, b.s, b.n, num, 0, &c->s)) c->mal = true;
        free(b.s);
    } else {
        c->mal |= cabeza->mal;
        kv_buf_mas(&c->s, cabeza->s, cabeza->n);
        if (datos) {
            if (n > TOPE_SALIDA) { /* sin pasar por memoria */
                vaciar(c);
                if (!c->mal && !c->disco && !kv_escribir_todo(c->fd, datos, n)) c->disco = true;
                c->pos += n;
            } else {
                kv_buf_mas(&c->s, datos, n);
            }
            kv_buf_mas(&c->s, FIN, sizeof(FIN) - 1);
        }
    }
    kv_buf_f(&c->s, "\nendobj\n");
    if (c->s.n > TOPE_SALIDA) vaciar(c);
}

/* Un flujo hecho aquí: `claves` y los datos, comprimidos. */
static void comprimido(copia *c, int num, const kv_buf *claves, const kv_buf *a, const kv_buf *b, bool cifra) {
    kv_buf t = {0}, k = {0};
    kv_buf_mas(&t, a->s, a->n);
    if (b) kv_buf_mas(&t, b->s, b->n);
    uLongf n = compressBound(t.n);
    uint8_t *z = malloc(n);
    if (!z || t.mal || a->mal || (b && b->mal) || claves->mal || compress(z, &n, (const Bytef *)t.s, t.n) != Z_OK) {
        c->mal = true;
    } else {
        kv_buf_f(&k, "<<");
        kv_buf_mas(&k, claves->s, claves->n);
        kv_buf_f(&k, "/Filter/FlateDecode/Length %lu>>\nstream\n", (unsigned long)n);
        suelto(c, num, &k, z, n, cifra ? c->llave.flujo : -1);
    }
    free(k.s);
    free(z);
    free(t.s);
}

static void cerrar_grupo(copia *c) {
    if (c->n_grupo == 0) return;
    kv_buf k = {0};
    kv_buf_f(&k, "/Type/ObjStm/N %d/First %zu", c->n_grupo, c->indice.n);
    comprimido(c, c->num_grupo, &k, &c->indice, &c->grupo, true);
    free(k.s);
    c->n_grupo = 0;
    c->grupo.n = c->indice.n = 0;
}

/* Un objeto sin flujo, que va con otros. Vacía `b`. */
static void agrupar(copia *c, int num, kv_buf *b) {
    if (c->n_grupo == 0) c->num_grupo = numero_nuevo(c);
    if (c->mal || b->mal) {
        c->mal = true;
        b->n = 0;
        return;
    }
    c->x[num] = (sitio){0, c->num_grupo, c->n_grupo++};
    kv_buf_f(&c->indice, "%d %zu ", num, c->grupo.n);
    kv_buf_mas(&c->grupo, b->s, b->n);
    kv_buf_car(&c->grupo, '\n');
    b->n = 0;
    if (c->n_grupo == POR_GRUPO || c->grupo.n > TOPE_GRUPO) cerrar_grupo(c);
}

/* ==================== Valores ==================== */

/* El número en la copia de un objeto del original, que se apunta para copiarlo; 0 si no pasa. */
static int pasar(copia *c, int num) {
    if (num <= 0 || num >= c->f->l.b->xref_cap || c->f->nuevo[num] < 0) return 0;
    if (c->f->nuevo[num]) return c->f->nuevo[num];
    struct pendiente *v = kv_crecer(c->cola, c->hasta, &c->cap_cola, sizeof(*v));
    if (!v) {
        c->mal = true;
        return 0;
    }
    c->cola = v;
    v[c->hasta++] = (struct pendiente){c->f, num};
    return c->f->nuevo[num] = numero_nuevo(c);
}

enum { VISTO = 1, SOLO_DIBUJO = 2 };

/* Como campo, no como anotación. */
static int pasar_campo(copia *c, int num) {
    return num > 0 && num < c->f->l.b->xref_cap && c->f->firmas && (c->f->firmas[num] & SOLO_DIBUJO) ? 0 : pasar(c, num);
}

static bool sin_estructura(const copia *c) { return c->f->quita || c->f != c->fs; }

static bool esta_en(const char *k, const char *const *lista) {
    while (*lista && strcmp(*lista, k) != 0) lista++;
    return *lista != NULL;
}

static void valor(copia *c, kv_buf *b, const bp_val *v, const char *clave);

/* Los nombres de los destinos son del documento principal: en los demás se pone a dónde llevan. */
static void destino(copia *c, kv_buf *b, const bp_val *v) {
    kv_buf resto = {0};
    int num = kv_destino_crudo(&c->f->l, &c->f->l.t, v, &resto);
    if (num > 0 && num < c->f->l.b->xref_cap && c->f->nuevo[num] > 0) {
        kv_buf_f(b, "[%d 0 R", c->f->nuevo[num]);
        kv_buf_mas(b, resto.s, resto.n);
        kv_buf_car(b, ']');
    } else {
        kv_buf_f(b, "null");
    }
    b->mal |= resto.mal;
    free(resto.s);
}

/* Las claves del diccionario menos las de `sin`. */
static void claves(copia *c, kv_buf *b, const bp_val *dic, const char *const *sin) {
    static const char *const nada[] = {NULL};
    static const char *const de_campo[] = {"FT", "Parent", "T", "TU", "TM", "Ff", "V", "DV", "DA", "Q", "DS", "RV", "MaxLen", "Opt", "TI", "I", "AA", NULL},
                             *const de_los_dos[] = {"AA", "DA", "Q", NULL}, *const de_dibujo[] = {"Rect", "AP", "F", NULL};
    int solo = c->solo;
    bool sin_kids = c->sin_kids;
    c->solo = ENTERO;
    c->sin_kids = false;
    /* una firma solo vale para el fichero que se firmó: queda lo que se ve de ella */
    bool firma = bp_val_is_name(bp_dict_get(dic, "FT"), "Sig");
    for (int i = 0; i < dic->u.dict.len; i++) {
        const char *k = dic->u.dict.kvs[i].key;
        if (esta_en(k, sin ? sin : nada) || (firma && strcmp(k, "V") == 0) || (sin_estructura(c) && strcmp(k, "StructParent") == 0)) continue;
        if ((sin_kids && strcmp(k, "Kids") == 0) || (solo == DEL_CAMPO && !esta_en(k, de_campo)) || (solo == DIBUJO && !esta_en(k, de_dibujo)) ||
            (solo == DEL_RECUADRO && esta_en(k, de_campo) && !esta_en(k, de_los_dos))) continue;
        kv_esc_nombre(b, k);
        kv_buf_car(b, ' ');
        const bp_val *d = dic->u.dict.kvs[i].val;
        if (c->f->recuadros && strcmp(k, "Obj") == 0 && kv_es(d, BP_VAL_REF) && d->u.ref.num > 0 && d->u.ref.num < c->f->l.b->xref_cap) {
            int j = c->f->recuadros[d->u.ref.num]; /* la estructura para accesibilidad señala el widget, no el campo */
            if (j && c->r[j - 1].parte) {
                kv_buf_f(b, "%d 0 R", c->r[j - 1].num);
                continue;
            }
        }
        if (c->f != c->fs && (strcmp(k, "Dest") == 0 || (strcmp(k, "D") == 0 && bp_val_is_name(bp_dict_get(dic, "S"), "GoTo")))) {
            d = kv_res(&c->f->l, &c->f->l.t, dic->u.dict.kvs[i].val);
            if (kv_es(d, BP_VAL_STR) || kv_es(d, BP_VAL_NAME)) {
                destino(c, b, d);
                continue;
            }
        }
        valor(c, b, dic->u.dict.kvs[i].val, k);
    }
}

static void valor(copia *c, kv_buf *b, const bp_val *v, const char *clave) {
    static const char *const sin_huecos[] = {"Kids", "Fields", "CO", "Annots", NULL};
    if (kv_es(v, BP_VAL_REF)) {
        int num = pasar(c, v->u.ref.num);
        if (num) kv_buf_f(b, "%d 0 R", num);
        else kv_buf_f(b, "null");
    } else if (kv_es(v, BP_VAL_ARRAY)) {
        bool salta = clave && esta_en(clave, sin_huecos), notas = salta && strcmp(clave, "Annots") == 0;
        kv_buf_car(b, '[');
        for (int i = 0; i < v->u.arr.len; i++) {
            const bp_val *e = v->u.arr.items[i];
            if (salta && (!e || e->type == BP_VAL_NULL || (e->type == BP_VAL_REF && !(notas ? pasar : pasar_campo)(c, e->u.ref.num)))) continue;
            valor(c, b, e, NULL);
            kv_buf_car(b, ' ');
        }
        kv_buf_car(b, ']');
    } else if (kv_es(v, BP_VAL_DICT)) {
        kv_buf_f(b, "<<");
        claves(c, b, v, NULL);
        kv_buf_f(b, ">>");
    } else {
        kv_esc_valor(b, v);
    }
}

/* Las claves de un objeto, que puede ser un campo con más widgets que en el original. */
static void claves_campo(copia *c, kv_buf *b, int viejo, const bp_val *d, const char *const *sin) {
    int h = c->f->recuadros ? c->f->recuadros[viejo] : 0;
    bool parte = false;
    for (int j = h; j; j = c->r[j - 1].sig) parte |= c->r[j - 1].parte;
    c->sin_kids = h != 0;
    c->solo = parte ? DEL_CAMPO : ENTERO;
    claves(c, b, d, sin);
    if (!h) return;
    const bp_val *kids = kv_de(&c->f->l, &c->f->l.t, d, "Kids");
    kv_buf_f(b, "/Kids[");
    for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len; i++) {
        const bp_val *e = kids->u.arr.items[i];
        int num = kv_es(e, BP_VAL_REF) ? pasar_campo(c, e->u.ref.num) : 0;
        if (num) kv_buf_f(b, "%d 0 R ", num);
    }
    for (int j = h; j; j = c->r[j - 1].sig) kv_buf_f(b, "%d 0 R ", c->r[j - 1].num);
    kv_buf_car(b, ']');
}

/* Lo que se ve de un widget, como un sello. */
static void un_dibujo(copia *c, kv_buf *b, const bp_val *widget) {
    c->solo = DIBUJO;
    kv_buf_f(b, "<</Type/Annot/Subtype/Stamp");
    claves(c, b, widget, NULL);
    kv_buf_f(b, ">>");
}

static void copiar_objeto(copia *c, int viejo) {
    static const char *const no_flujo[] = {"Length", NULL}, *const no_filtro[] = {"Length", "Filter", "DecodeParms", NULL};
    kv_lector *l = &c->f->l;
    int num = c->f->nuevo[viejo];
    kv_buf b = {0};
    const bp_val *v = kv_objeto(l, &l->t, viejo), *d = kv_dic(v), *tipo = bp_dict_get(d, "Type");
    /* las páginas y sus ramas ya están; si se llega a otra es que no estaba en el árbol */
    bool raro = bp_val_is_name(tipo, "Page") || bp_val_is_name(tipo, "Pages") || bp_val_is_name(tipo, "XRef") || bp_val_is_name(tipo, "ObjStm");
    if (kv_es(v, BP_VAL_STREAM) && !raro && !v->u.stream.en_memoria && v->u.stream.data_off <= l->b->data_len &&
        v->u.stream.data_len <= l->b->data_len - v->u.stream.data_off) {
        /* /Crypt nombra un filtro del /Encrypt de su documento; aquí ya está descifrado */
        const bp_val *fi = c->f != c->fs ? kv_de(l, &l->t, d, "Filter") : NULL, *dp = fi ? kv_de(l, &l->t, d, "DecodeParms") : NULL;
        bool lista = kv_es(fi, BP_VAL_ARRAY) && fi->u.arr.len > 0;
        bool crypt = bp_val_is_name(lista ? kv_res(l, &l->t, fi->u.arr.items[0]) : fi, "Crypt");
        kv_buf_f(&b, "<<");
        claves(c, &b, d, crypt ? no_filtro : no_flujo);
        for (int k = 0; crypt && lista && k < 2; k++) {
            const bp_val *a = k ? dp : fi;
            if (!kv_es(a, BP_VAL_ARRAY)) continue;
            kv_buf_f(&b, k ? "/DecodeParms[" : "/Filter[");
            for (int i = 1; i < a->u.arr.len; i++) {
                valor(c, &b, a->u.arr.items[i], NULL);
                kv_buf_car(&b, ' ');
            }
            kv_buf_car(&b, ']');
        }
        kv_buf_f(&b, "/Length %zu>>\nstream\n", v->u.stream.data_len);
        int m = c->protegido ? kv_metodo_flujo(l->b, &l->t, c->cifrado, &c->llave, d) : 0;
        if (!c->mal) suelto(c, num, &b, l->b->data + v->u.stream.data_off, v->u.stream.data_len, m);
    } else {
        if (raro || kv_es(v, BP_VAL_STREAM)) {
            kv_buf_f(&b, "null");
        } else if (c->f->firmas && (c->f->firmas[viejo] & SOLO_DIBUJO)) {
            un_dibujo(c, &b, v);
        } else if (kv_es(v, BP_VAL_DICT)) {
            kv_buf_f(&b, "<<");
            claves_campo(c, &b, viejo, v, NULL);
            kv_buf_f(&b, ">>");
        } else {
            valor(c, &b, v, NULL);
        }
        agrupar(c, num, &b);
    }
    free(b.s);
}

/* ==================== Páginas ==================== */

/* Un valor de la página o de la rama de la que cuelga. */
static const bp_val *heredado(kv_lector *l, const bp_val *dic, const char *k) {
    for (int i = 0; dic && i < HONDO; i++) {
        const bp_val *v = bp_dict_get(dic, k);
        if (v) return v;
        dic = kv_dic(kv_de(l, &l->t, dic, "Parent"));
    }
    return NULL;
}

enum { NO_ES_CAMPO = 1, CAMPO, CAMPO_FIRMA };

/* Se recuerda: puede tener miles de widgets y su lista es larga de leer. */
static int clase_campo(copia *c, const bp_val *ref, int hondo) {
    kv_lector *l = &c->f->l;
    int num = kv_num_ref(ref);
    if (num <= 0 || num >= l->b->xref_cap || c->f->nuevo[num] < 0 || hondo > HONDO) return NO_ES_CAMPO;
    if (c->f->clase[num]) return c->f->clase[num];
    bp_arena a;
    bp_arena_init(&a, 4096);
    const bp_val *d = kv_objeto(l, &a, num), *t = kv_de(l, &a, d, "FT");
    int k = !kv_es(d, BP_VAL_DICT) ? NO_ES_CAMPO : bp_val_is_name(t, "Sig") ? CAMPO_FIRMA : CAMPO;
    if (k == CAMPO && !t && clase_campo(c, bp_dict_get(d, "Parent"), hondo + 1) == CAMPO_FIRMA) k = CAMPO_FIRMA;
    bp_arena_free(&a);
    return c->f->clase[num] = (uint8_t)k;
}

static bool es_firma(copia *c, const bp_val *widget) {
    const bp_val *t = kv_de(&c->f->l, &c->f->l.t, widget, "FT");
    return t ? bp_val_is_name(t, "Sig") : clase_campo(c, bp_dict_get(widget, "Parent"), 0) == CAMPO_FIRMA;
}

/* Numera los widgets de más que piden las páginas repetidas. Antes que nada: cambian cómo sale su campo. */
static void apartar_recuadros(copia *c) {
    bool hay = false;
    for (int i = 0; i < c->n; i++) {
        fuente *f = &c->fs[c->v[i].doc];
        hay |= f->repe[c->v[i].pagina] = f->hecha[c->v[i].pagina];
        f->hecha[c->v[i].pagina] = true;
    }
    for (int k = 0; k < c->n_f; k++) memset(c->fs[k].hecha, 0, (size_t)kv_doc_paginas(c->fs[k].l.d));
    if (!hay) return;
    if (!(c->r_pagina = calloc((size_t)c->n + 1, sizeof(int)))) c->mal = true;
    for (int i = 0; i < c->n && !c->mal; i++) {
        fuente *f = c->f = &c->fs[c->v[i].doc];
        kv_lector *l = &f->l;
        bp_page_resolved p;
        int pagina = c->v[i].pagina;
        bool primera = !f->hecha[pagina];
        f->hecha[pagina] = true;
        c->r_pagina[i] = c->n_r;
        kv_sin_prisa(l);
        if (f->repe[pagina] && !f->clase) {
            f->clase = calloc((size_t)l->b->xref_cap + 1, 1);
            f->recuadros = calloc((size_t)l->b->xref_cap + 1, sizeof(int));
            if (!f->clase || !f->recuadros) {
                c->mal = true;
                break;
            }
        }
        const bp_val *an = f->repe[pagina] && kv_pagina(l, &l->t, pagina, &p) ? kv_de(l, &l->t, p.page_dict, "Annots") : NULL;
        for (int k = 0; kv_es(an, BP_VAL_ARRAY) && k < an->u.arr.len && !c->mal; k++) {
            const bp_val *ref = an->u.arr.items[k], *w = kv_res(l, &l->t, an->u.arr.items[k]);
            if (!kv_es(ref, BP_VAL_REF) || ref->u.ref.num <= 0 || ref->u.ref.num >= l->b->xref_cap || f->nuevo[ref->u.ref.num] < 0 ||
                !kv_es(w, BP_VAL_DICT) || !bp_val_is_name(kv_de(l, &l->t, w, "Subtype"), "Widget") || es_firma(c, w)) continue;
            const bp_val *padre = bp_dict_get(w, "Parent");
            int campo = bp_dict_get(w, "T") ? ref->u.ref.num : clase_campo(c, padre, 0) == NO_ES_CAMPO ? 0 : padre->u.ref.num;
            bool parte = campo == ref->u.ref.num;
            if (primera && !parte) continue; /* el suyo ya vale */
            recuadro *r = kv_crecer(c->r, c->n_r, &c->cap_r, sizeof(*r));
            if (!r) {
                c->mal = true;
                break;
            }
            c->r = r;
            r[c->n_r++] = (recuadro){f, ref->u.ref.num, campo, numero_nuevo(c), 0, parte};
        }
    }
    if (!c->mal) c->r_pagina[c->n] = c->n_r;
    for (int j = c->n_r - 1; j >= 0 && !c->mal; j--) { /* cada campo, los suyos en orden */
        recuadro *r = &c->r[j];
        if (!r->campo) continue;
        r->sig = r->f->recuadros[r->campo];
        r->f->recuadros[r->campo] = j + 1;
    }
    for (int k = 0; k < c->n_f; k++) memset(c->fs[k].hecha, 0, (size_t)kv_doc_paginas(c->fs[k].l.d));
    c->f = c->fs;
}

/* Las anotaciones de la página `i` de la copia, que sale varias veces: cada una es de una sola página, así que van copias. De
 * una firma, su dibujo. */
static void repetir_anotaciones(copia *c, kv_buf *b, const bp_val *lista, int i, bool primera) {
    static const char *const sin[] = {"P", "Popup", "IRT", "RT", "NM", "StructParent", "Parent", NULL}, *const sin_pagina[] = {"P", "Parent", NULL};
    kv_lector *l = &c->f->l;
    int j = c->r_pagina[i], fin = c->r_pagina[i + 1];
    kv_buf_f(b, "/Annots[");
    for (int k = 0; k < lista->u.arr.len; k++) {
        const bp_val *ref = lista->u.arr.items[k], *an = kv_res(l, &l->t, lista->u.arr.items[k]), *t = kv_de(l, &l->t, an, "Subtype");
        const recuadro *r = j < fin && kv_es(ref, BP_VAL_REF) && ref->u.ref.num == c->r[j].viejo ? &c->r[j++] : NULL;
        bool widget = bp_val_is_name(t, "Widget"), firma = !r && widget && !primera && bp_dict_get(an, "AP") && es_firma(c, an);
        if (!r && primera) {
            if (!kv_es(ref, BP_VAL_REF) ? !kv_es(ref, BP_VAL_DICT) : !pasar(c, ref->u.ref.num)) continue;
            valor(c, b, ref, NULL);
            kv_buf_car(b, ' ');
            continue;
        }
        if (!kv_es(an, BP_VAL_DICT) || (widget && !r && !firma) || bp_val_is_name(t, "Popup")) continue;
        kv_buf a = {0};
        int num = r ? r->num : numero_nuevo(c);
        if (firma) {
            un_dibujo(c, &a, an);
        } else {
            kv_buf_f(&a, "<<");
            c->solo = r && r->parte ? DEL_RECUADRO : ENTERO;
            claves(c, &a, an, primera ? sin_pagina : sin);
            if (r && r->campo) kv_buf_f(&a, "/Parent %d 0 R", pasar(c, r->campo));
            if (r) kv_buf_f(&a, "/P %d 0 R", 3 + i);
            kv_buf_f(&a, ">>");
        }
        if (num) agrupar(c, num, &a);
        free(a.s);
        kv_buf_f(b, "%d 0 R ", num);
    }
    kv_buf_car(b, ']');
}

static bool copiar_pagina(copia *c, int i, int num, int rama) {
    static const char *const heredables[] = {"Resources", "MediaBox", "CropBox"};
    static const char *const sin[] = {"Type", "Parent", "Rotate", "Resources", "MediaBox", "CropBox", "Annots", "B", "StructParents", NULL};
    kv_lector *l = &c->f->l;
    bp_page_resolved p;
    bool primera = !c->f->hecha[c->v[i].pagina];
    c->f->hecha[c->v[i].pagina] = true;
    if (!kv_pagina(l, &l->t, c->v[i].pagina, &p) || !kv_es(p.page_dict, BP_VAL_DICT)) return false;
    kv_buf b = {0};
    kv_buf_f(&b, "<</Type/Page/Parent %d 0 R", rama);
    for (size_t k = 0; k < sizeof(heredables) / sizeof(*heredables); k++) {
        const bp_val *v = heredado(l, p.page_dict, heredables[k]);
        if (!v) continue;
        kv_buf_f(&b, "/%s ", heredables[k]);
        valor(c, &b, v, heredables[k]);
    }
    int giro = ((p.rotate + c->v[i].giro) % 360 + 360) % 360;
    if (giro) kv_buf_f(&b, "/Rotate %d", giro);
    claves(c, &b, p.page_dict, sin);
    const bp_val *sp = bp_dict_get(p.page_dict, "StructParents"), *an = kv_de(l, &l->t, p.page_dict, "Annots");
    if (sp && primera && !sin_estructura(c)) {
        kv_buf_f(&b, "/StructParents ");
        valor(c, &b, sp, NULL);
    }
    if (kv_es(an, BP_VAL_ARRAY) && an->u.arr.len > 0) {
        if (primera && (!c->r_pagina || c->r_pagina[i] == c->r_pagina[i + 1])) {
            kv_buf_f(&b, "/Annots ");
            valor(c, &b, an, "Annots");
        } else {
            repetir_anotaciones(c, &b, an, i, primera);
        }
    }
    kv_buf_f(&b, ">>");
    agrupar(c, num, &b);
    free(b.s);
    return true;
}

/* El árbol: la raíz es el objeto 2 y las páginas van desde el 3. Con muchas, en ramas. */
static bool copiar_paginas(copia *c) {
    int ramas = c->n > RAMA ? (c->n + RAMA - 1) / RAMA : 0, r0 = c->sig;
    kv_buf b = {0};
    for (int i = 0; i < ramas; i++) (void)numero_nuevo(c);
    if (c->mal) return true;
    kv_buf_f(&b, "<</Type/Pages/Count %d/Kids[", c->n);
    for (int i = 0; i < (ramas ? ramas : c->n); i++) kv_buf_f(&b, "%d 0 R ", ramas ? r0 + i : 3 + i);
    kv_buf_f(&b, "]>>");
    agrupar(c, 2, &b);
    for (int i = 0; i < ramas; i++) {
        int de = i * RAMA, a = de + RAMA < c->n ? de + RAMA : c->n;
        kv_buf_f(&b, "<</Type/Pages/Parent 2 0 R/Count %d/Kids[", a - de);
        for (int k = de; k < a; k++) kv_buf_f(&b, "%d 0 R ", 3 + k);
        kv_buf_f(&b, "]>>");
        agrupar(c, r0 + i, &b);
    }
    free(b.s);
    bool bien = true;
    for (int i = 0; i < c->n && bien && !c->mal && !c->disco; i++) {
        c->f = &c->fs[c->v[i].doc];
        kv_sin_prisa(&c->f->l);
        bien = copiar_pagina(c, i, 3 + i, ramas ? r0 + i / RAMA : 2);
    }
    return bien;
}

/* ==================== Lo que apunta a páginas quitadas ==================== */

/* ¿Le queda al campo algún widget? Los que no tienen ninguno pasan. */
static bool campo_vive(copia *c, const bp_val *ref, int hondo) {
    kv_lector *l = &c->f->l;
    int num = kv_num_ref(ref);
    if (num <= 0 || num >= l->b->xref_cap || hondo > HONDO) return true;
    if (c->f->nuevo[num] < 0) return false;
    bp_arena a;
    bp_arena_init(&a, 4096);
    const bp_val *kids = kv_de(l, &a, kv_objeto(l, &a, num), "Kids");
    bool vive = !kv_es(kids, BP_VAL_ARRAY) || kids->u.arr.len == 0;
    for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len; i++) vive |= campo_vive(c, kids->u.arr.items[i], hondo + 1);
    bp_arena_free(&a);
    if (!vive) c->f->nuevo[num] = -1;
    return vive;
}

/* Una firma puesta ya no vale en la copia: pasa su dibujo, pero no el campo, que otros programas taparían con un «firme
 * aquí». Si no tiene dibujo, queda el campo vacío. */
static void apartar_firmas(copia *c, const bp_val *ref, const bp_val *tipo, int hondo) {
    kv_lector *l = &c->f->l;
    int num = kv_num_ref(ref);
    if (num <= 0 || num >= l->b->xref_cap || hondo > HONDO || c->f->nuevo[num] < 0 || c->mal) return;
    if (!c->f->firmas && !(c->f->firmas = calloc((size_t)l->b->xref_cap + 1, 1))) {
        c->mal = true;
        return;
    }
    if (c->f->firmas[num]) return;
    c->f->firmas[num] = VISTO;
    kv_sin_prisa(l);
    bp_arena a;
    bp_arena_init(&a, 4096);
    const bp_val *d = kv_dic(kv_objeto(l, &a, num)), *t = kv_de(l, &a, d, "FT"), *kids = kv_de(l, &a, d, "Kids");
    if (!t) t = tipo;
    int n = kv_es(kids, BP_VAL_ARRAY) ? kids->u.arr.len : 0;
    bool puesta = bp_val_is_name(t, "Sig") && kv_es(kv_de(l, &a, d, "V"), BP_VAL_DICT), dibujo = false;
    if (puesta && n == 0 && bp_dict_get(d, "AP")) c->f->firmas[num] |= SOLO_DIBUJO;
    for (int i = 0; i < n; i++) {
        const bp_val *k = kids->u.arr.items[i];
        int hijo = puesta ? kv_num_ref(k) : 0;
        if (!puesta) apartar_firmas(c, k, t, hondo + 1);
        if (hijo <= 0 || hijo >= l->b->xref_cap || c->f->nuevo[hijo] < 0 || !bp_dict_get(kv_dic(kv_objeto(l, &a, hijo)), "AP")) continue;
        c->f->firmas[hijo] |= SOLO_DIBUJO;
        dibujo = true;
    }
    bp_arena_free(&a);
    if (dibujo) c->f->nuevo[num] = -1;
}

/* Decide qué objetos no pasan: las páginas quitadas, sus anotaciones y los campos que solo estaban en ellas. */
static bool descartar(copia *c) {
    kv_lector *l = &c->f->l;
    int total = kv_doc_paginas(l->d);
    bp_page_resolved p;
    for (int pasada = 0; pasada < 2; pasada++) /* una anotación que esté también en una página que queda se salva */
        for (int i = 0; i < total; i++) {
            kv_sin_prisa(l);
            if (!kv_pagina(l, &l->t, i, &p)) {
                if (c->f->queda[i]) return false;
                continue;
            }
            if (c->f->queda[i] != (pasada == 1)) continue;
            if (pasada == 0 && p.page_obj_num > 0) c->f->nuevo[p.page_obj_num] = -1;
            const bp_val *an = c->f->quita ? kv_de(l, &l->t, p.page_dict, "Annots") : NULL;
            for (int k = 0; kv_es(an, BP_VAL_ARRAY) && k < an->u.arr.len; k++) {
                const bp_val *r = an->u.arr.items[k];
                if (kv_es(r, BP_VAL_REF) && r->u.ref.num > 0 && r->u.ref.num < l->b->xref_cap) c->f->nuevo[r->u.ref.num] = pasada - 1;
            }
        }
    for (int i = c->n - 1; i >= 0; i--) { /* los enlaces van a la primera de las repetidas */
        if (&c->fs[c->v[i].doc] != c->f) continue;
        kv_sin_prisa(l);
        if (kv_pagina(l, &l->t, c->v[i].pagina, &p) && p.page_obj_num > 0) c->f->nuevo[p.page_obj_num] = 3 + i;
    }
    const bp_val *f = kv_de(l, &l->a, kv_de(l, &l->a, l->catalogo, "AcroForm"), "Fields");
    for (int i = 0; kv_es(f, BP_VAL_ARRAY) && i < f->u.arr.len; i++) {
        if (c->f->quita) (void)campo_vive(c, f->u.arr.items[i], 0);
        apartar_firmas(c, f->u.arr.items[i], NULL, 0);
    }
    return true;
}

/* ¿Lleva a algún sitio de la copia? `dic`: con /Dest o /A. Lo que no es ir a una página pasa. */
static bool lleva(copia *c, const bp_val *dic) {
    kv_lector *l = &c->f->l;
    int pagina = kv_accion_pagina(l, &l->t, dic);
    if (pagina >= 0) return c->f->queda[pagina];
    const bp_val *a = kv_de(l, &l->t, dic, "A");
    return a && !bp_val_is_name(kv_de(l, &l->t, a, "S"), "GoTo");
}

typedef struct entrada { fuente *f; int viejo, padre, num, primera, ultima, antes, despues, dentro; bool abierta, propia, vive; } entrada;

static void leer_indice(copia *c, entrada **lista, int *cuantas, int *cap) {
    kv_lector *l = &c->f->l;
    const bp_val *v = bp_dict_get(kv_dic(kv_de(l, &l->a, l->catalogo, "Outlines")), "First");
    int tope = l->b->xref_cap, obj = kv_num_ref(v), padre = 0;
    uint8_t *visto = calloc((size_t)tope / 8 + 1, 1);
    int *pila = NULL, np = 0, cap_p = 0; /* parejas: objeto y padre */
    if (!visto) c->mal = true;
    while (!c->mal) {
        if (obj <= 0 || obj >= tope || (visto[obj >> 3] >> (obj & 7) & 1)) {
            if (np == 0) break;
            padre = pila[--np];
            obj = pila[--np];
            continue;
        }
        visto[obj >> 3] |= (uint8_t)(1u << (obj & 7));
        kv_sin_prisa(l);
        const bp_val *d = kv_dic(kv_objeto(l, &l->t, obj));
        entrada *w = kv_crecer(*lista, *cuantas, cap, sizeof(entrada));
        int *q = kv_crecer(pila, np + 1, &cap_p, sizeof(int));
        if (w) *lista = w;
        if (q) pila = q;
        if (!w || !q) {
            c->mal = true;
            break;
        }
        bool propia = d && lleva(c, d);
        w[*cuantas] = (entrada){.f = c->f, .viejo = obj, .padre = padre, .propia = propia, .vive = propia,
                         .abierta = bp_val_int(kv_de(l, &l->t, d, "Count"), 0) > 0};
        obj = 0;
        const bp_val *sigue = bp_dict_get(d, "Next"), *baja = bp_dict_get(d, "First");
        if (kv_es(sigue, BP_VAL_REF)) {
            pila[np++] = sigue->u.ref.num;
            pila[np++] = padre;
        }
        if (kv_es(baja, BP_VAL_REF)) {
            obj = baja->u.ref.num;
            padre = *cuantas;
        }
        (*cuantas)++;
    }
    free(pila);
    free(visto);
}

/* El índice de todos, uno detrás de otro, sin las entradas que llevaban a páginas quitadas, salvo las que tienen debajo
 * alguna que queda. Devuelve su número, o 0 si no queda nada. */
static int copiar_indice(copia *c) {
    static const char *const sin[] = {"First", "Last", "Next", "Prev", "Parent", "Count", "SE", NULL};
    static const char *const ni_destino[] = {"First", "Last", "Next", "Prev", "Parent", "Count", "SE", "Dest", "A", NULL};
    entrada *e = calloc(1, sizeof(*e)); /* la 0 es la raíz */
    int n = 1, cap = 1, num = 0;
    if (!e) c->mal = true;
    for (int k = 0; k < c->n_f && !c->mal; k++) {
        c->f = &c->fs[k];
        leer_indice(c, &e, &n, &cap);
    }
    for (int i = n - 1; i > 0 && !c->mal; i--) e[e[i].padre].vive |= e[i].vive; /* los hijos van detrás de su padre */
    if (!c->mal && e[0].vive) {
        for (int i = 0; i < n && !c->mal; i++) {
            if (!e[i].vive) continue;
            e[i].num = numero_nuevo(c);
            if (i == 0) continue;
            entrada *p = &e[e[i].padre];
            e[i].antes = p->ultima;
            if (p->ultima) e[p->ultima].despues = i;
            else p->primera = i;
            p->ultima = i;
        }
        for (int i = n - 1; i > 0; i--) /* cuántas se verían debajo */
            if (e[i].vive) e[e[i].padre].dentro += 1 + (e[i].abierta ? e[i].dentro : 0);
        num = e[0].num;
        for (int i = 0; i < n && !c->mal && !c->disco; i++) {
            if (!e[i].vive) continue;
            c->f = i ? e[i].f : c->fs;
            kv_lector *l = &c->f->l;
            kv_sin_prisa(l);
            kv_buf b = {0};
            kv_buf_f(&b, "<<");
            if (i) {
                const bp_val *d = kv_dic(kv_objeto(l, &l->t, e[i].viejo));
                if (d) claves(c, &b, d, e[i].propia ? sin : ni_destino);
                kv_buf_f(&b, "/Parent %d 0 R", e[e[i].padre].num);
                if (e[i].antes) kv_buf_f(&b, "/Prev %d 0 R", e[e[i].antes].num);
                if (e[i].despues) kv_buf_f(&b, "/Next %d 0 R", e[e[i].despues].num);
            } else {
                kv_buf_f(&b, "/Type/Outlines");
            }
            if (e[i].primera)
                kv_buf_f(&b, "/First %d 0 R/Last %d 0 R/Count %d", e[e[i].primera].num, e[e[i].ultima].num, i && !e[i].abierta ? -e[i].dentro : e[i].dentro);
            kv_buf_f(&b, ">>");
            agrupar(c, e[i].num, &b);
            free(b.s);
        }
    }
    free(e);
    return num;
}

typedef struct nombres { copia *c; kv_buf b; } nombres;

/* ¿Es un destino a una página que queda? */
static bool destino_vive(copia *c, bp_arena *ar, const bp_val *v) {
    kv_lector *l = &c->f->l;
    v = kv_res(l, ar, v);
    if (kv_es(v, BP_VAL_DICT)) v = kv_de(l, ar, v, "D");
    const bp_val *p = kv_es(v, BP_VAL_ARRAY) && v->u.arr.len > 0 ? v->u.arr.items[0] : NULL;
    return kv_es(p, BP_VAL_REF) && p->u.ref.num > 0 && p->u.ref.num < l->b->xref_cap && c->f->nuevo[p->u.ref.num] > 0;
}

static void un_nombre(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *v) {
    nombres *x = ctx;
    l->gastado = 0;
    if (!kv_es(clave, BP_VAL_STR) || !destino_vive(x->c, ar, v)) return;
    kv_esc_valor(&x->b, clave);
    valor(x->c, &x->b, v, NULL);
}

typedef struct adjunto { char *clave; size_t n; kv_buf v; } adjunto;
typedef struct adjuntos { copia *c; adjunto *v; int n, cap; } adjuntos;

static void un_adjunto(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *v) {
    (void)ar;
    adjuntos *x = ctx;
    l->gastado = 0;
    adjunto *w = kv_es(clave, BP_VAL_STR) ? kv_crecer(x->v, x->n, &x->cap, sizeof(*w)) : NULL;
    if (!w) {
        x->c->mal |= kv_es(clave, BP_VAL_STR);
        return;
    }
    x->v = w;
    w += x->n++;
    *w = (adjunto){malloc(clave->u.str.len + 1), clave->u.str.len, {0}};
    if (w->clave) memcpy(w->clave, clave->u.str.s, w->n);
    else x->c->mal = true;
    valor(x->c, &w->v, v, NULL);
}

static int cmp_adjunto(const void *a, const void *b) {
    const adjunto *x = a, *y = b;
    int r = memcmp(x->clave, y->clave, x->n < y->n ? x->n : y->n);
    return r ? r : (x->n > y->n) - (x->n < y->n);
}

/* Los de todos en una sola lista ordenada. Dos con la misma clave no pueden estar; el nombre que se ve va aparte. */
static void unir_adjuntos(copia *c, kv_buf *b) {
    adjuntos x = {.c = c};
    for (int k = 0; k < c->n_f; k++) {
        kv_lector *l = &c->fs[k].l;
        c->f = &c->fs[k];
        kv_sin_prisa(l);
        const bp_val *raiz = kv_de(l, &l->a, kv_de(l, &l->a, l->catalogo, "Names"), "EmbeddedFiles");
        if (kv_dic(raiz)) kv_arbol(l, raiz, "Names", un_adjunto, &x);
    }
    c->f = c->fs;
    bool repetidas = x.n > 1;
    for (int vuelta = 0; repetidas && !c->mal && vuelta < 8; vuelta++) {
        qsort(x.v, (size_t)x.n, sizeof(adjunto), cmp_adjunto);
        repetidas = false;
        for (int i = x.n - 1, extra = 0; i > 0 && !c->mal; i--) {
            if (cmp_adjunto(&x.v[i], &x.v[i - 1]) != 0) continue;
            char *p = realloc(x.v[i].clave, x.v[i].n + 16);
            if (!p) {
                c->mal = true;
                break;
            }
            x.v[i].clave = p;
            x.v[i].n += (size_t)snprintf(p + x.v[i].n, 16, "-%d", ++extra + 1);
            repetidas = true;
        }
    }
    if (x.n && !c->mal) {
        kv_buf_f(b, "/EmbeddedFiles<</Names[");
        for (int i = 0; i < x.n; i++) {
            kv_esc_hex(b, x.v[i].clave, x.v[i].n);
            kv_buf_mas(b, x.v[i].v.s, x.v[i].v.n);
            b->mal |= x.v[i].v.mal;
            kv_buf_car(b, ' ');
        }
        kv_buf_f(b, "]>>");
    }
    for (int i = 0; i < x.n; i++) {
        free(x.v[i].clave);
        free(x.v[i].v.s);
    }
    free(x.v);
}

/* Los nombres siguen en orden, y con una sola hoja no hacen falta /Limits. */
static void copiar_nombres(copia *c, kv_buf *b) {
    static const char *const sin[] = {"Dests", NULL}, *const ni_adjuntos[] = {"Dests", "EmbeddedFiles", NULL};
    kv_lector *l = &c->f->l;
    const bp_val *n = kv_dic(kv_de(l, &l->a, l->catalogo, "Names")), *d = n ? kv_dic(kv_de(l, &l->a, n, "Dests")) : NULL;
    kv_buf unidos = {0};
    if (c->n_f > 1) unir_adjuntos(c, &unidos);
    b->mal |= unidos.mal;
    if (n || unidos.n) {
        nombres x = {c, {0}};
        if (d) kv_arbol(l, d, "Names", un_nombre, &x);
        kv_buf_f(b, "/Names<<");
        if (n) claves(c, b, n, c->n_f > 1 ? ni_adjuntos : sin);
        if (unidos.n) kv_buf_mas(b, unidos.s, unidos.n);
        if (x.b.n) {
            kv_buf_f(b, "/Dests<</Names[");
            kv_buf_mas(b, x.b.s, x.b.n);
            kv_buf_f(b, "]>>");
        }
        kv_buf_f(b, ">>");
        b->mal |= x.b.mal;
        free(x.b.s);
    }
    free(unidos.s);
    d = kv_dic(kv_de(l, &l->a, l->catalogo, "Dests")); /* los de PDF 1.1 */
    if (!d) return;
    kv_buf_f(b, "/Dests<<");
    for (int i = 0; i < d->u.dict.len; i++) {
        kv_sin_prisa(l);
        if (!destino_vive(c, &l->t, d->u.dict.kvs[i].val)) continue;
        kv_esc_nombre(b, d->u.dict.kvs[i].key);
        kv_buf_car(b, ' ');
        valor(c, b, d->u.dict.kvs[i].val, NULL);
    }
    kv_buf_f(b, ">>");
}

/* Cada página conserva su etiqueta: se empieza una serie donde la anterior no sigue sola. */
static void copiar_etiquetas(copia *c, kv_buf *b) {
    kv_rotulo a = {0}, e;
    bool hay = false;
    for (int i = 0; i < c->n; i++) {
        if (!kv_rotulo_de(c->fs[c->v[i].doc].l.d, c->v[i].pagina, &e)) e = (kv_rotulo){'D', c->v[i].pagina + 1, NULL};
        bool sigue = i > 0 && e.estilo == a.estilo && e.numero == a.numero + 1 && strcmp(e.prefijo ? e.prefijo : "", a.prefijo ? a.prefijo : "") == 0;
        a = e;
        if (sigue) continue;
        if (!hay) kv_buf_f(b, "/PageLabels<</Nums[");
        hay = true;
        kv_buf_f(b, "%d<<", i);
        if (e.estilo) kv_buf_f(b, "/S/%c", e.estilo);
        if (e.numero != 1) kv_buf_f(b, "/St %lld", (long long)e.numero);
        if (e.prefijo && *e.prefijo) {
            kv_buf_f(b, "/P");
            kv_esc_texto(b, e.prefijo);
        }
        kv_buf_f(b, ">>");
    }
    if (hay) kv_buf_f(b, "]>>");
}

/* ==================== El documento ==================== */

/* Lista que se escribe a trozos: `antes` y `]` solo si tiene algo. */
static void lista(kv_buf *b, const char *antes, kv_buf *v) {
    if (v->n) {
        kv_buf_f(b, "/%s[", antes);
        kv_buf_mas(b, v->s, v->n);
        kv_buf_car(b, ']');
    }
    b->mal |= v->mal;
    free(v->s);
}

static void elementos(copia *c, kv_buf *b, const bp_val *v) {
    for (int i = 0; kv_es(v, BP_VAL_ARRAY) && i < v->u.arr.len; i++) {
        valor(c, b, v->u.arr.items[i], NULL);
        kv_buf_car(b, ' ');
    }
}

/* Todas las capas de todos, encendidas o apagadas como estaban. */
static void unir_capas(copia *c, kv_buf *b) {
    static const char *const otras[] = {"Order", "RBGroups", "Locked", "AS"};
    kv_buf ocgs = {0}, off = {0}, v[4] = {{0}};
    for (int k = 0; k < c->n_f; k++) {
        c->f = &c->fs[k];
        kv_lector *l = &c->f->l;
        kv_sin_prisa(l);
        const bp_val *oc = kv_de(l, &l->a, l->catalogo, "OCProperties"), *d = kv_de(l, &l->a, oc, "D"), *g = kv_de(l, &l->a, oc, "OCGs");
        if (!kv_es(g, BP_VAL_ARRAY)) continue;
        uint8_t *apagada = calloc((size_t)l->b->xref_cap + 1, 1);
        if (!apagada) c->mal = true;
        bool todas = bp_val_is_name(kv_de(l, &l->a, d, "BaseState"), "OFF");
        for (int j = 0; j < 2 && apagada; j++) {
            const bp_val *x = kv_de(l, &l->a, d, j ? "OFF" : "ON");
            for (int i = 0; kv_es(x, BP_VAL_ARRAY) && i < x->u.arr.len; i++) {
                const bp_val *r = x->u.arr.items[i];
                if (kv_es(r, BP_VAL_REF) && r->u.ref.num > 0 && r->u.ref.num < l->b->xref_cap) apagada[r->u.ref.num] = j ? 1 : 2;
            }
        }
        for (int i = 0; i < g->u.arr.len && apagada; i++) {
            const bp_val *r = g->u.arr.items[i];
            if (!kv_es(r, BP_VAL_REF) || r->u.ref.num <= 0 || r->u.ref.num >= l->b->xref_cap) continue;
            valor(c, &ocgs, r, NULL);
            kv_buf_car(&ocgs, ' ');
            if (apagada[r->u.ref.num] != 1 && (apagada[r->u.ref.num] == 2 || !todas)) continue;
            valor(c, &off, r, NULL);
            kv_buf_car(&off, ' ');
        }
        free(apagada);
        for (int j = 0; j < 4; j++) {
            const bp_val *x = kv_de(l, &l->a, d, otras[j]);
            elementos(c, &v[j], j == 0 && !x ? g : x);
        }
    }
    c->f = c->fs;
    if (ocgs.n) {
        kv_buf_f(b, "/OCProperties<<");
        lista(b, "OCGs", &ocgs);
        kv_buf_f(b, "/D<<");
        lista(b, "OFF", &off);
        for (int j = 0; j < 4; j++) lista(b, otras[j], &v[j]);
        kv_buf_f(b, ">>>>");
    }
}

static bool cogido(const char *const *v, int n, const char *s) {
    for (int i = 0; i < n; i++)
        if (strcmp(v[i], s) == 0) return true;
    return false;
}

/* Un campo de los que no son del principal: con su letra, si la tomaba del formulario, y otro nombre si está cogido. */
static void otro_campo(copia *c, int num, const bp_val *form, const char *nombre) {
    static const char *const sin[] = {"T", NULL}, *const nada[] = {NULL}, *const heredan[] = {"DA", "Q"};
    kv_lector *l = &c->f->l;
    kv_buf b = {0};
    const bp_val *d = kv_dic(kv_objeto(l, &l->t, num));
    if (!d) return;
    kv_buf_f(&b, "<<");
    claves_campo(c, &b, num, d, nombre ? sin : nada);
    if (nombre) {
        kv_buf_f(&b, "/T");
        kv_esc_texto(&b, nombre);
    }
    for (int i = 0; i < 2; i++) {
        const bp_val *v = bp_dict_get(d, heredan[i]) ? NULL : kv_de(l, &l->a, form, heredan[i]);
        if (!v) continue;
        kv_buf_f(&b, "/%s ", heredan[i]);
        valor(c, &b, v, NULL);
    }
    kv_buf_f(&b, ">>");
    int nuevo = numero_nuevo(c);
    if (nuevo) {
        c->f->nuevo[num] = nuevo;
        agrupar(c, nuevo, &b);
    }
    free(b.s);
}

/* El formulario, sin XFA (otra descripción del documento entero, que volvería a enseñar lo quitado) ni marcas de firma.
 * Antes que las páginas: los campos que cambian tienen que salir primero de aquí. */
static void copiar_formulario(copia *c) {
    static const char *const sin[] = {"Fields", "CO", "XFA", "SigFlags", "NeedAppearances", "DR", NULL}, *const sin_letras[] = {"Font", NULL};
    kv_buf campos = {0}, orden = {0}, resto = {0}, letras = {0}, *b = &c->formulario;
    const char **vistos = NULL, **usadas = NULL;
    int n = 0, cap = 0, n_letras = 0, cap_letras = 0;
    bool primero = true, dibujar = false;
    for (int k = 0; k < c->n_f && !c->mal; k++) {
        c->f = &c->fs[k];
        kv_lector *l = &c->f->l;
        kv_sin_prisa(l);
        const bp_val *form = kv_dic(kv_de(l, &l->a, l->catalogo, "AcroForm")), *f = kv_de(l, &l->a, form, "Fields");
        if (!form) continue;
        for (int i = 0, antes = n; kv_es(f, BP_VAL_ARRAY) && i < f->u.arr.len && !c->mal; i++) {
            const bp_val *r = f->u.arr.items[i];
            int num = kv_num_ref(r);
            if (num > 0 && (num >= l->b->xref_cap || c->f->nuevo[num] < 0 || (c->f->firmas && (c->f->firmas[num] & SOLO_DIBUJO)))) continue;
            if (c->n_f > 1 && num > 0 && c->f->nuevo[num] == 0) {
                kv_sin_prisa(l);
                char *t = kv_texto_de(l, &l->t, kv_dic(kv_objeto(l, &l->t, num)), "T", KV_LINEA), *otro = NULL;
                for (int j = 2; t && cogido(vistos, antes, otro ? otro : t); j++) {
                    free(otro);
                    size_t largo = strlen(t) + 16;
                    if (!(otro = malloc(largo))) break;
                    snprintf(otro, largo, "%s (%d)", t, j);
                }
                if (k > 0) otro_campo(c, num, form, otro);
                const char **w = t ? kv_crecer(vistos, n, &cap, sizeof(*w)) : NULL;
                if (w) {
                    vistos = w;
                    w[n++] = otro ? otro : t;
                    if (otro) free(t);
                } else {
                    free(t);
                    free(otro);
                }
            }
            valor(c, &campos, r, NULL);
            kv_buf_car(&campos, ' ');
        }
        const bp_val *co = kv_de(l, &l->a, form, "CO"), *dr = kv_dic(kv_de(l, &l->a, form, "DR")), *lt = kv_dic(kv_de(l, &l->a, dr, "Font")),
                     *na = kv_de(l, &l->a, form, "NeedAppearances");
        for (int i = 0; kv_es(co, BP_VAL_ARRAY) && i < co->u.arr.len; i++) {
            int num = kv_es(co->u.arr.items[i], BP_VAL_REF) ? pasar_campo(c, co->u.arr.items[i]->u.ref.num) : 0;
            if (num) kv_buf_f(&orden, "%d 0 R ", num);
        }
        dibujar |= kv_es(na, BP_VAL_BOOL) && na->u.b;
        if (primero) {
            claves(c, &resto, form, sin);
            kv_buf_f(&resto, "/DR<<");
            if (dr) claves(c, &resto, dr, sin_letras);
        }
        primero = false;
        for (int i = 0; lt && i < lt->u.dict.len; i++) {
            const char *nombre = lt->u.dict.kvs[i].key;
            if (cogido(usadas, n_letras, nombre)) continue;
            const char **w = kv_crecer(usadas, n_letras, &cap_letras, sizeof(*w));
            if (!w) {
                c->mal = true;
                break;
            }
            usadas = w;
            w[n_letras++] = nombre;
            kv_esc_nombre(&letras, nombre);
            kv_buf_car(&letras, ' ');
            valor(c, &letras, lt->u.dict.kvs[i].val, NULL);
        }
    }
    c->f = c->fs;
    if (!primero) {
        kv_buf_f(b, "/AcroForm<</Fields[");
        kv_buf_mas(b, campos.s, campos.n);
        kv_buf_car(b, ']');
        lista(b, "CO", &orden);
        if (dibujar) kv_buf_f(b, "/NeedAppearances true");
        kv_buf_mas(b, resto.s, resto.n);
        kv_buf_f(b, "/Font<<");
        kv_buf_mas(b, letras.s, letras.n);
        kv_buf_f(b, ">>>>>>");
    }
    b->mal |= campos.mal || resto.mal || letras.mal;
    free(campos.s);
    free(resto.s);
    free(letras.s);
    for (int i = 0; i < n; i++) free((void *)(uintptr_t)vistos[i]);
    free(vistos);
    free(usadas);
}

static void copiar_catalogo(copia *c, bool etiquetas) {
    /* /Perms y /DSS son de las firmas; /Threads va por las páginas */
    const char *sin[24] = {"Type", "Pages", "PageLabels", "Perms", "DSS", "Threads", "AcroForm", "NeedsRendering"};
    int n = 8;
    bool varios = c->n_f > 1, poda = varios || c->fs[0].quita;
    if (c->fs[0].quita) {
        sin[n++] = "StructTreeRoot";
        sin[n++] = "MarkInfo";
    }
    if (poda) {
        sin[n++] = "Outlines";
        sin[n++] = "Names";
        sin[n++] = "Dests";
        sin[n++] = "OpenAction";
    }
    if (varios) sin[n++] = "OCProperties";
    c->f = c->fs;
    kv_lector *l = &c->f->l;
    kv_buf b = {0};
    kv_buf_f(&b, "<</Type/Catalog/Pages 2 0 R");
    claves(c, &b, l->catalogo, sin);
    if (etiquetas) copiar_etiquetas(c, &b);
    kv_buf_mas(&b, c->formulario.s, c->formulario.n);
    b.mal |= c->formulario.mal;
    if (varios) unir_capas(c, &b);
    if (poda) {
        int indice = copiar_indice(c);
        c->f = c->fs;
        if (indice) kv_buf_f(&b, "/Outlines %d 0 R", indice);
        copiar_nombres(c, &b);
        kv_sin_prisa(l);
        const bp_val *abre = bp_dict_get(l->catalogo, "OpenAction"), *a = kv_res(l, &l->t, abre);
        bool va = kv_es(a, BP_VAL_DICT) ? !bp_val_is_name(kv_de(l, &l->t, a, "S"), "GoTo") || destino_vive(c, &l->t, a)
                                        : abre && destino_vive(c, &l->t, abre);
        if (va) {
            kv_buf_f(&b, "/OpenAction ");
            valor(c, &b, abre, NULL);
        }
    }
    kv_buf_f(&b, ">>");
    agrupar(c, 1, &b);
    free(b.s);
}

static void escribir_tabla(copia *c, int info, const kv_buf *cifrado, const kv_buf *id) {
    kv_buf k = {0}, t = {0};
    int num = numero_nuevo(c);
    if (c->mal) return;
    uint64_t aqui = c->pos + c->s.n;
    int ancho = aqui <= UINT32_MAX ? 4 : 8;
    c->x[num].pos = aqui;
    for (int i = 0; i < c->sig; i++) {
        const sitio *x = &c->x[i];
        uint64_t p = x->stm ? (uint64_t)x->stm : x->pos;
        uint8_t e[11] = {(uint8_t)(x->stm ? 2 : x->pos ? 1 : 0)};
        for (int j = 0; j < ancho; j++) e[1 + j] = (uint8_t)(p >> (8 * (ancho - 1 - j)));
        e[1 + ancho] = (uint8_t)(x->orden >> 8);
        e[2 + ancho] = (uint8_t)x->orden;
        kv_buf_mas(&t, e, (size_t)ancho + 3);
    }
    kv_buf_f(&k, "/Type/XRef/Size %d/W[1 %d 2]/Root 1 0 R", c->sig, ancho);
    if (info) kv_buf_f(&k, "/Info %d 0 R", info);
    if (cifrado->n) {
        kv_buf_f(&k, "/Encrypt ");
        kv_buf_mas(&k, cifrado->s, cifrado->n);
    }
    uint64_t h[2] = {14695981039346656037u ^ aqui, 1099511628211u ^ (uint64_t)time(NULL)};
    for (size_t i = 0; i < t.n; i++) h[i & 1] = (h[i & 1] ^ (uint8_t)t.s[i]) * 1099511628211u;
    char este[40];
    snprintf(este, sizeof(este), "<%016llX%016llX>", (unsigned long long)h[0], (unsigned long long)h[1]);
    kv_buf_f(&k, "/ID[");
    if (id->n) kv_buf_mas(&k, id->s, id->n);
    else kv_buf_f(&k, "%s", este);
    kv_buf_f(&k, "%s]", este);
    comprimido(c, num, &k, &t, NULL, false);
    kv_buf_f(&c->s, "startxref\n%llu\n%%%%EOF\n", (unsigned long long)aqui);
    free(k.s);
    free(t.s);
}

typedef struct encargo { copia *c; const kv_buf *cifrado, *id; bool etiquetas, raro; } encargo;

static bool escribir_copia(void *ctx, int fd) {
    encargo *q = ctx;
    copia *c = q->c;
    c->fd = fd;
    kv_buf_f(&c->s, "%%PDF-1.7\n%%\xE2\xE3\xCF\xD3\n");
    for (int i = 0; i < c->n + 3 && !c->mal; i++) (void)numero_nuevo(c); /* el 0, el catálogo, la raíz y las páginas */
    if (!c->mal) apartar_recuadros(c);
    if (c->mal) return false;
    copiar_formulario(c);
    if (!c->mal && !copiar_paginas(c)) q->raro = true;
    if (!c->mal && !q->raro) copiar_catalogo(c, q->etiquetas);
    c->f = c->fs;
    int info = c->mal || q->raro ? 0 : pasar(c, kv_num_info(&c->f->l));
    while (c->de < c->hasta && !c->mal && !c->disco && !q->raro) {
        struct pendiente p = c->cola[c->de++];
        c->f = p.f;
        kv_sin_prisa(&c->f->l);
        copiar_objeto(c, p.num);
    }
    if (!c->mal && !q->raro) cerrar_grupo(c);
    if (!c->mal && !q->raro) escribir_tabla(c, info, q->cifrado, q->id);
    vaciar(c);
    for (int i = 0; i < c->n_f; i++) c->disco |= c->fs[i].l.d->fd >= 0 && !kv_archivo_quieto(c->fs[i].l.d, c->fs[i].toque);
    for (int i = 0; i < c->n_f; i++) c->mal |= kv_lectura_falta(c->fs[i].l.d); /* se perdería lo que no se ha podido leer */
    return !c->mal && !c->disco && !q->raro;
}

/* ¿Hay una firma puesta en este campo o debajo? */
static bool firmado(kv_lector *l, const bp_val *ref, const bp_val *tipo, int hondo) {
    int num = kv_num_ref(ref);
    if (num <= 0 || hondo > HONDO || !kv_paso(l)) return false;
    bp_arena a;
    bp_arena_init(&a, 4096);
    const bp_val *d = kv_dic(kv_objeto(l, &a, num)), *t = kv_de(l, &a, d, "FT"), *kids = kv_de(l, &a, d, "Kids");
    if (!t) t = tipo;
    bool si = bp_val_is_name(t, "Sig") && kv_es(kv_de(l, &a, d, "V"), BP_VAL_DICT);
    for (int i = 0; !si && kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len; i++) si = firmado(l, kids->u.arr.items[i], t, hondo + 1);
    bp_arena_free(&a);
    return si;
}

int kv_doc_rasgos(kv_doc *d) {
    kv_lector l;
    if (!d || !kv_lector_abrir(&l, d)) return 0;
    const bp_val *f = kv_de(&l, &l.a, kv_de(&l, &l.a, l.catalogo, "AcroForm"), "Fields");
    int r = kv_es(kv_de(&l, &l.a, l.catalogo, "StructTreeRoot"), BP_VAL_DICT) ? KV_DOC_ETIQUETADO : 0;
    if (d->conservar_cifrado || l.b->cifra_tr) r |= KV_DOC_PROTEGIDO;
    const bp_val *nr = kv_de(&l, &l.a, l.catalogo, "NeedsRendering");
    if (kv_es(nr, BP_VAL_BOOL) && nr->u.b && kv_de(&l, &l.a, kv_de(&l, &l.a, l.catalogo, "AcroForm"), "XFA")) r |= KV_DOC_XFA;
    for (int i = 0; kv_es(f, BP_VAL_ARRAY) && i < f->u.arr.len && !(r & KV_DOC_FIRMADO); i++)
        if (firmado(&l, f->u.arr.items[i], NULL, 0)) r |= KV_DOC_FIRMADO;
    kv_lector_cerrar(&l);
    return r;
}

static kv_err preparar(fuente *f, bool *etiquetas) {
    size_t total = (size_t)kv_doc_paginas(f->l.d);
    f->queda = calloc(total, 1);
    f->hecha = calloc(total, 1);
    f->repe = calloc(total, 1);
    f->nuevo = calloc((size_t)f->l.b->xref_cap + 1, sizeof(int));
    if (!f->queda || !f->hecha || !f->repe || !f->nuevo) return KV_E_MEMORIA;
    if (!f->l.catalogo) return KV_E_FORMATO;
    *etiquetas |= bp_dict_get(f->l.catalogo, "PageLabels") != NULL;
    return KV_OK;
}

/* `*tocados`: por documento, si alguien lo ha cambiado mientras tanto. */
static kv_err unir(kv_doc *const *docs, int n_docs, const kv_unida *v, int n, const char *ruta, int fd, bool *tocados) {
    fuente *fs = calloc((size_t)n_docs, sizeof(*fs));
    if (!fs) return KV_E_MEMORIA;
    for (int i = 0; i < n_docs; i++) fs[i].toque = kv_archivo_asentado(docs[i]);
    copia c = {.fs = fs, .f = fs, .n_f = n_docs, .v = v, .n = n};
    kv_buf cifrado = {0}, id = {0};
    encargo q = {&c, &cifrado, &id, false, false};
    kv_err err = KV_OK;
    /* deja leídas las etiquetas, que tienen su propio cerrojo; los de lectura, siempre en el mismo orden */
    for (int i = 0; i < n_docs; i++) free(kv_doc_etiqueta(docs[i], 0));
    for (int hechos = 0; hechos < n_docs && err == KV_OK; hechos++) {
        int k = -1;
        for (int i = 0; i < n_docs; i++)
            if (!fs[i].abierta && (k < 0 || (uintptr_t)docs[i] < (uintptr_t)docs[k])) k = i;
        if (!(fs[k].abierta = kv_lector_abrir(&fs[k].l, docs[k]))) err = KV_E_FORMATO;
        else err = preparar(&fs[k], &q.etiquetas);
    }
    if (err == KV_OK) err = kv_proteccion(&fs[0].l, &c.llave, &cifrado, &id);
    if (err == KV_OK) {
        size_t p = 0;
        c.protegido = cifrado.n > 0;
        if (c.protegido) c.cifrado = bp_parse_obj_at(NULL, &fs[0].l.a, (const uint8_t *)cifrado.s, cifrado.n, &p);
        for (int i = 0; i < n; i++) fs[v[i].doc].queda[v[i].pagina] = true;
        for (int k = 0; k < n_docs && err == KV_OK; k++) {
            c.f = &fs[k];
            for (int i = 0; i < kv_doc_paginas(docs[k]); i++) c.f->quita |= !c.f->queda[i];
            if (!descartar(&c)) err = KV_E_FORMATO;
        }
    }
    if (err == KV_OK) err = kv_fichero_nuevo(docs[0], ruta, fd, escribir_copia, &q);
    if (err == KV_E_FICHERO && (c.mal || cifrado.mal || id.mal)) err = KV_E_MEMORIA;
    else if (err == KV_E_FICHERO && q.raro) err = KV_E_FORMATO;
    for (int i = 0; i < n_docs; i++) tocados[i] = err != KV_OK && docs[i]->fd >= 0 && !kv_archivo_quieto(docs[i], fs[i].toque);
    for (int i = 0; i < n_docs; i++)
        if (tocados[i]) err = KV_E_CAMBIADO; /* y no por el destino */
    for (int k = 0; k < n_docs; k++) {
        free(fs[k].queda);
        free(fs[k].hecha);
        free(fs[k].repe);
        free(fs[k].nuevo);
        free(fs[k].recuadros);
        free(fs[k].clase);
        free(fs[k].firmas);
        if (fs[k].abierta) kv_lector_cerrar(&fs[k].l);
        if (err == KV_E_CAMBIADO) kv_doc_soltar_memoria(docs[k]); /* para otra vez: el motor puede recordar ceros */
    }
    free(fs);
    free(c.cola);
    free(c.r);
    free(c.r_pagina);
    free(c.x);
    free(c.grupo.s);
    free(c.indice.s);
    free(c.formulario.s);
    free(c.s.s);
    free(cifrado.s);
    free(id.s);
    return err;
}

kv_err kv_doc_unir(kv_doc *const *docs, int n_docs, const kv_unida *v, int n, const char *ruta, int fd) {
    enum { MAX_DOCS = 1024 };
    if (!docs || n_docs <= 0 || n_docs > MAX_DOCS || !v || n <= 0 || n > 1 << 20 || (!ruta && fd < 0)) return KV_E_ARGUMENTO;
    for (int i = 0; i < n_docs; i++) {
        if (!docs[i] || (!ruta && kv_es_original(docs[i], fd))) return KV_E_ARGUMENTO;
        for (int k = 0; k < i; k++)
            if (docs[k] == docs[i]) return KV_E_ARGUMENTO;
    }
    for (int i = 0; i < n; i++)
        if (v[i].doc < 0 || v[i].doc >= n_docs || v[i].pagina < 0 || v[i].pagina >= kv_doc_paginas(docs[v[i].doc]) || v[i].giro % 90 != 0)
            return KV_E_ARGUMENTO;
    kv_doc **de = calloc((size_t)n_docs, sizeof(kv_doc *)), **otro = calloc((size_t)n_docs, sizeof(kv_doc *));
    bool *tocados = calloc((size_t)n_docs, sizeof(bool));
    kv_err err = de && otro && tocados ? KV_OK : KV_E_MEMORIA;
    for (int i = 0; i < n_docs && err == KV_OK; i++) {
        err = kv_de_la_foto(docs[i], &otro[i]);
        de[i] = otro[i] ? otro[i] : docs[i];
    }
    off_t desde = ruta ? 0 : lseek(fd, 0, SEEK_CUR);
    if (err == KV_OK) err = unir(de, n_docs, v, n, ruta, fd, tocados);
    if (err == KV_E_CAMBIADO && tocados && (ruta || (desde >= 0 && ftruncate(fd, desde) == 0 && lseek(fd, desde, SEEK_SET) == desde))) {
        bool todos = true, alguno = false; /* una vez más, sin lo que se leyó de los que han cambiado */
        for (int i = 0; i < n_docs && todos; i++) {
            if (!tocados[i]) continue;
            alguno = true;
            todos = !otro[i] && kv_otra_vez(docs[i], &otro[i]) == KV_OK;
            if (todos) de[i] = otro[i];
        }
        if (alguno && todos) err = unir(de, n_docs, v, n, ruta, fd, tocados);
    }
    for (int i = 0; otro && i < n_docs; i++) kv_doc_cerrar(otro[i]);
    free(de);
    free(otro);
    free(tocados);
    return err;
}

kv_err kv_doc_copiar_paginas(kv_doc *d, const kv_copiada *v, int n, const char *ruta, int fd) {
    if (!d || !v || n <= 0 || n > 1 << 20) return KV_E_ARGUMENTO;
    kv_unida *w = malloc((size_t)n * sizeof(*w));
    if (!w) return KV_E_MEMORIA;
    for (int i = 0; i < n; i++) w[i] = (kv_unida){0, v[i].pagina, v[i].giro};
    kv_err err = kv_doc_unir(&d, 1, w, n, ruta, fd);
    free(w);
    return err;
}
