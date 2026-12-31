/* SPDX-License-Identifier: AGPL-3.0-only */
/* Del contenido de una página a sus glifos, con un intérprete de los operadores que mueven el texto. Lo demás (trazos,
 * colores, imágenes) se salta sin convertir ni un número. */
#include "kv_texto_motor.h"

#include "kv_unicode.h"

enum {
    MAX_CONTENIDO = 96 << 20,   /* bytes descodificados por página, contando los formularios */
    MAX_GUARDADO = 32 << 20,    /* de ellos, los que se guardan por si el formulario se repite */
    MAX_NIVEL = 16,             /* formularios anidados */
    MAX_PILA = 4096,            /* q sin Q */
    MAX_MARCAS = 256,           /* BDC sin EMC */
    MAX_OPERANDOS = 40,
    MAX_FUENTES_BYTES = 24 << 20
};
#define MAX_TRABAJO ((int64_t)200 << 20) /* bytes de contenido recorridos por página; la unidad de todo lo demás */

struct kv_extractor {
    kvm_mapa fuentes;   /* número de objeto -> kvf_fuente */
    size_t bytes;
    kvm_mapa sin_texto; /* número de objeto de los XObject que no tienen texto */
};

typedef struct operando { char tipo; const uint8_t *s; uint32_t n; } operando;
/* tipos: '0' número, '/' nombre, '(' cadena, '<' hexadecimal, '[' lista, 'd' diccionario, 'x' otro */

typedef struct estado {
    bp_mat ctm;
    kvf_fuente *f;
    double tam, tc, tw, th, tl, subida;
} estado;

typedef struct marca { int desde; bool oculta; bool con_texto; uint32_t *u; int n; } marca;

/* Recursos en uso, con sus subdiccionarios resueltos una sola vez. */
typedef struct recursos { const bp_val *dic, *fuentes, *xobj, *estados, *props; bool vistos[4]; } recursos;

typedef struct formulario { uint8_t *d; size_t n; const bp_val *stm; } formulario;

typedef struct ejecucion {
    bp_doc *b;
    kv_extractor *x;
    bp_arena *a;
    kv_glifos *g;
    const atomic_bool *cortar;
    const atomic_int *esperan; /* quien quiere leer: si hay alguien, se deja la página a medias */
    float ancho, alto;         /* página */
    int64_t trabajo;
    size_t contenido, guardado;
    kvm_mapa sueltas;          /* fuentes que van en línea en los recursos: solo valen para esta página */
    kvm_mapa formularios;      /* los ya descodificados en esta página */
    kvm_mapa objetos;          /* número de objeto -> valor, de los que se piden una y otra vez (gs, BDC) */
    kvf_fuente *defecto;
    int activos[MAX_NIVEL];    /* formularios abiertos, para cortar los que se llaman a sí mismos */
    int nivel;
    int ocultas;               /* marcas de contenido opcional apagado que están abiertas */
    int64_t mostradas;         /* cadenas mostradas, para saber si un formulario tiene texto */
    bool fin, cortada;
} ejecucion;

/* ==================== Léxico ==================== */

enum { C_REG = 0, C_BLANCO, C_DELIM, C_NUM };
static const uint8_t clase[256] = {
    [0] = C_BLANCO, [9] = C_BLANCO, [10] = C_BLANCO, [11] = C_BLANCO, [12] = C_BLANCO, [13] = C_BLANCO, [' '] = C_BLANCO,
    ['('] = C_DELIM, [')'] = C_DELIM, ['<'] = C_DELIM, ['>'] = C_DELIM, ['['] = C_DELIM, [']'] = C_DELIM,
    ['{'] = C_DELIM, ['}'] = C_DELIM, ['/'] = C_DELIM, ['%'] = C_DELIM,
    ['0'] = C_NUM, ['1'] = C_NUM, ['2'] = C_NUM, ['3'] = C_NUM, ['4'] = C_NUM, ['5'] = C_NUM, ['6'] = C_NUM,
    ['7'] = C_NUM, ['8'] = C_NUM, ['9'] = C_NUM, ['+'] = C_NUM, ['-'] = C_NUM, ['.'] = C_NUM,
};

/* p señala el «(»; devuelve lo que sigue al «)» que lo cierra. */
static const uint8_t *tras_cadena(const uint8_t *p, const uint8_t *e) {
    int prof = 0;
    for (; p < e; p++) {
        if (*p == '\\') p++;
        else if (*p == '(') prof++;
        else if (*p == ')' && --prof == 0) return p + 1;
    }
    return e;
}

/* p señala un «[» o un «<<»; devuelve lo que sigue a su cierre. */
static const uint8_t *tras_grupo(const uint8_t *p, const uint8_t *e) {
    int prof = 0;
    while (p < e) {
        int c = *p;
        if (c == '(') {
            p = tras_cadena(p, e);
        } else if (c == '%') {
            while (p < e && *p != '\n' && *p != '\r') p++;
        } else if (c == '<' && !(p + 1 < e && p[1] == '<')) {
            while (p < e && *p != '>') p++;
            if (p < e) p++;
        } else if (c == '[' || c == '<') {
            prof++;
            p += c == '<' ? 2 : 1;
        } else if (c == ']' || c == '>') {
            p += c == '>' && p + 1 < e && p[1] == '>' ? 2 : 1;
            if (--prof <= 0) return p;
        } else {
            p++;
        }
    }
    return e;
}

static double leer_numero(const uint8_t *p, const uint8_t *e) {
    bool neg = false;
    while (p < e && (*p == '+' || *p == '-')) neg = *p++ == '-' || neg;
    double v = 0, esc = 1;
    for (; p < e && (unsigned)(*p - '0') < 10u; p++) v = v * 10 + (*p - '0');
    if (p < e && *p == '.')
        for (p++; p < e && (unsigned)(*p - '0') < 10u && esc < 1e15; p++) {
            v = v * 10 + (*p - '0');
            esc *= 10;
        }
    v /= esc;
    if (!(v < 1e30)) v = 0;
    return neg ? -v : v;
}

static double num(const operando *o, int n, int i) {
    return i >= 0 && i < n && o[i].tipo == '0' ? leer_numero(o[i].s, o[i].s + o[i].n) : 0;
}

static bp_mat matriz(const operando *o, int n) {
    return (bp_mat){num(o, n, 0), num(o, n, 1), num(o, n, 2), num(o, n, 3), num(o, n, 4), num(o, n, 5)};
}

/* Nombre con sus #xx deshechos; false si no cabe. */
static bool nombre_pdf(const uint8_t *s, size_t n, char *t, size_t cap) {
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        int c = s[i];
        if (c == '#' && i + 2 < n && kv_hexa(s[i + 1]) >= 0 && kv_hexa(s[i + 2]) >= 0) {
            c = kv_hexa(s[i + 1]) << 4 | kv_hexa(s[i + 2]);
            i += 2;
        }
        if (k + 1 >= cap) return false;
        t[k++] = (char)c;
    }
    t[k] = 0;
    return true;
}

/* Bytes de una cadena, literal o hexadecimal. Sin nada que deshacer, apunta al propio contenido; si no, a `*t`, que
 * crece (y se queda en *cap). */
static const uint8_t *leer_cadena(char tipo, const uint8_t *s, size_t n, uint8_t **t, size_t *cap, size_t *largo) {
    *largo = 0;
    if (tipo == '(' && !memchr(s, '\\', n)) {
        *largo = n;
        return s;
    }
    if (n + 1 > *cap) {
        uint8_t *g = realloc(*t, n + 256);
        if (!g) return s;
        *t = g;
        *cap = n + 256;
    }
    uint8_t *q = *t;
    if (tipo == '<') {
        int alto = -1;
        for (size_t i = 0; i < n; i++) {
            int c = s[i], h = kv_hexa(c);
            if (h < 0) continue;
            if (alto < 0) alto = h;
            else { *q++ = (uint8_t)(alto << 4 | h); alto = -1; }
        }
        if (alto >= 0) *q++ = (uint8_t)(alto << 4);
    } else {
        for (size_t i = 0; i < n; i++) {
            int c = s[i];
            if (c == '\\' && i + 1 < n) {
                c = s[++i];
                if (c >= '0' && c <= '7') {
                    int v = c - '0';
                    for (int k = 0; k < 2 && i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '7'; k++) v = v * 8 + (s[++i] - '0');
                    c = v & 255;
                } else if (c == '\r') {
                    if (i + 1 < n && s[i + 1] == '\n') i++;
                    continue;
                } else if (c == '\n') {
                    continue;
                } else {
                    c = c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
                }
            }
            *q++ = (uint8_t)c;
        }
    }
    *largo = (size_t)(q - *t);
    return *t;
}

/* ==================== Recursos ==================== */

static const bp_val *recurso(ejecucion *e, recursos *r, int cual, const uint8_t *s, size_t n) {
    static const char *const claves[4] = {"Font", "XObject", "ExtGState", "Properties"};
    const bp_val **sitio = cual == 0 ? &r->fuentes : cual == 1 ? &r->xobj : cual == 2 ? &r->estados : &r->props;
    if (!r->vistos[cual]) {
        r->vistos[cual] = true;
        *sitio = bp_dict_get_resolved(e->b, e->a, r->dic, claves[cual]);
    }
    char nombre[256];
    if (!*sitio || (*sitio)->type != BP_VAL_DICT || !nombre_pdf(s, n, nombre, sizeof(nombre))) return NULL;
    e->trabajo -= (*sitio)->u.dict.len;
    return bp_dict_get(*sitio, nombre);
}

static const bp_val *resuelto(ejecucion *e, const bp_val *v) {
    if (!v || v->type != BP_VAL_REF) return v;
    void *o = NULL;
    uint64_t k = (uint64_t)(uint32_t)v->u.ref.num + 1;
    if (kvm_mapa_buscar(&e->objetos, k, &o)) return o;
    o = bp_resolve(e->b, e->a, (bp_val *)(uintptr_t)v);
    e->trabajo -= 1024;
    (void)kvm_mapa_poner(&e->objetos, k, o);
    return o;
}

static kvf_fuente *fuente_nueva(ejecucion *e, const bp_val *crudo, const recursos *r, const char *nombre) {
    bp_arena t; /* un /W grande no tiene por qué durar lo que la página */
    bp_arena_init(&t, 32 << 10);
    const bp_val *fd = bp_resolve(e->b, &t, (bp_val *)(uintptr_t)crudo);
    kvf_fuente *f = kvf_cargar(e->b, &t, fd, r ? r->dic : NULL, nombre);
    bp_arena_free(&t);
    e->trabajo -= (1 << 14) + (f ? (int64_t)f->coste : 0);
    return f;
}

static kvf_fuente *fuente_de(ejecucion *e, const recursos *r, const bp_val *crudo, const char *nombre) {
    void *f = NULL;
    if (!crudo) {
        if (!e->defecto) e->defecto = fuente_nueva(e, NULL, NULL, "");
        return e->defecto;
    }
    if (crudo->type == BP_VAL_REF) {
        uint64_t k = (uint64_t)(uint32_t)crudo->u.ref.num + 1;
        if (kvm_mapa_buscar(&e->x->fuentes, k, &f)) return f;
        f = fuente_nueva(e, crudo, r, nombre);
        if (f && !kvm_mapa_poner(&e->x->fuentes, k, f)) {
            kvf_liberar(f);
            return NULL;
        }
        if (f) e->x->bytes += ((kvf_fuente *)f)->bytes;
        return f;
    }
    uint64_t k = (uint64_t)(uintptr_t)crudo;
    if (kvm_mapa_buscar(&e->sueltas, k, &f)) return f;
    f = fuente_nueva(e, crudo, r, nombre);
    if (f && !kvm_mapa_poner(&e->sueltas, k, f)) {
        kvf_liberar(f);
        return NULL;
    }
    return f;
}

/* ==================== Texto ==================== */

typedef struct texto { bp_mat tm, tlm; } texto;

static void correr(bp_mat *m, double x, double y) {
    m->e += x * m->a + y * m->c;
    m->f += x * m->b + y * m->d;
}

static void mostrar(ejecucion *e, const estado *g, texto *t, const uint8_t *s, size_t n) {
    kvf_fuente *f = g->f;
    if (!f || n == 0) return;
    e->mostradas++;
    e->trabajo -= (int64_t)n * 8;
    bp_mat m = bp_mat_mul(t->tm, g->ctm);
    double ex = hypot(m.a, m.b), det = m.a * m.d - m.b * m.c;
    double tx = 0, ty = 0;
    /* Marco del glifo en la página: dirección de avance, tamaño de 1 em a lo largo y a lo alto. En vertical se avanza
     * hacia abajo y la caja va centrada en la columna. */
    double sentido = g->tam * g->th < 0 ? -1 : 1;
    double dx, dy, largo_em = fabs(g->tam * g->th) * ex, alto_em = ex > 0 ? fabs(g->tam * det) / ex : 0;
    bool espejo;
    if (!f->vertical) {
        dx = sentido * m.a / ex;
        dy = sentido * m.b / ex;
        espejo = (det > 0) != (sentido * (g->tam < 0 ? -1 : 1) < 0);
    } else {
        double ey = hypot(m.c, m.d), sy = g->tam < 0 ? 1 : -1;
        dx = sy * m.c / ey;
        dy = sy * m.d / ey;
        largo_em = fabs(g->tam) * ey;
        alto_em = ey > 0 ? fabs(g->tam * g->th * det) / ey : 0;
        espejo = false;
    }
    bool visible = largo_em > 1e-6 && largo_em < 1e6 && alto_em > 1e-6 && alto_em < 1e6 && isfinite(dx) && isfinite(dy) &&
                   e->ocultas == 0;
    kv_glifo q = {.dx = (float)dx, .dy = (float)dy, .tam = (float)(alto_em * f->em)};
    q.asc = (float)((espejo ? f->desc : f->asc) * alto_em);
    q.desc = (float)((espejo ? f->asc : f->desc) * alto_em);
    double esc_hueco = sentido * ex;
    for (size_t i = 0; i < n;) {
        uint32_t cod = s[i];
        bool espacio = cod == 32;
        if (f->compuesta) {
            int k = kvf_siguiente(f, s + i, n - i, &cod);
            espacio = k == 1 && cod == 32;
            i += (size_t)k;
        } else {
            i++;
        }
        kvf_codigo c = kvf_buscar(f, cod);
        double extra = g->tc + (espacio ? g->tw : 0), px = tx, py = ty + g->subida, avance = c.ancho;
        if (f->vertical) {
            float vx, vy, w1;
            kvf_origen_vertical(f, cod, c.ancho, &vx, &vy, &w1);
            avance = -w1;
            py += (0.88 - vy) * g->tam; /* el origen vertical, llevado al borde de arriba de la caja */
            ty += w1 * g->tam + extra;
            q.hueco = (float)(-extra * hypot(m.c, m.d));
        } else {
            tx += (avance * g->tam + extra) * g->th;
            q.hueco = (float)(extra * g->th * esc_hueco);
        }
        if (!visible || c.u == KVF_NADA) continue;
        double x = m.a * px + m.c * py + m.e, y = m.b * px + m.d * py + m.f, w = avance * largo_em;
        if (w < 0) { /* avance negativo: el glifo queda detrás de la pluma */
            q.hueco += (float)w;
            w = 0;
        }
        /* su centro ha de caer en la página */
        double cx = x + dx * w * 0.5 + dy * q.tam * 0.3, cy = y + dy * w * 0.5 - dx * q.tam * 0.3;
        if (!(cx >= -1 && cy >= -1 && cx <= e->ancho + 1.0 && cy <= e->alto + 1.0 && fabs(x) < 1e7 && fabs(y) < 1e7)) continue;
        q.x = (float)x;
        q.y = (float)y;
        q.ancho = (float)w;
        uint32_t u1 = c.u ? c.u : 0xFFFD;
        const uint32_t *u = &u1;
        int nu = 1;
        if (c.u >= KVF_VARIOS) {
            u = f->varios + (c.u & ~KVF_VARIOS);
            nu = (int)*u++;
        }
        if (!kv_glifos_poner(e->g, &q, u, nu)) {
            e->fin = true;
            break;
        }
    }
    correr(&t->tm, fabs(tx) < 1e12 ? tx : 0, fabs(ty) < 1e12 ? ty : 0);
}

static void avanzar(const estado *g, texto *t, double milesimas) {
    double d = -milesimas / 1000 * g->tam;
    bool vertical = g->f && g->f->vertical;
    correr(&t->tm, vertical ? 0 : d * g->th, vertical ? d : 0);
}

static void mover(texto *t, double x, double y) {
    correr(&t->tlm, x, y);
    t->tm = t->tlm;
}

/* ==================== Contenido marcado ==================== */

/* Cadena de texto de PDF: UTF-16 con marca, UTF-8 con marca o PDFDocEncoding (que aquí basta con leer como WinAnsi). */
static uint32_t *cadena_unicode(const char *s, size_t n, int *k) {
    const uint8_t *b = (const uint8_t *)s;
    if (n > 65536) n = 65536;
    uint32_t *u = malloc((n + 1) * sizeof(*u));
    *k = 0;
    if (!u) return NULL;
    if (n >= 2 && b[0] == 0xFE && b[1] == 0xFF) {
        for (size_t i = 2; i + 1 < n; i += 2) {
            uint32_t v = (uint32_t)b[i] << 8 | b[i + 1];
            if (v == 0x1B) { /* idioma: hasta el siguiente escape */
                for (i += 2; i + 1 < n && !(b[i] == 0 && b[i + 1] == 0x1B);) i += 2;
                continue;
            }
            if (v >= 0xD800 && v < 0xDC00 && i + 3 < n) {
                v = 0x10000 + ((v - 0xD800) << 10) + (((uint32_t)b[i + 2] << 8 | b[i + 3]) & 0x3FF);
                i += 2;
            }
            if (v) u[(*k)++] = v;
        }
    } else if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        for (size_t i = 3; i < n;) i += (size_t)kv_uni_de_utf8(s + i, n - i, &u[(*k)++]);
    } else {
        for (size_t i = 0; i < n; i++) {
            uint32_t v = kfp_unicode_base(1, b[i]);
            if (v) u[(*k)++] = v;
        }
    }
    return u;
}

static void abrir_marca(ejecucion *e, recursos *r, marca *v, const operando *o, int n) {
    *v = (marca){.desde = e->g->n};
    if (n < 2 || o[n - 2].tipo != '/') return;
    const operando *q = &o[n - 1];
    const bp_val *d = NULL;
    bool oc = o[n - 2].n == 2 && memcmp(o[n - 2].s, "OC", 2) == 0;
    if (q->tipo == '/') {
        d = recurso(e, r, 3, q->s, q->n);
        if (oc && d && !bp_oc_visible(e->b, e->a, d)) v->oculta = true;
        if (oc) d = NULL;
        else d = resuelto(e, d);
    } else if (q->tipo == 'd' && q->n < 1u << 20) {
        /* casi todos son <</MCID 7>>: solo se analiza si trae lo que se busca */
        for (const uint8_t *p = q->s, *f = q->s + q->n; p + 10 < f && !d; p++) {
            if (!(p = memchr(p, 'A', (size_t)(f - p))) || p + 10 >= f) break;
            if (memcmp(p, "ActualText", 10) != 0) continue;
            size_t pos = 0;
            d = bp_parse_obj_at(e->b, e->a, q->s, q->n, &pos);
            break;
        }
    }
    const bp_val *at = d && d->type == BP_VAL_DICT ? resuelto(e, bp_dict_get(d, "ActualText")) : NULL;
    if (at && at->type == BP_VAL_STR) {
        v->u = cadena_unicode(at->u.str.s, at->u.str.len, &v->n);
        v->con_texto = v->u != NULL;
        e->trabajo -= v->n;
    }
}

/* Cambia el texto de los glifos desde m->desde por el de /ActualText, repartido sobre ellos. Si ocupan varias líneas
 * y ya tienen texto propio, se dejan: repartir un párrafo a ojo descuadraría las cajas. */
static void aplicar_actual(ejecucion *e, const marca *m) {
    int a = m->desde, k = e->g->n - a, n = m->n;
    if (k <= 0) return;
    kv_glifo *g = e->g->v + a;
    bool una = true, sin_texto = false;
    for (int i = 0; i < k; i++) {
        float ex = g[i].x - g[0].x, ey = g[i].y - g[0].y;
        if (fabsf(ex * g[0].dy - ey * g[0].dx) > 0.7f * g[0].tam) una = false;
        if (g[i].u == 0xFFFD || (g[i].u >= 0xE000 && g[i].u < 0xF900)) sin_texto = true;
    }
    if (!una && !sin_texto) return;
    kv_glifo *c = malloc((size_t)k * sizeof(*c));
    if (!c) return;
    memcpy(c, g, (size_t)k * sizeof(*c));
    e->g->n = a;
    for (int i = 0; i < n;) { /* tantos caracteres como toquen a cada glifo, o tantos glifos como a cada carácter */
        int j = (int)((int64_t)i * k / n), sig = i + 1;
        while (sig < n && (int64_t)sig * k / n == j) sig++;
        int j1 = sig < n ? (int)((int64_t)sig * k / n) : k;
        kv_glifo q = c[j];
        const kv_glifo *z = &c[j1 - 1];
        float largo = (z->x - q.x) * q.dx + (z->y - q.y) * q.dy + z->ancho;
        if (una && largo > q.ancho) q.ancho = largo;
        q.hueco = z->hueco;
        if (!kv_glifos_poner(e->g, &q, m->u + i, sig - i)) break;
        i = sig;
    }
    free(c);
}

static void cerrar_marca(ejecucion *e, marca *m) {
    if (m->oculta) e->ocultas--;
    if (m->con_texto && e->ocultas == 0) aplicar_actual(e, m);
    free(m->u);
    m->u = NULL;
}

/* ==================== Imágenes en línea ==================== */

/* p, tras «BI»; devuelve lo que sigue a «EI». */
static const uint8_t *tras_imagen(const uint8_t *p, const uint8_t *e) {
    int64_t w = 0, h = 0, bits = 8, comp = 0;
    bool filtro = false, mascara = false;
    while (p < e) {
        while (p < e && clase[*p] == C_BLANCO) p++;
        if (p >= e) return e;
        if (*p == 'I' && p + 1 < e && p[1] == 'D') { p += 2; break; }
        if (*p != '/') { /* basura entre claves */
            p = *p == '(' ? tras_cadena(p, e) : *p == '[' || *p == '<' ? tras_grupo(p, e) : p + 1;
            continue;
        }
        const uint8_t *k = ++p;
        while (p < e && clase[*p] != C_BLANCO && clase[*p] != C_DELIM) p++;
        size_t nk = (size_t)(p - k);
        while (p < e && clase[*p] == C_BLANCO) p++;
        const uint8_t *v = p;
        if (p < e && (*p == '[' || *p == '<')) p = tras_grupo(p, e);
        else if (p < e && *p == '(') p = tras_cadena(p, e);
        else {
            if (p < e) p++;
            while (p < e && clase[*p] != C_BLANCO && clase[*p] != C_DELIM) p++;
        }
        size_t nv = (size_t)(p - v);
#define CLAVE(corta, larga) ((nk == sizeof(corta) - 1 && memcmp(k, corta, nk) == 0) || (nk == sizeof(larga) - 1 && memcmp(k, larga, nk) == 0))
        if (CLAVE("W", "Width")) w = (int64_t)fmin(leer_numero(v, p), 1e6);
        else if (CLAVE("H", "Height")) h = (int64_t)fmin(leer_numero(v, p), 1e6);
        else if (CLAVE("BPC", "BitsPerComponent")) bits = (int64_t)fmin(leer_numero(v, p), 16);
        else if (CLAVE("IM", "ImageMask")) mascara = nv > 0 && v[0] == 't';
        else if (CLAVE("F", "Filter")) filtro = !(nv >= 2 && v[0] == '[' && v[1] == ']');
        else if (CLAVE("CS", "ColorSpace"))
            comp = nv >= 2 && v[0] == '/' ? (v[1] == 'G' || v[1] == 'I' ? 1 : v[1] == 'R' ? 3 : v[1] == 'C' ? 4 : 0) :
                   nv >= 3 && v[0] == '[' ? 1 : 0;
#undef CLAVE
    }
    if (p < e && clase[*p] == C_BLANCO) p++;
    if (mascara) bits = comp = 1;
    if (!filtro && comp > 0 && w > 0 && h > 0) { /* el tamaño se sabe: se salta de una vez si detrás está EI */
        int64_t n = (w * bits * comp + 7) / 8 * h;
        if (n < e - p) {
            const uint8_t *q = p + n;
            while (q < e && clase[*q] == C_BLANCO) q++;
            if (e - q >= 2 && q[0] == 'E' && q[1] == 'I') return q + 2;
        }
    }
    for (const uint8_t *q = p; q < e; q++) {
        if (!(q = memchr(q, 'E', (size_t)(e - q)))) return e;
        if (e - q < 2) return e;
        if (q[1] != 'I' || (q > p && clase[q[-1]] != C_BLANCO && !filtro) || (e - q > 2 && clase[q[2]] != C_BLANCO)) continue;
        bool contenido = true; /* lo que sigue ha de parecer contenido y no más imagen */
        for (const uint8_t *z = q + 2; z < e && z < q + 14; z++)
            if (*z > 126 || (*z < 32 && clase[*z] != C_BLANCO) || (*z == 0)) contenido = false;
        if (contenido) return q + 2;
    }
    return e;
}

/* ==================== Intérprete ==================== */

static void ejecutar(ejecucion *e, recursos *r, const estado *inicial, const uint8_t *p, size_t n);

static void mirar_si_basta(ejecucion *e) {
    if (e->trabajo <= 0) e->fin = true;
    if ((e->cortar && atomic_load_explicit(e->cortar, memory_order_relaxed)) ||
        (e->esperan && atomic_load_explicit(e->esperan, memory_order_relaxed) > 0))
        e->fin = e->cortada = true;
}

static void hacer(ejecucion *e, recursos *r, const estado *g, const uint8_t *s, size_t n) {
    const bp_val *ref = recurso(e, r, 1, s, n);
    if (!ref || e->ocultas > 0 || e->nivel >= MAX_NIVEL) return;
    int num_obj = ref->type == BP_VAL_REF ? ref->u.ref.num : 0;
    if (num_obj > 0 && kvm_mapa_buscar(&e->x->sin_texto, (uint64_t)num_obj, NULL)) return;
    for (int i = 0; i < e->nivel; i++)
        if (num_obj > 0 && e->activos[i] == num_obj) return;
    formulario *f = NULL;
    void *v = NULL;
    uint64_t clave = num_obj > 0 ? (uint64_t)num_obj : (uint64_t)(uintptr_t)ref;
    if (kvm_mapa_buscar(&e->formularios, clave, &v)) {
        f = v;
    } else {
        f = bp_arena_alloc(e->a, sizeof(*f));
        if (!f) return;
        memset(f, 0, sizeof(*f));
        f->stm = bp_resolve(e->b, e->a, (bp_val *)(uintptr_t)ref);
        e->trabajo -= 4096;
        if (!f->stm || f->stm->type != BP_VAL_STREAM ||
            !bp_val_is_name(bp_dict_get_resolved(e->b, e->a, f->stm->u.stream.dict, "Subtype"), "Form")) {
            if (num_obj > 0) (void)kvm_mapa_poner(&e->x->sin_texto, (uint64_t)num_obj, NULL);
            return;
        }
        if (!kvm_mapa_poner(&e->formularios, clave, f)) return;
    }
    e->trabajo -= 2048; /* anidados y vacíos, se multiplican sin gastar apenas contenido */
    mirar_si_basta(e);
    if (e->fin) return;
    const bp_val *dic = f->stm->u.stream.dict, *oc = bp_dict_get(dic, "OC");
    if (oc && !bp_oc_visible(e->b, e->a, oc)) return;
    uint8_t *d = f->d;
    size_t nd = f->n;
    if (!d) {
        size_t queda = e->contenido < MAX_CONTENIDO ? MAX_CONTENIDO - e->contenido : 0;
        if (queda == 0) return;
        d = kvm_leer_flujo(e->b, e->a, f->stm, queda, &nd);
        if (!d) return;
        e->contenido += nd;
        e->trabajo -= (int64_t)nd;
        if (e->guardado + nd <= MAX_GUARDADO) {
            e->guardado += nd;
            f->d = d;
            f->n = nd;
        }
    }
    estado h = *g;
    bp_mat m;
    if (bp_read_matrix(e->b, e->a, bp_dict_get(dic, "Matrix"), &m) && bp_mat_razonable(m, 1e9)) h.ctm = bp_mat_mul(m, g->ctm);
    recursos q = {.dic = bp_dict_get_resolved(e->b, e->a, dic, "Resources")};
    bool propios = q.dic != NULL;
    if (!propios) q = *r;
    int64_t antes = e->mostradas;
    e->activos[e->nivel++] = num_obj;
    ejecutar(e, &q, &h, d, nd);
    e->nivel--;
    /* sin recursos propios, lo que hace depende de quien lo llama */
    if (propios && num_obj > 0 && antes == e->mostradas && e->trabajo > 0 && !e->fin && e->nivel == 0 && e->ocultas == 0)
        (void)kvm_mapa_poner(&e->x->sin_texto, (uint64_t)num_obj, NULL);
    if (!f->d) free(d);
}

#define OP1(a) ((uint32_t)(a))
#define OP2(a, b) ((uint32_t)(a) | (uint32_t)(b) << 8)
#define OP3(a, b, c) (OP2(a, b) | (uint32_t)(c) << 16)

static void ejecutar(ejecucion *e, recursos *r, const estado *inicial, const uint8_t *p, size_t n) {
    const uint8_t *fin = p + n, *ultimo = p;
    operando o[MAX_OPERANDOS];
    int no = 0;
    estado g = *inicial, *pila = NULL;
    int np = 0, cp = 0, np_de_mas = 0;
    texto t = {bp_mat_identity(), bp_mat_identity()};
    marca *marcas = NULL;
    int nm = 0, cm = 0, nm_de_mas = 0;
    uint8_t *tmp = NULL;
    size_t ctmp = 0, largo;
    unsigned vueltas = 0;

    while (p < fin && !e->fin) {
        int c = *p, k = clase[c];
        if (k == C_BLANCO) { p++; continue; }
        const uint8_t *s = p;
        if (k == C_NUM) {
            do p++; while (p < fin && clase[*p] == C_NUM);
            if (p < fin && clase[*p] == C_REG) while (p < fin && (clase[*p] == C_REG || clase[*p] == C_NUM)) p++;
            if (no < MAX_OPERANDOS) o[no++] = (operando){'0', s, (uint32_t)(p - s)};
            continue;
        }
        if (k == C_DELIM) {
            operando q = {'x', s, 0};
            if (c == '/') {
                q.s = ++p;
                while (p < fin && clase[*p] != C_BLANCO && clase[*p] != C_DELIM) p++;
                q.tipo = '/';
                q.n = (uint32_t)(p - q.s);
            } else if (c == '(') {
                p = tras_cadena(p, fin);
                q = (operando){'(', s + 1, (uint32_t)(p - s - 1 - (p[-1] == ')' && p > s + 1))};
            } else if (c == '<' && !(p + 1 < fin && p[1] == '<')) {
                const uint8_t *z = memchr(p, '>', (size_t)(fin - p));
                p = z ? z + 1 : fin;
                q = (operando){'<', s + 1, (uint32_t)((z ? z : fin) - s - 1)};
            } else if (c == '[' || c == '<') {
                p = tras_grupo(p, fin);
                q = (operando){c == '[' ? '[' : 'd', s, (uint32_t)(p - s)};
            } else if (c == '%') {
                while (p < fin && *p != '\n' && *p != '\r') p++;
                continue;
            } else {
                p++;
                continue;
            }
            if (no < MAX_OPERANDOS) o[no++] = q;
            continue;
        }
        while (p < fin && (clase[*p] == C_REG || clase[*p] == C_NUM)) p++;
        size_t lop = (size_t)(p - s);
        uint32_t op = lop == 1 ? OP1(s[0]) : lop == 2 ? OP2(s[0], s[1]) : lop == 3 ? OP3(s[0], s[1], s[2]) : 0;
        if ((++vueltas & 1023) == 0) {
            e->trabajo -= p - ultimo;
            ultimo = p;
            mirar_si_basta(e);
        }
        switch (op) {
        case OP1('q'):
            if (np == cp && cp < MAX_PILA) {
                int cap = cp ? cp * 2 : 16;
                estado *z = realloc(pila, (size_t)cap * sizeof(*z));
                if (z) { pila = z; cp = cap; }
            }
            if (np < cp) pila[np++] = g;
            else np_de_mas++;
            break;
        case OP1('Q'):
            if (np_de_mas > 0) np_de_mas--;
            else if (np > 0) g = pila[--np];
            break;
        case OP2('c', 'm'): {
            if (no < 6) break;
            bp_mat m = bp_mat_mul(matriz(o, no), g.ctm);
            if (bp_mat_razonable(m, 1e15)) g.ctm = m;
            break;
        }
        case OP2('B', 'T'): t.tm = t.tlm = bp_mat_identity(); break;
        case OP2('T', 'f'):
            if (no >= 2 && o[no - 2].tipo == '/') {
                char nombre[256];
                if (!nombre_pdf(o[no - 2].s, o[no - 2].n, nombre, sizeof(nombre))) nombre[0] = 0;
                g.f = fuente_de(e, r, recurso(e, r, 0, o[no - 2].s, o[no - 2].n), nombre);
                g.tam = num(o, no, no - 1);
                mirar_si_basta(e);
            }
            break;
        case OP2('g', 's'):
            if (no >= 1 && o[no - 1].tipo == '/') {
                const bp_val *d = resuelto(e, recurso(e, r, 2, o[no - 1].s, o[no - 1].n));
                const bp_val *fv = d && d->type == BP_VAL_DICT ? resuelto(e, bp_dict_get(d, "Font")) : NULL;
                if (fv && fv->type == BP_VAL_ARRAY && fv->u.arr.len >= 2) {
                    g.f = fuente_de(e, NULL, fv->u.arr.items[0], "");
                    g.tam = bp_val_num(resuelto(e, fv->u.arr.items[1]), g.tam);
                    if (!(fabs(g.tam) < 1e9)) g.tam = 0;
                }
            }
            break;
        case OP2('T', 'd'): mover(&t, num(o, no, 0), num(o, no, 1)); break;
        case OP2('T', 'D'):
            g.tl = -num(o, no, 1);
            mover(&t, num(o, no, 0), num(o, no, 1));
            break;
        case OP2('T', 'm'):
            if (no >= 6) t.tm = t.tlm = matriz(o, no);
            break;
        case OP2('T', '*'): mover(&t, 0, -g.tl); break;
        case OP2('T', 'c'): g.tc = num(o, no, 0); break;
        case OP2('T', 'w'): g.tw = num(o, no, 0); break;
        case OP2('T', 'z'): g.th = num(o, no, 0) / 100; break;
        case OP2('T', 'L'): g.tl = num(o, no, 0); break;
        case OP2('T', 's'): g.subida = num(o, no, 0); break;
        case OP1('"'):
            if (no >= 3) { g.tw = num(o, no, no - 3); g.tc = num(o, no, no - 2); }
            /* fallthrough */
        case OP1('\''): mover(&t, 0, -g.tl);
            /* fallthrough */
        case OP2('T', 'j'):
            if (no >= 1 && (o[no - 1].tipo == '(' || o[no - 1].tipo == '<')) {
                const uint8_t *z = leer_cadena(o[no - 1].tipo, o[no - 1].s, o[no - 1].n, &tmp, &ctmp, &largo);
                mostrar(e, &g, &t, z, largo);
            }
            break;
        case OP2('T', 'J'): {
            if (no < 1 || o[no - 1].tipo != '[') break;
            const uint8_t *z = o[no - 1].s + 1, *f = o[no - 1].s + o[no - 1].n;
            while (z < f && !e->fin) {
                const uint8_t *y = z;
                if (*z == '(') {
                    z = tras_cadena(z, f);
                    const uint8_t *w = leer_cadena('(', y + 1, (size_t)(z - y - 1 - (z > y + 1 && z[-1] == ')')), &tmp, &ctmp, &largo);
                    mostrar(e, &g, &t, w, largo);
                } else if (*z == '<') {
                    while (z < f && *z != '>') z++;
                    const uint8_t *w = leer_cadena('<', y + 1, (size_t)(z - y - 1), &tmp, &ctmp, &largo);
                    mostrar(e, &g, &t, w, largo);
                    if (z < f) z++;
                } else if (clase[*z] == C_NUM) {
                    while (z < f && clase[*z] == C_NUM) z++;
                    avanzar(&g, &t, leer_numero(y, z));
                } else {
                    z++;
                }
            }
            break;
        }
        case OP2('D', 'o'):
            if (no >= 1 && o[no - 1].tipo == '/') hacer(e, r, &g, o[no - 1].s, o[no - 1].n);
            break;
        case OP2('B', 'I'): p = tras_imagen(p, fin); break;
        case OP3('B', 'M', 'C'):
        case OP3('B', 'D', 'C'):
            if (nm == cm && cm < MAX_MARCAS) {
                int cap = cm ? cm * 2 : 8;
                marca *z = realloc(marcas, (size_t)cap * sizeof(*z));
                if (z) { marcas = z; cm = cap; }
            }
            if (nm < cm) {
                abrir_marca(e, r, &marcas[nm], o, op == OP3('B', 'D', 'C') ? no : 0);
                if (marcas[nm++].oculta) e->ocultas++;
            } else {
                nm_de_mas++;
            }
            break;
        case OP3('E', 'M', 'C'):
            if (nm_de_mas > 0) nm_de_mas--;
            else if (nm > 0) cerrar_marca(e, &marcas[--nm]);
            break;
        default: break;
        }
        no = 0;
    }
    while (nm > 0) cerrar_marca(e, &marcas[--nm]);
    e->trabajo -= fin - ultimo;
    free(marcas);
    free(pila);
    free(tmp);
}

/* ==================== Página ==================== */

static uint8_t *contenido_de(ejecucion *e, const bp_val *v, size_t *n) {
    *n = 0;
    if (!v) return NULL;
    if (v->type == BP_VAL_STREAM) return kvm_leer_flujo(e->b, e->a, v, MAX_CONTENIDO, n);
    if (v->type != BP_VAL_ARRAY) return NULL;
    uint8_t *d = NULL;
    size_t cap = 0;
    for (int i = 0; i < v->u.arr.len && *n < MAX_CONTENIDO; i++) {
        mirar_si_basta(e);
        if (e->fin) break;
        size_t k;
        uint8_t *t = kvm_leer_flujo(e->b, e->a, bp_resolve(e->b, e->a, v->u.arr.items[i]), MAX_CONTENIDO - *n, &k);
        if (!t) continue;
        if (!d && v->u.arr.len == 1) {
            *n = k;
            return t;
        }
        if (*n + k + 1 > cap) {
            cap = (*n + k + 1) * 2;
            uint8_t *g = realloc(d, cap);
            if (!g) {
                free(t);
                break;
            }
            d = g;
        }
        memcpy(d + *n, t, k);
        *n += k;
        d[(*n)++] = '\n';
        free(t);
    }
    return d;
}

static void soltar_fuentes(kvm_mapa *m) {
    for (size_t i = 0; i < m->cap; i++)
        if (m->k[i]) kvf_liberar(m->v[i]);
    kvm_mapa_vaciar(m);
}

void kv_extractor_liberar(kv_extractor *x) {
    if (!x) return;
    soltar_fuentes(&x->fuentes);
    kvm_mapa_vaciar(&x->sin_texto);
    free(x);
}

bool kv_extraer(bp_doc *b, kv_extractor **x, int pagina, const atomic_bool *cortar, const atomic_int *esperan, kv_glifos *g) {
    bool entera = true;
    if (!*x && !(*x = calloc(1, sizeof(**x)))) {
        g->falta = true;
        return true;
    }
    const unsigned faltas = kv_faltas();
    if ((*x)->bytes > MAX_FUENTES_BYTES) {
        soltar_fuentes(&(*x)->fuentes);
        (*x)->bytes = 0;
    }
    if ((*x)->sin_texto.n > 1u << 18) kvm_mapa_vaciar(&(*x)->sin_texto);
    bp_arena a;
    bp_arena_init(&a, 64 << 10);
    bp_page_resolved pag;
    if (bp_resolve_page(b, &a, pagina, &pag) == 0) {
        double c[4];
        kv_caja_visible(&pag, c);
        double w = c[2] - c[0], h = c[3] - c[1], u = pag.user_unit > 0 && pag.user_unit < 1e6 ? pag.user_unit : 1;
        ejecucion e = {.b = b, .x = *x, .a = &a, .g = g, .cortar = cortar, .esperan = esperan, .trabajo = MAX_TRABAJO};
        e.ancho = (float)((pag.rotate % 180 ? h : w) * u);
        e.alto = (float)((pag.rotate % 180 ? w : h) * u);
        estado ini = {.ctm = kv_matriz_pagina(&pag), .th = 1};
        recursos r = {.dic = pag.resources};
        size_t n;
        uint8_t *d = contenido_de(&e, bp_dict_get_resolved(b, &a, pag.page_dict, "Contents"), &n);
        e.contenido = n;
        if (d) ejecutar(&e, &r, &ini, d, n);
        free(d);
        for (size_t i = 0; i < e.formularios.cap; i++)
            if (e.formularios.k[i]) free(((formulario *)e.formularios.v[i])->d);
        kvm_mapa_vaciar(&e.formularios);
        kvm_mapa_vaciar(&e.objetos);
        soltar_fuentes(&e.sueltas);
        kvf_liberar(e.defecto);
        entera = !e.cortada;
    }
    if (kv_faltas() != faltas || a.falta) {
        g->falta = true;
        soltar_fuentes(&(*x)->fuentes); /* alguna puede estar a medias */
        (*x)->bytes = 0;
        kvm_mapa_vaciar(&(*x)->sin_texto);
    }
    bp_arena_free(&a);
    return entera;
}
