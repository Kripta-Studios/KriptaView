/* SPDX-License-Identifier: AGPL-3.0-only */
/* Capas: los grupos de contenido opcional del PDF (ISO 32000-1, 8.11), para verlos en una lista y encenderlos o apagarlos.
 *
 * El motor saca al abrir los que el documento trae apagados y los consulta en cada dibujo (bp_doc.oc_off). Aquí se lleva
 * el estado común, con un número de versión que sube a cada cambio, y cada instancia del motor se pone al día cuando
 * alguien la toma (kv_lectura_tomar y kv_dibujo_tomar) y su versión no es esa. Así un cambio no espera a los dibujos en
 * marcha y las instancias que se abran después salen también bien.
 *
 * Como el motor, solo se hace caso de la configuración por omisión (/D) y no de /AS, que la cambia según se esté viendo,
 * imprimiendo o exportando. */
#include "kv_nav_interno.h"

enum {
    TOPE_CAPAS = 1 << 14,   /* filas de la lista */
    TOPE_GRUPOS = 1 << 16,  /* de contenido opcional, los que lee el motor */
    TOPE_RADIO = 1 << 18,   /* miembros de /RBGroups, entre todos */
    HONDURA = 64
};

typedef struct numeros { int *v, n, cap; } numeros;

struct kv_capas {
    kv_capa *v;              /* las filas; `encendida` no vale aquí */
    int n, cap;
    /* Todos los grupos que salen en alguna parte, por número de objeto. Lo que sigue va por su posición aquí. */
    numeros id;
    bool *bloqueada, *inicial, *apagada; /* `apagada`, bajo mu_capas: lo único que cambia una vez publicado */
    numeros miembros, fines; /* grupos de radio, uno detrás de otro: sus miembros y dónde acaba cada uno */
};

static bool meter(numeros *a, int x) {
    int *v = kv_crecer(a->v, a->n, &a->cap, sizeof(int));
    if (!v) return false;
    a->v = v;
    v[a->n++] = x;
    return true;
}

static int cmp(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

/* Posición del grupo, o -1. */
static int sitio(const numeros *a, int id) {
    const int *p = a->n ? bsearch(&id, a->v, (size_t)a->n, sizeof(int), cmp) : NULL;
    return p ? (int)(p - a->v) : -1;
}

static void soltar(struct kv_capas *c) {
    if (!c) return;
    kv_capas_liberar(c->v, c->n);
    free(c->id.v);
    free(c->bloqueada);
    free(c->inicial);
    free(c->apagada);
    free(c->miembros.v);
    free(c->fines.v);
    free(c);
}

/* ==================== Lectura ==================== */

static int ref(const bp_val *v) { return kv_es(v, BP_VAL_REF) && v->u.ref.num > 0 ? v->u.ref.num : 0; }

/* Las referencias de una lista, hasta que `a` tenga `tope`. */
static void referencias(const bp_val *lista, numeros *a, int tope) {
    for (int i = 0; kv_es(lista, BP_VAL_ARRAY) && i < lista->u.arr.len && a->n < tope; i++)
        if (ref(lista->u.arr.items[i]) && !meter(a, ref(lista->u.arr.items[i]))) return;
}

/* Fila nueva; se queda con `nombre`. */
static bool fila(struct kv_capas *c, char *nombre, int id, int nivel, bool aparte) {
    kv_capa *v = c->n < TOPE_CAPAS ? kv_crecer(c->v, c->n, &c->cap, sizeof(kv_capa)) : NULL;
    if (v) c->v = v;
    if (!v || (!nombre && !(nombre = calloc(1, 1)))) {
        free(nombre);
        return false;
    }
    v[c->n++] = (kv_capa){.nombre = nombre, .id = id, .nivel = nivel, .aparte = aparte};
    return true;
}

/* Fila de un grupo. false: no caben más. */
static bool fila_grupo(kv_lector *l, struct kv_capas *c, const bp_val *dic, int id, int nivel, bool aparte) {
    if (!dic || bp_val_is_name(kv_de(l, &l->t, dic, "Type"), "OCMD")) return true;
    return fila(c, kv_texto_de(l, &l->t, dic, "Name", KV_LINEA), id, nivel, aparte);
}

/* /Order: grupos y listas. Una lista que empieza por un texto es una colección con ese rótulo; si no, son las capas de
 * dentro de la que va delante. Cada lista con número de objeto se recorre una sola vez. */
static void leer_orden(kv_lector *l, struct kv_capas *c, const bp_val *orden) {
    struct { const bp_val *lista; int i, nivel; bool tras_grupo; } pila[HONDURA];
    int np = 0, n_obj = l->b->xref_cap;
    uint8_t *vistos = calloc((size_t)n_obj / 8 + 1, 1);
    if (!vistos || !kv_es(orden, BP_VAL_ARRAY)) {
        free(vistos);
        return;
    }
    pila[np].lista = orden;
    pila[np].i = pila[np].nivel = 0;
    pila[np++].tras_grupo = false;
    while (np > 0 && kv_paso(l)) {
        int k = np - 1, nivel = pila[k].nivel;
        if (pila[k].i >= pila[k].lista->u.arr.len) {
            np--;
            continue;
        }
        bp_val *e = pila[k].lista->u.arr.items[pila[k].i++];
        int o = ref(e);
        const bp_val *v = kv_res(l, &l->t, e);
        if (kv_es(v, BP_VAL_DICT) && o) {
            if (!fila_grupo(l, c, v, o, nivel, false)) break;
            pila[k].tras_grupo = true;
        } else if (kv_es(v, BP_VAL_ARRAY) && np < HONDURA) {
            if (o) {
                if (o >= n_obj || (vistos[o >> 3] >> (o & 7) & 1)) continue;
                vistos[o >> 3] |= (uint8_t)(1u << (o & 7));
                v = kv_objeto(l, &l->a, o); /* tiene que durar más que este elemento */
                if (!kv_es(v, BP_VAL_ARRAY)) continue;
            }
            const bp_val *primero = v->u.arr.len > 0 ? kv_res(l, &l->t, v->u.arr.items[0]) : NULL;
            bool rotulo = kv_es(primero, BP_VAL_STR);
            if (rotulo && !fila(c, kv_cadena((const uint8_t *)primero->u.str.s, primero->u.str.len, KV_LINEA), 0, nivel, false))
                break;
            pila[np].lista = v;
            pila[np].i = rotulo;
            pila[np].nivel = nivel + (rotulo || pila[k].tras_grupo);
            pila[np++].tras_grupo = false;
            if (rotulo) pila[k].tras_grupo = false;
        }
    }
    free(vistos);
}

/* `todos` son los de /OCGs. */
static bool rellenar(kv_lector *l, struct kv_capas *c, const bp_val *oc, numeros *todos) {
    const bp_val *d = kv_de(l, &l->a, oc, "D"), *orden = kv_de(l, &l->a, d, "Order");
    referencias(kv_de(l, &l->a, oc, "OCGs"), todos, TOPE_GRUPOS);

    /* antes que los nombres: si se agota el presupuesto, que lo que se pueda cambiar sea lo que toca */
    numeros fijas = {0};
    referencias(kv_de(l, &l->a, d, "Locked"), &fijas, TOPE_GRUPOS);
    const bp_val *radio = kv_de(l, &l->a, d, "RBGroups");
    for (int i = 0; kv_es(radio, BP_VAL_ARRAY) && i < radio->u.arr.len && c->miembros.n < TOPE_RADIO && kv_paso(l); i++) {
        int antes = c->miembros.n;
        referencias(kv_res(l, &l->t, radio->u.arr.items[i]), &c->miembros, TOPE_RADIO);
        if (c->miembros.n - antes < 2 || !meter(&c->fines, c->miembros.n)) c->miembros.n = antes;
    }
    leer_orden(l, c, orden);

    bool bien = true;
    for (int i = 0; i < todos->n; i++) bien = bien && meter(&c->id, todos->v[i]);
    for (int i = 0; i < c->n; i++) bien = bien && (c->v[i].id == 0 || meter(&c->id, c->v[i].id));
    for (int i = 0; i < c->miembros.n; i++) bien = bien && meter(&c->id, c->miembros.v[i]);
    for (int i = 0; i < l->b->oc_n_off; i++) bien = bien && meter(&c->id, l->b->oc_off[i]);
    if (c->id.n > 1) qsort(c->id.v, (size_t)c->id.n, sizeof(int), cmp);
    int n = 0;
    for (int i = 0; i < c->id.n; i++)
        if (n == 0 || c->id.v[n - 1] != c->id.v[i]) c->id.v[n++] = c->id.v[i];
    c->id.n = n;

    c->bloqueada = calloc((size_t)n + 1, sizeof(bool));
    c->inicial = calloc((size_t)n + 1, sizeof(bool));
    c->apagada = calloc((size_t)n + 1, sizeof(bool));
    bool *puesta = calloc((size_t)n + 1, sizeof(bool));
    bien = bien && c->bloqueada && c->inicial && c->apagada && puesta;
    if (bien) {
        for (int i = 0; i < l->b->oc_n_off; i++) c->inicial[sitio(&c->id, l->b->oc_off[i])] = true;
        memcpy(c->apagada, c->inicial, (size_t)n * sizeof(bool));
        for (int i = 0; i < fijas.n; i++) {
            int k = sitio(&c->id, fijas.v[i]);
            if (k >= 0) c->bloqueada[k] = true;
        }
        for (int i = 0; i < c->n; i++)
            if (c->v[i].id) puesta[sitio(&c->id, c->v[i].id)] = true;
        /* las que /Order no nombra, detrás; si no hay /Order, son la lista */
        for (int i = 0; i < todos->n && kv_paso(l); i++) {
            int k = sitio(&c->id, todos->v[i]);
            if (puesta[k]) continue;
            puesta[k] = true;
            const bp_val *dic = kv_objeto(l, &l->t, todos->v[i]);
            if (!fila_grupo(l, c, kv_es(dic, BP_VAL_DICT) ? dic : NULL, todos->v[i], 0, orden != NULL)) break;
        }
        /* de número de objeto a posición, y a qué grupo de radio va cada fila: el primero en que salga */
        int *radio_de = calloc((size_t)n + 1, sizeof(int));
        bien = radio_de != NULL;
        for (int g = c->fines.n - 1, i = c->miembros.n - 1; g >= 0 && bien; g--)
            for (int desde = g ? c->fines.v[g - 1] : 0; i >= desde; i--) {
                c->miembros.v[i] = sitio(&c->id, c->miembros.v[i]);
                radio_de[c->miembros.v[i]] = g + 1;
            }
        for (int i = 0; i < c->n && bien; i++) {
            int k = c->v[i].id ? sitio(&c->id, c->v[i].id) : -1;
            if (k < 0) continue;
            c->v[i].grupo = radio_de[k];
            c->v[i].bloqueada = c->bloqueada[k];
        }
        free(radio_de);
    }
    free(puesta);
    free(fijas.v);
    return bien;
}

/* Las del documento, leídas la primera vez. NULL sin memoria. */
static struct kv_capas *capas_de(kv_doc *d) {
    if (!d) return NULL;
    pthread_mutex_lock(&d->mu_capas);
    struct kv_capas *c = d->capas;
    pthread_mutex_unlock(&d->mu_capas);
    if (c) return c;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return NULL;
    pthread_mutex_lock(&d->mu_capas); /* quizá las ha leído otro mientras se esperaba */
    c = d->capas;
    pthread_mutex_unlock(&d->mu_capas);
    if (!c && (c = calloc(1, sizeof(*c))) != NULL) {
        /* sin capas leídas nadie ha podido cambiar nada: l.b tiene lo que trae el documento */
        numeros todos = {0};
        const bp_val *oc = kv_dic(kv_de(&l, &l.a, l.catalogo, "OCProperties"));
        if (rellenar(&l, c, oc, &todos) && !kv_lectura_falta(d)) { /* si no, se quedarían así */
            pthread_mutex_lock(&d->mu_capas);
            d->capas = c;
            pthread_mutex_unlock(&d->mu_capas);
        } else {
            soltar(c);
            c = NULL;
        }
        free(todos.v);
    }
    kv_lector_cerrar(&l);
    return c;
}

int kv_doc_capas(kv_doc *d, kv_capa **lista) {
    if (!lista) return 0;
    *lista = NULL;
    struct kv_capas *c = capas_de(d);
    if (!c || c->n == 0) return 0;
    kv_capa *v = malloc((size_t)c->n * sizeof(*v));
    if (!v) return 0;
    int n = 0;
    for (; n < c->n; n++) {
        v[n] = c->v[n];
        if (!(v[n].nombre = strdup(c->v[n].nombre))) break;
    }
    pthread_mutex_lock(&d->mu_capas);
    for (int i = 0; i < n; i++) v[i].encendida = v[i].id && !c->apagada[sitio(&c->id, v[i].id)];
    pthread_mutex_unlock(&d->mu_capas);
    *lista = v;
    return n;
}

void kv_capas_liberar(kv_capa *lista, int n) {
    for (int i = 0; lista && i < n; i++) free(lista[i].nombre);
    free(lista);
}

/* ==================== Cambio ==================== */

/* Tras cambiar `apagada`, con mu_capas; lo suelta. Primero la versión y luego los textos: así el que se esté sacando con
 * el estado anterior o ve la versión nueva y no se guarda, o ya está guardado y se tira aquí. */
static void publicar(kv_doc *d, struct kv_capas *c) {
    atomic_store(&d->capas_cambiadas, memcmp(c->apagada, c->inicial, (size_t)c->id.n * sizeof(bool)) != 0);
    atomic_fetch_add(&d->version, 1);
    pthread_mutex_unlock(&d->mu_capas);
    kv_textos_recortar(d);
}

kv_err kv_doc_capa_poner(kv_doc *d, int id, bool encendida) {
    if (!d || id <= 0) return KV_E_ARGUMENTO;
    struct kv_capas *c = capas_de(d);
    if (!c) return KV_E_MEMORIA;
    int k = sitio(&c->id, id);
    if (k < 0) return KV_E_ARGUMENTO;
    kv_err e = KV_OK;
    pthread_mutex_lock(&d->mu_capas);
    if (c->apagada[k] != encendida) { /* ya está así */
        pthread_mutex_unlock(&d->mu_capas);
        return KV_OK;
    }
    if (c->bloqueada[k]) e = KV_E_ARGUMENTO;
    /* al encender una, se apagan las otras de sus grupos de radio: primero se mira si se puede */
    for (int vuelta = 0; encendida && vuelta < 2 && !e; vuelta++) {
        for (int g = 0, desde = 0; g < c->fines.n; desde = c->fines.v[g++]) {
            const int *m = c->miembros.v;
            int hasta = c->fines.v[g], i = desde;
            while (i < hasta && m[i] != k) i++;
            if (i == hasta) continue;
            for (i = desde; i < hasta; i++) {
                if (m[i] == k || c->apagada[m[i]]) continue;
                if (vuelta) c->apagada[m[i]] = true;
                else if (c->bloqueada[m[i]]) e = KV_E_ARGUMENTO;
            }
        }
    }
    if (e) {
        pthread_mutex_unlock(&d->mu_capas);
        return e;
    }
    c->apagada[k] = !encendida;
    publicar(d, c);
    return KV_OK;
}

void kv_doc_capas_reponer(kv_doc *d) {
    if (!d || !atomic_load(&d->capas_cambiadas)) return;
    pthread_mutex_lock(&d->mu_capas);
    memcpy(d->capas->apagada, d->capas->inicial, (size_t)d->capas->id.n * sizeof(bool));
    publicar(d, d->capas);
}

unsigned kv_doc_version(const kv_doc *d) { return d ? atomic_load(&((kv_doc *)(uintptr_t)d)->version) : 0; }

/* ==================== En el motor ==================== */

void kv_capas_aplicar(kv_doc *d, bp_doc *b, unsigned *version) {
    if (*version == atomic_load(&d->version)) return;
    pthread_mutex_lock(&d->mu_capas);
    const struct kv_capas *c = d->capas;
    /* La lista del motor vive en la memoria de su documento, que no se puede soltar por partes: la primera vez se pide
     * para todos los grupos y después se reutiliza. Sin memoria se queda como estaba y se vuelve a intentar. */
    int *off = *version ? b->oc_off : bp_arena_alloc(&b->meta_arena, (size_t)c->id.n * sizeof(int));
    if (off) {
        int n = 0;
        for (int i = 0; i < c->id.n; i++)
            if (c->apagada[i]) off[n++] = c->id.v[i];
        b->oc_off = off;
        b->oc_n_off = n;
        *version = atomic_load(&d->version);
    }
    pthread_mutex_unlock(&d->mu_capas);
    if (!off) return;
    /* lo que recuerda de cada objeto; si el documento no apagaba nada, no lo ha pedido */
    if (!b->oc_memo && b->xref_cap > 0 && (b->oc_memo = bp_arena_alloc(&b->meta_arena, (size_t)b->xref_cap * sizeof(*b->oc_memo))) != NULL)
        b->oc_memo_n = b->xref_cap;
    if (b->oc_memo) memset(b->oc_memo, 0, (size_t)b->oc_memo_n * sizeof(*b->oc_memo));
    b->cuenta.pasos_capas = b->cuenta.dec_capas = 0; /* la de quien pregunta sin dibujar: el texto y los enlaces */
    bp_trim_caches(b); /* guarda formularios ya dibujados */
}

void kv_capas_soltar(kv_doc *d) {
    soltar(d->capas);
    d->capas = NULL;
}
