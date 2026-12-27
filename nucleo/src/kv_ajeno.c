/* SPDX-License-Identifier: AGPL-3.0-only */
/* Motores ajenos (kv_motor.h). KriptaPDF abre siempre el documento y da texto, enlaces e índice; un motor acoplado solo
 * dibuja. En cuanto algo no cuadra (otro número de páginas, otra caja o giro, un error al pintar), esa página la dibuja
 * KriptaPDF. */
#include "kv_ajeno.h"

#if defined(KV_MODULOS)
#include <dlfcn.h>
#endif

#define PAGINA_MAX 16000000u /* píxeles: tope para pintar entera una página si el motor no sabe recortar */

const char *kv_motor_adoptar(const kv_motor *t, kv_motor *m) {
    if (!t) return "el módulo no da su tabla";
    if (t->abi != KV_MOTOR_ABI) return "versión de interfaz desconocida";
    if (t->tam < KV_MOTOR_TAM_MIN) return "tabla demasiado corta";
    /* lo que un módulo viejo no trae queda a NULL; lo que uno nuevo trae de más, se ignora */
    memset(m, 0, sizeof(*m));
    memcpy(m, t, t->tam < sizeof(*m) ? t->tam : sizeof(*m));
    if (!m->nombre || !m->version || !m->licencia || !m->abrir || !m->cerrar || !m->paginas || !m->pagina || !m->dibujar)
        return "falta algo obligatorio";
    return NULL;
}

const char *kv_motor_cargar(const char *ruta, kv_motor *m) {
#if defined(KV_MODULOS)
    void *h = dlopen(ruta, RTLD_NOW | RTLD_LOCAL);
    if (!h) return dlerror();
    kv_motor_entrada f;
    void *s = dlsym(h, KV_MOTOR_SIMBOLO);
    if (!s) {
        dlclose(h);
        return "no es un motor de KriptaView (no exporta " KV_MOTOR_SIMBOLO ")";
    }
    memcpy(&f, &s, sizeof(f));
    return kv_motor_adoptar(f(), m); /* sin dlclose nunca: puede tener hilos vivos */
#else
    (void)ruta;
    (void)m;
    return "esta versión no admite módulos";
#endif
}

/* ---------- llamadas con la pila que pida el motor ---------- */

typedef struct llamada {
    enum { L_ABRIR, L_CERRAR, L_PAGINA, L_DIBUJAR } que;
    kv_ajeno *a;
    const kv_motor_fuente *f;
    int i;
    kv_motor_pagina *pg;
    const kv_motor_dibujo *d;
    int32_t r;
} llamada;

static void *hacer(void *arg) {
    llamada *l = arg;
    const kv_motor *m = &l->a->m;
    switch (l->que) {
    case L_ABRIR:
        l->r = m->abrir(l->f, &l->a->doc);
        if (l->r == KV_ME_OK) l->a->n = m->paginas(l->a->doc);
        break;
    case L_CERRAR: m->cerrar(l->a->doc); break;
    case L_PAGINA: l->r = m->pagina(l->a->doc, l->i, l->pg); break;
    case L_DIBUJAR: l->r = m->dibujar(l->a->doc, l->d); break;
    }
    return NULL;
}

static int32_t llamar(llamada *l) {
    size_t pila = l->a->m.pila;
    pthread_attr_t at;
    pthread_t h;
    l->r = KV_ME_OK;
    if (pila <= 512u * 1024u) {
        hacer(l);
        return l->r;
    }
    if (pthread_attr_init(&at) != 0) return KV_ME_MEMORIA;
    pila = (pila + 65535u) & ~(size_t)65535u;
    bool ok = pthread_attr_setstacksize(&at, pila) == 0 && pthread_create(&h, &at, hacer, l) == 0;
    pthread_attr_destroy(&at);
    if (!ok) return KV_ME_MEMORIA;
    pthread_join(h, NULL);
    return l->r;
}

/* ---------- acoplar ---------- */

void kv_ajeno_cerrar(kv_ajeno *a) {
    if (!a) return;
    if (a->doc) {
        llamada l = {.que = L_CERRAR, .a = a};
        llamar(&l);
    }
    if (a->mapa) {
        kv_hueco_dejar(a->mapa);
        munmap(a->mapa, a->n_mapa);
    }
    free(a->hoja.px);
    free(a->casa);
    free(a);
}

kv_err kv_doc_acoplar_motor(kv_doc *d, const kv_motor *motor, const char *contrasena) {
    kv_ajeno *a = NULL, *viejo;
    kv_err e = KV_OK;
    if (!d) return KV_E_ARGUMENTO;
    if (motor) {
        a = calloc(1, sizeof(*a));
        if (!a) return KV_E_MEMORIA;
        if (kv_motor_adoptar(motor, &a->m)) e = KV_E_ARGUMENTO;
        kv_motor_fuente f = {.tam = sizeof(f), .clave = contrasena, .datos = d->datos, .n = d->n_datos};
        char ruta[40];
        if (!e && !f.datos) {
            struct stat st;
            void *p = fstat(d->fd, &st) == 0 && st.st_size > 0
                          ? mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, d->fd, 0) : MAP_FAILED;
            if (p == MAP_FAILED) {
                e = KV_E_FICHERO;
            } else {
                kv_hueco_vigilar(p, (size_t)st.st_size, &d->con_ceros);
                a->mapa = p;
                f.datos = p;
                f.n = a->n_mapa = (size_t)st.st_size;
                snprintf(ruta, sizeof(ruta), "/dev/fd/%d", d->fd);
                f.ruta = ruta;
            }
        }
        if (!e) {
            llamada l = {.que = L_ABRIR, .a = a, .f = &f};
            int32_t r = llamar(&l);
            if (r != KV_ME_OK) a->doc = NULL;
            e = r == KV_ME_OK ? KV_OK : r == KV_ME_CONTRASENA ? KV_E_CONTRASENA : r == KV_ME_MEMORIA ? KV_E_MEMORIA : KV_E_FORMATO;
        }
        if (!e && a->n != d->n) e = KV_E_FORMATO; /* no entienden igual el documento */
        if (!e && !(a->casa = calloc((size_t)d->n, 1))) e = KV_E_MEMORIA;
        if (e) {
            kv_ajeno_cerrar(a);
            return e;
        }
    }
    kv_dibujo_tomar(d, true, KV_A_LA_VISTA);
    pthread_mutex_lock(&d->mu_bp); /* también lo mira quien elige instancia */
    viejo = d->ajeno;
    d->ajeno = a;
    pthread_mutex_unlock(&d->mu_bp);
    kv_dibujo_dejar(d, 0);
    kv_ajeno_cerrar(viejo);
    return KV_OK;
}

/* ---------- dibujar ---------- */

/* ¿Coloca este motor la página donde la coloca KriptaPDF? Si no, las cajas del texto no caerían sobre la imagen. */
static bool casa(kv_doc *d, kv_ajeno *a, int pagina) {
    if (a->casa[pagina]) return a->casa[pagina] == 1;
    a->casa[pagina] = 2;
    kv_motor_pagina pg = {.tam = sizeof(pg)};
    llamada l = {.que = L_PAGINA, .a = a, .i = pagina, .pg = &pg};
    if (llamar(&l) != KV_ME_OK) return false;
    bp_arena ar;
    bp_arena_init(&ar, 4096);
    bp_page_resolved p;
    if (bp_resolve_page(d->bp[0], &ar, pagina, &p) == 0) {
        double c[4], t = 0.0;
        bp_mat m = kv_matriz_pagina(&p);
        kv_caja_visible(&p, c);
        for (int i = 0; i < 4; i++) { /* las cuatro esquinas, a menos de medio punto */
            double x = c[i & 1 ? 2 : 0], y = c[i & 2 ? 3 : 1], u, v;
            bp_mat_apply(m, x, y, &u, &v);
            t = fmax(t, fabs(pg.m[0] * x + pg.m[2] * y + pg.m[4] - u));
            t = fmax(t, fabs(pg.m[1] * x + pg.m[3] * y + pg.m[5] - v));
        }
        double u = p.user_unit > 0.0 ? p.user_unit : 1.0, w = (c[2] - c[0]) * u, h = (c[3] - c[1]) * u;
        if (p.rotate % 180 != 0) { double s = w; w = h; h = s; }
        t = fmax(t, fmax(fabs(pg.ancho - w), fabs(pg.alto - h)));
        /* fmax descarta los NaN: hay que mirarlos aparte */
        bool finito = isfinite(pg.ancho) && isfinite(pg.alto);
        for (int i = 0; i < 6; i++) finito = finito && isfinite(pg.m[i]);
        if (finito && t < 0.5) a->casa[pagina] = 1;
    }
    bp_arena_free(&ar);
    return a->casa[pagina] == 1;
}

/* Un motor que no puede con la página no lo vuelve a intentar en cada tesela, ni la deja a medias entre dos motores. */
static bool dibujo(kv_ajeno *a, llamada *l) {
    int32_t r = llamar(l);
    bool grande = r == KV_ME_NO_SOPORTADO && (l->d->w > 1024 || l->d->h > 1024); /* quizá sea solo el tamaño */
    if (r != KV_ME_OK && r != KV_ME_MEMORIA && r != KV_ME_CANCELADO && r != KV_ME_ARGUMENTO && !grande)
        a->casa[l->d->pagina] = 2;
    return r == KV_ME_OK;
}

/* Recorte (x, y, w, h) de la página sin girar, de W x H, empaquetado en `px`. Con bp[0] tomado. false: que lo haga
 * KriptaPDF. */
bool kv_ajeno_dibujar(kv_doc *d, int pagina, int W, int H, int x, int y, int w, int h, int hilos, uint8_t *px) {
    kv_ajeno *a = d->ajeno;
    if (!casa(d, a, pagina)) return false;
    kv_motor_dibujo q = {.tam = sizeof(q), .pagina = pagina, .ancho = W, .alto = H, .x = x, .y = y, .w = w, .h = h,
                         .hilos = hilos, .px = px, .paso = (size_t)w * 4};
    llamada l = {.que = L_DIBUJAR, .a = a, .d = &q};
    if ((a->m.capacidades & KV_MC_RECORTE) || (w == W && h == H)) return dibujo(a, &l);

    /* no sabe recortar: se pinta entera una vez y de ahí salen las teselas */
    if ((size_t)W > PAGINA_MAX / (size_t)H) return false;
    if (!a->hoja.px || a->hoja.pagina != pagina || a->hoja.w != W || a->hoja.h != H) {
        free(a->hoja.px);
        a->hoja.px = malloc((size_t)W * (size_t)H * 4);
        if (!a->hoja.px) return false;
        a->hoja.pagina = pagina;
        a->hoja.w = W;
        a->hoja.h = H;
        q.x = q.y = 0;
        q.w = W;
        q.h = H;
        q.px = a->hoja.px;
        q.paso = (size_t)W * 4;
        if (!dibujo(a, &l)) {
            free(a->hoja.px);
            a->hoja.px = NULL;
            return false;
        }
    }
    for (int i = 0; i < h; i++)
        memcpy(px + (size_t)i * (size_t)w * 4, a->hoja.px + ((size_t)(y + i) * (size_t)W + (size_t)x) * 4, (size_t)w * 4);
    return true;
}

void kv_ajeno_recortar(kv_ajeno *a) {
    free(a->hoja.px);
    a->hoja.px = NULL;
    if (a->m.soltar_memoria) a->m.soltar_memoria(a->doc);
}
