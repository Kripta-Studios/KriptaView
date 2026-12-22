/* SPDX-License-Identifier: AGPL-3.0-only */
#include "encuadre.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define HUECO 12.0 /* el SEPARACION de kv_vista con densidad 1 */

static double entre(double x, double a, double b) { return fmin(fmax(x, a), b); }

kva_encuadre *kva_nuevo(kv_doc *d) {
    kva_encuadre *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->d = d;
    e->n = kv_doc_paginas(d);
    e->columnas = 1;
    e->v = kv_vista_nueva(d);
    if (!e->v) { free(e); return NULL; }
    kv_vista_ajustar(e->v, KV_AJUSTE_ANCHO);
    return e;
}

void kva_liberar(kva_encuadre *e) {
    if (!e) return;
    kv_vista_liberar(e->v);
    free(e);
}

/* ---------- filas ---------- */

int kva_fila(const kva_encuadre *e, int p) {
    if (e->columnas == 1) return p;
    return e->portada ? (p + 1) / 2 : p / 2;
}

int kva_primera(const kva_encuadre *e, int f) {
    if (e->columnas == 1) return f;
    if (!e->portada) return f * 2;
    return f == 0 ? 0 : f * 2 - 1;
}

int kva_filas(const kva_encuadre *e) { return kva_fila(e, e->n - 1) + 1; }

static int hojas_en(const kva_encuadre *e, int f) {
    int b = f + 1 < kva_filas(e) ? kva_primera(e, f + 1) : e->n;
    return b - kva_primera(e, f);
}

int kva_vecina(const kva_encuadre *e, int pasos) {
    int f = kva_fila(e, kv_vista_pagina(e->v)) + pasos;
    return f < 0 || f >= kva_filas(e) ? -1 : kva_primera(e, f);
}

static void tam_hoja(const kva_encuadre *e, int p, double *w, double *h) {
    float a, b;
    kv_doc_tam(e->d, p, &a, &b);
    bool gira = kv_vista_giro_actual(e->v) % 180 != 0;
    *w = gira ? b : a;
    *h = gira ? a : b;
}

static void tam_fila(const kva_encuadre *e, int f, double *w, double *h) {
    int a = kva_primera(e, f), n = hojas_en(e, f);
    *w = *h = 0.0;
    for (int i = 0; i < n; i++) {
        double pw, ph;
        tam_hoja(e, a + i, &pw, &ph);
        *w += pw;
        *h = fmax(*h, ph);
    }
}

/* ---------- rellenos ---------- */

static bool cabe(const kva_encuadre *e) {
    if (e->modo == KV_PAGINA) {
        double w, h;
        tam_fila(e, kva_fila(e, kv_vista_pagina(e->v)), &w, &h);
        return h * kv_vista_zoom_actual(e->v) + 2.0 * HUECO <= e->vh;
    }
    double alto;
    kv_vista_posicion(e->v, NULL, NULL, NULL, &alto);
    return alto <= e->vh + 0.5;
}

void kva_desplazar(kva_encuadre *e, double dx, double dy, double *resto_x, double *resto_y) {
    double rx, ry;
    kv_vista_desplazar(e->v, dx, dy - e->desfase, &rx, &ry);
    e->desfase = cabe(e) ? 0.0 : entre(-ry, -e->ri, e->rs);
    if (resto_x) *resto_x = rx;
    if (resto_y) *resto_y = ry + e->desfase;
    if (cabe(e) && resto_y) *resto_y = ry;
}

/* Tras cualquier cambio que no sea desplazar: recoloca el desfase con la posición nueva. */
static void encajar(kva_encuadre *e) { kva_desplazar(e, 0.0, 0.0, NULL, NULL); }

void kva_ventana(kva_encuadre *e, int ancho, int alto, double rs, double ri) {
    if (ancho <= 0 || alto <= 0) return;
    bool primera = e->vw == 0;
    int p = kv_vista_pagina(e->v);
    bool cambia = ancho != e->vw || alto != e->vh;
    double antes = e->rs;
    e->rs = rs;
    e->ri = ri;
    e->vw = ancho;
    e->vh = alto;
    e->lado = 0.0;
    if (cambia) kv_vista_ventana(e->v, ancho, alto, 1.0f);
    if (primera) kva_ir_pagina(e, 0);
    else if (cambia && e->modo == KV_PAGINA) kva_ir_pagina(e, p);
    else if (e->desfase >= antes && antes > 0.0) e->desfase = rs;
    encajar(e);
}

void kva_modo(kva_encuadre *e, kv_modo modo, int columnas, bool portada) {
    int p = kv_vista_pagina(e->v);
    e->modo = modo;
    e->columnas = columnas == 2 ? 2 : 1;
    e->portada = portada;
    e->lado = 0.0;
    kv_vista_modo(e->v, modo, e->columnas, portada);
    kva_ir_pagina(e, p);
}

void kva_giro(kva_encuadre *e, int giro) {
    int p = kv_vista_pagina(e->v);
    kv_vista_giro(e->v, giro);
    kva_ir_pagina(e, p);
}

void kva_ajustar(kva_encuadre *e, kv_ajuste a) {
    kv_vista_ajustar(e->v, a);
    encajar(e);
}

/* Las mismas cuentas que kv_vista: solo hacen falta para animar el cambio y para las filas vecinas. */
static double zoom_fila(const kva_encuadre *e, int f, kv_ajuste a) {
    double w, h;
    tam_fila(e, f, &w, &h);
    double z = fmax(e->vw - HUECO * (hojas_en(e, f) + 1), 16.0) / w;
    if (a == KV_AJUSTE_PAGINA) z = fmin(z, fmax(e->vh - 2.0 * HUECO, 16.0) / h);
    return z;
}

double kva_zoom_ajuste(kva_encuadre *e, kv_ajuste a) {
    double x, y, z = kv_vista_zoom_actual(e->v);
    kv_ajuste tenia = kv_vista_ajuste_actual(e->v);
    int p = kv_vista_pagina(e->v);
    if (e->modo == KV_PAGINA) return zoom_fila(e, kva_fila(e, p), a);
    kv_vista_posicion(e->v, &x, &y, NULL, NULL);
    kv_vista_ajustar(e->v, a);
    double r = kv_vista_zoom_actual(e->v);
    if (tenia == KV_LIBRE) kv_vista_zoom(e->v, (float)z, 0.0f, 0.0f);
    else kv_vista_ajustar(e->v, tenia);
    kv_vista_poner(e->v, x, y);
    return r;
}

void kva_zoom(kva_encuadre *e, double zoom, double cx, double cy) {
    kv_vista_zoom(e->v, (float)zoom, (float)cx, (float)(cy - e->desfase));
    encajar(e);
}

/* ---------- barra de desplazamiento ---------- */

void kva_recorrido(const kva_encuadre *e, double *pos, double *total) {
    double y, alto;
    kv_vista_posicion(e->v, NULL, &y, NULL, &alto);
    if (e->modo == KV_PAGINA) {
        *pos = kva_fila(e, kv_vista_pagina(e->v));
        *total = kva_filas(e) - 1;
        return;
    }
    *total = alto > e->vh + 0.5 ? alto - e->vh + e->rs + e->ri : 0.0;
    *pos = *total > 0.0 ? entre(y - e->desfase + e->rs, 0.0, *total) : 0.0;
}

void kva_poner_recorrido(kva_encuadre *e, double pos) {
    if (e->modo == KV_PAGINA) {
        int f = (int)entre(floor(pos + 0.5), 0.0, kva_filas(e) - 1);
        if (f != kva_fila(e, kv_vista_pagina(e->v))) kva_ir_pagina(e, kva_primera(e, f));
        return;
    }
    double p, total;
    kva_recorrido(e, &p, &total);
    if (total > 0.0) kva_desplazar(e, 0.0, entre(pos, 0.0, total) - p, NULL, NULL);
}

/* ---------- ir a ---------- */

void kva_ir_pagina(kva_encuadre *e, int pagina) {
    e->desfase = 0.0;
    e->lado = 0.0;
    kv_vista_ir_pagina(e->v, pagina);
    kv_ajuste a = kv_vista_ajuste_actual(e->v);
    if (e->modo == KV_PAGINA && a != KV_LIBRE) { /* cada fila, con su propio ajuste */
        kv_vista_ajustar(e->v, a);
        kv_vista_ir_pagina(e->v, pagina);
    }
    kva_desplazar(e, 0.0, -e->rs, NULL, NULL); /* que la cabecera no quede debajo de la cámara */
}

void kva_restaurar(kva_encuadre *e, int pagina, double py) {
    kva_ir_pagina(e, pagina);
    double y0, y1;
    /* con el giro puesto, «py» puede ir en horizontal: entonces basta con la página */
    if (kv_vista_giro_actual(e->v) != 0) return;
    kva_a_pantalla(e, pagina, 0.0, 0.0, NULL, &y0);
    kva_a_pantalla(e, pagina, 0.0, py, NULL, &y1);
    kva_desplazar(e, 0.0, y1 - e->rs, NULL, NULL);
    (void)y0;
}

void kva_ir(kva_encuadre *e, const kv_destino *dst) {
    e->desfase = 0.0;
    e->lado = 0.0;
    kv_vista_ir(e->v, dst);
    kva_desplazar(e, 0.0, -e->rs, NULL, NULL);
}

static void tras_historial(kva_encuadre *e) {
    double y;
    kv_vista_posicion(e->v, NULL, &y, NULL, NULL);
    e->desfase = y <= 0.5 ? e->rs : 0.0;
    e->lado = 0.0;
    encajar(e);
}

bool kva_atras(kva_encuadre *e) {
    if (!kv_vista_atras(e->v)) return false;
    tras_historial(e);
    return true;
}

bool kva_adelante(kva_encuadre *e) {
    if (!kv_vista_adelante(e->v)) return false;
    tras_historial(e);
    return true;
}

void kva_mostrar(kva_encuadre *e, int pagina, kv_rect c) {
    if (e->modo == KV_PAGINA && kva_fila(e, pagina) != kva_fila(e, kv_vista_pagina(e->v))) kva_ir_pagina(e, pagina);
    kv_vista_mostrar(e->v, pagina, c);
    encajar(e);
}

/* ---------- puntos ---------- */

bool kva_a_pagina(kva_encuadre *e, double x, double y, int *pagina, float *px, float *py) {
    return kv_vista_a_pagina(e->v, x - e->lado, y - e->desfase, pagina, px, py);
}

void kva_a_pantalla(kva_encuadre *e, int pagina, double px, double py, double *x, double *y) {
    kv_vista_a_pantalla(e->v, pagina, (float)px, (float)py, x, y);
    if (x) *x += e->lado;
    if (y) *y += e->desfase;
}

/* ---------- hojas ---------- */

/* Una fila vecina en modo página, tal como quedará al llegar a ella. */
static int fila_al_lado(const kva_encuadre *e, int f, int lado, kv_hoja *h, int tope) {
    double w, alto, x, ancho_total;
    int n = hojas_en(e, f), p = kva_primera(e, f);
    if (n > tope) return 0;
    kv_ajuste a = kv_vista_ajuste_actual(e->v);
    double z = a == KV_LIBRE ? (double)kv_vista_zoom_actual(e->v) : zoom_fila(e, f, a);
    tam_fila(e, f, &w, &alto);
    kv_vista_posicion(e->v, &x, NULL, &ancho_total, NULL);
    double fila_w = w * z + HUECO * (n - 1);
    double izq = (a == KV_LIBRE ? ancho_total / 2.0 - x : e->vw / 2.0) - fila_w / 2.0;
    double sup = alto * z + 2.0 * HUECO <= e->vh ? (e->vh - alto * z) / 2.0 : HUECO + e->rs;
    izq += (double)lado * e->vw + e->lado;
    for (int i = 0; i < n; i++) {
        double pw, ph;
        tam_hoja(e, p + i, &pw, &ph);
        h[i].pagina = p + i;
        h[i].ancho = (int)fmax(1.0, floor(pw * z + 0.5));
        h[i].alto = (int)fmax(1.0, floor(ph * z + 0.5));
        h[i].x = floor(izq + 0.5);
        h[i].y = floor(sup + (alto - ph) * z / 2.0 + 0.5);
        izq += pw * z + HUECO;
    }
    return n;
}

static bool se_ve(const kva_encuadre *e, const kv_hoja *h) {
    return h->x < e->vw && h->x + h->ancho > 0.0 && h->y < e->vh && h->y + h->alto > 0.0;
}

int kva_hojas(kva_encuadre *e, double margen, double velocidad, kv_hoja *h, int tope, int *n_visibles) {
    int n = 0;
    if (e->modo == KV_PAGINA) {
        int f = kva_fila(e, kv_vista_pagina(e->v)), sentido = e->lado > 0.0 ? -1 : 1;
        n = kv_vista_hojas(e->v, 0.0, h, tope);
        for (int i = 0; i < n; i++) { h[i].x += floor(e->lado + 0.5); h[i].y += floor(e->desfase + 0.5); }
        for (int k = 0; k < 2; k++, sentido = -sentido) {
            int g = f + sentido;
            if (g >= 0 && g < kva_filas(e)) n += fila_al_lado(e, g, sentido, h + n, tope - n);
        }
    } else {
        n = kv_vista_hojas(e->v, margen, h, tope);
        for (int i = 0; i < n; i++) h[i].y += floor(e->desfase + 0.5);
    }
    /* partición estable: visibles delante */
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (!se_ve(e, &h[i])) continue;
        kv_hoja t = h[i];
        memmove(h + v + 1, h + v, (size_t)(i - v) * sizeof(*h));
        h[v++] = t;
    }
    *n_visibles = v;
    if (e->modo == KV_PAGINA) {
        /* kv_teselas solo adelanta lo que se alcanza bajando o subiendo: se le dice que las vecinas están ahí */
        int f = kva_fila(e, kv_vista_pagina(e->v));
        for (int i = v; i < n; i++) {
            h[i].x = fmin(0.0, (e->vw - h[i].ancho) / 2.0);
            h[i].y = kva_fila(e, h[i].pagina) > f ? e->vh + 1.0 : -h[i].alto - 1.0;
        }
        return n;
    }
    /* detrás, por cercanía, y las del sentido de la marcha antes que las otras */
    for (int i = v + 1; i < n; i++) {
        kv_hoja t = h[i];
        int j = i;
        #define LEJOS(q) (((q).y >= e->vh ? (q).y - e->vh : -((q).y + (q).alto)) + \
                          (((q).y >= e->vh) == (velocidad >= 0.0) ? 0.0 : 2.0 * margen))
        double d = LEJOS(t);
        for (; j > v && LEJOS(h[j - 1]) > d; j--) h[j] = h[j - 1];
        #undef LEJOS
        h[j] = t;
    }
    return n;
}

/* ---------- texto ---------- */

static bool caja_linea(const kv_texto *t, int a, int b, kv_rect *r) {
    const kv_car *c = kv_texto_cars(t);
    bool hay = false;
    for (int i = a; i < b; i++) {
        if (c[i].marcas & KV_CAR_INVENTADO) continue;
        for (int k = 0; k < 4; k++) {
            float x = c[i].caja.x[k], y = c[i].caja.y[k];
            if (!hay) { *r = (kv_rect){x, y, x, y}; hay = true; }
            r->x0 = fminf(r->x0, x); r->x1 = fmaxf(r->x1, x);
            r->y0 = fminf(r->y0, y); r->y1 = fmaxf(r->y1, y);
        }
    }
    return hay && r->x1 > r->x0 && r->y1 > r->y0;
}

/* ¿La línea `l` sigue la columna `c`? Se solapan casi del todo en horizontal y no hay un salto grande entre ellas. */
static bool sigue(const kv_rect *c, const kv_rect *l) {
    float comun = fminf(c->x1, l->x1) - fmaxf(c->x0, l->x0);
    float menor = fminf(c->x1 - c->x0, l->x1 - l->x0), mayor = fmaxf(c->x1 - c->x0, l->x1 - l->x0);
    float hueco = fmaxf(l->y0 - c->y1, c->y0 - l->y1);
    return comun > 0.8f * menor && mayor < 1.6f * fmaxf(menor, 0.6f * (c->x1 - c->x0)) &&
           hueco < 2.0f * (l->y1 - l->y0);
}

bool kva_columna(const kv_texto *t, float x, float y, kv_rect *caja) {
    int n = kv_texto_n(t), i = n > 0 ? kv_texto_en_punto(t, x, y, 18.0f) : -1;
    if (i < 0) return false;
    if (i >= n) i = n - 1;
    int a, b;
    kv_rect r, l;
    kv_texto_linea(t, i, &a, &b);
    if (b <= a || !caja_linea(t, a, b, &r)) return false;
    enum { LINEAS = 60 };
    for (int k = 0, p = a; k < LINEAS && p > 0; k++) {
        int c, d;
        kv_texto_linea(t, p - 1, &c, &d);
        if (c >= p || !caja_linea(t, c, p, &l) || !sigue(&r, &l)) break;
        r = (kv_rect){fminf(r.x0, l.x0), fminf(r.y0, l.y0), fmaxf(r.x1, l.x1), fmaxf(r.y1, l.y1)};
        p = c;
    }
    for (int k = 0, p = b; k < LINEAS && p < n; k++) {
        int c, d;
        kv_texto_linea(t, p, &c, &d);
        if (d <= p || !caja_linea(t, p, d, &l) || !sigue(&r, &l)) break;
        r = (kv_rect){fminf(r.x0, l.x0), fminf(r.y0, l.y0), fmaxf(r.x1, l.x1), fmaxf(r.y1, l.y1)};
        p = d;
    }
    *caja = r;
    return true;
}

int kva_parrafos(const kv_texto *t, int largo, int *fin, int tope) {
    int n = kv_texto_n(t), k = 0, desde = 0, linea = 0;
    const kv_car *c = kv_texto_cars(t);
    for (int i = 0; i < n && k < tope; i++) {
        if (c[i].marcas & (KV_CAR_FIN_LINEA | KV_CAR_FIN_PARRAFO)) linea = i + 1;
        if ((c[i].marcas & KV_CAR_FIN_PARRAFO) || i + 1 == n) {
            fin[k++] = desde = i + 1;
        } else if (i + 1 - desde >= largo) { /* demasiado largo para leerlo de una vez: por una línea */
            fin[k++] = desde = linea > desde ? linea : i + 1;
        }
    }
    if (k == tope && tope > 0) fin[k - 1] = n;
    return k;
}
