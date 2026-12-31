/* SPDX-License-Identifier: AGPL-3.0-only */
/* Metadatos, etiquetas de página, índice y enlaces.
 *
 * Las consultas leen los objetos con las funciones internas del motor, sobre el documento de lectura, y pasan por un
 * kv_lector, que lleva la cuenta de lo leído. Lo que sale caro de averiguar se guarda en kv_nav la primera vez: qué
 * página es cada objeto, los destinos con nombre y las etiquetas. */
#include "kv_escribir.h"

#include <time.h>

enum {
    TOPE_INDICE = 1 << 18,      /* entradas del índice */
    TOPE_NIVEL = 64,            /* más hondo, todo en ese nivel */
    TOPE_CUADROS = 256,         /* /QuadPoints de un enlace */
    TOPE_XMP = 4 << 20,
    PREGUNTAS_MS = 300,         /* por las páginas de un árbol con las cuentas mal */
    PROFUNDIDAD = 64,           /* árboles de páginas y de nombres */
    POR_LIMITES = 16            /* nombres que se buscan bajando por el árbol antes de leerlo entero */
};
#define TOPE_BYTES ((size_t)3 << 30) /* de objetos leídos en una consulta */
#define TOPE_MS 5000.0

/* Destino como está en el PDF. */
typedef enum ajuste { A_XYZ, A_PAGINA, A_ANCHO, A_ALTO, A_CAJA } ajuste;
typedef struct crudo {
    int obj;      /* página por su objeto, o 0 y va en `num` */
    int num;
    ajuste tipo;
    float v[4];   /* NAN: null o falta */
} crudo;

typedef struct nombre { uint64_t h; int orden, obj, directo; } nombre; /* directo: posición en `directos`, o -1 y va en obj */
typedef struct herencia { double caja[4], corte[4]; int giro; bool hay_corte; } herencia; /* /MediaBox, /CropBox, /Rotate */
typedef struct rotulo { int64_t desde, primero; int orden; char estilo; char *prefijo; } rotulo;
typedef struct rotulos { int n; rotulo *v; } rotulos;

struct kv_nav {
    /* páginas: qué objeto es cada una y al revés */
    bool paginas_hechas, del_motor; /* del_motor: el árbol ya lo tiene el motor en tree_idx */
    double preguntas_ms;            /* lo que ha tardado en decirlas */
    bool supuestas, leer_hojas;     /* hay páginas repartidas sin leerlas (hojas_sin_leer); ya no se puede suponer */
    bool torcido;                   /* las cuentas del árbol no cuadran: cada página, como diga el motor */
    int n_paginas;
    int *obj, *her;                 /* por página; `her`, posición en herencias */
    herencia *herencias;
    int n_her, cap_her;
    int *pagina_de;                 /* por objeto: página + 1 */
    int n_obj;

    bool nombres_hechos;
    int busquedas;
    nombre *nombres;
    int n_nombres, cap_nombres;
    crudo *directos;
    int n_directos, cap_directos;

    bool info_buscada;
    int info;                       /* objeto de /Info, o 0 */

    rotulos *_Atomic rotulos;       /* se publican hechos: después se leen sin cerrojo */
};

/* Sitio para uno más en un vector. NULL sin memoria, y el vector queda como estaba. */
void *kv_crecer(void *v, int n, int *cap, size_t tam) {
    if (n < *cap) return v;
    if (*cap > INT32_MAX / 2) return NULL;
    int c = *cap ? *cap * 2 : 32;
    void *r = realloc(v, (size_t)c * tam);
    if (r) *cap = c;
    return r;
}

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CON_SANEADOR 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define CON_SANEADOR 1
#endif

/* El único sitio que recicla memoria del motor: se queda el bloque y lo demás empieza de cero con bp_arena_init, porque la
 * arena puede guardar otros punteros a lo que había dentro. Con el saneador se ensucia, para que uno viejo falle siempre. */
static void vaciar(bp_arena *a) {
    size_t cap = a->default_cap;
    bp_arena_block *b = a->head;
    if (b && (b->next || b->cap != cap)) {
        bp_arena_free(a);
        b = NULL;
    }
    bp_arena_init(a, cap);
    if (!b) return;
#ifdef CON_SANEADOR
    memset(b->data, 0xA5, b->cap);
#endif
    b->used = 0;
    a->head = b;
}

bp_val *kv_res(kv_lector *l, bp_arena *ar, const bp_val *ref) {
    bp_val *v = (bp_val *)(uintptr_t)ref;
    for (int i = 0; v && v->type == BP_VAL_REF; i++) {
        if (i == 16 || l->agotado) return NULL;
        bp_arena_block *antes = ar->head;
        size_t usado = antes ? antes->used : 0, g = 64;
        v = bp_load_obj(l->b, ar, v->u.ref.num);
        for (bp_arena_block *b = ar->head; b && b != antes; b = b->next) g += b->used;
        if (antes) g += antes->used - usado;
        l->gastado += g;
        if (l->gastado > TOPE_BYTES || ((++l->cargas & 15) == 0 && ahora_ms() > l->limite)) l->agotado = true;
    }
    return v;
}

bp_val *kv_objeto(kv_lector *l, bp_arena *ar, int num) {
    bp_val r;
    memset(&r, 0, sizeof(r));
    r.type = BP_VAL_REF;
    r.u.ref.num = num;
    return kv_res(l, ar, &r);
}

bp_val *kv_de(kv_lector *l, bp_arena *ar, const bp_val *dic, const char *k) {
    return kv_res(l, ar, bp_dict_get(kv_dic(dic), k));
}

static bool es_numero(const bp_val *v) { return v && (v->type == BP_VAL_INT || v->type == BP_VAL_REAL); }

bool kv_numeros(kv_lector *l, bp_arena *ar, const bp_val *v, int desde, int n, double *r) {
    if (!kv_es(v, BP_VAL_ARRAY) || v->u.arr.len - desde < n) return false;
    for (int i = 0; i < n; i++) {
        const bp_val *e = kv_res(l, ar, v->u.arr.items[desde + i]);
        if (!es_numero(e)) return false;
        r[i] = bp_val_num(e, 0.0);
        if (!isfinite(r[i])) return false;
    }
    return true;
}

bool kv_rect_de(kv_lector *l, bp_arena *ar, const bp_val *dic, const char *k, double r[4]) {
    return kv_numeros(l, ar, kv_de(l, ar, dic, k), 0, 4, r);
}

char *kv_texto_val(const bp_val *v, kv_limpieza modo) {
    if (!kv_es(v, BP_VAL_STR) && !kv_es(v, BP_VAL_NAME)) return NULL;
    return kv_cadena((const uint8_t *)v->u.str.s, v->u.str.len, modo);
}

char *kv_texto_de(kv_lector *l, bp_arena *ar, const bp_val *dic, const char *k, kv_limpieza modo) {
    return kv_texto_val(kv_de(l, ar, dic, k), modo);
}

uint8_t *kv_flujo(kv_lector *l, bp_arena *ar, const bp_val *v, size_t tope, size_t *n) {
    *n = 0;
    if (!kv_es(v, BP_VAL_STREAM)) return NULL;
    size_t off = v->u.stream.data_off, largo = v->u.stream.data_len;
    if (off > l->b->data_len || largo > l->b->data_len - off) return NULL;
    const bp_val *f = kv_de(l, ar, v, "Filter");
    if (kv_es(f, BP_VAL_ARRAY)) {
        if (f->u.arr.len > 1) return NULL;
        f = f->u.arr.len ? kv_res(l, ar, f->u.arr.items[0]) : NULL;
    }
    if (!f || f->type == BP_VAL_NULL) {
        if (largo > tope) largo = tope;
        uint8_t *r = malloc(largo + 1);
        if (!r) return NULL;
        memcpy(r, l->b->data + off, largo);
        *n = largo;
        return r;
    }
    if (!bp_val_is_name(f, "FlateDecode") && !bp_val_is_name(f, "Fl")) return NULL;
    if (bp_val_int(kv_de(l, ar, kv_de(l, ar, v, "DecodeParms"), "Predictor"), 1) > 1) return NULL;
    bp_flate_stream *fs = bp_flate_stream_open(l->b, off, largo);
    if (!fs) return NULL;
    kv_buf b = {0};
    uint8_t trozo[4096];
    bool fin = false;
    while (!fin && b.n < tope && !b.mal) {
        size_t quiere = tope - b.n < sizeof(trozo) ? tope - b.n : sizeof(trozo);
        int64_t r = bp_flate_stream_read(fs, trozo, quiere, &fin);
        if (r <= 0) break;
        kv_buf_mas(&b, trozo, (size_t)r);
    }
    bp_flate_stream_close(fs);
    *n = b.n;
    uint8_t *r = (uint8_t *)kv_buf_fin(&b);
    if (!r) *n = 0;
    return r;
}

bool kv_lector_abrir(kv_lector *l, kv_doc *d) {
    memset(l, 0, sizeof(*l));
    if (!d) return false;
    l->b = kv_lectura_tomar(d);
    if (!l->b) return false;
    if (!d->nav) {
        struct kv_nav *n = calloc(1, sizeof(*n));
        if (!n) {
            kv_lectura_dejar(d);
            return false;
        }
        __atomic_store_n(&d->nav, n, __ATOMIC_RELEASE); /* kv_doc_etiqueta lo mira sin cerrojo */
    }
    bp_dec_pagina(l->b); /* el tope de descompresión del motor es por página y aquí nadie empieza ninguna */
    l->d = d;
    l->nav = d->nav;
    l->limite = ahora_ms() + TOPE_MS;
    bp_arena_init(&l->a, 16 * 1024);
    bp_arena_init(&l->t, 16 * 1024);
    l->catalogo = kv_dic(kv_objeto(l, &l->a, l->b->root_obj_num));
    return true;
}

void kv_lector_cerrar(kv_lector *l) {
    bp_arena_free(&l->a);
    bp_arena_free(&l->t);
    free(l->base);
    kv_lectura_dejar(l->d);
}

bool kv_paso(kv_lector *l) {
    vaciar(&l->t);
    return !l->agotado;
}

void kv_sin_prisa(kv_lector *l) {
    vaciar(&l->t);
    l->gastado = 0;
    l->limite = INFINITY;
}

static bool poner_pagina(struct kv_nav *v, int pagina, int obj, int her) {
    if (obj <= 0 || obj >= v->n_obj) return false;
    v->obj[pagina] = obj;
    v->her[pagina] = her;
    if (v->pagina_de[obj] == 0 || v->pagina_de[obj] > pagina + 1) v->pagina_de[obj] = pagina + 1;
    return true;
}

static bool es_rama(const bp_val *dic) {
    return bp_val_is_name(bp_dict_get(dic, "Type"), "Pages") || bp_dict_get(dic, "Kids");
}

/* El objeto que el motor dibuja en una página; 0 si es una en blanco sin objeto, y -1 si no hay ninguna o ya se ha
 * preguntado mucho. */
static int objeto_del_motor(kv_lector *l, int pagina) {
    bp_arena a;
    bp_page_resolved p;
    double t = ahora_ms();
    if (l->nav->preguntas_ms >= PREGUNTAS_MS) return -1;
    bp_arena_init(&a, 16 * 1024);
    int o = bp_resolve_page(l->b, &a, pagina, &p) == 0 ? p.page_obj_num : -1;
    bp_arena_free(&a);
    l->nav->preguntas_ms += ahora_ms() - t;
    return o;
}

/* Reparte las páginas en el orden de las hojas, sin mirar ningún /Count. Un hijo que no se puede leer solo ocupa página si
 * el motor la pone ahí. Devuelve cuántas ha puesto. */
static int recorrer_hojas(kv_lector *l) {
    typedef struct nodo { int obj, desde, prof; } nodo; /* obj < 0: se acaba esa rama, que empezó en la página `desde` */
    enum { FUERA, DENTRO, VACIA };
    struct kv_nav *v = l->nav;
    int np = 0, cap = 32, pos = 0;
    nodo *pila = malloc(sizeof(nodo) * 32);
    /* DENTRO, las ramas de la raíz a aquí: ninguna se contiene a sí misma. En una VACIA no se vuelve a entrar: repetidas unas
     * dentro de otras, son millones de caminos. */
    uint8_t *rama = calloc((size_t)v->n_obj + 1, 1);
    if (!pila || !rama) goto fin;
    pila[np++] = (nodo){l->b->pages_root_obj_num, 0, 0};
    bp_arena x;
    bp_arena_init(&x, 16 * 1024);
    while (np > 0 && pos < v->n_paginas && !l->agotado) {
        nodo n = pila[--np];
        if (n.obj < 0) {
            rama[-n.obj] = pos > n.desde ? FUERA : VACIA;
            continue;
        }
        if (n.obj == 0) { /* un null: como el que no se puede leer */
            pos += objeto_del_motor(l, pos) == 0;
            continue;
        }
        if (n.obj >= v->n_obj || rama[n.obj] != FUERA) continue;
        vaciar(&x);
        const bp_val *dic = kv_objeto(l, &x, n.obj);
        if (!kv_es(dic, BP_VAL_DICT)) {
            if (!l->agotado && objeto_del_motor(l, pos) == n.obj) poner_pagina(v, pos++, n.obj, 0);
            continue;
        }
        if (!es_rama(dic)) {
            poner_pagina(v, pos++, n.obj, 0);
            continue;
        }
        const bp_val *hijos = kv_de(l, &x, dic, "Kids");
        if (!kv_es(hijos, BP_VAL_ARRAY) || n.prof >= PROFUNDIDAD) continue;
        rama[n.obj] = DENTRO;
        for (int i = hijos->u.arr.len; i >= 0; i--) { /* al revés: sale primero el primero, y al final la marca */
            const bp_val *ref = i < hijos->u.arr.len ? hijos->u.arr.items[i] : NULL;
            int num = i == hijos->u.arr.len ? -n.obj : kv_es(ref, BP_VAL_REF) && ref->u.ref.num > 0 ? ref->u.ref.num : 0;
            nodo *mas = kv_crecer(pila, np, &cap, sizeof(nodo));
            if (!mas) {
                l->agotado = true;
                break;
            }
            pila = mas;
            pila[np++] = (nodo){num, pos, n.prof + 1};
        }
    }
    bp_arena_free(&x);
fin:
    free(pila);
    free(rama);
    return pos;
}

/* De un PDF que aún se está bajando: si un nodo tiene tantas páginas como hijos, se supone que cada hijo es una. Leerlos, cada uno en un
 * sitio del fichero, sería bajarlo entero para saber a qué página va un enlace. Si no lo eran, repartir_leyendo. */
static bool hojas_sin_leer(const kv_lector *l, const bp_val *hijos, int paginas) {
    if (!bp_trozos_quedan(l->b->data) || l->nav->leer_hojas || hijos->u.arr.len != paginas) return false;
    for (int i = 0; i < paginas; i++)
        if (!kv_es(hijos->u.arr.items[i], BP_VAL_REF)) return false;
    return true;
}

/* Reparte las páginas por los /Count: cada rama ocupa las que dice el suyo, tenga las que tenga. Devuelve si cuadraban. */
static bool recorrer_paginas(kv_lector *l) {
    typedef struct nodo { int obj, base, tope, her, prof; } nodo;
    struct kv_nav *v = l->nav;
    bp_doc *b = l->b;
    nodo *pila = malloc(sizeof(nodo) * 32);
    int np = 0, cap = 32;
    bool cuadra = true;
    v->herencias = calloc(1, sizeof(herencia));
    if (!pila || !v->herencias) {
        free(pila);
        return true;
    }
    v->n_her = v->cap_her = 1;
    v->herencias[0] = (herencia){.caja = {0.0, 0.0, 612.0, 792.0}};
    pila[np++] = (nodo){b->pages_root_obj_num, 0, v->n_paginas, 0, 0};

    bp_arena x, y;
    bp_arena_init(&x, 16 * 1024);
    bp_arena_init(&y, 16 * 1024);
    while (np > 0 && !l->agotado) {
        nodo n = pila[--np];
        vaciar(&x);
        if (n.prof > 16) {
            /* con un árbol tan hondo el motor prefiere hacer su propio índice */
            bp_page_resolved p;
            (void)bp_resolve_page(b, &x, n.base, &p);
            if (b->tree_idx.built || n.prof > PROFUNDIDAD) break;
        }
        const bp_val *dic = kv_dic(kv_objeto(l, &x, n.obj));
        if (!dic) continue;
        herencia h = v->herencias[n.her];
        const bp_val *giro = kv_de(l, &x, dic, "Rotate");
        double r[4];
        bool caja = kv_rect_de(l, &x, dic, "MediaBox", r);
        if (caja) memcpy(h.caja, r, sizeof(r));
        bool corte = kv_rect_de(l, &x, dic, "CropBox", r);
        if (corte) memcpy(h.corte, r, sizeof(r));
        h.hay_corte |= corte;
        if (giro) h.giro = (int)(bp_val_int(giro, 0) % 360);
        if (caja || corte || giro) {
            herencia *nh = kv_crecer(v->herencias, v->n_her, &v->cap_her, sizeof(herencia));
            if (!nh) break;
            v->herencias = nh;
            n.her = v->n_her;
            nh[v->n_her++] = h;
        }
        const bp_val *hijos = kv_de(l, &x, dic, "Kids");
        if (!kv_es(hijos, BP_VAL_ARRAY)) {
            poner_pagina(v, n.base, n.obj, n.her);
            cuadra &= n.tope - n.base == 1;
            continue;
        }
        int pos = n.base, i = 0;
        if (hojas_sin_leer(l, hijos, n.tope - n.base)) {
            for (; i < hijos->u.arr.len; i++) poner_pagina(v, pos++, hijos->u.arr.items[i]->u.ref.num, n.her);
            v->supuestas = true;
            continue;
        }
        for (; i < hijos->u.arr.len && pos < n.tope && !l->agotado; i++) {
            const bp_val *ref = hijos->u.arr.items[i];
            if (!kv_es(ref, BP_VAL_REF)) {
                cuadra = false; /* si es una página, lo dice el motor */
                continue;
            }
            vaciar(&y);
            const bp_val *hijo = kv_objeto(l, &y, ref->u.ref.num);
            if (!kv_es(hijo, BP_VAL_DICT)) {
                cuadra = false;
                continue;
            }
            if (!es_rama(hijo)) {
                poner_pagina(v, pos++, ref->u.ref.num, n.her);
                continue;
            }
            int64_t cuantas = bp_val_int(kv_de(l, &y, hijo, "Count"), 0);
            cuadra &= cuantas >= 0 && cuantas <= n.tope - pos;
            if (cuantas <= 0) continue;
            int tope = cuantas < n.tope - pos ? pos + (int)cuantas : n.tope;
            nodo *np_ = kv_crecer(pila, np, &cap, sizeof(nodo));
            if (!np_) break;
            pila = np_;
            pila[np++] = (nodo){ref->u.ref.num, pos, tope, n.her, n.prof + 1};
            pos = tope;
        }
        cuadra &= pos == n.tope && i == hijos->u.arr.len;
    }
    bp_arena_free(&x);
    bp_arena_free(&y);
    free(pila);
    return cuadra || l->agotado;
}

/* Las cuentas del árbol no cuadran: según el motor, la página 5 es la que dicen los /Count o la quinta que hay de verdad.
 * Se le pregunta por la primera en que las dos cosas no coinciden, para que los enlaces vayan a lo que se dibuja. */
static void decidir_paginas(kv_lector *l) {
    struct kv_nav *v = l->nav;
    int *obj = v->obj, *pagina_de = v->pagina_de, i = 0;
    v->obj = calloc((size_t)v->n_paginas + 1, sizeof(int));
    v->pagina_de = calloc((size_t)v->n_obj + 1, sizeof(int));
    bool valen = v->obj && v->pagina_de && recorrer_hojas(l) > 0;
    if (valen) {
        while (i < v->n_paginas && obj[i] == v->obj[i]) i++;
        valen = i < v->n_paginas && objeto_del_motor(l, i) == v->obj[i];
    }
    free(valen ? obj : v->obj);
    free(valen ? pagina_de : v->pagina_de);
    if (!valen) {
        v->obj = obj;
        v->pagina_de = pagina_de;
    }
    /* Con ciclos y ramas repetidas aún puede no ser así: se le pregunta por todas, mientras no tarde. */
    for (i = 0; i < v->n_paginas && v->preguntas_ms < PREGUNTAS_MS; i++) {
        int o = objeto_del_motor(l, i);
        v->obj[i] = o > 0 && o < v->n_obj ? o : 0;
    }
    memset(v->pagina_de, 0, ((size_t)v->n_obj + 1) * sizeof(int));
    for (i = v->n_paginas - 1; i >= 0; i--)
        if (v->obj[i] > 0) v->pagina_de[v->obj[i]] = i + 1;
}

static void preparar_paginas(kv_lector *l) {
    struct kv_nav *v = l->nav;
    bp_doc *b = l->b;
    if (v->paginas_hechas) return;
    v->paginas_hechas = true;
    v->n_obj = b->xref_cap > 0 ? b->xref_cap : 0;
    v->pagina_de = calloc((size_t)v->n_obj + 1, sizeof(int));
    if (!v->pagina_de) return;
    if (!b->tree_idx.built) {
        /* calloc: de las páginas que no aparezcan (/Count puede decir cualquier cosa) no se gasta memoria */
        v->n_paginas = b->page_count;
        v->obj = calloc((size_t)v->n_paginas + 1, sizeof(int));
        v->her = calloc((size_t)v->n_paginas + 1, sizeof(int));
        if (!v->obj || !v->her) v->n_paginas = 0;
        else if (!recorrer_paginas(l) && !b->tree_idx.built) {
            v->torcido = true;
            decidir_paginas(l);
        }
    }
    if (b->tree_idx.built && !v->torcido) {
        v->del_motor = true;
        v->n_paginas = b->tree_idx.count < b->page_count ? b->tree_idx.count : b->page_count;
        memset(v->pagina_de, 0, ((size_t)v->n_obj + 1) * sizeof(int));
        for (int i = v->n_paginas - 1; i >= 0; i--) {
            int o = b->tree_idx.page_objs[i];
            if (o > 0 && o < v->n_obj) v->pagina_de[o] = i + 1;
        }
    }
}

/* Lo supuesto no era así: se reparten otra vez, leyéndolas. */
static bool repartir_leyendo(kv_lector *l) {
    struct kv_nav *v = l->nav;
    if (!v->supuestas) return false;
    free(v->obj);
    free(v->her);
    free(v->pagina_de);
    free(v->herencias);
    v->obj = v->her = v->pagina_de = NULL;
    v->herencias = NULL;
    v->n_paginas = v->n_her = v->cap_her = 0;
    v->paginas_hechas = v->supuestas = false;
    v->leer_hojas = true;
    preparar_paginas(l);
    return true;
}

int kv_pagina_de(kv_lector *l, int num) {
    preparar_paginas(l);
    const struct kv_nav *v = l->nav;
    if (num <= 0 || num >= v->n_obj || !v->pagina_de) return -1;
    if (v->pagina_de[num] == 0 && !repartir_leyendo(l)) return -1;
    return v->pagina_de ? v->pagina_de[num] - 1 : -1;
}

bool kv_pagina(kv_lector *l, bp_arena *ar, int i, bp_page_resolved *p) {
    struct kv_nav *v = l->nav;
    preparar_paginas(l);
    if (i < 0 || i >= v->n_paginas) return false;
    if (v->del_motor || v->torcido) return bp_resolve_page(l->b, ar, i, p) == 0;
    memset(p, 0, sizeof(*p));
    if (v->obj[i] == 0) return false;
    bp_val *dic = kv_objeto(l, ar, v->obj[i]);
    if (!kv_es(dic, BP_VAL_DICT)) return false;
    if (v->supuestas && es_rama(dic) && repartir_leyendo(l)) return kv_pagina(l, ar, i, p);
    const herencia *h = &v->herencias[v->her[i]];
    p->page_obj_num = v->obj[i];
    p->page_dict = dic;
    if (!kv_rect_de(l, ar, dic, "MediaBox", p->media_box)) memcpy(p->media_box, h->caja, sizeof(h->caja));
    p->has_crop_box = kv_rect_de(l, ar, dic, "CropBox", p->crop_box);
    if (!p->has_crop_box && h->hay_corte) {
        memcpy(p->crop_box, h->corte, sizeof(h->corte));
        p->has_crop_box = true;
    }
    p->user_unit = bp_val_num(kv_de(l, ar, dic, "UserUnit"), 1.0);
    const bp_val *giro = kv_de(l, ar, dic, "Rotate");
    p->rotate = ((giro ? (int)(bp_val_int(giro, 0) % 360) : h->giro) + 360) % 360;
    return true;
}

/* /Annots pertenece a la página y nunca se hereda. Si el motor ya tiene el índice,
 * podemos leerla sin recorrer los padres en busca de cajas, giro y recursos. */
const bp_val *kv_anotaciones_pagina(kv_lector *l, int i, bp_page_resolved *p) {
    preparar_paginas(l);
    struct kv_nav *v = l->nav;
    if (i < 0 || i >= v->n_paginas) return NULL;
    if (v->del_motor && i < l->b->tree_idx.count) {
        const bp_val *dic = kv_dic(kv_objeto(l, &l->a, l->b->tree_idx.page_objs[i]));
        if (dic) {
            *p = (bp_page_resolved){0};
            return kv_de(l, &l->a, dic, "Annots");
        }
    }
    return kv_pagina(l, &l->a, i, p) ? kv_de(l, &l->a, p->page_dict, "Annots") : NULL;
}

void kv_tamano(const bp_page_resolved *p, double *w, double *h) {
    double c[4], u = p->user_unit > 0.0 && p->user_unit < 1e6 ? p->user_unit : 1.0;
    kv_caja_visible(p, c);
    bool tumbada = p->rotate % 180 != 0;
    *w = (tumbada ? c[3] - c[1] : c[2] - c[0]) * u;
    *h = (tumbada ? c[2] - c[0] : c[3] - c[1]) * u;
}

bool kv_caja(const bp_page_resolved *p, const double r[4], kv_rect *c) {
    bp_mat m = kv_matriz_pagina(p);
    double x0, y0, x1, y1, w, h;
    bp_mat_apply(m, r[0], r[1], &x0, &y0);
    bp_mat_apply(m, r[2], r[3], &x1, &y1);
    kv_tamano(p, &w, &h);
    c->x0 = (float)fmax(fmin(x0, x1), 0.0);
    c->y0 = (float)fmax(fmin(y0, y1), 0.0);
    c->x1 = (float)fmin(fmax(x0, x1), w);
    c->y1 = (float)fmin(fmax(y0, y1), h);
    if (c->x1 > c->x0 && c->y1 > c->y0) return true; /* falso también con NAN */
    *c = (kv_rect){0.0f, 0.0f, 0.0f, 0.0f};
    return false;
}

static bool empieza_en(const uint8_t *d, size_t n, size_t p, const char *que) {
    size_t m = strlen(que);
    return p <= n && n - p >= m && memcmp(d + p, que, m) == 0;
}

int64_t kv_ultimo_xref(const uint8_t *d, size_t n, bp_arena *ar) {
    size_t suelo = n > 16384 ? n - 16384 : 0, p = n;
    bp_trozos_pedir(d + suelo, n - suelo);
    while (p > suelo && !empieza_en(d, n, p, "startxref")) p--;
    if (!empieza_en(d, n, p, "startxref")) return -1;
    p += 9;
    return bp_val_int(bp_parse_obj_at(NULL, ar, d, n, &p), -1);
}

const bp_val *kv_trailer(const uint8_t *d, size_t n, bp_arena *ar, int64_t pos, bool *flujo) {
    size_t p = (size_t)pos;
    if (pos < 0 || (uint64_t)pos >= n) return NULL;
    bp_trozos_pedir(d + p, 4096);
    while (p < n && d[p] <= ' ') p++;
    *flujo = !empieza_en(d, n, p, "xref");
    bp_trozos_hasta(d + p, *flujo ? "endstream" : "startxref");
    if (!*flujo) {
        const uint8_t *t = memmem(d + p, n - p, "trailer", 7);
        if (!t) return NULL;
        p = (size_t)(t - d) + 7;
    } else {
        for (int i = 0; i < 2; i++) /* número y generación */
            if (!kv_es(bp_parse_obj_at(NULL, ar, d, n, &p), BP_VAL_INT)) return NULL;
        while (p < n && d[p] <= ' ') p++;
        if (!empieza_en(d, n, p, "obj")) return NULL;
        p += 3;
    }
    return kv_dic(bp_parse_obj_at(NULL, ar, d, n, &p));
}

/* El motor no guarda el tráiler: se repasa la cadena de tablas XRef, de la más nueva a la más vieja. */
static int buscar_info(kv_lector *l) {
    const bp_doc *b = l->b;
    int64_t pos = kv_ultimo_xref(b->data, b->data_len, &l->t);
    for (int i = 0; i < 128; i++) {
        bool flujo;
        vaciar(&l->t);
        const bp_val *dic = kv_trailer(b->data, b->data_len, &l->t, pos, &flujo), *info = bp_dict_get(dic, "Info");
        if (!dic) return 0;
        if (kv_es(info, BP_VAL_REF)) return info->u.ref.num;
        pos = bp_val_int(bp_dict_get(dic, "Prev"), -1);
    }
    return 0;
}

int kv_num_info(kv_lector *l) {
    if (!l->nav->info_buscada) {
        l->nav->info = buscar_info(l);
        l->nav->info_buscada = true;
        kv_paso(l);
    }
    return l->nav->info;
}

/* La mayor de la cabecera y la del catálogo. */
static char *version(kv_lector *l) {
    char v[8] = "";
    const bp_doc *b = l->b;
    for (size_t i = 0; i < 1024 && i + 8 <= b->data_len; i++) {
        const uint8_t *s = b->data + i;
        if (memcmp(s, "%PDF-", 5) != 0) continue;
        if (s[5] >= '0' && s[5] <= '9' && s[6] == '.' && s[7] >= '0' && s[7] <= '9') memcpy(v, s + 5, 3);
        break;
    }
    const bp_val *n = kv_de(l, &l->t, l->catalogo, "Version");
    if (kv_es(n, BP_VAL_NAME) && n->u.str.len == 3 && n->u.str.s[0] >= '0' && n->u.str.s[0] <= '9' &&
        n->u.str.s[1] == '.' && n->u.str.s[2] >= '0' && n->u.str.s[2] <= '9' && strcmp(n->u.str.s, v) > 0)
        memcpy(v, n->u.str.s, 3);
    return v[0] ? kv_cadena((const uint8_t *)v, 3, KV_LINEA) : NULL;
}

char *kv_doc_meta(kv_doc *d, const char *clave) {
    kv_lector l;
    if (!clave || !kv_lector_abrir(&l, d)) return NULL;
    char *r = NULL;
    if (strcmp(clave, "Version") == 0) {
        r = version(&l);
    } else {
        int info = kv_num_info(&l);
        if (info > 0) r = kv_texto_de(&l, &l.t, kv_objeto(&l, &l.t, info), clave, KV_LINEA);
        if (!r) {
            size_t n;
            uint8_t *x = kv_flujo(&l, &l.t, kv_de(&l, &l.t, l.catalogo, "Metadata"), TOPE_XMP, &n);
            if (x) r = kv_xmp(x, n, clave);
            free(x);
            if (r && strcmp(r, "()") == 0) { /* así deja Ghostscript lo que está vacío */
                free(r);
                r = NULL;
            }
        }
        if (strcmp(clave, "CreationDate") == 0 || strcmp(clave, "ModDate") == 0) r = kv_fecha(r);
    }
    kv_lector_cerrar(&l);
    return r;
}

void kv_arbol(kv_lector *l, const bp_val *raiz, const char *lista, kv_arbol_hoja fn, void *ctx) {
    int *pila = NULL, np = 0, cap = 0, n_obj = l->b->xref_cap;
    uint8_t *vistos = NULL;
    bp_arena x;
    bp_arena_init(&x, 16 * 1024);
    for (const bp_val *nodo = raiz; !l->agotado;) {
        const bp_val *v = kv_de(l, &x, nodo, lista);
        if (kv_es(v, BP_VAL_ARRAY))
            for (int i = 0; i + 1 < v->u.arr.len && !l->agotado; i += 2)
                fn(l, &x, ctx, kv_res(l, &x, v->u.arr.items[i]), v->u.arr.items[i + 1]);
        v = kv_de(l, &x, nodo, "Kids");
        if (kv_es(v, BP_VAL_ARRAY)) {
            if (!vistos) vistos = calloc((size_t)n_obj / 8 + 1, 1);
            for (int i = v->u.arr.len - 1; i >= 0 && vistos; i--) {
                const bp_val *h = v->u.arr.items[i];
                int o = kv_num_ref(h);
                if (o <= 0 || o >= n_obj || (vistos[o >> 3] >> (o & 7) & 1)) continue;
                int *p = kv_crecer(pila, np, &cap, sizeof(int));
                if (!p) break;
                pila = p;
                pila[np++] = o;
                vistos[o >> 3] |= (uint8_t)(1u << (o & 7));
            }
        }
        if (np == 0) break;
        vaciar(&x);
        nodo = kv_objeto(l, &x, pila[--np]);
    }
    bp_arena_free(&x);
    free(pila);
    free(vistos);
}

typedef struct haciendo { rotulos *r; int cap; } haciendo;

static void nuevo_rotulo(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *valor) {
    haciendo *h = ctx;
    rotulos *r = h->r;
    const bp_val *dic = kv_dic(kv_res(l, ar, valor));
    int64_t desde = kv_es(clave, BP_VAL_INT) ? clave->u.i : -1;
    if (!dic || desde < 0 || desde >= l->b->page_count) return;
    rotulo *v = kv_crecer(r->v, r->n, &h->cap, sizeof(rotulo));
    if (!v) return;
    r->v = v;
    const bp_val *s = kv_de(l, ar, dic, "S");
    int64_t st = bp_val_int(kv_de(l, ar, dic, "St"), 1);
    char *prefijo = kv_texto_de(l, ar, dic, "P", KV_CRUDO);
    if (prefijo) { /* sin controles, pero conserva los espacios de los lados */
        char *p = prefijo;
        for (const char *q = prefijo; *q && p - prefijo < 200; q++)
            if ((uint8_t)*q >= ' ' && *q != 0x7F) *p++ = *q;
        while (p > prefijo && *p && ((uint8_t)*p & 0xC0) == 0x80) p--; /* no partir un carácter */
        *p = '\0';
    }
    v[r->n] = (rotulo){.desde = desde, .primero = st >= 1 && st <= INT32_MAX ? st : 1, .orden = r->n, .prefijo = prefijo};
    if (kv_es(s, BP_VAL_NAME) && s->u.str.len == 1 && strchr("DRrAa", s->u.str.s[0])) v[r->n].estilo = s->u.str.s[0];
    r->n++;
}

static int cmp_rotulo(const void *a, const void *b) {
    const rotulo *x = a, *y = b;
    return x->desde != y->desde ? (x->desde > y->desde) - (x->desde < y->desde) : x->orden - y->orden;
}

static void soltar_rotulos(rotulos *r) {
    for (int i = 0; r && i < r->n; i++) free(r->v[i].prefijo);
    if (r) free(r->v);
    free(r);
}

static rotulos *leer_rotulos(kv_doc *d) {
    struct kv_nav *v = __atomic_load_n(&d->nav, __ATOMIC_ACQUIRE);
    rotulos *r = v ? atomic_load_explicit(&v->rotulos, memory_order_acquire) : NULL;
    if (r) return r;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return NULL;
    r = atomic_load_explicit(&l.nav->rotulos, memory_order_relaxed);
    if (!r && (r = calloc(1, sizeof(*r))) != NULL) {
        haciendo h = {r, 0};
        const bp_val *raiz = kv_de(&l, &l.a, l.catalogo, "PageLabels");
        if (kv_dic(raiz)) kv_arbol(&l, raiz, "Nums", nuevo_rotulo, &h);
        if (r->n > 1) qsort(r->v, (size_t)r->n, sizeof(rotulo), cmp_rotulo);
        if (kv_lectura_falta(d)) { /* se quedarían así */
            soltar_rotulos(r);
            r = NULL;
        } else {
            atomic_store_explicit(&l.nav->rotulos, r, memory_order_release);
        }
    }
    kv_lector_cerrar(&l);
    return r;
}

bool kv_rotulo_de(const kv_doc *d, int pagina, kv_rotulo *s) {
    const rotulos *r = d->nav ? atomic_load_explicit(&d->nav->rotulos, memory_order_acquire) : NULL;
    if (!r) return false;
    int lo = 0, hi = r->n; /* el último que empieza en `pagina` o antes */
    while (lo < hi) {
        int m = lo + (hi - lo) / 2;
        if (r->v[m].desde <= pagina) lo = m + 1;
        else hi = m;
    }
    if (lo == 0) return false;
    const rotulo *e = &r->v[lo - 1];
    *s = (kv_rotulo){e->estilo, e->primero + (pagina - e->desde), e->prefijo};
    return true;
}

char *kv_doc_etiqueta(kv_doc *d, int pagina) {
    kv_rotulo r;
    if (!d || pagina < 0 || pagina >= d->n || !leer_rotulos(d) || !kv_rotulo_de(d, pagina, &r)) return NULL;
    kv_buf b = {0};
    if (r.prefijo) kv_buf_mas(&b, r.prefijo, strlen(r.prefijo));
    if (r.estilo) kv_numero(&b, r.numero, r.estilo);
    return kv_buf_fin(&b);
}

static uint64_t hash(const char *s, size_t n) {
    uint64_t h = 14695981039346656037u;
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 1099511628211u;
    return h;
}

static bool leer_destino(kv_lector *l, bp_arena *ar, bp_val *v, crudo *c, int prof);

static int comparar(const bp_val *a, const char *s, size_t n) {
    size_t m = a->u.str.len < n ? a->u.str.len : n;
    int c = memcmp(a->u.str.s, s, m);
    return c ? c : (a->u.str.len > n) - (a->u.str.len < n);
}

/* Baja por el árbol /Names /Dests guiándose por /Limits. NULL si no está o el árbol no está ordenado. */
static bp_val *por_limites(kv_lector *l, bp_arena *ar, const char *s, size_t n) {
    const bp_val *nodo = kv_de(l, ar, kv_de(l, ar, l->catalogo, "Names"), "Dests");
    for (int prof = 0; prof < PROFUNDIDAD && kv_dic(nodo); prof++) {
        const bp_val *v = kv_de(l, ar, nodo, "Names");
        if (kv_es(v, BP_VAL_ARRAY)) {
            for (int i = 0; i + 1 < v->u.arr.len; i += 2) {
                const bp_val *k = kv_res(l, ar, v->u.arr.items[i]);
                if (kv_es(k, BP_VAL_STR) && comparar(k, s, n) == 0) return v->u.arr.items[i + 1];
            }
            return NULL;
        }
        v = kv_de(l, ar, nodo, "Kids");
        if (!kv_es(v, BP_VAL_ARRAY)) return NULL;
        nodo = NULL;
        for (int lo = 0, hi = v->u.arr.len; lo < hi && !nodo;) {
            int m = lo + (hi - lo) / 2;
            const bp_val *h = kv_res(l, ar, v->u.arr.items[m]), *lim = kv_de(l, ar, h, "Limits");
            if (!kv_es(lim, BP_VAL_ARRAY) || lim->u.arr.len < 2) return NULL;
            const bp_val *a = kv_res(l, ar, lim->u.arr.items[0]), *b = kv_res(l, ar, lim->u.arr.items[1]);
            if (!kv_es(a, BP_VAL_STR) || !kv_es(b, BP_VAL_STR)) return NULL;
            if (comparar(a, s, n) > 0) hi = m;
            else if (comparar(b, s, n) < 0) lo = m + 1;
            else nodo = h;
        }
    }
    return NULL;
}

static void nuevo_nombre(kv_lector *l, bp_arena *ar, struct kv_nav *v, const char *s, size_t n, bp_val *valor) {
    nombre e = {.h = hash(s, n), .orden = v->n_nombres, .directo = -1};
    if (kv_es(valor, BP_VAL_REF)) {
        e.obj = valor->u.ref.num;
    } else {
        crudo c;
        if (!leer_destino(l, ar, valor, &c, PROFUNDIDAD)) return;
        crudo *w = kv_crecer(v->directos, v->n_directos, &v->cap_directos, sizeof(crudo));
        if (!w) return;
        v->directos = w;
        e.directo = v->n_directos;
        w[v->n_directos++] = c;
    }
    nombre *w = kv_crecer(v->nombres, v->n_nombres, &v->cap_nombres, sizeof(nombre));
    if (!w) return;
    v->nombres = w;
    w[v->n_nombres++] = e;
}

static void hoja_nombre(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *valor) {
    if (kv_es(clave, BP_VAL_STR)) nuevo_nombre(l, ar, ctx, clave->u.str.s, clave->u.str.len, valor);
}

static int cmp_nombre(const void *a, const void *b) {
    const nombre *x = a, *y = b;
    return x->h != y->h ? (x->h > y->h) - (x->h < y->h) : (x->orden > y->orden) - (x->orden < y->orden);
}

/* Todos los nombres de una vez: el árbol y, detrás, el diccionario /Dests de los PDF 1.1. */
static void leer_nombres(kv_lector *l) {
    struct kv_nav *v = l->nav;
    if (v->nombres_hechos) return;
    v->nombres_hechos = true;
    bp_arena x;
    bp_arena_init(&x, 16 * 1024);
    const bp_val *raiz = kv_de(l, &x, kv_de(l, &x, l->catalogo, "Names"), "Dests");
    if (kv_dic(raiz)) kv_arbol(l, raiz, "Names", hoja_nombre, v);
    const bp_val *dic = kv_dic(kv_de(l, &x, l->catalogo, "Dests"));
    for (int i = 0; dic && i < dic->u.dict.len && !l->agotado; i++) {
        const char *k = dic->u.dict.kvs[i].key;
        nuevo_nombre(l, &x, v, k, strlen(k), dic->u.dict.kvs[i].val);
    }
    bp_arena_free(&x);
    if (v->n_nombres > 1) qsort(v->nombres, (size_t)v->n_nombres, sizeof(nombre), cmp_nombre);
}

static bool destino_nombre(kv_lector *l, bp_arena *ar, const bp_val *clave, crudo *c, int prof) {
    struct kv_nav *v = l->nav;
    const char *s = clave->u.str.s;
    size_t n = clave->u.str.len;
    if (clave->type == BP_VAL_STR && !v->nombres_hechos && v->busquedas < POR_LIMITES) {
        v->busquedas++;
        bp_val *r = por_limites(l, ar, s, n);
        if (r) return leer_destino(l, ar, r, c, prof);
    }
    leer_nombres(l);
    uint64_t h = hash(s, n);
    int lo = 0, hi = v->n_nombres;
    while (lo < hi) {
        int m = lo + (hi - lo) / 2;
        if (v->nombres[m].h < h) lo = m + 1;
        else hi = m;
    }
    if (lo >= v->n_nombres || v->nombres[lo].h != h) return false;
    if (v->nombres[lo].directo < 0) return leer_destino(l, ar, kv_objeto(l, ar, v->nombres[lo].obj), c, prof);
    *c = v->directos[v->nombres[lo].directo];
    return true;
}

/* `v`: array, nombre, cadena o diccionario con /D. `prof` corta los nombres que llevan a otros nombres. */
static bool leer_destino(kv_lector *l, bp_arena *ar, bp_val *v, crudo *c, int prof) {
    static const struct { const char *s; ajuste tipo; int n; } tipos[] = {
        {"XYZ", A_XYZ, 3},     {"Fit", A_PAGINA, 0},  {"FitH", A_ANCHO, 1},  {"FitV", A_ALTO, 1},
        {"FitR", A_CAJA, 4},   {"FitB", A_PAGINA, 0}, {"FitBH", A_ANCHO, 1}, {"FitBV", A_ALTO, 1},
    };
    v = kv_res(l, ar, v);
    if (kv_es(v, BP_VAL_DICT)) v = kv_de(l, ar, v, "D");
    if (kv_es(v, BP_VAL_STR) || kv_es(v, BP_VAL_NAME)) return prof < 3 && destino_nombre(l, ar, v, c, prof + 1);
    if (!kv_es(v, BP_VAL_ARRAY) || v->u.arr.len < 1) return false;
    *c = (crudo){0, -1, A_XYZ, {NAN, NAN, NAN, NAN}};
    const bp_val *p = v->u.arr.items[0];
    if (kv_es(p, BP_VAL_REF)) {
        c->obj = p->u.ref.num;
    } else if (kv_es(p, BP_VAL_INT) && p->u.i >= 0 && p->u.i < INT32_MAX) { /* solo vale en GoToR, pero se ve */
        c->num = (int)p->u.i;
    } else {
        return false;
    }
    const bp_val *t = v->u.arr.len > 1 ? kv_res(l, ar, v->u.arr.items[1]) : NULL;
    for (size_t i = 0; i < sizeof(tipos) / sizeof(*tipos); i++) {
        if (!bp_val_is_name(t, tipos[i].s)) continue;
        c->tipo = tipos[i].tipo;
        for (int k = 0; k < tipos[i].n && k + 2 < v->u.arr.len; k++) {
            const bp_val *e = kv_res(l, ar, v->u.arr.items[k + 2]);
            double x = bp_val_num(e, (double)NAN);
            if (fabs(x) < 1e9) c->v[k] = (float)x;
        }
        break;
    }
    return true;
}

int kv_destino_crudo(kv_lector *l, bp_arena *ar, const bp_val *v, kv_buf *b) {
    static const struct { const char *s; int n; } tipos[] = {
        [A_XYZ] = {"XYZ", 3}, [A_PAGINA] = {"Fit", 0}, [A_ANCHO] = {"FitH", 1}, [A_ALTO] = {"FitV", 1}, [A_CAJA] = {"FitR", 4},
    };
    crudo c;
    if (!leer_destino(l, ar, (bp_val *)(uintptr_t)v, &c, 0) || c.obj <= 0) return 0;
    kv_buf_f(b, "/%s", tipos[c.tipo].s);
    for (int i = 0; i < tipos[c.tipo].n; i++) {
        kv_buf_car(b, ' ');
        if (isnan(c.v[i])) kv_buf_f(b, "null");
        else kv_esc_num(b, round((double)c.v[i] * 1000.0) / 1000.0);
    }
    return c.obj;
}

static const kv_destino SIN_DESTINO = {-1, NAN, NAN, 0.0f};

static bool situar(kv_lector *l, bp_arena *ar, const crudo *c, kv_destino *r) {
    preparar_paginas(l);
    int pagina = c->obj == 0 ? c->num : kv_pagina_de(l, c->obj);
    if (pagina < 0 || pagina >= l->b->page_count) return false;
    *r = (kv_destino){pagina, NAN, NAN, 0.0f};
    double x = NAN, y = NAN;
    switch (c->tipo) {
    case A_PAGINA: r->zoom = -1.0f; return true;
    case A_ALTO: r->zoom = -1.0f; x = c->v[0]; break;
    case A_ANCHO: r->zoom = -2.0f; y = c->v[0]; break;
    case A_CAJA: break;
    case A_XYZ:
        x = c->v[0];
        y = c->v[1];
        if (c->v[2] > 0.0f) r->zoom = c->v[2];
        break;
    }
    bp_page_resolved p;
    if ((isnan(x) && isnan(y) && c->tipo != A_CAJA) || !kv_pagina(l, ar, pagina, &p)) return true;
    if (c->tipo == A_CAJA) {
        kv_rect caja;
        if (kv_caja(&p, (const double[4]){c->v[0], c->v[1], c->v[2], c->v[3]}, &caja)) {
            r->x = caja.x0;
            r->y = caja.y0;
        }
        return true;
    }
    bp_mat m = kv_matriz_pagina(&p);
    double w, h;
    kv_tamano(&p, &w, &h);
    /* con la página tumbada, el alto del PDF es el ancho de la pantalla: lo que falte se queda en NAN */
    double px = (m.a != 0.0 ? m.a * x : m.c * y) + m.e, py = (m.d != 0.0 ? m.d * y : m.b * x) + m.f;
    if (!isnan(px)) r->x = (float)bp_clampd(px, 0.0, w);
    if (!isnan(py)) r->y = (float)bp_clampd(py, 0.0, h);
    return true;
}

static const char *base_uri(kv_lector *l) {
    if (!l->base_leida) {
        l->base_leida = true;
        const bp_val *v = kv_de(l, &l->a, kv_de(l, &l->a, l->catalogo, "URI"), "Base");
        if (kv_es(v, BP_VAL_STR)) l->base = kv_uri((const uint8_t *)v->u.str.s, v->u.str.len, NULL);
    }
    return l->base;
}

/* /Dest o /A de un enlace o de una entrada del índice. `pagina`: la del enlace, o -1. Solo se siguen GoTo, URI y las
 * cuatro acciones con nombre de cambiar de página: ni otros ficheros, ni programas, ni JavaScript. */
static bool leer_accion(kv_lector *l, bp_arena *ar, const bp_val *dic, int pagina, kv_destino *dst, char **uri) {
    *dst = SIN_DESTINO;
    *uri = NULL;
    crudo c;
    bp_val *v = bp_dict_get(dic, "Dest");
    if (v && leer_destino(l, ar, v, &c, 0) && situar(l, ar, &c, dst)) return true;
    const bp_val *a = kv_de(l, ar, dic, "A"), *s = kv_de(l, ar, a, "S");
    if (bp_val_is_name(s, "GoTo")) {
        return leer_destino(l, ar, bp_dict_get(kv_dic(a), "D"), &c, 0) && situar(l, ar, &c, dst);
    }
    if (bp_val_is_name(s, "URI")) {
        v = kv_de(l, ar, a, "URI");
        if (kv_es(v, BP_VAL_STR)) *uri = kv_uri((const uint8_t *)v->u.str.s, v->u.str.len, base_uri(l));
        return *uri != NULL;
    }
    if (bp_val_is_name(s, "Named")) {
        const bp_val *n = kv_de(l, ar, a, "N");
        int ir = bp_val_is_name(n, "FirstPage") ? 0
               : bp_val_is_name(n, "LastPage") ? l->b->page_count - 1
               : pagina >= 0 && bp_val_is_name(n, "NextPage") ? pagina + 1
               : pagina >= 0 && bp_val_is_name(n, "PrevPage") ? pagina - 1 : -1;
        if (ir < 0 || ir >= l->b->page_count) return false;
        dst->pagina = ir;
        return true;
    }
    return false;
}

int kv_accion_pagina(kv_lector *l, bp_arena *ar, const bp_val *dic) {
    kv_destino r;
    char *uri;
    (void)leer_accion(l, ar, dic, -1, &r, &uri);
    free(uri);
    return r.pagina;
}

int kv_doc_indice(kv_doc *d, kv_entrada **lista) {
    typedef struct pendiente { int obj, nivel; } pendiente;
    if (!lista) return 0;
    *lista = NULL;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return 0;
    kv_entrada *v = NULL;
    pendiente *pila = NULL;
    int n = 0, cap = 0, np = 0, cap_p = 0, n_obj = l.b->xref_cap;
    uint8_t *vistos = calloc((size_t)n_obj / 8 + 1, 1);
    const bp_val *sig = bp_dict_get(kv_dic(kv_de(&l, &l.a, l.catalogo, "Outlines")), "First");
    int obj = kv_num_ref(sig), nivel = 0;
    while (vistos && n < TOPE_INDICE) {
        if (obj <= 0 || obj >= n_obj || (vistos[obj >> 3] >> (obj & 7) & 1)) {
            if (np == 0) break;
            obj = pila[--np].obj;
            nivel = pila[np].nivel;
            continue;
        }
        vistos[obj >> 3] |= (uint8_t)(1u << (obj & 7));
        if (!kv_paso(&l)) break;
        const bp_val *e = kv_dic(kv_objeto(&l, &l.t, obj));
        obj = 0;
        if (!e) continue;
        kv_entrada *w = kv_crecer(v, n, &cap, sizeof(kv_entrada));
        if (!w) break;
        v = w;
        char *titulo = kv_texto_de(&l, &l.t, e, "Title", KV_LINEA);
        if (!titulo && !(titulo = calloc(1, 1))) break;
        v[n] = (kv_entrada){.titulo = titulo, .nivel = nivel < TOPE_NIVEL ? nivel : TOPE_NIVEL,
                            .abierta = bp_val_int(kv_de(&l, &l.t, e, "Count"), 0) >= 0};
        leer_accion(&l, &l.t, e, -1, &v[n].destino, &v[n].uri);
        n++;
        /* primero lo de dentro; el hermano, a la pila */
        const bp_val *dentro = bp_dict_get(e, "First");
        sig = bp_dict_get(e, "Next");
        if (kv_es(sig, BP_VAL_REF)) {
            pendiente *p = kv_crecer(pila, np, &cap_p, sizeof(pendiente));
            if (!p) break;
            pila = p;
            pila[np++] = (pendiente){sig->u.ref.num, nivel};
        }
        if (kv_es(dentro, BP_VAL_REF)) {
            obj = dentro->u.ref.num;
            nivel++;
        }
    }
    free(pila);
    free(vistos);
    kv_lector_cerrar(&l);
    *lista = v;
    return n;
}

void kv_indice_liberar(kv_entrada *lista, int n) {
    for (int i = 0; lista && i < n; i++) {
        free(lista[i].titulo);
        free(lista[i].uri);
    }
    free(lista);
}

bool kv_anotacion_visible(kv_lector *l, bp_arena *ar, const bp_val *an) {
    if (bp_val_int(kv_de(l, ar, an, "F"), 0) & (2 | 32)) return false; /* Hidden, NoView */
    const bp_val *oc = bp_dict_get(an, "OC");
    return !oc || bp_oc_visible(l->b, ar, oc);
}

/* Botón de un formulario sin más función que su acción: a efectos del lector, un enlace. */
static bool es_boton(kv_lector *l, bp_arena *ar, const bp_val *an) {
    const bp_val *tipo = NULL, *marcas = NULL;
    for (int i = 0; i < 8 && kv_dic(an) && !(tipo && marcas); i++, an = kv_de(l, ar, an, "Parent")) {
        if (!tipo) tipo = kv_de(l, ar, an, "FT");
        if (!marcas) marcas = kv_de(l, ar, an, "Ff");
    }
    return bp_val_is_name(tipo, "Btn") && (bp_val_int(marcas, 0) & 1 << 16) != 0;
}

/* Cajas de /QuadPoints, si están todas dentro de /Rect; si no, 0 y manda /Rect (12.5.6.5). */
static int cuadros(kv_lector *l, bp_arena *ar, const bp_val *an, const double r[4], double (*c)[4]) {
    const bp_val *q = kv_de(l, ar, an, "QuadPoints");
    int n = kv_es(q, BP_VAL_ARRAY) ? q->u.arr.len / 8 : 0;
    if (n > TOPE_CUADROS) return 0;
    double x0 = fmin(r[0], r[2]) - 1, x1 = fmax(r[0], r[2]) + 1, y0 = fmin(r[1], r[3]) - 1, y1 = fmax(r[1], r[3]) + 1;
    for (int i = 0; i < n; i++) {
        double p[8];
        if (!kv_numeros(l, ar, q, i * 8, 8, p)) return 0;
        c[i][0] = fmin(fmin(p[0], p[2]), fmin(p[4], p[6]));
        c[i][1] = fmin(fmin(p[1], p[3]), fmin(p[5], p[7]));
        c[i][2] = fmax(fmax(p[0], p[2]), fmax(p[4], p[6]));
        c[i][3] = fmax(fmax(p[1], p[3]), fmax(p[5], p[7]));
        if (c[i][0] < x0 || c[i][1] < y0 || c[i][2] > x1 || c[i][3] > y1) return 0;
    }
    return n;
}

int kv_doc_enlaces(kv_doc *d, int pagina, kv_enlace **lista) {
    if (!lista) return 0;
    *lista = NULL;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return 0;
    kv_enlace *v = NULL;
    int n = 0, cap = 0;
    bp_page_resolved p;
    const bp_val *ans = kv_anotaciones_pagina(&l, pagina, &p);
    int total = kv_es(ans, BP_VAL_ARRAY) ? ans->u.arr.len : 0;
    for (int i = 0; i < total && n < TOPE_ANOTACIONES && kv_paso(&l); i++) {
        const bp_val *an = kv_dic(kv_res(&l, &l.t, ans->u.arr.items[i])), *tipo = kv_de(&l, &l.t, an, "Subtype");
        double r[4], c[TOPE_CUADROS][4];
        if (!bp_val_is_name(tipo, "Link") &&
            !(bp_val_is_name(tipo, "Widget") && bp_dict_get(an, "A") && es_boton(&l, &l.t, an)))
            continue;
        if (!kv_rect_de(&l, &l.t, an, "Rect", r) || !kv_anotacion_visible(&l, &l.t, an)) continue;
        if (!kv_geometria_anotaciones(&l, pagina, &p)) break;
        kv_destino dst;
        char *uri;
        if (!leer_accion(&l, &l.t, an, pagina, &dst, &uri)) continue;
        int nc = cuadros(&l, &l.t, an, r, c);
        if (nc == 0) {
            memcpy(c[0], r, sizeof(r));
            nc = 1;
        }
        for (int k = 0; k < nc; k++) {
            kv_rect caja;
            if (!kv_caja(&p, c[k], &caja)) continue;
            kv_enlace *w = kv_crecer(v, n, &cap, sizeof(kv_enlace));
            if (!w) break;
            v = w;
            char *copia = uri ? strdup(uri) : NULL;
            if (uri && !copia) break;
            v[n++] = (kv_enlace){caja, dst, copia};
        }
        free(uri);
    }
    kv_lector_cerrar(&l);
    *lista = v;
    return n;
}

void kv_enlaces_liberar(kv_enlace *lista, int n) {
    for (int i = 0; lista && i < n; i++) free(lista[i].uri);
    free(lista);
}

void kv_nav_olvidar(kv_doc *d) {
    struct kv_nav *v = d->nav;
    if (!v) return;
    free(v->obj);
    free(v->her);
    free(v->herencias);
    free(v->pagina_de);
    free(v->nombres);
    free(v->directos);
    v->obj = v->her = v->pagina_de = NULL;
    v->herencias = NULL;
    v->nombres = NULL;
    v->directos = NULL;
    v->n_paginas = v->n_her = v->cap_her = v->n_obj = v->busquedas = v->n_nombres = v->cap_nombres = v->n_directos = v->cap_directos = 0;
    v->preguntas_ms = 0;
    v->paginas_hechas = v->del_motor = v->torcido = v->nombres_hechos = v->info_buscada = false;
}

void kv_nav_liberar(kv_doc *d) {
    struct kv_nav *v = d->nav;
    if (!v) return;
    kv_nav_olvidar(d);
    soltar_rotulos(atomic_load(&v->rotulos));
    free(v);
    d->nav = NULL;
}
