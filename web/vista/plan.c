/* SPDX-License-Identifier: AGPL-3.0-only */
/* Qué teselas hacen falta y en qué orden, sin hilos y sin dibujar: eso lo hacen los Workers, cada uno con su documento. Sale del
 * planificador de las aplicaciones (nucleo/src/kv_teselas.c) y da las mismas piezas; aquí las teselas son pequeñas y van por
 * lotes, porque interpretar una página cuesta lo mismo para una que para veinte. Todo se llama desde la interfaz. */
#include "plan.h"
#include "kv_color.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MAX_PEDIDOS = 384, MAX_MINIS = 32, MAX_CACHE = 768, SOLAPE = 2, MAX_ENCARGOS = MAX_PEDIDOS };
enum { BORRADOR, VISIBLE, ADELANTO, RESPALDO, MINIATURA };

typedef struct pedido {
    kv_pintar p;            /* incluye el solape, recortado a los límites de la página */
    int x, y, w, h;          /* región útil, sin solape */
    int clase, hoja;
    double distancia;
    unsigned version;        /* la del documento (capas) al pedirlo */
} pedido;

typedef struct entrada {
    pedido clave;
    void *textura;
    size_t bytes;
    bool prestada, necesaria;
    struct entrada *sig;
} entrada;

struct kv_teselas {
    kv_doc *doc;
    kv_plataforma plataforma;
    int paginas;
    pedido encargos[MAX_ENCARGOS];
    bool encargado[MAX_ENCARGOS];
    int lote_w, lote_h;         /* la rejilla de las teselas del último fotograma */
    bool rapido, aplazar;
    bool completo;              /* lo visible del último fotograma, entero y nítido */
    int primera;
    unsigned version;           /* la del último fotograma */
    double origen_y;
    struct timespec reanudar;
    int visibles;
    pedido cola[MAX_PEDIDOS], minis[MAX_MINIS];
    int n, n_mini;
    /* La cabeza es la más reciente. Al expulsar una textura prestada se sigue
     * conservando hasta el próximo fotograma. Solo entonces pasa a «libres». */
    entrada *cache, *retiradas, *libres;
    int entradas;
    size_t bytes, tope;
};

static int minimo(int a, int b) { return a < b ? a : b; }
static int maximo(int a, int b) { return a > b ? a : b; }

static bool iguales(const pedido *a, const pedido *b) {
    const kv_pintar *p = &a->p, *q = &b->p;
    if (p->pagina != q->pagina || p->ancho != q->ancho || a->version != b->version) return false;
    if (a->clase == MINIATURA || b->clase == MINIATURA)
        return a->clase == b->clase && p->tema == q->tema;
    /* lo que se pinta de más alrededor (solape, o el lote entero) no distingue a una tesela */
    return p->alto == q->alto && p->giro == q->giro && p->tema == q->tema &&
           a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h;
}

static void apilar(entrada **lista, entrada *e) {
    e->sig = *lista;
    *lista = e;
}

static void soltar(kv_teselas *t, entrada *lista) {
    while (lista) {
        entrada *e = lista;
        lista = e->sig;
        t->plataforma.soltar(t->plataforma.ctx, e->textura);
        free(e);
    }
}

/* Mover al principio solo en un acierto. Los anticipos nunca desplazan algo
 * que la interfaz está usando. El límite cuenta el paso real de la plataforma. */
static entrada *buscar(kv_teselas *t, const pedido *p) {
    for (entrada **it = &t->cache; *it; it = &(*it)->sig) {
        entrada *e = *it;
        if (!iguales(&e->clave, p)) continue;
        *it = e->sig;
        apilar(&t->cache, e);
        return e;
    }
    return NULL;
}

static bool hacer_hueco(kv_teselas *t, size_t bytes, bool visible) {
    if (bytes > t->tope) return false;
    while (t->bytes > t->tope - bytes || (bytes && t->entradas >= MAX_CACHE)) {
        entrada **victima = NULL;
        for (entrada **it = &t->cache; *it; it = &(*it)->sig)
            if (!(*it)->necesaria && !(*it)->prestada) victima = it;
        if (!victima && visible) {
            for (entrada **it = &t->cache; *it; it = &(*it)->sig)
                if (!(*it)->necesaria) victima = it;
        }
        if (!victima && visible) {
            for (entrada **it = &t->cache; *it; it = &(*it)->sig) victima = it;
        }
        if (!victima) return false;
        entrada *e = *victima;
        *victima = e->sig;
        t->bytes -= e->bytes;
        t->entradas--;
        apilar(e->prestada ? &t->retiradas : &t->libres, e);
    }
    return true;
}

static void devolver_prestamos(kv_teselas *t) {
    for (entrada *e = t->cache; e; e = e->sig) e->prestada = e->necesaria = false;
    while (t->retiradas) {
        entrada *e = t->retiradas;
        t->retiradas = e->sig;
        apilar(&t->libres, e);
    }
}

static int indice(const pedido *v, int n, const pedido *p) {
    for (int i = 0; i < n; i++) if (iguales(&v[i], p)) return i;
    return -1;
}

static bool antes(const pedido *a, const pedido *b) {
    return a->clase < b->clase || (a->clase == b->clase && a->distancia < b->distancia);
}

static bool terminar(kv_teselas *t, pedido *p) {
    if (p->clase == MINIATURA) {
        int i = indice(t->minis, t->n_mini, p);
        if (i < 0) return false;
        t->n_mini--;
        memmove(t->minis + i, t->minis + i + 1, (size_t)(t->n_mini - i) * sizeof(*p));
    } else {
        int i = indice(t->cola, t->n, p);
        if (i < 0) return false;
        p->clase = t->cola[i].clase;
        p->hoja = t->cola[i].hoja;
        t->cola[i] = t->cola[--t->n];
    }
    return true;
}

/* Lo que falta por decidir de un pedido al ir a dibujarlo. false: no se puede. */
static bool completar(const kv_teselas *t, pedido *solicitud, size_t tope) {
    kv_pintar *p = &solicitud->p;
    if (solicitud->clase == MINIATURA) {
        float ancho, alto;
        kv_doc_tam(t->doc, p->pagina, &ancho, &alto);
        if (!(ancho > 0) || !(alto > 0)) return false;
        double h = (double)p->ancho * alto / ancho;
        if (!isfinite(h) || h > 16384) return false;
        solicitud->h = p->h = p->alto = maximo(1, (int)(h + 0.5));
    }
    p->pixel = t->plataforma.pixel;
    p->sin_valores = t->plataforma.sin_valores;
    return (size_t)p->w <= tope / 4 / (size_t)p->h;
}

static bool plazo(struct timespec *fin, long ms) {
    if (clock_gettime(CLOCK_MONOTONIC, fin)) return false;
    fin->tv_nsec += ms * 1000000L;
    if (fin->tv_nsec >= 1000000000L) {
        fin->tv_nsec -= 1000000000L;
        fin->tv_sec++;
    }
    return true;
}

/* La última rueda o el último toque no siempre traen velocidad cero. La
 * espera solo rige hasta que se mueve el encuadre, transcurren 50 ms o se
 * pide la imagen definitiva expresamente. Un repintado no la prolonga. */
static void movimiento(kv_teselas *t, const kv_fotograma *f, int n) {
    bool rapido = !f->en_gesto && n && f->n_visibles && isfinite(f->velocidad) &&
                  fabs(f->velocidad) >= 4.0 * f->ventana_h;
    if (!rapido) t->aplazar = false;
    else if (!t->rapido || t->primera != f->hojas[0].pagina || t->origen_y != f->hojas[0].y) {
        t->primera = f->hojas[0].pagina;
        t->origen_y = f->hojas[0].y;
        t->aplazar = plazo(&t->reanudar, 50);
    }
    t->rapido = rapido;
    t->visibles = f->n_visibles;
}

/* Guarda lo dibujado, si todavía hace falta. Devuelve si hay algo nuevo que enseñar. */
static bool publicar(kv_teselas *t, pedido *p, entrada *e) {
    bool vigente = terminar(t, p);
    bool visible = p->clase <= VISIBLE && p->hoja < t->visibles;
    if (vigente && e && e->bytes && hacer_hueco(t, e->bytes, visible)) {
        e->necesaria = visible;
        apilar(&t->cache, e);
        t->bytes += e->bytes;
        t->entradas++;
        return visible || p->clase == MINIATURA;
    }
    if (e) apilar(&t->libres, e);
    return false;
}

kv_teselas *kv_teselas_sin_hilos(kv_doc *d, const kv_plataforma *p, size_t tope_bytes) {
    if (!d || !p || !p->soltar) return NULL;
    kv_teselas *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->doc = d;
    t->paginas = kv_doc_paginas(d);
    t->plataforma = *p;
    t->tope = tope_bytes;
    return t;
}

static void soltar_libres(kv_teselas *t) {
    entrada *lista = t->libres;
    t->libres = NULL;
    soltar(t, lista);
}

static int faltan_ms(struct timespec fin) {
    struct timespec ahora;
    if (clock_gettime(CLOCK_MONOTONIC, &ahora)) return 0;
    double ms = (double)(fin.tv_sec - ahora.tv_sec) * 1e3 + (double)(fin.tv_nsec - ahora.tv_nsec) * 1e-6;
    return ms > 0 ? (int)ceil(ms) : 0;
}

/* Cada dibujante tiene su documento: dos pueden ir a la vez con la misma página. */
static pedido *por_encargar(kv_teselas *t, pedido *v, int n) {
    pedido *mejor = NULL;
    for (int i = 0; i < n; i++) {
        bool en_marcha = false;
        for (int k = 0; k < MAX_ENCARGOS && !en_marcha; k++) en_marcha = t->encargado[k] && iguales(&t->encargos[k], v + i);
        if (!en_marcha && (!mejor || antes(v + i, mejor) || v == t->minis)) mejor = v + i;
    }
    return mejor;
}

bool kv_teselas_encargo(kv_teselas *t, kv_encargo *e, int *espera_ms) {
    if (espera_ms) *espera_ms = 0;
    if (!t || !e) return false;
    soltar_libres(t);
    int k = 0;
    while (k < MAX_ENCARGOS && t->encargado[k]) k++;
    if (k == MAX_ENCARGOS) return false;
    for (;;) {
        pedido *p = por_encargar(t, t->cola, t->n);
        if (!p) p = por_encargar(t, t->minis, t->n_mini);
        if (!p) return false;
        if (t->aplazar && p->clase != BORRADOR) {
            int ms = faltan_ms(t->reanudar);
            if (ms > 0) {
                if (espera_ms) *espera_ms = ms;
                return false;
            }
            t->aplazar = false;
        }
        pedido listo = *p;
        if (!completar(t, &listo, t->tope)) {
            (void)terminar(t, &listo);
            continue;
        }
        listo.p.hilos = 1;
        t->encargos[k] = listo;
        t->encargado[k] = true;
        *e = (kv_encargo){.id = k, .pintar = listo.p};
        return true;
    }
}

static bool en_marcha(const kv_teselas *t, const pedido *p) {
    for (int k = 0; k < MAX_ENCARGOS; k++)
        if (t->encargado[k] && iguales(&t->encargos[k], p)) return true;
    return false;
}

/* Las teselas pendientes de la misma hoja, escala y clase que una dada. */
typedef struct pendientes { int n; const pedido *v[MAX_PEDIDOS]; } pendientes;

static void reunir(const kv_teselas *t, const pedido *a, pendientes *r) {
    r->n = 0;
    for (int i = 0; i < t->n; i++) {
        const pedido *p = t->cola + i;
        if (p->clase == a->clase && p->p.pagina == a->p.pagina && p->p.ancho == a->p.ancho && p->p.alto == a->p.alto &&
            !en_marcha(t, p)) r->v[r->n++] = p;
    }
}

/* La que tiene la esquina en (x, y), o NULL. */
static const pedido *vecina(const pendientes *r, int x, int y) {
    for (int i = 0; i < r->n; i++)
        if (r->v[i]->x == x && r->v[i]->y == y) return r->v[i];
    return NULL;
}

int kv_teselas_lote(kv_teselas *t, int partes, kv_encargo *v, int max, int *espera_ms) {
    if (max < 1 || !kv_teselas_encargo(t, v, espera_ms)) return 0;
    const pedido a = t->encargos[v->id];
    const int w = t->lote_w, h = t->lote_h;
    if ((a.clase != VISIBLE && a.clase != ADELANTO) || a.x % w || a.y % h) return 1;
    t->encargado[v->id] = false; /* vuelve a estar pendiente, como sus vecinas */
    pendientes r;
    reunir(t, &a, &r);
    int x0 = a.x, y0 = a.y, columnas = 0, filas = 0;
    while (vecina(&r, x0 - w, y0)) x0 -= w;
    while (vecina(&r, x0, y0 - h)) y0 -= h;
    while (vecina(&r, x0 + columnas * w, y0)) columnas++;
    for (int c = columnas; c == columnas; filas += c == columnas)
        for (c = 0; c < columnas && vecina(&r, x0 + c * w, y0 + filas * h); c++) {}
    /* Su parte de todo lo pendiente, y con la más urgente dentro */
    const int suyas = columnas * maximo(partes, 1);
    const int parte = maximo(1, minimo(minimo(filas, (r.n + suyas - 1) / suyas), max / columnas));
    const int desde = (a.y - y0) / h < filas ? (a.y - y0) / h / parte * parte : 0;
    y0 += desde * h;
    filas = minimo(parte, filas - desde);
    kv_pintar junto = {0};
    int n = 0;
    for (int i = 0; i < filas * columnas && n < max; i++) {
        const pedido *p = vecina(&r, x0 + i % columnas * w, y0 + i / columnas * h);
        int k = 0;
        while (k < MAX_ENCARGOS && t->encargado[k]) k++;
        if (!p || k == MAX_ENCARGOS) break;
        t->encargos[k] = *p;
        t->encargado[k] = true;
        v[n++].id = k;
        if (n == 1) junto = p->p;
        junto.w = maximo(junto.w, p->p.x + p->p.w - junto.x);
        junto.h = maximo(junto.h, p->p.y + p->p.h - junto.y);
    }
    junto.pixel = t->plataforma.pixel;
    junto.sin_valores = t->plataforma.sin_valores;
    junto.hilos = 1;
    for (int i = 0; i < n; i++) t->encargos[v[i].id].p = v[i].pintar = junto;
    return n;
}

bool kv_teselas_entregar(kv_teselas *t, int id, void *textura, size_t bytes) {
    if (!t || id < 0 || id >= MAX_ENCARGOS || !t->encargado[id]) return false;
    t->encargado[id] = false;
    entrada *e = textura ? calloc(1, sizeof(*e)) : NULL;
    if (!e) {
        if (textura) t->plataforma.soltar(t->plataforma.ctx, textura);
        return false; /* sigue en la cola: se volverá a encargar */
    }
    e->textura = textura;
    e->bytes = bytes;
    e->clave = t->encargos[id];
    bool nuevo = publicar(t, &t->encargos[id], e);
    soltar_libres(t);
    return nuevo;
}

void kv_teselas_liberar(kv_teselas *t) {
    if (!t) return;
    soltar(t, t->libres);
    soltar(t, t->retiradas);
    soltar(t, t->cache);
    free(t);
}

void kv_teselas_tope(kv_teselas *t, size_t tope_bytes) {
    if (!t) return;
    t->tope = tope_bytes;
    hacer_hueco(t, 0, true);
}

/* El motor reserva hasta 16 bytes por píxel además de la salida. Limitar la
 * página completa a una fracción del presupuesto deja sitio para la anterior,
 * la siguiente y el cambio de escala. En zoom fuerte solo se recorre la región
 * visible, incluso si la página virtual mide millones de píxeles. */
static int lado_tesela(size_t tope) {
    int lado = 1024;
    while (lado > 32 && (size_t)lado * lado > tope / 32)
        lado /= 2;
    return lado;
}

static int acotar(double v, int max) {
    if (v <= 0) return 0;
    if (v >= max) return max;
    return (int)v;
}

static int ordenar(const void *x, const void *y) {
    const pedido *a = x, *b = y;
    return antes(a, b) ? -1 : antes(b, a) ? 1 : 0;
}

/* Las teselas son pequeñas para no dibujar mucho más de lo que se ve, y se encargan por lotes: interpretar la
 * página cuesta lo mismo para una que para veinte. Más grandes si la ventana lo es, para que quepan en MAX_PEDIDOS. */
static void lados_lote(const kv_fotograma *f, size_t tope, int *ancho, int *alto) {
    *ancho = minimo(256, lado_tesela(tope));
    while (*ancho < 2048 && ((double)f->ventana_w / *ancho + 2) * (2.0 * f->ventana_h / (*ancho / 4) + 2) > MAX_PEDIDOS * .75)
        *ancho *= 2;
    *alto = *ancho / 4;
}

static int planificar(const kv_fotograma *f, int paginas, size_t tope, int lote_w, int lote_h, pedido *plan) {
    int n = 0;
    const bool lotes = lote_w != lote_h;
    double vw = f->ventana_w, vh = f->ventana_h;
    double velocidad = isfinite(f->velocidad) ? f->velocidad : 0;
    double margen = fmin(vh, fmax(vh * .33, fabs(velocidad) * .18));
    /* Si ni siquiera cabe una pantalla, se baja la resolución, en lugar de
     * repetir sin fin trabajos que se expulsarían unos a otros. */
    double escala = fmin(1.0, sqrt((double)tope / (8.0 * vw * vh)));
    size_t max_entera = tope / 16;
    if (max_entera > 2500000) max_entera = 2500000;
    int limite = minimo(f->n, MAX_PEDIDOS);
    for (int i = 0; i < limite && n < MAX_PEDIDOS; i++) {
        const kv_hoja *a = &f->hojas[i];
        if (a->pagina < 0 || a->pagina >= paginas || a->ancho <= 0 || a->alto <= 0 ||
            !isfinite(a->x) || !isfinite(a->y) || a->x >= vw || a->x + a->ancho <= 0) continue;
        int w = maximo(1, (int)floor(a->ancho * escala + .5));
        int h = maximo(1, (int)floor(a->alto * escala + .5));
        double sx = (double)w / a->ancho, sy = (double)h / a->alto;
        bool entera = w <= 8192 && h <= 8192 && (size_t)w <= max_entera / (size_t)h;
        if (lotes) entera = entera && w <= lote_w && h <= lote_w;
        int dx = entera ? w : lote_w, dy = entera ? h : lote_h;
        int x0 = acotar(-a->x * sx, w-1) / dx * dx;
        int x1 = acotar(ceil((vw-a->x) * sx), w);
        double arriba = velocidad < 0 ? margen : 0;
        double abajo = velocidad >= 0 ? margen : 0;
        int y0 = acotar((-arriba-a->y) * sy, h-1) / dy * dy;
        int y1 = acotar(ceil((vh+abajo-a->y) * sy), h);
        if (i >= f->n_visibles) {
            /* Una fila del lado más próximo de las hojas que anticipamos. */
            y0 = a->y >= 0 ? 0 : (h-1) / dy * dy;
            y1 = y0 + minimo(dy, h-y0);
            if (lotes) { /* la parte que se vería al llegar a ella, hasta media ventana */
                int cuantas = maximo(1, (int)(vh * sy / 2 / dy)) * dy;
                if (a->y >= 0) y1 = minimo(h, cuantas);
                else { y0 = maximo(0, y0 + dy - cuantas); y1 = h; }
            }
        }
        for (int y = y0; y < y1 && n < MAX_PEDIDOS; ) {
            int alto = minimo(dy, h - y);
            for (int x = x0; x < x1 && n < MAX_PEDIDOS; ) {
                int ancho = minimo(dx, w - x);
                double l = a->x + x / sx, r = a->x + (x + ancho) / sx;
                double u = a->y + y / sy, b = a->y + (y + alto) / sy;
                bool visible = i < f->n_visibles && l < vw && r > 0 && u < vh && b > 0;
                double cx = (fmax(l, 0) + fmin(r, vw)) / 2 - vw / 2;
                double cy = (u + b) / 2 - vh / 2;
                double d = cx*cx + cy*cy;
                if (!visible && cy * velocidad < 0) d += 4 * vh * vh;
                int izq = minimo(x, SOLAPE), sup = minimo(y, SOLAPE);
                int der = minimo(w - x - ancho, SOLAPE), inf = minimo(h - y - alto, SOLAPE);
                plan[n++] = (pedido){
                    .p = { .pagina = a->pagina, .ancho = w, .alto = h, .giro = f->giro, .tema = f->tema,
                           .x = x - izq, .y = y - sup, .w = ancho + izq + der, .h = alto + sup + inf },
                    .x = x, .y = y, .w = ancho, .h = alto, .hoja = i,
                    .clase = visible ? VISIBLE : ADELANTO, .distancia = d };
                x += ancho;
            }
            y += alto;
        }
    }
    qsort(plan, (size_t)n, sizeof(*plan), ordenar);
    return n;
}

static kv_pieza pieza(entrada *e, const kv_hoja *hoja, unsigned version) {
    const pedido *a = &e->clave;
    const kv_pintar *p = &a->p;
    /* Cada frontera se calcula una sola vez en la misma cuadrícula. Dividir
     * al final conserva exactamente los extremos de una página completa. */
    double x0 = (double)a->x * hoja->ancho / p->ancho;
    double y0 = (double)a->y * hoja->alto / p->alto;
    double x1 = (double)(a->x + a->w) * hoja->ancho / p->ancho;
    double y1 = (double)(a->y + a->h) * hoja->alto / p->alto;
    e->prestada = true;
    return (kv_pieza){ .textura = e->textura,
        .u0 = (float)(a->x - p->x) / p->w, .v0 = (float)(a->y - p->y) / p->h,
        .u1 = (float)(a->x - p->x + a->w) / p->w, .v1 = (float)(a->y - p->y + a->h) / p->h,
        .x = hoja->x + x0, .y = hoja->y + y0, .w = x1 - x0, .h = y1 - y0,
        .nitida = p->ancho == hoja->ancho && p->alto == hoja->alto && a->version == version };
}

static bool sirve(const entrada *e, const kv_fotograma *f, const kv_hoja *h) {
    const pedido *a = &e->clave;
    const kv_pintar *p = &a->p;
    if (p->pagina != h->pagina || p->giro != f->giro || p->tema != f->tema || e->prestada) return false;
    double sx = (double)h->ancho / p->ancho, sy = (double)h->alto / p->alto;
    return h->x + sx*a->x < f->ventana_w && h->y + sy*a->y < f->ventana_h &&
           h->x + sx*(a->x+a->w) > 0 && h->y + sy*(a->y+a->h) > 0;
}

/* Reutilizamos la mejor hoja entera como fondo y, por encima, un solo nivel
 * de teselas de la escala anterior. El tema y la rotación deben coincidir.
 * Lo pintado con otras capas solo sirve si no hay nada con las de ahora. */
static int fondo(kv_teselas *t, const kv_fotograma *f, const kv_hoja *h, kv_pieza *out, int max, bool *cubre) {
    entrada *entera = NULL, *parcial = NULL;
    double d_entera = INFINITY, d_parcial = INFINITY;
    for (entrada *e = t->cache; e; e = e->sig) {
        const pedido *a = &e->clave;
        if (!sirve(e, f, h)) continue;
        double ratio = (double)a->p.ancho / h->ancho;
        double d = fmax(ratio, 1.0 / ratio) + (a->version == t->version ? 0 : 1e9);
        if (a->w == a->p.ancho && a->h == a->p.alto) {
            if (d < d_entera) { entera = e; d_entera = d; }
        } else if (d < d_parcial) { parcial = e; d_parcial = d; }
    }
    int n = 0;
    *cubre = entera != NULL;
    if (entera && n < max) out[n++] = pieza(entera, h, t->version);
    if (parcial && d_parcial < d_entera) {
        for (entrada *e = t->cache; e && n < max; e = e->sig) {
            if (e->clave.p.ancho == parcial->clave.p.ancho && e->clave.p.alto == parcial->clave.p.alto &&
                e->clave.version == parcial->clave.version && sirve(e, f, h)) out[n++] = pieza(e, h, t->version);
        }
    }
    return n;
}

/* Al alejar con la pinza o recorrer varias pantallas por segundo se pide
 * una escala baja y estable, independiente de la posición de los dedos. */
static void borrador(kv_teselas *t, const kv_fotograma *f, int i, size_t *queda) {
    const kv_hoja *a = f->hojas + i;
    if (a->pagina < 0 || a->pagina >= t->paginas || a->ancho <= 0 || a->alto <= 0 ||
        !isfinite(a->x) || !isfinite(a->y) || a->x >= f->ventana_w || a->x + a->ancho <= 0) return;
    int lado = minimo(t->rapido ? 288 : 512, lado_tesela(t->tope));
    double r = fmin(1.0, (double)lado / maximo(a->ancho, a->alto));
    int w = maximo(1, (int)(a->ancho * r + .5)), h = maximo(1, (int)(a->alto * r + .5));
    pedido p = { .p = { .pagina = a->pagina, .ancho = w, .alto = h, .w = w, .h = h,
                         .giro = f->giro, .tema = f->tema },
                 .w = w, .h = h, .hoja = i, .clase = BORRADOR, .distancia = i, .version = t->version };
    if (t->rapido) {
        double centro = a->y + a->alto * .5;
        double objetivo = (f->velocidad > 0 ? 1.15 : -.15) * f->ventana_h;
        p.distancia = fabs(centro - objetivo);
    }
    size_t bytes = (size_t)w * h * 4;
    int k = indice(t->cola, t->n, &p);
    if (k >= 0) {
        /* Una hoja pequeña ya se había pedido a tamaño definitivo. */
        t->cola[k] = p;
    } else if (bytes <= *queda && t->n < MAX_PEDIDOS && !buscar(t, &p)) {
        t->cola[t->n++] = p;
        *queda -= bytes;
    }
}

bool kv_teselas_completo(const kv_teselas *t) { return t && t->completo; }

int kv_teselas_fotograma(kv_teselas *t, const kv_fotograma *f, kv_pieza *piezas, int tope) {
    if (!t || !f || (f->n > 0 && !f->hojas) || f->n < 0 ||
        f->n_visibles < 0 || f->n_visibles > f->n) return 0;
    if (!piezas || tope < 0) tope = 0;
    pedido plan[MAX_PEDIDOS];
    kv_pieza listas[MAX_PEDIDOS];
    bool incompleta[MAX_PEDIDOS] = {false};
    int n = 0, listas_n = 0, fondos_n = 0;
    const size_t presupuesto = t->tope;
    int lote_w, lote_h;
    lados_lote(f, presupuesto, &lote_w, &lote_h);
    t->lote_w = lote_w;
    t->lote_h = lote_h;
    if (presupuesto && f->ventana_w > 0 && f->ventana_h > 0)
        n = planificar(f, t->paginas, presupuesto, lote_w, lote_h, plan);

    devolver_prestamos(t);
    t->n = 0;
    t->version = kv_doc_version(t->doc);
    movimiento(t, f, n);
    size_t queda = t->tope;
    size_t adelantado = 0, adelanto_max = (size_t)f->ventana_w * (size_t)f->ventana_h * 6; /* bytes: ventana y media */
    for (int i = 0; i < n; i++) {
        pedido *p = plan + i;
        p->version = t->version;
        bool visible = p->clase == VISIBLE;
        if (!visible && (f->en_gesto || adelantado > adelanto_max)) break;
        entrada *e = buscar(t, p);
        size_t bytes = e ? e->bytes : (size_t)p->p.w * 4 * (size_t)p->p.h;
        if (bytes > queda) {
            if (visible) incompleta[p->hoja] = true;
            continue;
        }
        queda -= bytes;
        if (!visible) {
            adelantado += bytes;
        }
        if (e) {
            if (visible) {
                e->necesaria = true;
                if (listas_n < tope) listas[listas_n++] = pieza(e, f->hojas + p->hoja, t->version);
            }
        } else {
            if (visible) incompleta[p->hoja] = true;
            if (!f->en_gesto && indice(t->cola, t->n, p) < 0) t->cola[t->n++] = *p;
        }
    }
    int visibles = minimo(f->n_visibles, MAX_PEDIDOS);
    t->completo = n > 0;
    for (int i = 0; i < visibles; i++) t->completo &= !incompleta[i];
    for (int i = 0; i < visibles && fondos_n + listas_n < tope; i++) {
        if (!incompleta[i]) continue;
        bool cubre;
        fondos_n += fondo(t, f, f->hojas + i, piezas + fondos_n, tope - listas_n - fondos_n, &cubre);
        /* aunque haya teselas, nítidas o de otra escala: donde faltan se vería un hueco en blanco hasta que se pare */
        if ((f->en_gesto || t->aplazar) && !cubre) borrador(t, f, i, &queda);
    }
    /* No competir con el texto que ya está delante del lector. A gran
     * velocidad importa el borde por el que entrará la próxima página. */
    if (t->aplazar) {
        for (int i = visibles; i < minimo(f->n, visibles + 4); i++) {
            const kv_hoja *a = f->hojas + i;
            if (f->velocidad > 0 ? a->y < f->ventana_h : a->y + a->alto > 0) continue;
            bool tiene = false;
            for (entrada *e = t->cache; e; e = e->sig) {
                const kv_pintar *p = &e->clave.p;
                if (p->pagina == a->pagina && p->giro == f->giro && p->tema == f->tema &&
                    e->clave.version == t->version && p->w == p->ancho && p->h == p->alto) { tiene = true; break; }
            }
            if (!tiene) borrador(t, f, i, &queda);
        }
    }
    /* Sin hojas enteras en la caché, al alejar se verían huecos: cuando no haya nada mejor que hacer, la hoja pequeña. */
    for (int i = 0; !f->en_gesto && !t->aplazar && i < visibles; i++) {
        const int antes_n = t->n;
        borrador(t, f, i, &queda);
        if (t->n > antes_n) t->cola[t->n - 1].clase = RESPALDO;
    }
    if (listas_n) memcpy(piezas + fondos_n, listas, (size_t)listas_n * sizeof(*piezas));
    return fondos_n + listas_n;
}

void *kv_teselas_miniatura(kv_teselas *t, int pagina, int ancho, int *w, int *h) {
    return kv_teselas_miniatura_tema(t, pagina, ancho, KV_CLARO, w, h);
}

void *kv_teselas_miniatura_tema(kv_teselas *t, int pagina, int ancho, kv_tema tema, int *w, int *h) {
    if (w) *w = 0;
    if (h) *h = 0;
    if (!t || pagina < 0 || pagina >= t->paginas || ancho < 1 || ancho > 4096 || !kv_tema_vale(tema))
        return NULL;
    pedido p = { .clase = MINIATURA, .p = { .pagina = pagina, .ancho = ancho, .w = ancho, .tema = tema },
                 .w = ancho, .version = kv_doc_version(t->doc) };
    void *textura = NULL;
    entrada *e = buscar(t, &p);
    if (e) {
        e->prestada = true;
        textura = e->textura;
        if (w) *w = e->clave.w;
        if (h) *h = e->clave.h;
    } else if (t->tope && indice(t->minis, t->n_mini, &p) < 0) {
        if (t->n_mini == MAX_MINIS) {
            t->n_mini--;
            memmove(t->minis, t->minis + 1, (size_t)t->n_mini * sizeof(p));
        }
        t->minis[t->n_mini++] = p;
    }
    return textura;
}
