/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF nuevo con las páginas que se quieran de otro, en el orden que se quiera y giradas.
 *
 * No es una actualización incremental: solo se copia lo que se alcanza desde lo que queda, con números nuevos, así que de
 * una página quitada no queda nada dentro. Los flujos pasan tal cual, sin volver a comprimirlos, y lo demás va en object
 * streams (ISO 32000-1, 7.5.7). Si el original está protegido, la copia también, con las mismas contraseñas. */
#include "kv_escribir.h"

#include <zlib.h>

enum { HONDO = 64, RAMA = 64, POR_GRUPO = 200, TOPE_GRUPO = 1 << 20, TOPE_SALIDA = 1 << 20 };

typedef struct sitio { uint64_t pos; int stm, orden; } sitio; /* `stm`: el object stream en que va; 0 si va suelto */

typedef struct copia {
    kv_lector *l;
    const kv_copiada *v;
    int n;
    bool *queda;           /* por página del original */
    bool quita;            /* falta alguna */
    int *nuevo;            /* por objeto del original: su número en la copia; 0 si aún no ha salido y -1 si no pasa */
    int *cola;             /* objetos por copiar */
    int de, hasta, cap_cola;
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
    if (num <= 0 || num >= c->l->b->xref_cap || c->nuevo[num] < 0) return 0;
    if (c->nuevo[num]) return c->nuevo[num];
    int *v = kv_crecer(c->cola, c->hasta, &c->cap_cola, sizeof(int));
    if (!v) {
        c->mal = true;
        return 0;
    }
    c->cola = v;
    v[c->hasta++] = num;
    return c->nuevo[num] = numero_nuevo(c);
}

static bool esta_en(const char *k, const char *const *lista) {
    while (*lista && strcmp(*lista, k) != 0) lista++;
    return *lista != NULL;
}

static void valor(copia *c, kv_buf *b, const bp_val *v, const char *clave);

/* Las claves del diccionario menos las de `sin`. */
static void claves(copia *c, kv_buf *b, const bp_val *dic, const char *const *sin) {
    static const char *const nada[] = {NULL};
    /* una firma solo vale para el fichero que se firmó: queda lo que se ve de ella */
    bool firma = bp_val_is_name(bp_dict_get(dic, "FT"), "Sig");
    for (int i = 0; i < dic->u.dict.len; i++) {
        const char *k = dic->u.dict.kvs[i].key;
        if (esta_en(k, sin ? sin : nada) || (firma && strcmp(k, "V") == 0) || (c->quita && strcmp(k, "StructParent") == 0)) continue;
        kv_esc_nombre(b, k);
        kv_buf_car(b, ' ');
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
        bool salta = clave && esta_en(clave, sin_huecos);
        kv_buf_car(b, '[');
        for (int i = 0; i < v->u.arr.len; i++) {
            const bp_val *e = v->u.arr.items[i];
            if (salta && (!e || e->type == BP_VAL_NULL || (e->type == BP_VAL_REF && !pasar(c, e->u.ref.num)))) continue;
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

static void copiar_objeto(copia *c, int viejo) {
    static const char *const no_flujo[] = {"Length", NULL};
    kv_lector *l = c->l;
    int num = c->nuevo[viejo];
    kv_buf b = {0};
    const bp_val *v = kv_objeto(l, &l->t, viejo), *d = kv_dic(v), *tipo = bp_dict_get(d, "Type");
    /* las páginas y sus ramas ya están; si se llega a otra es que no estaba en el árbol */
    bool raro = bp_val_is_name(tipo, "Page") || bp_val_is_name(tipo, "Pages") || bp_val_is_name(tipo, "XRef") || bp_val_is_name(tipo, "ObjStm");
    if (kv_es(v, BP_VAL_STREAM) && !raro && !v->u.stream.en_memoria && v->u.stream.data_off <= l->b->data_len &&
        v->u.stream.data_len <= l->b->data_len - v->u.stream.data_off) {
        kv_buf_f(&b, "<<");
        claves(c, &b, d, no_flujo);
        kv_buf_f(&b, "/Length %zu>>\nstream\n", v->u.stream.data_len);
        int m = c->protegido ? kv_metodo_flujo(l->b, &l->t, c->cifrado, &c->llave, d) : 0;
        if (!c->mal) suelto(c, num, &b, l->b->data + v->u.stream.data_off, v->u.stream.data_len, m);
    } else {
        if (raro || kv_es(v, BP_VAL_STREAM)) kv_buf_f(&b, "null");
        else valor(c, &b, v, NULL);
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

/* Las anotaciones de una página que ya ha salido: cada una es de una sola página, así que van copias. Los campos no se
 * repiten, que tendrían que cambiar a la vez. */
static void repetir_anotaciones(copia *c, kv_buf *b, const bp_val *lista) {
    static const char *const sin[] = {"P", "Popup", "IRT", "RT", "NM", "StructParent", "Parent", NULL};
    kv_lector *l = c->l;
    kv_buf_f(b, "/Annots[");
    for (int i = 0; i < lista->u.arr.len; i++) {
        const bp_val *an = kv_res(l, &l->t, lista->u.arr.items[i]), *t = kv_de(l, &l->t, an, "Subtype");
        if (!kv_es(an, BP_VAL_DICT) || bp_val_is_name(t, "Widget") || bp_val_is_name(t, "Popup")) continue;
        kv_buf a = {0};
        int num = numero_nuevo(c);
        kv_buf_f(&a, "<<");
        claves(c, &a, an, sin);
        kv_buf_f(&a, ">>");
        if (num) agrupar(c, num, &a);
        free(a.s);
        kv_buf_f(b, "%d 0 R ", num);
    }
    kv_buf_car(b, ']');
}

static bool copiar_pagina(copia *c, int i, int num, int rama, bool primera) {
    static const char *const heredables[] = {"Resources", "MediaBox", "CropBox"};
    static const char *const sin[] = {"Type", "Parent", "Rotate", "Resources", "MediaBox", "CropBox", "Annots", "B", "StructParents", NULL};
    kv_lector *l = c->l;
    bp_page_resolved p;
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
    if (sp && primera && !c->quita) {
        kv_buf_f(&b, "/StructParents ");
        valor(c, &b, sp, NULL);
    }
    if (kv_es(an, BP_VAL_ARRAY) && an->u.arr.len > 0) {
        if (primera) {
            kv_buf_f(&b, "/Annots ");
            valor(c, &b, an, "Annots");
        } else {
            repetir_anotaciones(c, &b, an);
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
    bool *hecha = calloc((size_t)kv_doc_paginas(c->l->d), 1), bien = true;
    if (!hecha) c->mal = true;
    for (int i = 0; i < c->n && bien && !c->mal && !c->disco; i++) {
        kv_sin_prisa(c->l);
        bien = copiar_pagina(c, i, 3 + i, ramas ? r0 + i / RAMA : 2, !hecha[c->v[i].pagina]);
        hecha[c->v[i].pagina] = true;
    }
    free(hecha);
    return bien;
}

/* ==================== Lo que apunta a páginas quitadas ==================== */

/* ¿Le queda al campo algún widget? Los que no tienen ninguno pasan. */
static bool campo_vive(copia *c, const bp_val *ref, int hondo) {
    kv_lector *l = c->l;
    int num = kv_es(ref, BP_VAL_REF) ? ref->u.ref.num : 0;
    if (num <= 0 || num >= l->b->xref_cap || hondo > HONDO) return true;
    if (c->nuevo[num] < 0) return false;
    bp_arena a;
    bp_arena_init(&a, 4096);
    const bp_val *kids = kv_de(l, &a, kv_objeto(l, &a, num), "Kids");
    bool vive = !kv_es(kids, BP_VAL_ARRAY) || kids->u.arr.len == 0;
    for (int i = 0; kv_es(kids, BP_VAL_ARRAY) && i < kids->u.arr.len; i++) vive |= campo_vive(c, kids->u.arr.items[i], hondo + 1);
    bp_arena_free(&a);
    if (!vive) c->nuevo[num] = -1;
    return vive;
}

/* Decide qué objetos no pasan: las páginas quitadas, sus anotaciones y los campos que solo estaban en ellas. */
static bool descartar(copia *c) {
    kv_lector *l = c->l;
    int total = kv_doc_paginas(l->d);
    bp_page_resolved p;
    for (int pasada = 0; pasada < 2; pasada++) /* una anotación que esté también en una página que queda se salva */
        for (int i = 0; i < total; i++) {
            kv_sin_prisa(l);
            if (!kv_pagina(l, &l->t, i, &p)) {
                if (c->queda[i]) return false;
                continue;
            }
            if (c->queda[i] != (pasada == 1)) continue;
            if (pasada == 0 && p.page_obj_num > 0) c->nuevo[p.page_obj_num] = -1;
            const bp_val *an = c->quita ? kv_de(l, &l->t, p.page_dict, "Annots") : NULL;
            for (int k = 0; kv_es(an, BP_VAL_ARRAY) && k < an->u.arr.len; k++) {
                const bp_val *r = an->u.arr.items[k];
                if (kv_es(r, BP_VAL_REF) && r->u.ref.num > 0 && r->u.ref.num < l->b->xref_cap) c->nuevo[r->u.ref.num] = pasada - 1;
            }
        }
    for (int i = c->n - 1; i >= 0; i--) { /* los enlaces van a la primera de las repetidas */
        kv_sin_prisa(l);
        if (kv_pagina(l, &l->t, c->v[i].pagina, &p) && p.page_obj_num > 0) c->nuevo[p.page_obj_num] = 3 + i;
    }
    if (c->quita) {
        const bp_val *f = kv_de(l, &l->t, kv_de(l, &l->t, l->catalogo, "AcroForm"), "Fields");
        for (int i = 0; kv_es(f, BP_VAL_ARRAY) && i < f->u.arr.len; i++) (void)campo_vive(c, f->u.arr.items[i], 0);
    }
    return true;
}

/* ¿Lleva a algún sitio de la copia? `dic`: con /Dest o /A. Lo que no es ir a una página pasa. */
static bool lleva(copia *c, const bp_val *dic) {
    kv_lector *l = c->l;
    int pagina = kv_accion_pagina(l, &l->t, dic);
    if (pagina >= 0) return c->queda[pagina];
    const bp_val *a = kv_de(l, &l->t, dic, "A");
    return a && !bp_val_is_name(kv_de(l, &l->t, a, "S"), "GoTo");
}

typedef struct entrada { int viejo, padre, num, primera, ultima, antes, despues, dentro; bool abierta, propia, vive; } entrada;

/* El índice sin las entradas que llevaban a páginas quitadas, salvo las que tienen debajo alguna que queda. Devuelve su
 * número, o 0 si no queda nada. */
static int copiar_indice(copia *c) {
    static const char *const sin[] = {"First", "Last", "Next", "Prev", "Parent", "Count", "SE", NULL};
    static const char *const ni_destino[] = {"First", "Last", "Next", "Prev", "Parent", "Count", "SE", "Dest", "A", NULL};
    kv_lector *l = c->l;
    const bp_val *raiz = kv_dic(kv_de(l, &l->a, l->catalogo, "Outlines")), *v = bp_dict_get(raiz, "First");
    entrada *e = calloc(1, sizeof(*e)); /* la 0 es la raíz */
    int n = 1, cap = 1, tope = l->b->xref_cap, num = 0;
    uint8_t *visto = calloc((size_t)tope / 8 + 1, 1);
    int *pila = NULL, np = 0, cap_p = 0; /* parejas: objeto y padre */
    if (!e || !visto) c->mal = true;
    int obj = kv_es(v, BP_VAL_REF) ? v->u.ref.num : 0, padre = 0;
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
        entrada *w = kv_crecer(e, n, &cap, sizeof(*e));
        int *q = kv_crecer(pila, np + 1, &cap_p, sizeof(int));
        if (w) e = w;
        if (q) pila = q;
        if (!w || !q) {
            c->mal = true;
            break;
        }
        bool propia = d && lleva(c, d);
        e[n] = (entrada){.viejo = obj, .padre = padre, .propia = propia, .vive = propia,
                         .abierta = bp_val_int(kv_de(l, &l->t, d, "Count"), 0) > 0};
        obj = 0;
        const bp_val *sigue = bp_dict_get(d, "Next"), *baja = bp_dict_get(d, "First");
        if (kv_es(sigue, BP_VAL_REF)) {
            pila[np++] = sigue->u.ref.num;
            pila[np++] = padre;
        }
        if (kv_es(baja, BP_VAL_REF)) {
            obj = baja->u.ref.num;
            padre = n;
        }
        n++;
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
    free(pila);
    free(visto);
    free(e);
    return num;
}

typedef struct nombres { copia *c; kv_buf b; } nombres;

/* ¿Es un destino a una página que queda? */
static bool destino_vive(copia *c, bp_arena *ar, bp_val *v) {
    kv_lector *l = c->l;
    v = kv_res(l, ar, v);
    if (kv_es(v, BP_VAL_DICT)) v = kv_de(l, ar, v, "D");
    const bp_val *p = kv_es(v, BP_VAL_ARRAY) && v->u.arr.len > 0 ? v->u.arr.items[0] : NULL;
    return kv_es(p, BP_VAL_REF) && p->u.ref.num > 0 && p->u.ref.num < l->b->xref_cap && c->nuevo[p->u.ref.num] > 0;
}

static void un_nombre(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *v) {
    nombres *x = ctx;
    l->gastado = 0;
    if (!kv_es(clave, BP_VAL_STR) || !destino_vive(x->c, ar, v)) return;
    kv_esc_valor(&x->b, clave);
    valor(x->c, &x->b, v, NULL);
}

/* Los nombres siguen en orden, y con una sola hoja no hacen falta /Limits. */
static void copiar_nombres(copia *c, kv_buf *b) {
    static const char *const sin[] = {"Dests", NULL};
    kv_lector *l = c->l;
    const bp_val *n = kv_dic(kv_de(l, &l->a, l->catalogo, "Names")), *d = n ? kv_dic(kv_de(l, &l->a, n, "Dests")) : NULL;
    if (n) {
        nombres x = {c, {0}};
        if (d) kv_arbol(l, d, "Names", un_nombre, &x);
        kv_buf_f(b, "/Names<<");
        claves(c, b, n, sin);
        if (x.b.n) {
            kv_buf_f(b, "/Dests<</Names[");
            kv_buf_mas(b, x.b.s, x.b.n);
            kv_buf_f(b, "]>>");
        }
        kv_buf_f(b, ">>");
        b->mal |= x.b.mal;
        free(x.b.s);
    }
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
        if (!kv_rotulo_de(c->l->d, c->v[i].pagina, &e)) e = (kv_rotulo){'D', c->v[i].pagina + 1, NULL};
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

static void copiar_catalogo(copia *c, bool etiquetas) {
    /* /Perms y /DSS son de las firmas; /Threads va por las páginas */
    static const char *const sin[] = {"Type", "Pages", "PageLabels", "Perms", "DSS", "Threads", NULL};
    static const char *const quitando[] = {"Type", "Pages", "PageLabels", "Perms", "DSS", "Threads", "Outlines", "Names", "Dests",
                                           "StructTreeRoot", "MarkInfo", "OpenAction", NULL};
    kv_lector *l = c->l;
    kv_buf b = {0};
    kv_buf_f(&b, "<</Type/Catalog/Pages 2 0 R");
    claves(c, &b, l->catalogo, c->quita ? quitando : sin);
    if (etiquetas) copiar_etiquetas(c, &b);
    if (c->quita) {
        int indice = copiar_indice(c);
        if (indice) kv_buf_f(&b, "/Outlines %d 0 R", indice);
        copiar_nombres(c, &b);
        kv_sin_prisa(l);
        const bp_val *abre = bp_dict_get(l->catalogo, "OpenAction"), *a = kv_res(l, &l->t, (bp_val *)(uintptr_t)abre);
        bool va = kv_es(a, BP_VAL_DICT) ? !bp_val_is_name(kv_de(l, &l->t, a, "S"), "GoTo") || destino_vive(c, &l->t, (bp_val *)(uintptr_t)a)
                                        : abre && destino_vive(c, &l->t, (bp_val *)(uintptr_t)abre);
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
    kv_lector *l = c->l;
    c->fd = fd;
    kv_buf_f(&c->s, "%%PDF-1.7\n%%\xE2\xE3\xCF\xD3\n");
    for (int i = 0; i < c->n + 3 && !c->mal; i++) (void)numero_nuevo(c); /* el 0, el catálogo, la raíz y las páginas */
    if (c->mal) return false;
    if (!copiar_paginas(c)) q->raro = true;
    if (!c->mal && !q->raro) copiar_catalogo(c, q->etiquetas);
    int info = c->mal || q->raro ? 0 : pasar(c, kv_num_info(l));
    while (c->de < c->hasta && !c->mal && !c->disco && !q->raro) {
        kv_sin_prisa(l);
        copiar_objeto(c, c->cola[c->de++]);
    }
    if (!c->mal && !q->raro) cerrar_grupo(c);
    if (!c->mal && !q->raro) escribir_tabla(c, info, q->cifrado, q->id);
    vaciar(c);
    return !c->mal && !c->disco && !q->raro;
}

/* ¿Hay una firma puesta en este campo o debajo? */
static bool firmado(kv_lector *l, const bp_val *ref, const bp_val *tipo, int hondo) {
    int num = kv_es(ref, BP_VAL_REF) ? ref->u.ref.num : 0;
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
    for (int i = 0; kv_es(f, BP_VAL_ARRAY) && i < f->u.arr.len && !(r & KV_DOC_FIRMADO); i++)
        if (firmado(&l, f->u.arr.items[i], NULL, 0)) r |= KV_DOC_FIRMADO;
    kv_lector_cerrar(&l);
    return r;
}

kv_err kv_doc_copiar_paginas(kv_doc *d, const kv_copiada *v, int n, const char *ruta, int fd) {
    int total = d ? kv_doc_paginas(d) : 0;
    if (!d || !v || n <= 0 || n > 1 << 20 || (!ruta && fd < 0)) return KV_E_ARGUMENTO;
    for (int i = 0; i < n; i++)
        if (v[i].pagina < 0 || v[i].pagina >= total || v[i].giro % 90 != 0) return KV_E_ARGUMENTO;
    char *una = kv_doc_etiqueta(d, 0); /* deja leídas las etiquetas, que tienen su propio cerrojo */
    free(una);
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return KV_E_FORMATO;
    copia c = {.l = &l, .v = v, .n = n, .queda = calloc((size_t)total, 1), .nuevo = calloc((size_t)l.b->xref_cap + 1, sizeof(int))};
    kv_buf cifrado = {0}, id = {0};
    encargo q = {&c, &cifrado, &id, bp_dict_get(l.catalogo, "PageLabels") != NULL, false};
    kv_err err = !c.queda || !c.nuevo ? KV_E_MEMORIA : !l.catalogo ? KV_E_FORMATO : kv_proteccion(&l, &c.llave, &cifrado, &id);
    if (err == KV_OK) {
        size_t p = 0;
        c.protegido = cifrado.n > 0;
        if (c.protegido) c.cifrado = bp_parse_obj_at(NULL, &l.a, (const uint8_t *)cifrado.s, cifrado.n, &p);
        for (int i = 0; i < n; i++) c.queda[v[i].pagina] = true;
        for (int i = 0; i < total; i++) c.quita |= !c.queda[i];
        if (!descartar(&c)) err = KV_E_FORMATO;
    }
    if (err == KV_OK) err = kv_fichero_nuevo(d, ruta, fd, escribir_copia, &q);
    if (err == KV_E_FICHERO && (c.mal || cifrado.mal || id.mal)) err = KV_E_MEMORIA;
    else if (err == KV_E_FICHERO && q.raro) err = KV_E_FORMATO;
    free(c.queda);
    free(c.nuevo);
    free(c.cola);
    free(c.x);
    free(c.grupo.s);
    free(c.indice.s);
    free(c.s.s);
    free(cifrado.s);
    free(id.s);
    kv_lector_cerrar(&l);
    return err;
}
