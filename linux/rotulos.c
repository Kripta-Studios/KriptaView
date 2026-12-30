/* SPDX-License-Identifier: AGPL-3.0-only */
/* Apariencia de los campos, compartida entre la página y la lista de F8. */
#include "lector.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Solo se actualiza al cambiar el formulario o recibir un cálculo.
 * El cuadro de edición conserva el valor escrito, sin adornos. */
typedef struct rotulo_campo {
    guint64 version;
    char *texto;
    float cuerpo;
    bool rojo, cambio, listo;
    PangoLayout *disposicion;
} rotulo_campo;

void soltar_rotulos(capa *c) {
    if (!c->rotulos) return;
    for (int i = 0; i < c->n_campos; i++) {
        free(c->rotulos[i].texto);
        g_clear_object(&c->rotulos[i].disposicion);
    }
    g_clear_pointer(&c->rotulos, g_free);
}

static rotulo_campo *rotulo_de(capa *c, int i, const documento *d, estado_campo e) {
    if (!c->rotulos) c->rotulos = g_new0(rotulo_campo, c->n_campos);
    rotulo_campo *r = c->rotulos+i;
    if (r->listo && (r->version == d->version_campos || (!r->cambio && !e.cambio))) return r;
    const kv_campo *k = c->campos+i;
    const char *s = e.texto;
    g_clear_object(&r->disposicion);
    free(r->texto);
    r->listo = true;
    r->rojo = false;
    r->cambio = e.cambio;
    r->version = d->version_campos;
    r->texto = k->formato ? kv_campo_visto(k, s, &r->rojo) : NULL;
    r->cuerpo = r->cambio ? kv_campo_cuerpo(k, r->texto ? r->texto : s) : k->cuerpo;
    return r;
}

char *describir_campo(capa *c, int indice, const documento *d) {
    const kv_campo *k = c->campos+indice;
    estado_campo e = consultar_campo(d, k);
    const char *nombre = k->rotulo && *k->rotulo ? k->rotulo : *k->nombre ? k->nombre : T("Sin nombre");
    const char *tipo = T("Campo"), *detalle = "";
    const char *s = e.texto;
    if (k->marcas & KV_CAMPO_CONTRASENA) s = T("contenido oculto");
    else if (e.casilla) {
        tipo = k->tipo == KV_CAMPO_RADIO ? T("Opción") : T("Casilla");
        s = e.marcado ? T("marcada") : T("sin marcar");
    } else if (k->tipo == KV_CAMPO_FIRMA) {
        tipo = T("Firma digital");
        s = k->marcado ? T("sin verificar") : T("sin firmar");
    } else if (k->tipo == KV_CAMPO_BOTON) tipo = T("Botón");
    else if (k->tipo == KV_CAMPO_LISTA || k->tipo == KV_CAMPO_DESPLEGABLE) tipo = T("Lista");
    else {
        const rotulo_campo *r = rotulo_de(c, indice, d, e);
        if (r->texto) s = r->texto;
        if (r->rojo) detalle = T(" · negativo");
        if (k->marcas & KV_CAMPO_SIN_CALCULAR) tipo = T("Campo sin cálculo automático");
        else if (k->marcas & KV_CAMPO_CALCULADO) {
            tipo = e.manual ? T("Campo editado manualmente") : T("Campo calculado");
            if (e.espera) {
                s = T("calculando…");
                detalle = "";
            }
        }
    }
    return g_strdup_printf("%s · %s · %s%s%s%s", tipo, nombre, s && *s ? s : T("vacío"), detalle,
                           k->marcas & KV_CAMPO_OBLIGATORIO ? T(" · obligatorio") : "",
                           permite_firma_visible(d, k) ? T(" · Intro para colocar una imagen de la firma") :
                           e.editable ? "" : T(" · solo lectura"));
}

static void marcar(cairo_t *cr, bool radio, double w, double h, bool si) {
    double l = fmin(w, h);
    cairo_set_line_width(cr, l*.06);
    if (radio) cairo_arc(cr, w*.5, h*.5, l*.435, 0, 2*G_PI);
    else cairo_rectangle(cr, .07*l, .07*l, w-.14*l, h-.14*l);
    cairo_stroke(cr);
    if (!si) return;
    if (radio) {
        cairo_arc(cr, w*.5, h*.5, l*.26, 0, 2*G_PI);
        cairo_fill(cr);
    } else {
        cairo_set_line_width(cr, l*.11);
        cairo_move_to(cr, w*.21, h*.52);
        cairo_line_to(cr, w*.42, h*.73);
        cairo_line_to(cr, w*.80, h*.25);
        cairo_stroke(cr);
    }
}

static PangoLayout *composicion(cairo_t *cr) {
    /* Medidas en puntos de la página, independientes de la escala del lienzo. */
    cairo_save(cr);
    cairo_identity_matrix(cr);
    PangoLayout *l = pango_cairo_create_layout(cr);
    cairo_restore(cr);
    PangoContext *contexto = pango_layout_get_context(l);
    cairo_font_options_t *o = cairo_font_options_create();
    cairo_get_font_options(cr, o);
    cairo_font_options_set_hint_metrics(o, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(contexto, o);
    cairo_font_options_destroy(o);
#if PANGO_VERSION_CHECK(1, 44, 0)
    pango_context_set_round_glyph_positions(contexto, FALSE);
#endif
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    return l;
}

static void rotular(cairo_t *cr, PangoLayout *l, const kv_campo *k, const char *s, double cuerpo,
                    double w, double h, bool compuesto) {
    if (k->giro) {
        cairo_translate(cr, k->giro == 90 || k->giro == 180 ? w : 0, k->giro >= 180 ? h : 0);
        cairo_rotate(cr, k->giro*G_PI/180.);
        if (k->giro != 180) { double t = w; w = h; h = t; }
    }
    bool varias = k->marcas & KV_CAMPO_VARIAS_LINEAS;
    double margen = fmax(2.*k->borde, 2.*(k->unidad > 0 ? k->unidad : 1.));
    double util = fmax(1., w-2.*margen);
    if (!(cuerpo > 0)) cuerpo = fmin(11., h*.68);
    if (!compuesto) {
        PangoFontDescription *letra = pango_font_description_new();
        pango_font_description_set_family(letra, k->fija ? "Courier New, Liberation Mono, Monospace" :
                                                        "Helvetica, Liberation Sans, Arial, Sans");
        pango_font_description_set_absolute_size(letra, fmin(cuerpo*PANGO_SCALE, G_MAXINT));
        pango_layout_set_font_description(l, letra);
        pango_font_description_free(letra);
        pango_layout_set_width(l, varias ? (int)fmin(util*PANGO_SCALE, G_MAXINT) : -1);
        pango_layout_set_single_paragraph_mode(l, !varias);
    }
    double y = varias ? margen+cuerpo*.8 : (h+cuerpo*.7)*.5;
    if ((k->marcas & KV_CAMPO_CASILLAS) && k->largo > 0) {
        double celda = w/k->largo;
        for (int i = 0; *s && i < k->largo; i++) {
            const char *fin = g_utf8_next_char(s);
            pango_layout_set_text(l, s, (int)(fin-s));
            int a;
            pango_layout_get_size(l, &a, NULL);
            cairo_move_to(cr, (i+.5)*celda-.5*a/PANGO_SCALE, y);
            pango_cairo_show_layout_line(cr, pango_layout_get_line_readonly(l, 0));
            s = fin;
        }
        return;
    }
    if (!compuesto) pango_layout_set_text(l, s, -1);
    for (GSList *lineas = pango_layout_get_lines_readonly(l); lineas && y < h+cuerpo; lineas = lineas->next) {
        PangoLayoutLine *linea = lineas->data;
        PangoRectangle caja;
        pango_layout_line_get_extents(linea, NULL, &caja);
        double ancho = (double)caja.width/PANGO_SCALE;
        double ajuste = (k->marcas & KV_CAMPO_AUTOMATICO) && ancho > util ? util/ancho : 1.;
        double x = margen+(util-ancho*ajuste)*k->alineacion*.5;
        cairo_save(cr);
        cairo_translate(cr, x, y);
        cairo_scale(cr, ajuste, 1.);
        cairo_move_to(cr, 0, 0);
        pango_cairo_show_layout_line(cr, linea);
        cairo_restore(cr);
        y += cuerpo*1.15;
    }
}

static void tinta(cairo_t *cr, int color, kv_tema tema, bool rojo) {
    if (rojo) {
        if (kv_tema_es_oscuro(tema)) cairo_set_source_rgb(cr, 1., .57, .56);
        else cairo_set_source_rgb(cr, .67, .04, .08);
    } else {
        double r = (color >> 16 & 255)/255., g = (color >> 8 & 255)/255., b = (color & 255)/255.;
        double brillo = .21*r+.72*g+.07*b;
        if (kv_tema_es_oscuro(tema) && brillo < .72) cairo_set_source_rgb(cr, .90, .93, .99);
        else if (!kv_tema_es_oscuro(tema) && brillo > .38) cairo_set_source_rgb(cr, .08, .16, .26);
        else cairo_set_source_rgb(cr, r, g, b);
    }
}

/* En impresión, la página subyacente procede de la copia con los cambios.
 * Solo añadimos valores que no traían un aspecto normal y que el documento
 * marca para imprimir. En presentación se omiten las señales de edición. */
static void pintar(cairo_t *cr, capa *c, const documento *d, bool presentacion, bool papel) {
    double x0, y0, x1, y1;
    kv_tema tema = papel ? KV_CLARO : d->tema;
    PangoLayout *l = NULL;
    cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
    for (int j = 0; j < c->n_campos; j++) {
        const kv_campo *k = c->campos+j;
        kv_rect r = k->caja;
        if (r.x1 <= x0 || r.x0 >= x1 || r.y1 <= y0 || r.y0 >= y1 ||
            k->tipo == KV_CAMPO_BOTON || (k->marcas & KV_CAMPO_CONTRASENA)) continue;
        if (k->tipo == KV_CAMPO_FIRMA) {
            if (!presentacion && permite_firma_visible(d, k)) {
                /* Una pauta de pantalla. No tapar el dibujo de un sello
                 * situado sobre el campo ni simular un valor digital. */
                cairo_save(cr);
                cairo_set_source_rgba(cr, .2, .5, .82, .8);
                cairo_set_dash(cr, (double[]){3,2}, 2, 0);
                cairo_set_line_width(cr, 1.);
                cairo_move_to(cr, r.x0, r.y1-.5);
                cairo_line_to(cr, r.x1, r.y1-.5);
                cairo_stroke(cr);
                cairo_restore(cr);
            }
            continue;
        }
        if (papel && (k->marcas & KV_CAMPO_SOLO_PANTALLA)) continue;
        double w = r.x1-r.x0, h = r.y1-r.y0;
        if (w <= 0 || h <= 0) continue;
        estado_campo e = consultar_campo(d, k);
        bool editando = !presentacion && e.editable, espera = e.espera;
        bool propio = !e.cambio && !espera && !(k->marcas & KV_CAMPO_SIN_ASPECTO);
        if (!editando && (propio || (!e.cambio && !espera && !e.casilla && !*e.texto))) continue;
        cairo_save(cr);
        cairo_translate(cr, r.x0, r.y0);
        cairo_rectangle(cr, 0, 0, w, h);
        cairo_clip(cr);
        if (!propio && (editando || e.cambio || espera)) {
            unsigned fondo = kv_tema_color(tema, editando ? 0xe9f2ff : 0xffffff);
            GdkRGBA tono = color_gdk(fondo);
            gdk_cairo_set_source_rgba(cr, &tono);
            cairo_paint(cr);
        }
        if (!propio && e.casilla) {
            tinta(cr, 0x142942, tema, false);
            marcar(cr, k->tipo == KV_CAMPO_RADIO, w, h, e.marcado);
        } else if (!propio) {
            rotulo_campo *t = rotulo_de(c, j, d, e);
            const char *s = espera ? "…" : t->texto ? t->texto : e.texto;
            if (s && *s) {
                PangoLayout *lineas = espera ? NULL : t->disposicion;
                bool compuesto = lineas != NULL;
                if (!lineas) {
                    if (!l) l = composicion(cr);
                    /* Acotar la caché en formularios de muchas páginas.
                     * Las casillas se componen de un carácter en uno. */
                    if (!papel && !espera && j < 512 && !(k->marcas & KV_CAMPO_CASILLAS) && strlen(s) <= 256)
                        lineas = t->disposicion = pango_layout_new(pango_layout_get_context(l));
                    else lineas = l;
                }
                tinta(cr, k->color, tema, t->rojo && !espera);
                cairo_save(cr);
                rotular(cr, lineas, k, s, t->cuerpo, w, h, compuesto);
                cairo_restore(cr);
            }
        }
        if (editando && !e.casilla) {
            cairo_set_source_rgba(cr, .18, .45, .82, e.cambio ? .9 : .52);
            cairo_rectangle(cr, 0, h-1., w, 1.);
            cairo_fill(cr);
        }
        cairo_restore(cr);
    }
    if (l) g_object_unref(l);
}

void pintar_campos(cairo_t *cr, capa *c, const documento *d, bool presentacion) {
    pintar(cr, c, d, presentacion, false);
}

bool completar_campos_impresos(kv_doc *pdf, const kv_pintar *p, cairo_surface_t *s) {
    capa c = {0};
    c.n_campos = kv_doc_campos(pdf, p->pagina, &c.campos);
    bool bien = true;
    float w = 0, h = 0;
    if (c.n_campos) kv_doc_tam(pdf, p->pagina, &w, &h);
    if (w > 0 && h > 0) {
        cairo_t *cr = cairo_create(s);
        int giro = p->giro;
        cairo_scale(cr, p->w/(double)(giro%180 ? h : w), p->h/(double)(giro%180 ? w : h));
        cairo_translate(cr, giro == 90 ? h : giro == 180 ? w : 0, giro == 180 ? h : giro == 270 ? w : 0);
        cairo_rotate(cr, giro*G_PI/180.);
        documento limpio = {.tema=KV_CLARO};
        pintar(cr, &c, &limpio, true, true);
        bien = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
        cairo_destroy(cr);
        soltar_rotulos(&c);
    }
    kv_campos_liberar(c.campos, c.n_campos);
    return bien;
}

/* Los valores que no traen su dibujo los escribimos nosotros: el motor, no, o saldrían dos veces. */
bool pintar_hoja_impresa(kv_doc *pdf, kv_pintar p, cairo_surface_t *s) {
    p.sin_valores = true;
    cairo_surface_flush(s);
    const int r = kv_doc_pintar(pdf, &p, cairo_image_surface_get_data(s), (size_t)cairo_image_surface_get_stride(s));
    if (r != 0 && r != KV_SIMPLE) return false;
    cairo_surface_mark_dirty(s);
    return completar_campos_impresos(pdf, &p, s);
}
