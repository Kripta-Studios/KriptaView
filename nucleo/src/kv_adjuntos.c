/* SPDX-License-Identifier: AGPL-3.0-only */
/* Ficheros adjuntos (ISO 32000-1, 7.11.4): los del documento (/Names /EmbeddedFiles) y los de las anotaciones
 * /FileAttachment. Se dan en una lista y se guardan donde diga la aplicación; aquí nunca se abren ni se interpretan. */
#include "kv_nav_interno.h"

enum {
    TOPE_ADJUNTOS = 1 << 14,
    TOPE_NOMBRE = 200,          /* bytes; los sistemas de ficheros suelen admitir 255 */
    TOPE_EXTENSION = 20,
    TROZO = 64 * 1024,
    /* Con filtros que no sean solo Flate, el motor lo descomprime entero en memoria: datos del PDF que se admiten, según
     * puedan crecer unas mil veces (Flate, LZW) o como mucho 64 (los demás). */
    ENTERO_EXPANDE = 1 << 20,
    ENTERO = 16 << 20
};

/* ==================== Nombres ==================== */

/* Invisibles o que cambian el sentido de la escritura: «factura<RLO>fdp.exe» se lee «facturaexe.pdf». */
static bool enganosa(uint32_t u) {
    return (u >= 0x200B && u <= 0x200F) || (u >= 0x202A && u <= 0x202E) || (u >= 0x2060 && u <= 0x206F) || u == 0x061C ||
           u == 0x00AD || u == 0x180E || (u >= 0xE0000 && u <= 0xE0FFF);
}

/* Quita del final los puntos y los espacios. */
static void pulir(kv_buf *b) {
    while (b->n > 0 && (b->s[b->n - 1] == '.' || b->s[b->n - 1] == ' ')) b->n--;
}

/* Nombre que se puede usar tal cual al guardar: sin carpetas, sin caracteres con significado para el sistema, sin punto ni
 * guion delante (ocultos y opciones de programas) y de largo razonable. Se queda con `s`. NULL si no queda nada. */
static char *nombre_limpio(char *s) {
    if (!s) return NULL;
    kv_buf b = {0};
    for (const uint8_t *p = (const uint8_t *)s, *fin = p + strlen(s); p < fin;) {
        uint32_t u = kv_utf8_leer(&p, fin);
        if (u == '/' || u == '\\') { /* lo de antes eran carpetas; si detrás no hay nada, no */
            if (p < fin) b.n = 0;
            continue;
        }
        if (enganosa(u) || u < 0x20 || u == 0x7F) continue;
        if (b.n == 0 && (u == '.' || u == ' ' || u == '-')) continue;
        kv_buf_car(&b, strchr("<>:\"|?*", (int)u < 0x80 ? (int)u : 'a') ? '_' : u);
    }
    free(s);
    pulir(&b);
    if (b.n > TOPE_NOMBRE) { /* se acorta por el medio, para no perder la extensión, y sin partir caracteres */
        size_t ext = b.n;
        while (ext > b.n - TOPE_EXTENSION && b.s[ext - 1] != '.') ext--;
        ext = ext > b.n - TOPE_EXTENSION ? ext - 1 : b.n;
        size_t corte = TOPE_NOMBRE - (b.n - ext);
        while (corte > 0 && ((uint8_t)b.s[corte] & 0xC0) == 0x80) corte--;
        memmove(b.s + corte, b.s + ext, b.n - ext);
        b.n = corte + (b.n - ext);
        pulir(&b);
    }
    return kv_buf_fin(&b);
}

/* «text/plain». NULL si no tiene esa forma. */
static char *tipo_limpio(char *s) {
    int barras = 0;
    size_t n = s ? strlen(s) : 0;
    bool bien = n > 2 && n < 128 && s[0] != '/' && s[n - 1] != '/';
    for (size_t i = 0; bien && i < n; i++) {
        char c = s[i];
        barras += c == '/';
        bien = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("/.+-_!#$&^", c);
    }
    if (bien && barras == 1) return s;
    free(s);
    return NULL;
}

/* ==================== Lista ==================== */

typedef struct lista { kv_adjunto *v; int n, cap; } lista;

/* Añade el fichero de una especificación (/Type /Filespec) si va dentro del PDF; en l->t. */
static bool anadir(kv_lector *l, lista *a, const bp_val *esp, const bp_val *clave) {
    static const char *const formas[] = {"UF", "F", "Unix", "Mac", "DOS"};
    const bp_val *ef = kv_de(l, &l->t, esp, "EF"), *flujo = NULL;
    int id = 0;
    for (size_t i = 0; i < 5 && !flujo; i++) {
        bp_val *r = bp_dict_get(kv_dic(ef), formas[i]);
        if (!kv_es(r, BP_VAL_REF) || !kv_es(flujo = kv_res(l, &l->t, r), BP_VAL_STREAM)) flujo = NULL;
        else id = r->u.ref.num;
    }
    if (!flujo || a->n >= TOPE_ADJUNTOS) return false;
    kv_adjunto *v = kv_crecer(a->v, a->n, &a->cap, sizeof(*v));
    if (!v) return false;
    a->v = v;
    char *nombre = NULL;
    for (size_t i = 0; i < 5 && !nombre; i++) nombre = nombre_limpio(kv_texto_de(l, &l->t, esp, formas[i], KV_LINEA));
    if (!nombre && kv_es(clave, BP_VAL_STR))
        nombre = nombre_limpio(kv_cadena((const uint8_t *)clave->u.str.s, clave->u.str.len, KV_LINEA));
    if (!nombre && !(nombre = strdup("adjunto"))) return false;
    const bp_val *par = kv_de(l, &l->t, flujo, "Params"), *filtro = kv_de(l, &l->t, flujo, "Filter");
    char *fecha = kv_texto_de(l, &l->t, par, "ModDate", KV_LINEA);
    int64_t tam = bp_val_int(kv_de(l, &l->t, par, "Size"), -1);
    if (!filtro || filtro->type == BP_VAL_NULL) tam = (int64_t)flujo->u.stream.data_len;
    v[a->n++] = (kv_adjunto){
        .id = id,
        .nombre = nombre,
        .descripcion = kv_texto_de(l, &l->t, esp, "Desc", KV_LINEA),
        .tipo = tipo_limpio(kv_texto_de(l, &l->t, flujo, "Subtype", KV_LINEA)),
        .fecha = kv_fecha(fecha ? fecha : kv_texto_de(l, &l->t, par, "CreationDate", KV_LINEA)),
        .tam = tam >= 0 ? tam : -1,
    };
    return true;
}

static void hoja(kv_lector *l, bp_arena *ar, void *ctx, bp_val *clave, bp_val *valor) {
    (void)ar;
    lista *a = ctx;
    if (a->n < TOPE_ADJUNTOS && kv_paso(l)) anadir(l, a, kv_dic(kv_res(l, &l->t, valor)), clave);
}

int kv_doc_adjuntos(kv_doc *d, int pagina, kv_adjunto **sale) {
    if (!sale) return 0;
    *sale = NULL;
    kv_lector l;
    if (!kv_lector_abrir(&l, d)) return 0;
    lista a = {0};
    bp_page_resolved p;
    if (pagina < 0) {
        const bp_val *raiz = kv_de(&l, &l.a, kv_de(&l, &l.a, l.catalogo, "Names"), "EmbeddedFiles");
        if (kv_dic(raiz)) kv_arbol(&l, raiz, "Names", hoja, &a);
    } else {
        const bp_val *ans = kv_anotaciones_pagina(&l, pagina, &p);
        for (int i = 0; kv_es(ans, BP_VAL_ARRAY) && i < ans->u.arr.len && a.n < TOPE_ADJUNTOS && kv_paso(&l); i++) {
            const bp_val *an = kv_dic(kv_res(&l, &l.t, ans->u.arr.items[i]));
            double r[4];
            if (!bp_val_is_name(kv_de(&l, &l.t, an, "Subtype"), "FileAttachment") || !kv_anotacion_visible(&l, &l.t, an))
                continue;
            if (!kv_geometria_anotaciones(&l, pagina, &p)) break;
            if (!anadir(&l, &a, kv_dic(kv_de(&l, &l.t, an, "FS")), NULL)) continue;
            kv_adjunto *v = &a.v[a.n - 1];
            if (kv_rect_de(&l, &l.t, an, "Rect", r)) (void)kv_caja(&p, r, &v->caja);
            if (!v->descripcion) v->descripcion = kv_texto_de(&l, &l.t, an, "Contents", KV_LINEA);
        }
    }
    kv_lector_cerrar(&l);
    *sale = a.v;
    return a.n;
}

void kv_adjuntos_liberar(kv_adjunto *v, int n) {
    for (int i = 0; v && i < n; i++) {
        free(v[i].nombre);
        free(v[i].descripcion);
        free(v[i].tipo);
        free(v[i].fecha);
    }
    free(v);
}

/* ==================== Guardar ==================== */

typedef struct salida { int fd; int64_t tope, escritos; uint64_t resumen; bool entero; } salida; /* fd < 0: solo se resume */

static kv_err escribir(salida *s, const uint8_t *p, size_t n) {
    bool cabe = (uint64_t)n <= (uint64_t)(s->tope - s->escritos);
    if (!cabe) n = (size_t)(s->tope - s->escritos);
    for (size_t i = 0; i < n; i++) s->resumen = (s->resumen ^ p[i]) * 1099511628211u; /* FNV-1a */
    if (s->fd < 0) {
        s->escritos += (int64_t)n;
        n = 0;
    }
    while (n > 0) {
        ssize_t k = write(s->fd, p, n < TROZO ? n : TROZO);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return KV_E_FICHERO;
        p += k;
        n -= (size_t)k;
        s->escritos += k;
    }
    return cabe ? KV_OK : KV_E_ARGUMENTO;
}

typedef enum filtros { NINGUNO, FLATE, OTROS, OTROS_EXPANDEN } filtros;

static filtros que_filtros(kv_lector *l, const bp_val *flujo) {
    const bp_val *f = kv_de(l, &l->t, flujo, "Filter"), *parm = kv_de(l, &l->t, flujo, "DecodeParms");
    bool varios = kv_es(f, BP_VAL_ARRAY);
    int n = varios ? f->u.arr.len : kv_es(f, BP_VAL_NAME);
    if (n == 0) return NINGUNO;
    if (kv_es(parm, BP_VAL_ARRAY)) parm = parm->u.arr.len ? kv_res(l, &l->t, parm->u.arr.items[0]) : NULL;
    bool expande = false, flate = false;
    for (int i = 0; i < n && i < 16; i++) {
        const bp_val *x = varios ? kv_res(l, &l->t, f->u.arr.items[i]) : f;
        flate = bp_val_is_name(x, "FlateDecode") || bp_val_is_name(x, "Fl");
        expande = expande || flate || bp_val_is_name(x, "LZWDecode") || bp_val_is_name(x, "LZW");
    }
    if (n == 1 && flate && bp_val_int(kv_de(l, &l->t, parm, "Predictor"), 1) <= 1) return FLATE;
    return expande ? OTROS_EXPANDEN : OTROS;
}

static kv_err sacar(kv_doc *d, int id, salida *s) {
    kv_lector l;
    if (d->adjuntos_cifrados) return KV_E_CONTRASENA;
    const bool del_fichero = d->fd >= 0 && (!d->datos || d->proyectado);
    const struct timespec toque = del_fichero ? kv_archivo_asentado(d) : (struct timespec){0, 0};
    if (!kv_lector_abrir(&l, d)) return KV_E_MEMORIA;
    const bp_val *v = kv_objeto(&l, &l.t, id);
    /* Los datos y el descriptor del documento de lectura no cambian hasta cerrarlo, así que se lee sin su cerrojo: guardar
     * uno grande no para el texto ni los enlaces. */
    const bp_doc *b = l.b;
    size_t off = 0, n = 0, n_entero = 0;
    uint8_t *entero = NULL;
    bp_flate_stream *fs = NULL;
    filtros q = NINGUNO;
    kv_err e = KV_OK;
    if (!kv_es(v, BP_VAL_STREAM) || (off = v->u.stream.data_off) > b->data_len ||
        (n = v->u.stream.data_len) > b->data_len - off) {
        e = kv_es(v, BP_VAL_STREAM) ? KV_E_FORMATO : KV_E_ARGUMENTO;
    } else if ((q = que_filtros(&l, v)) == FLATE) {
        if (!(fs = bp_flate_stream_open(l.b, off, n))) e = KV_E_MEMORIA;
    } else if (q != NINGUNO) {
        if (n <= (q == OTROS ? ENTERO : ENTERO_EXPANDE)) entero = bp_decode_stream(l.b, &l.t, v, &n_entero);
        if (!entero) e = KV_E_FORMATO;
    }
    if (kv_lectura_falta(d)) { /* cortado, o sin descifrar */
        e = KV_E_MEMORIA;
        free(entero);
        entero = NULL;
    }
    kv_lector_cerrar(&l);

    uint8_t *trozo = entero || e ? NULL : malloc(TROZO);
    if (!trozo && !entero && !e) e = KV_E_MEMORIA;
    if (fs) {
        for (bool fin = false; !fin && !e;) {
            int64_t k = bp_flate_stream_read(fs, trozo, TROZO, &fin);
            if (k < 0) e = KV_E_FORMATO;
            else if (k > 0) e = escribir(s, trozo, (size_t)k);
        }
        bp_flate_stream_close(fs);
    } else if (entero) {
        e = escribir(s, entero, n_entero);
    } else {
        /* por una copia: lo que se resume tiene que ser lo que se escribe, aunque el fichero cambie entre medias */
        for (size_t i = 0, m; i < n && !e; i += m) {
            m = n - i < TROZO ? n - i : TROZO;
            memcpy(trozo, b->data + off + i, m);
            e = escribir(s, trozo, m);
        }
    }
    free(trozo);
    free(entero);
    /* lo que lee ceros porque alguien lo ha vaciado parece solo dañado al final */
    s->entero = e == KV_OK;
    if (del_fichero && (e == KV_OK || e == KV_E_FORMATO || e == KV_E_FICHERO) && !kv_archivo_quieto(d, toque)) e = KV_E_CAMBIADO;
    return e;
}

kv_err kv_doc_adjunto_guardar(kv_doc *d, int id, int fd, int64_t tope, int64_t *escritos) {
    if (escritos) *escritos = 0;
    if (!d || id <= 0 || fd < 0 || tope <= 0) return KV_E_ARGUMENTO;
    salida s = {.fd = fd, .tope = tope};
    kv_err e = sacar(d, id, &s);
    /* Sustituirlo por otro, borrarlo o cambiarle los permisos también es tocarlo, y lo que se lee es lo mismo. La fecha no
     * basta para saberlo, que se puede devolver: se vuelve a leer, y si sale igual, lo escrito vale. */
    if (e == KV_E_CAMBIADO && s.entero && kv_archivo_intacto(d)) {
        salida otra = {.fd = -1, .tope = tope};
        (void)sacar(d, id, &otra);
        if (otra.entero && otra.escritos == s.escritos && otra.resumen == s.resumen && kv_archivo_intacto(d)) e = KV_OK;
    }
    if (escritos) *escritos = s.escritos;
    return e;
}
