/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los extremos de la selección siguen al texto. El radio de los controles
 * y el área que acepta el dedo se expresan en unidades lógicas de GTK. */
#include "lector.h"
#include <math.h>

typedef struct tirador {
    double x, y, x0, y0, x1, y1;
} tirador;

static bool situar(ventana *v, cursor c, bool fin, tirador *r) {
    documento *d = v->doc;
    capa *hoja = capa_de(d, c.pagina);
    if (!hoja || !hoja->texto) return false;
    int i = c.posicion - (fin ? 1 : 0);
    if (i < 0 || i >= kv_texto_n(hoja->texto)) return false;
    if (d->modo == KV_PAGINA) {
        kv_hoja visibles[2];
        int n = kv_vista_hojas(d->vista, 0, visibles, 2);
        if (!n || (visibles[0].pagina != c.pagina && (n < 2 || visibles[1].pagina != c.pagina))) return false;
    }
    kv_cuad q;
    if (!kv_texto_cajas(hoja->texto, i, i+1, &q, 1)) return false;
    bool rtl = kv_uni_es_rtl(kv_texto_cars(hoja->texto)[i].u);
    int a = fin != rtl ? 1 : 0, b = 3-a;
    kv_vista_a_pantalla(d->vista, c.pagina, q.x[a], q.y[a], &r->x0, &r->y0);
    kv_vista_a_pantalla(d->vista, c.pagina, q.x[b], q.y[b], &r->x1, &r->y1);
    r->x0 /= v->escala; r->y0 /= v->escala;
    r->x1 /= v->escala; r->y1 /= v->escala;
    double dx = r->x1-r->x0, dy = r->y1-r->y0, h = hypot(dx, dy);
    if (!(h > 0) || !isfinite(h)) return false;
    double x = fin ? r->x1 : r->x0, y = fin ? r->y1 : r->y0;
    double ancho = (double)v->ancho/v->escala, alto = (double)v->alto/v->escala;
    if (x < 0 || x > ancho || y < 0 || y > alto || ancho < 20 || alto < 20) return false;
    double distancia = (fin ? 9. : -9.)/h;
    r->x = CLAMP(x+dx*distancia, 10., ancho-10.);
    r->y = CLAMP(y+dy*distancia, 10., alto-10.);
    return true;
}

static void dibujar(cairo_t *cr, const tirador *r) {
    cairo_move_to(cr, r->x0, r->y0);
    cairo_line_to(cr, r->x1, r->y1);
    cairo_set_source_rgb(cr, 1., 1., 1.);
    cairo_set_line_width(cr, 4.);
    cairo_stroke_preserve(cr);
    cairo_set_source_rgb(cr, .06, .36, .78);
    cairo_set_line_width(cr, 2.);
    cairo_stroke(cr);
    cairo_arc(cr, r->x, r->y, 8., 0, 2.*G_PI);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 1., 1., 1.);
    cairo_stroke(cr);
}

void pintar_tiradores(ventana *v, cairo_t *cr) {
    cursor a, b;
    if (!limites_seleccion(v, &a, &b)) return;
    tirador r;
    cairo_save(cr);
    if (situar(v, a, false, &r)) dibujar(cr, &r);
    if (situar(v, b, true, &r)) dibujar(cr, &r);
    cairo_restore(cr);
}

bool tocar_tirador(ventana *v, double x, double y) {
    cursor a, b;
    if (!v->dedo.tiradores || !limites_seleccion(v, &a, &b)) return false;
    tirador izq, der;
    double ini = situar(v, a, false, &izq) ? hypot(x-izq.x, y-izq.y) : INFINITY;
    double fin = situar(v, b, true, &der) ? hypot(x-der.x, y-der.y) : INFINITY;
    if (MIN(ini, fin) > 22.) return false;
    const tirador *r = ini < fin ? &izq : &der;
    v->dedo.inicio = a;
    v->dedo.fin = b;
    v->ancla = ini < fin ? b : a;
    v->extremo = ini < fin ? a : b;
    /* Tomar los desplazamientos desde el centro del carácter. Si se toma
     * el borde del círculo, el cursor no salta al renglón siguiente. */
    v->toque_x = (r->x0+r->x1)*.5;
    v->toque_y = (r->y0+r->y1)*.5;
    v->toque_breve = false;
    v->dedo.moviendo = v->seleccionando = true;
    return true;
}

void ocultar_acciones(ventana *v) {
    g_clear_pointer(&v->dedo.acciones, gtk_widget_destroy);
}

void mostrar_acciones(ventana *v) {
    cursor a, b;
    if (v->presentacion || !limites_seleccion(v, &a, &b)) return;
    tirador p, q;
    bool primero = situar(v, a, false, &p), ultimo = situar(v, b, true, &q);
    if (!primero && !ultimo) return;
    if (v->dedo.acciones && !gtk_widget_get_visible(v->dedo.acciones)) ocultar_acciones(v);
    if (!primero) p = q;
    if (!ultimo) q = p;
    double arriba = MIN(p.y, q.y), abajo = MAX(p.y, q.y);
    bool encima = arriba >= 100 || abajo > (double)v->alto/v->escala - 100;
    double x = fabs(p.y-q.y) < 70 ? (p.x+q.x)/2 : (encima == (p.y < q.y) ? p.x : q.x);
    double y = encima ? arriba-17 : abajo+17;
    GdkRectangle zona = {(int)x, (int)CLAMP(y, 0., (double)v->alto/v->escala-1), 1, 1};
    ocultar_acciones(v);
    GtkWidget *pop = v->dedo.acciones = acciones_tactiles(v);
    gtk_popover_set_position(GTK_POPOVER(pop), encima ? GTK_POS_TOP : GTK_POS_BOTTOM);
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &zona);
    gtk_widget_show_all(pop);
}
