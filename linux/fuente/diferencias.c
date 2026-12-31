/* SPDX-License-Identifier: AGPL-3.0-only */
/* Emparejar por número. Un cambio de tamaño o una página sin pareja
 * se puede detectar sin dibujar nada. */
#include "diferencias.h"
#include <math.h>

enum { AUMENTO_MAXIMO = 6 };

static bool comparar_una(kv_doc *a, kv_doc *b, int na, int nb, int i, diferencia *f) {
    *f = (diferencia){.pagina=i, .zona={0, 0, 1, 1}};
    if (i >= na) { f->clase = SOLO_AHORA; return true; }
    if (i >= nb) { f->clase = SOLO_ANTES; return true; }
    float w, h, x, y;
    kv_doc_tam(a, i, &x, &y);
    kv_doc_tam(b, i, &w, &h);
    if (x != w || y != h) { f->clase = OTRO_TAMANO; return true; }
    kv_rect r = {0};
    int resultado = kv_doc_comparar(a, i, b, i, &r);
    if (!resultado) return false;
    /* Un fallo no implica que la página haya cambiado. Si el dibujo
     * completo sí difiere, la zona puede abarcar todo el papel. */
    if (resultado < 0 || !(r.x1 > r.x0 && r.y1 > r.y0)) {
        f->clase = SIN_COMPARAR;
        return true;
    }
    f->clase = CAMBIO_VISIBLE;
    f->zona = (kv_rect){CLAMP(r.x0/w, 0, 1), CLAMP(r.y0/h, 0, 1),
                        CLAMP(r.x1/w, 0, 1), CLAMP(r.y1/h, 0, 1)};
    return true;
}

void comparar_lote(kv_doc *a, kv_doc *b, int desde, gint *cancelar, lote_diferencias *lote) {
    int na = kv_doc_paginas(a), nb = kv_doc_paginas(b);
    gint64 fin = g_get_monotonic_time() + 90000;
    *lote = (lote_diferencias){.siguiente=desde};
    while (lote->siguiente < MAX(na, nb) && lote->siguiente-desde < TAM_LOTE) {
        if (g_atomic_int_get(cancelar)) break;
        if (comparar_una(a, b, na, nb, lote->siguiente, lote->filas+lote->n)) lote->n++;
        lote->siguiente++;
        if (g_get_monotonic_time() >= fin) break;
    }
}

/* Mismo encuadre en las dos versiones. Un margen alrededor de lo que
 * cambió permite situarlo. El tope de seis aumentos limita el trabajo
 * incluso para un cambio de un píxel. */
kv_rect ampliar_cambio(kv_rect zona) {
    float x = (zona.x0 + zona.x1) * .5f, y = (zona.y0 + zona.y1) * .5f;
    float w = CLAMP(1.2f*(zona.x1-zona.x0), 1.f/AUMENTO_MAXIMO, 1.f);
    float h = CLAMP(1.2f*(zona.y1-zona.y0), 1.f/AUMENTO_MAXIMO, 1.f);
    float izq = CLAMP(x-w*.5f, 0, 1-w), arriba = CLAMP(y-h*.5f, 0, 1-h);
    return (kv_rect){izq, arriba, izq+w, arriba+h};
}

/* Tanto el organizador como la comparación piden al motor solo la zona
 * que se va a mostrar. Nunca se reserva la página completa a seis aumentos. */
cairo_surface_t *muestra_pagina(kv_doc *pdf, int pagina, const kv_rect *recorte) {
    float w, h;
    kv_doc_tam(pdf, pagina, &w, &h);
    kv_rect r = recorte ? *recorte : (kv_rect){0, 0, 1, 1};
    if (!(r.x0 >= 0 && r.y0 >= 0 && r.x1 <= 1 && r.y1 <= 1 &&
          r.x1 > r.x0 && r.y1 > r.y0)) return NULL;
    double z = LADO_MUESTRA / MAX((double)w*(r.x1-r.x0), (double)h*(r.y1-r.y0));
    z = MIN(z, (double)LADO_MUESTRA*AUMENTO_MAXIMO/MAX(w, h));
    int ancho = MAX(1, (int)lround(w*z)), alto = MAX(1, (int)lround(h*z));
    int x = CLAMP((int)lround(r.x0*ancho), 0, ancho-1);
    int y = CLAMP((int)lround(r.y0*alto), 0, alto-1);
    int rw = CLAMP((int)lround((r.x1-r.x0)*ancho), 1, MIN(LADO_MUESTRA, ancho-x));
    int rh = CLAMP((int)lround((r.y1-r.y0)*alto), 1, MIN(LADO_MUESTRA, alto-y));
    kv_pintar p = {.pagina=pagina, .ancho=ancho, .alto=alto, .x=x, .y=y, .w=rw, .h=rh,
                   .pixel=KV_BGRA, .tema=KV_CLARO, .hilos=1};
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, rw, rh);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); return NULL; }
    cairo_surface_flush(s);
    if (kv_doc_pintar(pdf, &p, cairo_image_surface_get_data(s), (size_t)cairo_image_surface_get_stride(s))) {
        cairo_surface_destroy(s);
        return NULL;
    }
    cairo_surface_mark_dirty(s);
    return s;
}
