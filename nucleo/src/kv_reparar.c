/* SPDX-License-Identifier: AGPL-3.0-only */
/* PDF con la tabla de referencias dañada o ausente: se recorre el fichero buscando «n g obj», gana la última copia de
 * cada objeto y se añade detrás una tabla nueva. El original queda intacto delante, así que sus posiciones valen. Lo usa
 * kv_doc.c solo cuando el motor no puede abrir el fichero, no encuentra su primera página o la tabla está corrida.
 *
 * También cuando va cifrado con contraseña y el árbol de páginas está dentro de un flujo de objetos: sin ella el motor
 * no lo ve y no abre. Se le da un catálogo de mentira, /KvFalso, para que abra y pida la contraseña, y se apunta el de
 * verdad en /KvRoot; kv_descifrar lo devuelve a su sitio, y el resultado, ya en claro, vuelve a pasar por aquí. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kv_escribir.h"

enum { MAX_NUM = 8388607 }; /* el mayor número de objeto que admite la norma */

typedef struct objeto {
    int num, gen;
    size_t pos;
    int stm;     /* el flujo de objetos que lo contiene, o 0 */
    int i;       /* su lugar en él */
    bool es_stm; /* es un flujo de objetos */
} objeto;

typedef struct reparo {
    const uint8_t *d;
    size_t n;
    objeto *o;
    int n_o, cap_o;
    size_t *tr;    /* tráileres: posición de su diccionario */
    int n_tr, cap_tr;
    int mayor, raiz, info, cifra, gen_cifra;
    char id[300];  /* /ID ya escrito, o vacío */
    kv_buf b;      /* cabecera si falta, los datos y la cola */
    size_t antes;  /* bytes de cabecera añadidos */
    size_t cola;   /* donde empieza lo añadido detrás */
} reparo;

static bool blanco(uint8_t c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == 0; }
static bool cifra(uint8_t c) { return c >= '0' && c <= '9'; }
static bool letra(uint8_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

static const uint8_t *buscar(const uint8_t *d, size_t n, const char *t) {
    size_t m = strlen(t);
    for (const uint8_t *p = d, *fin = d + n; n >= m && p <= fin - m; p++) {
        p = memchr(p, t[0], (size_t)(fin - p) - m + 1);
        if (!p) return NULL;
        if (memcmp(p, t, m) == 0) return p;
    }
    return NULL;
}

static bool apuntar(reparo *r, objeto o) {
    objeto *v = kv_crecer(r->o, r->n_o, &r->cap_o, sizeof(*v));
    if (!v) return false;
    r->o = v;
    v[r->n_o++] = o;
    return true;
}

static bool apuntar_trailer(reparo *r, size_t pos) {
    size_t *v = kv_crecer(r->tr, r->n_tr, &r->cap_tr, sizeof(*v));
    if (!v) return false;
    r->tr = v;
    v[r->n_tr++] = pos;
    return true;
}

/* Número que acaba justo antes de `*p`, con blancos detrás; -1 si no lo hay. */
static int64_t numero_atras(const uint8_t *d, size_t *p) {
    size_t i = *p, fin;
    while (i > 0 && blanco(d[i - 1])) i--;
    if (i == *p) return -1;
    fin = i;
    while (i > 0 && fin - i < 10 && cifra(d[i - 1])) i--;
    if (i == fin || (i > 0 && cifra(d[i - 1]))) return -1;
    int64_t x = 0;
    for (size_t k = i; k < fin; k++) x = x * 10 + (d[k] - '0');
    *p = i;
    return x;
}

/* /Length escrito directamente en el diccionario [d, d+n); 0 si no está o es una referencia. */
static size_t largo_directo(const uint8_t *d, size_t n) {
    const uint8_t *p = buscar(d, n, "/Length"), *fin = d + n;
    while (p && p + 7 < fin && !blanco(p[7])) p = buscar(p + 7, (size_t)(fin - p) - 7, "/Length");
    if (!p) return 0;
    p += 7;
    while (p < fin && blanco(*p)) p++;
    size_t x = 0;
    for (int k = 0; p < fin && cifra(*p) && k < 12; k++) x = x * 10 + (size_t)(*p++ - '0');
    while (p < fin && blanco(*p)) p++;
    return p < fin && cifra(*p) ? 0 : x;
}

static bool recorrer(reparo *r) {
    const uint8_t *d = r->d;
    size_t n = r->n, cuerpo = 0;
    bool sin_fin = false; /* no quedan «endstream» */
    objeto *o = NULL;
    for (size_t p = 1; p + 3 <= n;) {
        uint8_t c = d[p];
        if (c == 'o' && d[p + 1] == 'b' && d[p + 2] == 'j' && blanco(d[p - 1]) && !(p + 3 < n && letra(d[p + 3]))) {
            size_t q = p;
            int64_t gen = numero_atras(d, &q), num = gen >= 0 ? numero_atras(d, &q) : -1;
            if (num > 0 && num <= MAX_NUM && gen <= 65535) {
                if (!apuntar(r, (objeto){.num = (int)num, .gen = (int)gen, .pos = q})) return false;
                o = &r->o[r->n_o - 1];
                if (num > r->mayor) r->mayor = (int)num;
                cuerpo = p + 3;
            }
            p += 3;
        } else if (c == 't' && p + 7 <= n && memcmp(d + p, "trailer", 7) == 0) {
            if (!apuntar_trailer(r, p + 7)) return false;
            p += 7;
            o = NULL;
        } else if (c == 's' && o && p + 7 <= n && memcmp(d + p, "stream", 6) == 0 && (d[p + 6] == '\n' || d[p + 6] == '\r')) {
            size_t q = p, ini = p + 7;
            while (q > cuerpo && blanco(d[q - 1])) q--;
            if (q < cuerpo + 2 || d[q - 1] != '>' || d[q - 2] != '>') { p += 6; continue; }
            if (d[p + 6] == '\r' && ini < n && d[ini] == '\n') ini++;
            if (buscar(d + cuerpo, q - cuerpo, "/ObjStm")) o->es_stm = true;
            else if (buscar(d + cuerpo, q - cuerpo, "/XRef") && !apuntar_trailer(r, cuerpo)) return false;
            size_t l = largo_directo(d + cuerpo, q - cuerpo), fin = l < n - ini ? ini + l : n;
            while (fin < n && blanco(d[fin])) fin++;
            if (l == 0 || n - fin < 9 || memcmp(d + fin, "endstream", 9) != 0) {
                const uint8_t *e = sin_fin ? NULL : buscar(d + ini, n - ini, "endstream");
                sin_fin = !e;
                fin = e ? (size_t)(e - d) : ini;
            }
            p = cuerpo = fin > p ? fin : p + 6;
            o = NULL;
        } else {
            p++;
        }
    }
    return true;
}

static int por_numero(const void *a, const void *b) {
    const objeto *x = a, *y = b;
    if (x->num != y->num) return x->num < y->num ? -1 : 1;
    if (x->pos != y->pos) return x->pos < y->pos ? -1 : 1;
    return x->i < y->i ? -1 : x->i > y->i;
}

/* Ordena por número y deja la última copia de cada objeto. */
static void ordenar(reparo *r) {
    int n = 0;
    if (r->n_o) qsort(r->o, (size_t)r->n_o, sizeof(*r->o), por_numero);
    for (int i = 0; i < r->n_o; i++) {
        if (n && r->o[n - 1].num == r->o[i].num) n--;
        r->o[n++] = r->o[i];
    }
    r->n_o = n;
}

static const objeto *hallar(const reparo *r, int num) {
    for (int a = 0, b = r->n_o - 1; a <= b;) {
        int m = a + (b - a) / 2;
        if (r->o[m].num == num) return &r->o[m];
        if (r->o[m].num < num) a = m + 1;
        else b = m - 1;
    }
    return NULL;
}

static void fila(uint8_t *x, int tipo, uint64_t a, unsigned b) {
    x[0] = (uint8_t)tipo;
    for (int i = 0; i < 6; i++) x[1 + i] = (uint8_t)(a >> (8 * (5 - i)));
    for (int i = 0; i < 3; i++) x[7 + i] = (uint8_t)(b >> (8 * (2 - i)));
}

/* Escribe detrás de los datos la tabla y el tráiler, en lugar de los que hubiera de otra pasada. Con raiz 0 pone un
 * catálogo vacío: basta para que el motor deje leer objetos. */
static bool escribir(reparo *r, int raiz, bool cifrado) {
    kv_buf *b = &r->b;
    b->n = r->cola;
    size_t falso[2] = {0, 0};
    int m = r->mayor;
    if (raiz == 0) {
        falso[0] = b->n;
        kv_buf_f(b, "\n%d 0 obj\n<</Type /Catalog /KvFalso true /Pages %d 0 R>>\nendobj\n", m + 1, m + 2);
        falso[1] = b->n;
        kv_buf_f(b, "\n%d 0 obj\n<</Type /Pages /Kids [] /Count 1>>\nendobj\n", m + 2);
    }
    kv_buf_f(b, "\n");
    size_t pos = b->n;
    int filas = r->n_o + 1 + (raiz == 0 ? 2 : 0);
    uint8_t *x = malloc((size_t)filas * 10);
    if (!x) return false;
    kv_buf_f(b, "%d 0 obj\n<</Type /XRef /W [1 6 3] /Size %d /Root %d 0 R", m + 3, m + 4, raiz ? raiz : m + 1);
    if (r->info) kv_buf_f(b, " /Info %d 0 R", r->info);
    if (cifrado) kv_buf_f(b, " /Encrypt %d %d R", r->cifra, r->gen_cifra);
    if (cifrado && raiz == 0) kv_buf_f(b, r->raiz ? " /KvRoot %d 0 R" : " /KvRoot null", r->raiz);
    if (r->id[0]) kv_buf_f(b, " /ID %s", r->id);
    kv_buf_f(b, " /Index [");
    int k = 0;
    for (int i = 0, j; i < r->n_o; i = j) {
        for (j = i; j < r->n_o && r->o[j].num - r->o[i].num == j - i; j++, k++) {
            const objeto *o = &r->o[j];
            if (o->stm) fila(x + (size_t)k * 10, 2, (uint64_t)o->stm, (unsigned)o->i);
            else fila(x + (size_t)k * 10, 1, o->pos + r->antes, (unsigned)o->gen);
        }
        kv_buf_f(b, "%d %d ", r->o[i].num, j - i);
    }
    if (raiz == 0) {
        kv_buf_f(b, "%d 3", m + 1);
        for (int i = 0; i < 2; i++, k++) fila(x + (size_t)k * 10, 1, falso[i], 0);
    } else {
        kv_buf_f(b, "%d 1", m + 3);
    }
    fila(x + (size_t)k * 10, 1, pos, 0);
    kv_buf_f(b, "] /Length %d>>\nstream\n", filas * 10);
    kv_buf_mas(b, x, (size_t)filas * 10);
    kv_buf_f(b, "\nendstream\nendobj\nstartxref\n%zu\n%%%%EOF\n", pos);
    free(x);
    return !b->mal;
}

static int ref_a(const reparo *r, const bp_val *dic, const char *k, int *gen) {
    const bp_val *v = bp_dict_get(dic, k);
    if (!v || v->type != BP_VAL_REF || !hallar(r, v->u.ref.num)) return 0;
    if (gen) *gen = v->u.ref.gen;
    return v->u.ref.num;
}

/* /Root, /Info, /Encrypt e /ID del último tráiler que los dé. false si va cifrado de una forma que no se puede pasar. */
static bool leer_trailers(reparo *r, bp_doc *d) {
    bool cifrado = false;
    for (int i = r->n_tr - 1; i >= 0; i--) {
        bp_arena a;
        bp_arena_init(&a, 4096);
        size_t pos = r->tr[i] + r->antes;
        const bp_val *t = kv_dic(bp_parse_obj_at(d, &a, r->b.s ? (uint8_t *)r->b.s : NULL, r->cola, &pos));
        if (t) {
            if (!r->raiz) r->raiz = ref_a(r, t, "Root", NULL);
            if (!r->info) r->info = ref_a(r, t, "Info", NULL);
            if (!r->cifra) r->cifra = ref_a(r, t, "Encrypt", &r->gen_cifra);
            if (bp_dict_get(t, "Encrypt")) cifrado = true;
            const bp_val *id = bp_dict_get(t, "ID");
            if (!r->id[0] && kv_es(id, BP_VAL_ARRAY) && id->u.arr.len > 0 && kv_es(id->u.arr.items[0], BP_VAL_STR) &&
                id->u.arr.items[0]->u.str.len <= 64) {
                /* la clave sale solo de la primera mitad */
                const bp_val *s = id->u.arr.items[0];
                char h[130];
                h[0] = 0;
                for (size_t k = 0; k < (size_t)s->u.str.len; k++) snprintf(h + 2 * k, 3, "%02X", (uint8_t)s->u.str.s[k]);
                snprintf(r->id, sizeof(r->id), "[<%s> <%s>]", h, h);
            }
        }
        bp_arena_free(&a);
        if (r->raiz && r->info && r->id[0] && (r->cifra || i < r->n_tr - 8)) break;
    }
    return !cifrado || r->cifra;
}

/* Apunta los objetos que hay dentro de los flujos de objetos. */
static bool abrir_flujos(reparo *r, bp_doc *d) {
    int n = r->n_o;
    for (int s = 0; s < n; s++) {
        objeto c = r->o[s];
        if (!c.es_stm) continue;
        bp_arena a;
        bp_arena_init(&a, 16384);
        const bp_val *v = bp_load_obj(d, &a, c.num);
        size_t largo = 0, pos = 0;
        uint8_t *t = kv_es(v, BP_VAL_STREAM) ? bp_decode_stream(d, &a, v, &largo) : NULL;
        bool bien = true;
        int64_t cuantos = t ? bp_val_int(bp_dict_get_resolved(d, &a, v->u.stream.dict, "N"), 0) : 0;
        for (int i = 0; bien && i < cuantos && i < 0xFFFFFF; i++) {
            int64_t x[2] = {0, 0};
            for (int k = 0; k < 2; k++) {
                while (pos < largo && blanco(t[pos])) pos++;
                size_t ini = pos;
                while (pos < largo && cifra(t[pos]) && pos - ini < 10) x[k] = x[k] * 10 + (t[pos++] - '0');
                if (pos == ini) cuantos = 0;
            }
            if (cuantos == 0 || x[0] <= 0 || x[0] > MAX_NUM || x[0] == c.num) continue;
            bien = apuntar(r, (objeto){.num = (int)x[0], .pos = c.pos, .stm = c.num, .i = i});
            if (x[0] > r->mayor) r->mayor = (int)x[0];
        }
        free(t);
        bp_arena_free(&a);
        if (!bien) return false;
    }
    ordenar(r);
    return true;
}

static int buscar_catalogo(const reparo *r, bp_doc *d) {
    int raiz = 0;
    for (int i = 0; i < r->n_o; i++) {
        bp_arena a;
        bp_arena_init(&a, 4096);
        const bp_val *v = r->o[i].es_stm ? NULL : bp_load_obj(d, &a, r->o[i].num);
        if (kv_es(v, BP_VAL_DICT) && bp_val_is_name(bp_dict_get(v, "Type"), "Catalog") && bp_dict_get(v, "Pages") && !bp_dict_get(v, "KvFalso")) raiz = r->o[i].num;
        bp_arena_free(&a);
    }
    return raiz;
}

static bp_doc *abrir(const reparo *r) { return bp_open_memory((const uint8_t *)r->b.s, r->b.n, NULL, 0); }

static bool reparar(reparo *r) {
    if (!recorrer(r) || r->n_o == 0) return false;
    ordenar(r);
    bool flujos = false;
    for (int i = 0; i < r->n_o; i++) flujos |= r->o[i].es_stm;

    if (!buscar(r->d, r->n < 1024 ? r->n : 1024, "%PDF-")) {
        kv_buf_f(&r->b, "%%PDF-1.7\n");
        r->antes = r->b.n;
    }
    kv_buf_mas(&r->b, r->d, r->n);
    r->cola = r->b.n;
    if (!escribir(r, 0, false)) return false;
    bp_doc *d = abrir(r);
    if (!d) return false;
    bool bien = leer_trailers(r, d);
    if (bien && flujos) {
        int raiz = r->raiz, info = r->info;
        if (r->cifra) { /* hay que descifrarlos */
            bp_close(d);
            d = escribir(r, 0, true) ? abrir(r) : NULL;
            if (d && d->cifra_tr && !d->cifra) { /* falta la contraseña: se queda así */
                bp_close(d);
                return true;
            }
        }
        bien = d && abrir_flujos(r, d);
        /* /Root e /Info pueden estar dentro de ellos: ahora ya se encuentran */
        if (bien && (!raiz || !info)) {
            bien = leer_trailers(r, d);
            if (bien && !r->raiz) {
                bp_close(d);
                d = escribir(r, 0, r->cifra != 0) ? abrir(r) : NULL;
                bien = d != NULL;
            }
        }
    }
    if (bien && !r->raiz) r->raiz = buscar_catalogo(r, d);
    if (d) bp_close(d);
    return bien && r->raiz && escribir(r, r->raiz, r->cifra != 0);
}

bool kv_reparar(const uint8_t *datos, size_t n, uint8_t **salida, size_t *n_salida) {
    reparo r = {.d = datos, .n = n};
    bp_trozos_todo(datos);
    bool bien = reparar(&r);
    free(r.o);
    free(r.tr);
    if (!bien) {
        free(r.b.s);
        return false;
    }
    *salida = (uint8_t *)r.b.s;
    *n_salida = r.b.n;
    return true;
}

bp_doc *kv_abrir_tapado(const uint8_t *datos, size_t n, uint8_t **copia, size_t *n_copia) {
    bp_doc *d = NULL;
    bp_arena a;
    bp_arena_init(&a, 4096);
    bool flujo;
    bp_trozos_todo(datos);
    int64_t prev = kv_ultimo_xref(datos, n, &a), m;
    const bp_val *tr = kv_trailer(datos, n, &a, prev, &flujo), *raiz = bp_dict_get(tr, "Root"), *v;
    kv_buf b = {0};
    if (kv_es(raiz, BP_VAL_REF) && bp_dict_get(tr, "Encrypt") && (m = bp_val_int(bp_dict_get(tr, "Size"), 0)) > 0 && m <= MAX_NUM) {
        kv_buf_mas(&b, datos, n);
        size_t falso = b.n + 1;
        kv_buf_f(&b, "\n%d 0 obj\n<</Type/Catalog/KvFalso true/Pages %d 0 R>>\nendobj\n", (int)m, (int)m + 1);
        size_t paginas = b.n;
        kv_buf_f(&b, "%d 0 obj\n<</Type/Pages/Kids[]/Count 1>>\nendobj\n", (int)m + 1);
        size_t pos = b.n;
        kv_buf_f(&b, "xref\n%d 2\n%010zu 00000 n \n%010zu 00000 n \ntrailer\n<</Size %d/Root %d 0 R/Prev %lld/KvRoot ", (int)m, falso,
                 paginas, (int)m + 2, (int)m, (long long)prev);
        kv_esc_valor(&b, raiz);
        static const char *const heredar[] = {"Info", "ID", "Encrypt"};
        for (int i = 0; i < 3; i++) {
            if (!(v = bp_dict_get(tr, heredar[i]))) continue;
            kv_esc_nombre(&b, heredar[i]);
            kv_buf_car(&b, ' ');
            kv_esc_valor(&b, v);
        }
        kv_buf_f(&b, ">>\nstartxref\n%zu\n%%%%EOF\n", pos);
        char error[128] = "";
        if (!b.mal) d = bp_open_memory((const uint8_t *)b.s, b.n, error, sizeof(error));
        if (d && (error[0] || !d->cifra_tr || kv_tabla_corrida(d))) {
            bp_close(d);
            d = NULL;
        }
    }
    bp_arena_free(&a);
    if (d) {
        *copia = (uint8_t *)b.s;
        *n_copia = b.n;
    } else {
        free(b.s);
    }
    return d;
}

/* Una tabla que empieza a contar donde no debe («1 7» por «0 7») abre sin errores, pero cada número lleva a otro objeto y
 * faltan páginas o salen cambiadas de sitio. Basta con mirar unos pocos: si donde se dice que está uno empieza otro, no
 * se puede confiar en ella. */
bool kv_tabla_corrida(const bp_doc *b) {
    enum { MIRAR = 8, BUSCAR = 4096 };
    if (bp_trozos_quedan(b->data)) return false; /* no se baja nada solo por mirarlo: al primer objeto que no esté en su sitio, el motor lo pide todo */
    for (int num = 1, vistos = 0; num < b->xref_cap && num < BUSCAR && vistos < MIRAR; num++) {
        size_t p = 0;
        if (b->xref32) p = b->xref32[num] < 0x80000000u ? b->xref32[num] : 0;
        else if (b->xref && BP_XREF_TYPE(b->xref[num]) == 1) p = (size_t)BP_XREF_HIGH(b->xref[num]);
        if (p == 0) continue;
        vistos++;
        int x[2] = {0, 0}, i = 0;
        for (; i < 2; i++) {
            while (p < b->data_len && blanco(b->data[p])) p++;
            size_t ini = p;
            while (p < b->data_len && cifra(b->data[p]) && p - ini < 9) x[i] = x[i] * 10 + (b->data[p++] - '0');
            if (p == ini) break;
        }
        while (p < b->data_len && blanco(b->data[p])) p++;
        if (i == 2 && x[0] != num && p < b->data_len && b->data_len - p >= 3 && memcmp(b->data + p, "obj", 3) == 0) return true;
    }
    return false;
}
