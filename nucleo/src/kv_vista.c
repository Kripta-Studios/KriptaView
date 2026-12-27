/* SPDX-License-Identifier: AGPL-3.0-only */
/* Vista: dónde cae cada página en pantalla. Solo aritmética, sin tocar el motor.
 *
 * El documento es una columna de filas (una o dos hojas por fila). El alto de una fila es alto_en_puntos * escala +
 * SEPARACION; con sumas acumuladas en un árbol de Fenwick, pasar de fila a posición y al revés cuesta O(log n) también
 * en documentos de un millón de páginas, y corregir un tamaño que se suponía, lo mismo.
 * La posición se guarda como (fila, fracción de esa fila), no en píxeles: así el zoom, el giro, un cambio de ventana o
 * un tamaño corregido no mueven lo que se está leyendo. */
#include "kv_interno.h"

#define SEPARACION 12.0      /* la de omisión: entre hojas y en los bordes, en píxeles lógicos */
#define ZOOM_MIN 0.05
#define ZOOM_MAX 64.0
#define HISTORIAL 64
#define LADO_MAX 1000000.0   /* píxeles por lado de una hoja */

typedef struct marca { int pagina; double fx, fy; double zoom; kv_ajuste ajuste; } marca;

struct kv_vista {
    kv_doc *d;
    int n;                   /* páginas */
    double vw, vh, dens;     /* ventana y píxeles por punto al 100 % */
    kv_modo modo;
    int columnas;
    bool portada;
    int giro;
    kv_ajuste ajuste;
    double zoom;

    int filas;
    double *arbol;           /* Fenwick (1..filas) con el alto de cada fila en puntos */
    double ancho_max;        /* de la fila más ancha, en puntos */
    int hojas_ancho_max;
    double ancho_usual;      /* el que basta para nueve de cada diez filas: a él se ajusta el zoom */
    int medidas;             /* páginas ya metidas en el árbol con su tamaño real */

    double x, y;             /* esquina de la ventana en el documento, en píxeles */
    /* Lo que el documento está metido en los márgenes (de -inferior a superior), en píxeles: la ventana empieza de verdad
     * en y - apartado. Va aparte para que `y` diga siempre qué fila se lee, por grandes que sean los márgenes. */
    double apartado;
    double separacion, superior, inferior, cabecera; /* en píxeles lógicos */
    marca hist[HISTORIAL];
    int h_n, h_i;            /* entradas y posición actual */
};

/* ---------- filas ---------- */

static int fila_de(const kv_vista *v, int p) {
    if (v->columnas == 1) return p;
    return v->portada ? (p + 1) / 2 : p / 2;
}

static int primera_de(const kv_vista *v, int f) {
    if (v->columnas == 1) return f;
    if (!v->portada) return f * 2;
    return f == 0 ? 0 : f * 2 - 1;
}

static int hojas_en(const kv_vista *v, int f) {
    int a = primera_de(v, f), b = f + 1 < v->filas ? primera_de(v, f + 1) : v->n;
    return b - a;
}

static void tam_hoja(const kv_vista *v, int p, double *w, double *h) {
    float a, b;
    kv_doc_tam(v->d, p, &a, &b);
    if (v->giro % 180 != 0) { float t = a; a = b; b = t; }
    *w = a;
    *h = b;
}

static void tam_fila(const kv_vista *v, int f, double *w, double *h) {
    int a = primera_de(v, f), n = hojas_en(v, f);
    double sw = 0.0, mh = 0.0;
    for (int i = 0; i < n; i++) {
        double pw, ph;
        tam_hoja(v, a + i, &pw, &ph);
        sw += pw;
        mh = fmax(mh, ph);
    }
    *w = sw;
    *h = mh;
}

/* ---------- Fenwick ---------- */

static void sumar(kv_vista *v, int f, double x) {
    for (int i = f + 1; i <= v->filas; i += i & -i) v->arbol[i] += x;
}

static double acumulado(const kv_vista *v, int f) { /* suma de las filas [0, f) */
    double s = 0.0;
    for (int i = f; i > 0; i -= i & -i) s += v->arbol[i];
    return s;
}

static double escala(const kv_vista *v) { return v->zoom * v->dens; }
static double px(const kv_vista *v, double logicos) { return logicos * fmax(1.0, v->dens); }
static double hueco(const kv_vista *v) { return px(v, v->separacion); }
static double y_fila(const kv_vista *v, int f) { return acumulado(v, f) * escala(v) + hueco(v) * (f + 1); }

/* La fila que contiene la altura y (el hueco de debajo cuenta como suyo). */
static int fila_en(const kv_vista *v, double y) {
    int f = 0, bit = 1;
    double e = escala(v), g = hueco(v), s = 0.0;
    while (bit * 2 <= v->filas) bit *= 2;
    for (; bit > 0; bit >>= 1) {
        int k = f + bit;
        if (k <= v->filas && (s + v->arbol[k]) * e + g * (k + 1) <= y) {
            f = k;
            s += v->arbol[k];
        }
    }
    return f < v->filas ? f : v->filas - 1;
}

/* ---------- disposición ---------- */

/* Una lámina apaisada no debe encoger las otras mil páginas. */
static double ancho_usual(const kv_vista *v) {
    enum { TRAMOS = 2048 }; /* de 4 puntos */
    int cuantas[TRAMOS] = {0};
    float ancho[TRAMOS] = {0};
    for (int f = 0; f < v->filas; f++) {
        double w, h;
        tam_fila(v, f, &w, &h);
        int k = (int)fmin(w / 4.0, TRAMOS - 1);
        cuantas[k]++;
        ancho[k] = fmaxf(ancho[k], (float)w);
    }
    int k = TRAMOS - 1, sobran = v->filas / 10; /* filas que pueden no caber */
    while (k > 0 && cuantas[k] <= sobran) sobran -= cuantas[k--];
    return fmax(ancho[k], 1.0);
}

static void construir(kv_vista *v) {
    v->filas = fila_de(v, v->n - 1) + 1;
    v->medidas = kv_doc_tam_sabidos(v->d);
    v->ancho_max = 0.0;
    v->hojas_ancho_max = 1;
    v->arbol[0] = 0.0;
    for (int f = 0; f < v->filas; f++) {
        double w, h;
        tam_fila(v, f, &w, &h);
        v->arbol[f + 1] = h;
        if (w > v->ancho_max) { v->ancho_max = w; v->hojas_ancho_max = hojas_en(v, f); }
    }
    for (int i = 1; i <= v->filas; i++) { /* Fenwick en O(n) */
        int j = i + (i & -i);
        if (j <= v->filas) v->arbol[j] += v->arbol[i];
    }
    v->ancho_usual = ancho_usual(v);
}

static double ancho_total(const kv_vista *v) {
    return fmax(v->vw, v->ancho_max * escala(v) + hueco(v) * (v->hojas_ancho_max + 1));
}

static int fila_actual(const kv_vista *v);

/* Tramo vertical por el que se puede mover la ventana. En modo página, solo la fila en curso. */
static void tramo(const kv_vista *v, double *a, double *b) {
    if (v->modo == KV_PAGINA) {
        int f = fila_actual(v);
        double y0 = y_fila(v, f) - hueco(v), y1 = y_fila(v, f + 1);
        double sobra = v->vh - (y1 - y0);
        if (sobra >= 0.0) { *a = *b = y0 - sobra / 2.0; return; }
        *a = y0;
        *b = y1 - v->vh;
        return;
    }
    double alto = y_fila(v, v->filas);
    *a = alto < v->vh ? (alto - v->vh) / 2.0 : 0.0;
    *b = alto < v->vh ? *a : alto - v->vh;
}

/* Lleva a la altura `q` el borde de arriba: lo que se salga del tramo va a los márgenes, y lo que ni así quepa se
 * devuelve. Lo que cabe entero no se mueve. */
static double poner_y(kv_vista *v, double q, double a, double b) {
    v->y = fmin(fmax(q, a), b);
    v->apartado = b - a <= 0.5 ? 0.0 : fmin(fmax(v->y - q, -px(v, v->inferior)), px(v, v->superior));
    return q - (v->y - v->apartado);
}

/* Lo apartado que conviene conservar en un cambio. Lo que cabía entero no usa los márgenes, pero si deja de caber se
 * queda como al ir a ello. */
static double apartado_util(const kv_vista *v) {
    double a, b;
    tramo(v, &a, &b);
    return b - a > 0.5 ? v->apartado : px(v, fila_actual(v) == 0 ? v->superior : v->cabecera);
}

static void encajar(kv_vista *v) {
    double a, b;
    tramo(v, &a, &b);
    poner_y(v, v->y - v->apartado, a, b);
    v->x = fmin(fmax(v->x, 0.0), ancho_total(v) - v->vw);
}

/* Punto del documento que no debe moverse: fila y fracción dentro de ella, y horizontal respecto al centro. Con
 * cy = apartado es el que está en `y`: así, al cambiar de zoom, quien está al principio sigue teniendo su margen. */
typedef struct ancla { int fila; double fy, dx, cx, cy; bool principio; } ancla;

static ancla anclar(const kv_vista *v, double cx, double cy) {
    ancla a;
    a.cx = cx;
    a.cy = cy;
    a.principio = false;
    cy -= v->apartado;
    a.fila = fila_en(v, v->y + cy);
    double w, h;
    tam_fila(v, a.fila, &w, &h);
    a.fy = (v->y + cy - y_fila(v, a.fila)) / (h * escala(v));
    a.dx = (v->x + cx - ancho_total(v) / 2.0) / escala(v);
    return a;
}

static ancla anclar_arriba(const kv_vista *v) {
    ancla a = anclar(v, v->vw / 2.0, v->apartado);
    a.cy = apartado_util(v);
    double y0, y1;
    tramo(v, &y0, &y1);
    a.principio = v->y <= y0 && a.cy >= px(v, v->superior);
    return a;
}

/* Al principio de lo que hay, con todo su margen. */
static void al_principio(kv_vista *v) {
    double y0, y1;
    tramo(v, &y0, &y1);
    poner_y(v, y0 - px(v, v->superior), y0, y1);
}

static void volver(kv_vista *v, const ancla *a) {
    int f = a->fila < v->filas ? a->fila : v->filas - 1;
    double w, h;
    tam_fila(v, f, &w, &h);
    v->y = y_fila(v, f) + a->fy * h * escala(v) - (a->cy - v->apartado);
    v->x = ancho_total(v) / 2.0 + a->dx * escala(v) - a->cx;
    if (a->principio && v->superior > 0.0) al_principio(v);
    encajar(v);
}

/* Dónde puede ir la ventana en horizontal con lo que hay a la vista: centrada si cabe, aunque más allá haya filas más
 * anchas. */
static void rango_x(const kv_vista *v, int f0, int f1, double *a, double *b) {
    double ancho = 0.0, centro = (ancho_total(v) - v->vw) / 2.0;
    for (int f = f0; f <= f1; f++) {
        double w, h;
        tam_fila(v, f, &w, &h);
        ancho = fmax(ancho, w * escala(v) + hueco(v) * (hojas_en(v, f) + 1));
    }
    double medio = fmax(ancho - v->vw, 0.0) / 2.0;
    *a = centro - medio;
    *b = centro + medio;
}

static double limitar(const kv_vista *v, double z) {
    double lado = fmax(v->ancho_max, 1.0) * v->dens;
    z = fmin(fmax(z, ZOOM_MIN), ZOOM_MAX);
    return fmin(z, LADO_MAX / lado);
}

static int fila_actual(const kv_vista *v) { return fila_en(v, v->y + v->vh * 0.5); }

static void aplicar_ajuste(kv_vista *v) {
    if (v->ajuste == KV_LIBRE || v->vw <= 0.0 || v->vh <= 0.0) return;
    double w, h;
    int f = fila_actual(v);
    tam_fila(v, f, &w, &h);
    double g = hueco(v);
    /* en continuo, el zoom es el mismo para todas: el que conviene a casi todas, y a la que se está leyendo */
    double wa = v->modo == KV_CONTINUO ? fmax(v->ancho_usual, w) : w;
    int nh = v->modo == KV_CONTINUO && v->filas > 1 ? v->columnas : hojas_en(v, f);
    double za = fmax(v->vw - g * (nh + 1), 16.0) / (wa * v->dens);
    double zp = fmin(fmax(v->vw - g * (hojas_en(v, f) + 1), 16.0) / (w * v->dens),
                     fmax(v->vh - 2.0 * g, 16.0) / (h * v->dens));
    double z = za;
    if (v->ajuste == KV_AJUSTE_PAGINA) z = zp;
    else if (v->ajuste == KV_AJUSTE_AUTO) z = fmin(za, 1.25); /* como pdf.js: al ancho, sin pasarse */
    v->zoom = limitar(v, z);
}

/* Mete en el árbol los tamaños que han ido llegando. Barato si no hay nada nuevo. */
static void poner_al_dia(kv_vista *v) {
    int k = kv_doc_tam_sabidos(v->d);
    if (k <= v->medidas) return;
    ancla a = anclar_arriba(v);
    int f0 = fila_de(v, v->medidas), f1 = fila_de(v, k - 1);
    double antes = v->ancho_usual;
    /* cuesta menos rehacerlo entero que corregir muchas filas una a una */
    if (f1 - f0 > v->filas / 16) {
        construir(v);
    } else {
        v->medidas = k;
        for (int f = f0; f <= f1; f++) {
            double w, h;
            tam_fila(v, f, &w, &h);
            double tenia = acumulado(v, f + 1) - acumulado(v, f);
            if (fabs(h - tenia) > 1e-6) sumar(v, f, h - tenia);
            if (w > v->ancho_max) { v->ancho_max = w; v->hojas_ancho_max = hojas_en(v, f); }
        }
    }
    /* el zoom se corrige una vez, cuando ya se saben todos: cada cambio obliga a dibujar de nuevo lo que se ve */
    if (k == v->n) v->ancho_usual = ancho_usual(v);
    else v->ancho_usual = antes;
    if (v->ancho_usual != antes) aplicar_ajuste(v);
    volver(v, &a);
}

/* ---------- interfaz ---------- */

kv_vista *kv_vista_nueva(kv_doc *d) {
    if (!d) return NULL;
    kv_vista *v = calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->d = d;
    v->n = kv_doc_paginas(d);
    v->arbol = malloc(((size_t)v->n + 2) * sizeof(double));
    if (!v->arbol) { free(v); return NULL; }
    v->columnas = 1;
    v->zoom = 1.0;
    v->dens = 1.0;
    v->ajuste = KV_AJUSTE_AUTO;
    v->separacion = SEPARACION;
    construir(v);
    return v;
}

bool kv_vista_cambiar_doc(kv_vista *v, kv_doc *nuevo) {
    int n = kv_doc_paginas(nuevo);
    double *a = n > 0 ? malloc(((size_t)n + 2) * sizeof(double)) : NULL;
    if (!a) return false;
    double w, h, w2, h2, fy;
    int f = fila_en(v, v->y);
    tam_fila(v, f, &w, &h);
    fy = (v->y - y_fila(v, f)) / (h * escala(v));
    double dx = (v->x + v->vw / 2.0 - ancho_total(v) / 2.0) / escala(v), apartado = apartado_util(v);
    free(v->arbol);
    v->arbol = a;
    v->d = nuevo;
    v->n = n;
    construir(v);
    aplicar_ajuste(v);
    v->zoom = limitar(v, v->zoom);
    if (f >= v->filas) { f = v->filas - 1; fy = 0.0; }
    tam_fila(v, f, &w2, &h2);
    v->y = y_fila(v, f) + fy * h2 * escala(v);
    v->apartado = apartado;
    v->x = ancho_total(v) / 2.0 + dx * escala(v) - v->vw / 2.0;
    encajar(v);
    for (int i = 0; i < v->h_n; i++)
        if (v->hist[i].pagina >= n) v->hist[i] = (marca){n - 1, -1.0, 0.0, v->hist[i].zoom, v->hist[i].ajuste};
    return true;
}

void kv_vista_liberar(kv_vista *v) {
    if (!v) return;
    free(v->arbol);
    free(v);
}

void kv_vista_ventana(kv_vista *v, int ancho, int alto, float densidad) {
    if (ancho <= 0 || alto <= 0 || !(densidad > 0.0f)) return;
    poner_al_dia(v);
    bool primera = v->vw <= 0.0;
    ancla a = anclar_arriba(v);
    a.cy *= fmax(1.0, densidad) / fmax(1.0, v->dens);
    v->vw = ancho;
    v->vh = alto;
    v->dens = densidad;
    aplicar_ajuste(v);
    v->zoom = limitar(v, v->zoom);
    a.cx = v->vw / 2.0;
    if (primera) { v->x = (ancho_total(v) - v->vw) / 2.0; v->y = 0.0; v->apartado = px(v, v->superior); encajar(v); }
    else volver(v, &a);
}

void kv_vista_margenes(kv_vista *v, double separacion, double superior, double inferior, double cabecera) {
    poner_al_dia(v);
    bool otra = fmax(separacion, 0.0) != v->separacion;
    ancla a = anclar_arriba(v);
    v->separacion = fmax(separacion, 0.0);
    v->superior = fmax(superior, 0.0);
    v->inferior = fmax(inferior, 0.0);
    v->cabecera = fmax(cabecera, 0.0);
    if (v->vw <= 0.0) return; /* sin ventana aún no hay sitio que conservar */
    if (otra) {
        aplicar_ajuste(v);
        v->zoom = limitar(v, v->zoom);
        volver(v, &a);
    } else if (a.principio) al_principio(v);
    encajar(v);
}

void kv_vista_modo(kv_vista *v, kv_modo modo, int columnas, bool portada) {
    poner_al_dia(v);
    int p = kv_vista_pagina(v);
    v->modo = modo;
    v->columnas = columnas == 2 ? 2 : 1;
    v->portada = portada;
    construir(v);
    v->y = y_fila(v, fila_de(v, p)) - hueco(v);
    aplicar_ajuste(v);
    kv_vista_ir_pagina(v, p);
}

void kv_vista_giro(kv_vista *v, int giro) {
    poner_al_dia(v);
    int p = kv_vista_pagina(v);
    v->giro = ((giro % 360) + 360) % 360 / 90 * 90;
    construir(v);
    v->y = y_fila(v, fila_de(v, p)) - hueco(v);
    aplicar_ajuste(v);
    kv_vista_ir_pagina(v, p);
}

int kv_vista_giro_actual(const kv_vista *v) { return v ? v->giro : 0; }

void kv_vista_ajustar(kv_vista *v, kv_ajuste a) {
    poner_al_dia(v);
    int p = kv_vista_pagina(v);
    ancla an = anclar_arriba(v);
    v->ajuste = a;
    aplicar_ajuste(v);
    volver(v, &an);
    if (a == KV_AJUSTE_PAGINA) kv_vista_ir_pagina(v, p);
}

void kv_vista_zoom(kv_vista *v, float zoom, float cx, float cy) {
    if (!(zoom > 0.0f)) return;
    poner_al_dia(v);
    ancla a = anclar(v, cx, cy);
    v->ajuste = KV_LIBRE;
    v->zoom = limitar(v, zoom);
    volver(v, &a);
}

void kv_vista_zoom_paso(kv_vista *v, int pasos, float cx, float cy) {
    static const double niveles[] = {0.05, 0.1, 0.25, 0.33, 0.5, 0.67, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0,
                                     2.5, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 12.0, 16.0, 24.0, 32.0, 48.0, 64.0};
    enum { N = sizeof(niveles) / sizeof(niveles[0]) };
    double z = v->zoom;
    for (; pasos > 0; pasos--) {
        int i = 0;
        while (i < N - 1 && niveles[i] <= z * 1.005) i++;
        z = niveles[i];
    }
    for (; pasos < 0; pasos++) {
        int i = N - 1;
        while (i > 0 && niveles[i] >= z * 0.995) i--;
        z = niveles[i];
    }
    kv_vista_zoom(v, (float)z, cx, cy);
}

void kv_vista_encuadrar(kv_vista *v, int pagina, kv_rect c, float cx, float cy) {
    poner_al_dia(v);
    if (pagina < 0 || pagina >= v->n) return;
    float px, py;
    int q;
    kv_vista_a_pagina(v, cx, cy, &q, &px, &py);
    if (q != pagina) { px = (c.x0 + c.x1) / 2.0f; py = c.y0; }
    double ancho = v->giro % 180 != 0 ? fabsf(c.y1 - c.y0) : fabsf(c.x1 - c.x0), x0, y0, x1, y1, x, y;
    v->ajuste = KV_LIBRE;
    v->zoom = limitar(v, fmax(v->vw - 2.0 * hueco(v), 16.0) / (fmax(ancho, 8.0) * v->dens));
    /* ya con el zoom nuevo, se corrige lo que falte para dejar la caja centrada y el punto donde estaba */
    if (v->modo == KV_CONTINUO || fila_de(v, pagina) != fila_actual(v)) v->y = y_fila(v, fila_de(v, pagina));
    kv_vista_a_pantalla(v, pagina, c.x0, c.y0, &x0, &y0);
    kv_vista_a_pantalla(v, pagina, c.x1, c.y1, &x1, &y1);
    kv_vista_a_pantalla(v, pagina, px, py, &x, &y);
    v->x += (x0 + x1) / 2.0 - v->vw / 2.0;
    v->y += y - cy;
    encajar(v);
}

float kv_vista_zoom_actual(const kv_vista *v) { return v ? (float)v->zoom : 1.0f; }
kv_ajuste kv_vista_ajuste_actual(const kv_vista *v) { return v ? v->ajuste : KV_LIBRE; }

void kv_vista_desplazar(kv_vista *v, double dx, double dy, double *resto_x, double *resto_y) {
    poner_al_dia(v);
    double qx = v->x + dx, a, b;
    tramo(v, &a, &b); /* antes de mover: en modo página depende de la fila en curso */
    double ry = poner_y(v, v->y - v->apartado + dy, a, b);
    /* lo que ya estuviera fuera del rango (viene de una fila más ancha) no salta: solo puede volver */
    double c, d;
    rango_x(v, v->modo == KV_PAGINA ? fila_actual(v) : fila_en(v, v->y),
            v->modo == KV_PAGINA ? fila_actual(v) : fila_en(v, v->y + v->vh), &c, &d);
    v->x = dx < 0.0 ? fmax(qx, fmin(v->x, c)) : fmin(qx, fmax(v->x, d));
    if (resto_x) *resto_x = qx - v->x;
    if (resto_y) *resto_y = ry;
}

void kv_vista_posicion(const kv_vista *v, double *x, double *y, double *ancho, double *alto) {
    if (x) *x = v->x;
    if (y) *y = v->y - v->apartado;
    if (ancho) *ancho = ancho_total(v);
    if (alto) *alto = fmax(v->vh, y_fila(v, v->filas));
}

void kv_vista_poner(kv_vista *v, double x, double y) {
    poner_al_dia(v);
    v->x = x;
    v->y = y;
    v->apartado = 0.0;
    encajar(v);
}

int kv_vista_pagina(const kv_vista *v) {
    /* la fila que cruza el centro; al principio y al final del documento, la primera y la última */
    int f = fila_actual(v);
    if (v->modo == KV_CONTINUO && v->vh > 0.0) {
        double fin = y_fila(v, v->filas);
        if (fin > v->vh && v->y <= 0.0) f = 0;
        else if (fin > v->vh && v->y >= fin - v->vh - 0.5) f = v->filas - 1;
    }
    return primera_de(v, f);
}

static void ir_a(kv_vista *v, int pagina, double fx, double fy) { /* fx < 0: horizontal como esté */
    if (pagina < 0) pagina = 0;
    if (pagina >= v->n) pagina = v->n - 1;
    int f = fila_de(v, pagina);
    double w, h;
    tam_fila(v, f, &w, &h);
    double a, b, q = y_fila(v, f) - hueco(v), pw, ph;
    if (v->modo == KV_PAGINA) v->y = y_fila(v, f) + h * escala(v) / 2.0 - v->vh / 2.0; /* el tramo, el de su fila */
    tramo(v, &a, &b);
    if (v->modo == KV_PAGINA) q = a;
    tam_hoja(v, pagina, &pw, &ph);
    if (fy > 0.0) q = y_fila(v, f) + fy * ph * escala(v) - hueco(v);
    /* por debajo de lo que tape la parte de arriba, pero sin abrir el margen del final */
    poner_y(v, fmin(q - px(v, f == 0 && !(fy > 0.0) ? v->superior : v->cabecera), b), a, b);
    if (fx >= 0.0) {
        double x = ancho_total(v) / 2.0 - (w * escala(v) + hueco(v) * (hojas_en(v, f) - 1)) / 2.0;
        for (int k = primera_de(v, f); k < pagina; k++) {
            double aw, ah;
            tam_hoja(v, k, &aw, &ah);
            x += aw * escala(v) + hueco(v);
        }
        v->x = x + fx * pw * escala(v) - hueco(v);
    } else {
        rango_x(v, f, f, &a, &b);
        v->x = fmin(fmax(v->x, a), b);
    }
    encajar(v);
}

void kv_vista_ir_pagina(kv_vista *v, int pagina) {
    poner_al_dia(v);
    ir_a(v, pagina, -1.0, 0.0);
}

/* Giro del usuario de un punto en fracciones de la hoja. */
static void girar_punto(int giro, double *x, double *y) {
    double a = *x, b = *y;
    if (giro == 90) { *x = 1.0 - b; *y = a; }
    else if (giro == 180) { *x = 1.0 - a; *y = 1.0 - b; }
    else if (giro == 270) { *x = b; *y = 1.0 - a; }
}

static marca aqui(const kv_vista *v) {
    marca m;
    double w, h;
    /* a la altura en la que ir_a deja las cosas, para que volver no mueva nada */
    double y = v->y - v->apartado + hueco(v), alto = px(v, v->cabecera);
    if (v->y <= 0.0 && v->apartado > alto) alto = v->apartado;
    y += alto;
    /* en modo página, una fila centrada empieza más abajo del borde: ahí arriba está la anterior */
    m.pagina = primera_de(v, v->modo == KV_PAGINA ? fila_actual(v) : fila_en(v, y));
    tam_hoja(v, m.pagina, &w, &h);
    m.fx = -1.0;
    m.fy = (y - y_fila(v, fila_de(v, m.pagina))) / (h * escala(v));
    m.zoom = v->zoom;
    m.ajuste = v->ajuste;
    return m;
}

void kv_vista_ir(kv_vista *v, const kv_destino *dst) {
    if (!dst || dst->pagina < 0) return;
    poner_al_dia(v);
    if (v->h_i == HISTORIAL - 1) {
        memmove(v->hist, v->hist + 1, (HISTORIAL - 1) * sizeof(marca));
        v->h_i--;
    }
    v->hist[v->h_i++] = aqui(v);

    if (dst->zoom > 0.0f) { v->ajuste = KV_LIBRE; v->zoom = limitar(v, dst->zoom); }
    float w, h;
    int p = dst->pagina < v->n ? dst->pagina : v->n - 1;
    kv_doc_tam(v->d, p, &w, &h);
    bool hay_x = !isnan(dst->x), hay_y = !isnan(dst->y);
    double fx = hay_x ? fmin(fmax(dst->x / w, 0.0), 1.0) : 0.0, fy = hay_y ? fmin(fmax(dst->y / h, 0.0), 1.0) : 0.0;
    girar_punto(v->giro, &fx, &fy);
    if (dst->zoom == -1.0f || dst->zoom == -2.0f) {
        v->ajuste = dst->zoom == -1.0f ? KV_AJUSTE_PAGINA : KV_AJUSTE_ANCHO;
        v->y = y_fila(v, fila_de(v, p));
        aplicar_ajuste(v);
    }
    bool gira = v->giro != 0;
    /* Girada, el punto cae en otro sitio de la hoja; sin coordenadas, siempre la cabecera. */
    ir_a(v, p, hay_x && !gira ? fx : -1.0, hay_y || (gira && hay_x) ? fy : 0.0);
    v->hist[v->h_i] = aqui(v);
    v->h_n = v->h_i + 1;
}

static bool ir_marca(kv_vista *v, int i) {
    if (i < 0 || i >= v->h_n) return false;
    poner_al_dia(v);
    v->hist[v->h_i] = aqui(v);
    v->h_i = i;
    marca m = v->hist[i];
    v->ajuste = m.ajuste;
    v->zoom = limitar(v, m.zoom);
    v->y = y_fila(v, fila_de(v, m.pagina));
    aplicar_ajuste(v);
    ir_a(v, m.pagina, m.fx, m.fy);
    return true;
}

bool kv_vista_atras(kv_vista *v) { return ir_marca(v, v->h_i - 1); }
bool kv_vista_adelante(kv_vista *v) { return ir_marca(v, v->h_i + 1); }

/* ---------- hojas y puntos ---------- */

static int hojas_de_fila(const kv_vista *v, int f, kv_hoja h[2]) {
    double w, alto, e = escala(v), g = hueco(v);
    int n = hojas_en(v, f), p = primera_de(v, f);
    tam_fila(v, f, &w, &alto);
    double x = ancho_total(v) / 2.0 - (w * e + g * (n - 1)) / 2.0, y = y_fila(v, f);
    for (int i = 0; i < n; i++) {
        double pw, ph;
        tam_hoja(v, p + i, &pw, &ph);
        h[i].pagina = p + i;
        h[i].ancho = (int)fmax(1.0, floor(pw * e + 0.5));
        h[i].alto = (int)fmax(1.0, floor(ph * e + 0.5));
        /* a píxel entero: una textura del tamaño justo se ve nítida */
        h[i].x = floor(x - v->x + 0.5);
        h[i].y = floor(y + (alto - ph) * e / 2.0 - v->y + v->apartado + 0.5);
        x += pw * e + g;
    }
    return n;
}

int kv_vista_hojas(kv_vista *v, double margen, kv_hoja *h, int tope) {
    poner_al_dia(v);
    int n = 0;
    double y0 = v->y - v->apartado - margen, y1 = v->y - v->apartado + v->vh + margen;
    int f0 = fila_en(v, y0), f1 = fila_en(v, y1);
    if (v->modo == KV_PAGINA && margen <= 0.0) f0 = f1 = fila_actual(v);
    for (int f = f0; f <= f1 && n < tope; f++) {
        kv_hoja t[2];
        int k = hojas_de_fila(v, f, t);
        for (int i = 0; i < k && n < tope; i++) {
            if (t[i].y + t[i].alto > -margen && t[i].y < v->vh + margen) h[n++] = t[i];
        }
    }
    return n;
}

/* Lo que falta para que asome: 0 si se ve; lo que queda a contramarcha cuenta como un margen más lejos. */
static double lejania(const kv_vista *v, const kv_hoja *h, double margen, double velocidad) {
    if (h->x < v->vw && h->x + h->ancho > 0.0 && h->y < v->vh && h->y + h->alto > 0.0) return 0.0;
    bool abajo = h->y + h->alto / 2.0 >= v->vh / 2.0;
    double d = abajo ? h->y - v->vh : -(h->y + h->alto);
    return 1.0 + fmax(d, 0.0) + (abajo == (velocidad >= 0.0) ? 0.0 : margen);
}

int kv_vista_fotograma(kv_vista *v, double margen, double velocidad, kv_hoja *h, int tope, int *visibles) {
    int n = 0, vis = 0;
    if (v->modo == KV_PAGINA) { /* la fila que se lee, siempre entera aunque las cercanas llenen la tabla */
        n = vis = kv_vista_hojas(v, 0.0, h, tope);
    }
    int m = kv_vista_hojas(v, margen, h + n, tope - n);
    for (int i = n, fin = n + m; i < fin; i++) {
        kv_hoja t = h[i];
        bool repetida = false;
        for (int j = 0; j < vis && v->modo == KV_PAGINA; j++) repetida |= h[j].pagina == t.pagina;
        if (repetida) continue;
        double d = lejania(v, &t, margen, velocidad);
        if (v->modo == KV_PAGINA) d = fmax(d, 1.0);
        int j = n++;
        for (; j > 0 && lejania(v, &h[j - 1], margen, velocidad) > d; j--) h[j] = h[j - 1];
        h[j] = t;
        if (d <= 0.0) vis++;
    }
    if (visibles) *visibles = vis;
    return n;
}

bool kv_vista_a_pagina(kv_vista *v, double x, double y, int *pagina, float *px, float *py) {
    kv_hoja h[2], *m = h;
    int f = v->modo == KV_PAGINA ? fila_actual(v) : fila_en(v, v->y - v->apartado + y);
    int n = hojas_de_fila(v, f, h);
    double mejor = INFINITY;
    for (int i = 0; i < n; i++) {
        double dx = fmax(fmax(h[i].x - x, x - (h[i].x + h[i].ancho)), 0.0);
        if (dx < mejor) { mejor = dx; m = &h[i]; }
    }
    double fx = (x - m->x) / m->ancho, fy = (y - m->y) / m->alto;
    bool dentro = fx >= 0.0 && fx < 1.0 && fy >= 0.0 && fy < 1.0;
    girar_punto((360 - v->giro) % 360, &fx, &fy);
    float w, a;
    kv_doc_tam(v->d, m->pagina, &w, &a);
    if (pagina) *pagina = m->pagina;
    if (px) *px = (float)(fx * w);
    if (py) *py = (float)(fy * a);
    return dentro;
}

void kv_vista_a_pantalla(kv_vista *v, int pagina, float px, float py, double *x, double *y) {
    if (pagina < 0) pagina = 0;
    if (pagina >= v->n) pagina = v->n - 1;
    kv_hoja h[2];
    int f = fila_de(v, pagina);
    hojas_de_fila(v, f, h);
    const kv_hoja *m = &h[pagina - primera_de(v, f)];
    float w, a;
    kv_doc_tam(v->d, pagina, &w, &a);
    double fx = px / w, fy = py / a;
    girar_punto(v->giro, &fx, &fy);
    if (x) *x = m->x + fx * m->ancho;
    if (y) *y = m->y + fy * m->alto;
}

void kv_vista_mostrar(kv_vista *v, int pagina, kv_rect c) {
    poner_al_dia(v);
    if (pagina < 0 || pagina >= v->n) return;
    if (v->modo == KV_PAGINA && fila_de(v, pagina) != fila_actual(v)) ir_a(v, pagina, -1.0, 0.0);
    double x0, y0, x1, y1;
    kv_vista_a_pantalla(v, pagina, c.x0, c.y0, &x0, &y0);
    kv_vista_a_pantalla(v, pagina, c.x1, c.y1, &x1, &y1);
    if (x1 < x0) { double t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { double t = y0; y0 = y1; y1 = t; }
    double m = 3.0 * hueco(v), dx = 0.0, dy = 0.0, sup = px(v, v->superior), inf = px(v, v->inferior);
    if (sup + inf > v->vh / 2.0) sup = inf = 0.0; /* en una ventana muy baja no quedaría sitio */
    /* si no se ve, un tercio por debajo del borde de arriba: queda contexto a los dos lados */
    if (y0 < sup + m || y1 > v->vh - inf - m) dy = y0 - sup - (v->vh - sup - inf) / 3.0;
    if (x0 < m) dx = x0 - m;
    else if (x1 > v->vw - m) dx = fmin(x1 - v->vw + m, x0 - m);
    if (dx != 0.0 || dy != 0.0) kv_vista_desplazar(v, dx, dy, NULL, NULL);
}
