/* SPDX-License-Identifier: AGPL-3.0-only */
/* El núcleo decide qué texto se guarda, los cortes, el avance de cada
 * línea y su posición. La pantalla usa una fuente disponible en el equipo. */
#include "lector.h"
#include <math.h>
#include <stdlib.h>

const char *disponer_texto(kv_doc *pdf, const kv_nota_nueva *q, bool colocar, kv_nota_renglones **r) {
    kv_err error = kv_nota_lineas(pdf, q, r);
    if (error == KV_E_LETRA)
        return T("Hay caracteres que la fuente del PDF no puede dibujar. Puedes escribirlos en una nota.");
    if (error == KV_E_ARGUMENTO) return T("Escribe un texto para la anotación.");
    if (error != KV_OK) return T("No se pudo preparar el texto.");
    if (!colocar) return NULL;
    float w, h;
    kv_doc_tam(pdf, q->pagina, &w, &h);
    kv_rect caja = (*r)->caja;
    if (caja.y1 <= h+.01f) return NULL;
    /* Cerca del pie, subir lo justo para que no se pierda el final. El
     * resultado y la zona donde se puede volver a pulsar usan la misma caja. */
    free(*r);
    *r = NULL;
    float alto = caja.y1-caja.y0;
    if (alto > h+.01f) return T("El texto no cabe en la página. Acórtalo o usa una nota.");
    kv_nota_nueva corregida = *q;
    corregida.caja.y0 = fmaxf(0, h-alto);
    corregida.caja.y1 = h;
    if (kv_nota_lineas(pdf, &corregida, r) != KV_OK) return T("No se pudo colocar el texto.");
    return NULL;
}

void dibujar_renglones(cairo_t *cr, const kv_nota_renglones *r, float cuerpo) {
    if (!r || !r->n) return;
    if (cuerpo <= 0) cuerpo = 12;
    double x0, y0, x1, y1;
    cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoContext *contexto = pango_layout_get_context(l);
    cairo_font_options_t *opciones = cairo_font_options_create();
    cairo_get_font_options(cr, opciones);
    cairo_font_options_set_hint_metrics(opciones, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(contexto, opciones);
    cairo_font_options_destroy(opciones);
#if PANGO_VERSION_CHECK(1, 44, 0)
    pango_context_set_round_glyph_positions(contexto, FALSE);
#endif
    PangoFontDescription *letra = pango_font_description_new();
    pango_font_description_set_family(letra, "Helvetica, Liberation Sans, Arial, Sans");
    pango_font_description_set_absolute_size(letra, cuerpo*PANGO_SCALE);
    pango_layout_set_font_description(l, letra);
    pango_font_description_free(letra);
    pango_layout_set_single_paragraph_mode(l, TRUE);
    for (int i = 0; i < r->n; i++) {
        const kv_nota_linea *linea = r->v+i;
        if (linea->y-cuerpo > y1) break;
        if (linea->y+cuerpo < y0 || linea->x+linea->ancho < x0 || linea->x > x1 || linea->ancho <= 0) continue;
        pango_layout_set_text(l, linea->texto, -1);
        int ancho;
        pango_layout_get_size(l, &ancho, NULL);
        if (ancho <= 0) continue;
        cairo_save(cr);
        cairo_translate(cr, linea->x, linea->y);
        cairo_scale(cr, linea->ancho*PANGO_SCALE/ancho, 1.);
        cairo_move_to(cr, 0, -(double)pango_layout_get_baseline(l)/PANGO_SCALE);
        pango_cairo_show_layout(cr, l);
        cairo_restore(cr);
    }
    g_object_unref(l);
}
