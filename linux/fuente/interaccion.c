/* SPDX-License-Identifier: AGPL-3.0-only */
/* Capas de interacción de las páginas visibles. Los recorridos del PDF se
 * hacen en segundo plano y el puntero solo consulta datos ya preparados. */
#include "lector.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct peticion {
    int ranura;
    unsigned version;
    capa *c;
} peticion;

void soltar_capa(capa *c) {
    if (!c || !g_atomic_int_dec_and_test(&c->refs)) return;
    if (c->texto) kv_texto_soltar(c->texto);
    if (c->enlaces) kv_enlaces_liberar(c->enlaces, c->n_pdf);
    if (c->automaticos) kv_enlaces_liberar(c->automaticos, c->n_enlaces - c->n_pdf);
    if (c->notas) kv_notas_liberar(c->notas, c->n_notas);
    if (c->notas_visibles) g_array_unref(c->notas_visibles);
    if (c->tinta_movida) g_ptr_array_unref(c->tinta_movida);
    soltar_rotulos(c);
    if (c->campos) kv_campos_liberar(c->campos, c->n_campos);
    kv_adjuntos_liberar(c->adjuntos, c->n_adjuntos);
    free(c->etiqueta);
    g_free(c);
}

void soltar_capas(documento *d) {
    for (guint i = 0; i < G_N_ELEMENTS(d->capas); i++) g_clear_pointer(&d->capas[i], soltar_capa);
}

capa *capa_de(documento *d, int pagina) {
    if (!d) return NULL;
    for (guint i = 0; i < G_N_ELEMENTS(d->capas); i++)
        if (d->capas[i] && d->capas[i]->pagina == pagina) return d->capas[i];
    return NULL;
}

const kv_enlace *enlace_de(const capa *c, int i) {
    return i < c->n_pdf ? &c->enlaces[i] : &c->automaticos[i-c->n_pdf];
}

void extraer_capa(documento *d, capa *c) {
    int p = c->pagina;
    c->texto = kv_doc_texto(d->pdf, p);
    c->n_pdf = kv_doc_enlaces(d->pdf, p, &c->enlaces);
    c->n_enlaces = c->n_pdf;
    if (c->texto)
        c->n_enlaces += kv_texto_enlaces(c->texto, c->enlaces, c->n_pdf, &c->automaticos);
    c->n_notas = kv_doc_notas(d->pdf, p, &c->notas);
    c->n_campos = kv_doc_campos(d->pdf, p, &c->campos);
    c->n_adjuntos = kv_doc_adjuntos(d->pdf, p, &c->adjuntos);
    c->etiqueta = kv_doc_etiqueta(d->pdf, p);
}

static void extraer(documento *d, gpointer datos) {
    extraer_capa(d, ((peticion *)datos)->c);
}

static void liberar_peticion(gpointer datos) {
    peticion *e = datos;
    soltar_capa(e->c);
    g_free(e);
}

static void mostrar_capa(ventana *v, documento *d, gpointer datos) {
    peticion *e = datos;
    d->en_curso[e->ranura] = 0;
    if (e->version != kv_doc_version(d->pdf)) {
        gtk_widget_queue_draw(v->hoja);
        return;
    }
    /* Al alejar mucho el zoom puede haber más páginas que ranuras. Solo
     * renovamos la antigüedad de las que vamos a volver a pedir. */
    guint lugar = 0;
    for (guint i = 0; i < G_N_ELEMENTS(d->capas); i++) {
        if (!d->capas[i]) { lugar = i; break; }
        if (d->capas[i]->uso < d->capas[lugar]->uso) lugar = i;
    }
    capa *c = e->c;
    c->uso = ++d->usos;
    e->c = d->capas[lugar];
    d->capas[lugar] = c;
    if (c->n_adjuntos) ofrecer_adjuntos(v);
    if (c->n_campos) avisar_calculo(v, c);
    mostrar_hallazgo(v, c);
    gtk_widget_queue_draw(v->hoja);
}

static void pedir_capa(ventana *v, int p) {
    documento *d = v->doc;
    int ranura = -1;
    for (guint i = 0; i < G_N_ELEMENTS(d->en_curso); i++) {
        if (d->en_curso[i] == p+1) return;
        if (!d->en_curso[i]) ranura = (int)i;
    }
    if (ranura < 0) return;
    peticion *e = g_new0(peticion, 1);
    e->c = g_new0(capa, 1);
    e->c->refs = 1;
    e->c->pagina = p;
    e->ranura = ranura;
    e->version = kv_doc_version(d->pdf);
    d->en_curso[ranura] = p+1;
    tarea(v, d, e, extraer, mostrar_capa, liberar_peticion);
}

static int comparar(cursor a, cursor b) {
    return a.pagina != b.pagina ? a.pagina-b.pagina : a.posicion-b.posicion;
}

bool limites_seleccion(ventana *v, cursor *a, cursor *b) {
    if (!v->seleccion || !comparar(v->ancla, v->extremo)) return false;
    bool orden = comparar(v->ancla, v->extremo) < 0;
    *a = orden ? v->ancla : v->extremo;
    *b = orden ? v->extremo : v->ancla;
    return true;
}

/* La matriz lleva de puntos de la página a píxeles físicos una sola vez
 * por hoja, incluso si hay cientos de resultados o el usuario la ha girado. */
bool matriz_pagina(kv_vista *a, int p, cairo_matrix_t *m) {
    double x, y, x1, y1, x2, y2;
    kv_vista_a_pantalla(a, p, 0, 0, &x, &y);
    kv_vista_a_pantalla(a, p, 1, 0, &x1, &y1);
    kv_vista_a_pantalla(a, p, 0, 1, &x2, &y2);
    *m = (cairo_matrix_t){x1-x, y1-y, x2-x, y2-y, x, y};
    double escala = hypot(m->xx, m->yx);
    return escala > 0 && isfinite(escala) && hypot(m->xy, m->yy) > 0;
}

void pintar_rango(ventana *v, cairo_t *cr, const capa *c, int desde, int hasta) {
    if (!c->texto || desde >= hasta) return;
    kv_cuad local[32], *cajas = local;
    int n = kv_texto_cajas(c->texto, desde, hasta, cajas, G_N_ELEMENTS(local));
    if (n > (int)G_N_ELEMENTS(local)) {
        n = MIN(n, 16384);
        cajas = g_new(kv_cuad, n);
        kv_texto_cajas(c->texto, desde, hasta, cajas, n);
    }
    for (int i = 0; i < n; i++) {
        const kv_cuad *q = cajas+i;
        cairo_move_to(cr, q->x[0], q->y[0]);
        for (int k = 1; k < 4; k++) cairo_line_to(cr, q->x[k], q->y[k]);
        cairo_close_path(cr);
    }
    if (v->doc->busqueda && v->actual.pagina == c->pagina &&
        v->actual.desde == desde && v->actual.hasta == hasta) {
        cairo_fill_preserve(cr);
        cairo_save(cr);
        cairo_set_source_rgb(cr, kv_tema_es_oscuro(v->doc->tema) ? 1. : .78, .35, .02);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_stroke(cr);
        cairo_restore(cr);
    } else cairo_fill(cr);
    if (cajas != local) g_free(cajas);
}

static void clip_adjunto(cairo_t *cr, kv_rect r) {
    double l = fmin(r.x1-r.x0, r.y1-r.y0);
    if (l <= 0) return;
    cairo_save(cr);
    cairo_translate(cr, .5*(r.x0+r.x1-l), .5*(r.y0+r.y1-l));
    cairo_scale(cr, l/24., l/24.);
    cairo_arc(cr, 12, 12, 11.5, 0, 2*G_PI);
    cairo_set_source_rgb(cr, .93, .96, 1.);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, .09, .3, .51);
    cairo_set_line_width(cr, 1.);
    cairo_stroke(cr);
    cairo_translate(cr, 12, 12);
    cairo_rotate(cr, G_PI/4);
    cairo_set_line_width(cr, 1.65);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, -4.5, -4);
    cairo_line_to(cr, -4.5, 3.5);
    cairo_arc_negative(cr, 0, 3.5, 4.5, G_PI, 0);
    cairo_line_to(cr, 4.5, -4.5);
    cairo_arc_negative(cr, 1.25, -4.5, 3.25, 0, -G_PI);
    cairo_line_to(cr, -2, 3);
    cairo_arc_negative(cr, 0, 3, 2, G_PI, 0);
    cairo_line_to(cr, 2, -4);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void notas_y_enlaces(ventana *v, cairo_t *cr, capa *c, double unidad) {
    cairo_set_line_width(cr, unidad);
    cairo_set_source_rgba(cr, .12, .43, .76, .52);
    for (int i = 0; i < c->n_enlaces; i++) {
        kv_rect r = enlace_de(c, i)->caja;
        if (r.y1-r.y0 > 40 || r.x1 <= r.x0) continue;
        cairo_move_to(cr, r.x0, r.y1);
        cairo_line_to(cr, r.x1, r.y1);
    }
    cairo_stroke(cr);
    const kv_nota *notas;
    int n = notas_pagina(v->doc, c, &notas);
    for (int i = 0; i < n; i++) {
        const kv_nota *nota = notas+i;
        kv_rect r = nota->caja;
        if (r.x1 <= r.x0 || r.y1 <= r.y0 || nota->clase != KV_NOTA_ICONO) continue;
        double l = fmin(r.x1-r.x0, r.y1-r.y0);
        int rgb = nota->color >= 0 ? nota->color : 0xffd85c;
        cairo_set_source_rgba(cr, ((rgb>>16)&255)/255., ((rgb>>8)&255)/255., (rgb&255)/255., .95);
        cairo_rectangle(cr, r.x0, r.y0, l, l);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, .35, .22, .04, .85);
        cairo_stroke(cr);
        for (int k = 1; k <= 3; k++) {
            cairo_move_to(cr, r.x0+.18*l, r.y0+k*.24*l);
            cairo_rel_line_to(cr, k == 3 ? .38*l : .64*l, 0);
        }
        cairo_stroke(cr);
    }
    for (int i = 0; i < c->n_adjuntos; i++) clip_adjunto(cr, c->adjuntos[i].caja);
}

static gboolean al_frenar(gpointer datos) {
    ventana *v = datos;
    v->recuperar_texto = 0;
    if (v->marco) gtk_widget_queue_draw(v->hoja);
    return G_SOURCE_REMOVE;
}

void solicitar_capas(ventana *v, cairo_t *cr, const kv_hoja *h, int n) {
    documento *d = v->doc;
    bool rapido = fabs(v->vy) >= 4.*v->alto;
    if (rapido && !v->recuperar_texto) v->recuperar_texto = g_timeout_add(110, al_frenar, v);
    cursor a, b;
    bool seleccion = limites_seleccion(v, &a, &b);
    int pagina = kv_vista_pagina(d->vista);
    for (int i = 0; i < n; i++) {
        int p = h[i].pagina;
        bool prioritaria = p == pagina || i < 6;
        capa *c = capa_de(d, p);
        if (!c) {
            if (!v->en_gesto && !rapido && prioritaria) pedir_capa(v, p);
            if (!d->apuntes && !v->notas.trazo && !v->notas.pos) continue;
        }
        if (c && prioritaria) c->uso = ++d->usos;
        cairo_save(cr);
        cairo_rectangle(cr, round(h[i].x), round(h[i].y), h[i].ancho, h[i].alto);
        cairo_clip(cr);
        cairo_matrix_t m;
        if (matriz_pagina(d->vista, p, &m)) {
            cairo_transform(cr, &m);
            double z = hypot(m.xx, m.yx);
            dibujar_apuntes(v, p, cr, v->escala/z);
            if (!c) {
                dibujar_sellos(d, p, cr);
                dibujar_posicion(v, p, cr, v->escala/z);
                cairo_restore(cr);
                continue;
            }
            if (!v->presentacion) notas_y_enlaces(v, cr, c, v->escala/z);
            if (c->n_campos) pintar_campos(cr, c, d, v->presentacion);
            dibujar_sellos(d, p, cr);
            cairo_set_operator(cr, kv_tema_es_oscuro(d->tema) ? CAIRO_OPERATOR_SCREEN : CAIRO_OPERATOR_MULTIPLY);
            cairo_set_line_width(cr, v->escala/z);
            if (c->texto && d->busqueda) resaltar_busqueda(v, cr, c);
            if (c->texto && seleccion && a.pagina <= p && p <= b.pagina) {
                cairo_set_source_rgba(cr, .19, .55, 1., .36);
                pintar_rango(v, cr, c, p == a.pagina ? a.posicion : 0,
                             p == b.pagina ? b.posicion : kv_texto_n(c->texto));
            }
            dibujar_posicion(v, p, cr, v->escala/z);
        }
        cairo_restore(cr);
    }
}

typedef struct punto {
    int p;
    float x, y;
    capa *c;
    const kv_enlace *enlace;
    const kv_nota *nota;
    const kv_campo *campo;
    const kv_adjunto *adjunto;
} punto;

static bool contiene(kv_rect r, float x, float y) {
    return r.x0 <= x && x < r.x1 && r.y0 <= y && y < r.y1;
}

static punto localizar(ventana *v, double x, double y, bool cerca) {
    punto u = {0};
    if (!v->doc) return u;
    bool dentro = kv_vista_a_pagina(v->doc->vista, x*v->escala, y*v->escala, &u.p, &u.x, &u.y);
    if (!dentro && !cerca) return u;
    u.c = capa_de(v->doc, u.p);
    if (!dentro || !u.c) return u;
    const kv_nota *notas;
    int n = notas_pagina(v->doc, u.c, &notas);
    /* Un sello que se acaba de colocar puede cubrir una casilla de firma.
     * El campo sigue disponible desde la lista de elementos (F8). */
    for (int i = n-1; i >= 0 && notas[i].id < 0; i--)
        if (notas[i].clase == KV_NOTA_SELLO && contiene(notas[i].caja, u.x, u.y)) {
            u.nota = notas+i;
            return u;
        }
    for (int i = u.c->n_campos-1; i >= 0; i--) {
        const kv_campo *k = u.c->campos+i;
        if (!contiene(k->caja, u.x, u.y)) continue;
        if (permite_firma_visible(v->doc, k)) {
            for (int j = n-1; j >= 0; j--)
                if (notas[j].clase == KV_NOTA_SELLO && contiene(notas[j].caja, u.x, u.y)) {
                    u.nota = notas+j;
                    return u;
                }
        }
        u.campo = k;
        return u;
    }
    for (int i = u.c->n_adjuntos-1; i >= 0; i--)
        if (contiene(u.c->adjuntos[i].caja, u.x, u.y)) { u.adjunto = u.c->adjuntos+i; return u; }
    float margen = 4.f*v->escala/(v->densidad*kv_vista_zoom_actual(v->doc->vista));
    for (int i = n-1; i >= 0; i--)
        if (sobre_nota(notas+i, u.x, u.y, margen)) { u.nota = notas+i; return u; }
    for (int i = u.c->n_enlaces-1; i >= 0; i--) {
        const kv_enlace *e = enlace_de(u.c, i);
        if (contiene(e->caja, u.x, u.y)) { u.enlace = e; return u; }
    }
    return u;
}

const char *clase_nota(const kv_nota *n) {
    switch (n->clase) {
    case KV_NOTA_RESALTADO: return T("Resaltado");
    case KV_NOTA_SUBRAYADO: return T("Subrayado");
    case KV_NOTA_TACHADO: return T("Tachado");
    case KV_NOTA_ICONO: return T("Nota");
    case KV_NOTA_TEXTO: return T("Texto");
    case KV_NOTA_TRAZO: return T("Trazo");
    case KV_NOTA_SELLO: return T("Sello");
    default: return T("Anotación");
    }
}

/* «Resaltado de Ana», y debajo el día del último cambio. */
char *titulo_nota(const kv_nota *n) {
    return n->autor && *n->autor ? g_strdup_printf(T("%s de %s"), clase_nota(n), n->autor) : g_strdup(clase_nota(n));
}

char *fecha_nota(const kv_nota *n) {
    /* Puede traer solo el día, o la hora sin decir de qué zona. */
    size_t largo = n->fecha ? strlen(n->fecha) : 0;
    if (largo < 10) return NULL;
    GTimeZone *aqui = g_time_zone_new_local();
    char *entera = largo == 10 ? g_strconcat(n->fecha, "T12:00:00", NULL) : g_strdup(n->fecha);
    GDateTime *t = g_date_time_new_from_iso8601(entera, aqui), *local = t ? g_date_time_to_timezone(t, aqui) : NULL;
    char *s = local ? g_date_time_format(local, T("%d/%m/%Y")) : NULL;
    if (local) g_date_time_unref(local);
    if (t) g_date_time_unref(t);
    g_time_zone_unref(aqui);
    g_free(entera);
    return s;
}

static void nota(ventana *v, const kv_nota *n, double x, double y) {
    GtkWidget *pop = gtk_popover_new(v->hoja);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 14);
    gtk_container_add(GTK_CONTAINER(pop), caja);
    char *titulo = titulo_nota(n), *dia = fecha_nota(n);
    GtkWidget *nombre = gtk_label_new(titulo);
    gtk_label_set_xalign(GTK_LABEL(nombre), 0);
    gtk_label_set_ellipsize(GTK_LABEL(nombre), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(nombre), 36);
    gtk_style_context_add_class(gtk_widget_get_style_context(nombre), "kv-seccion");
    gtk_container_add(GTK_CONTAINER(caja), nombre);
    if (dia) {
        GtkWidget *cuando = gtk_label_new(dia);
        gtk_label_set_xalign(GTK_LABEL(cuando), 0);
        dar_clase(cuando, "kv-suave");
        gtk_container_add(GTK_CONTAINER(caja), cuando);
    }
    g_free(titulo);
    g_free(dia);
    GtkWidget *texto = gtk_label_new(n->texto && *n->texto ? n->texto : T("Sin comentario"));
    gtk_label_set_selectable(GTK_LABEL(texto), TRUE);
    gtk_label_set_xalign(GTK_LABEL(texto), 0);
    gtk_label_set_line_wrap(GTK_LABEL(texto), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(texto), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(texto), 36);
    gtk_label_set_width_chars(GTK_LABEL(texto), 24);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 240);
    gtk_container_add(GTK_CONTAINER(scroll), texto);
    gtk_container_add(GTK_CONTAINER(caja), scroll);
    GdkRectangle r = {(int)x, (int)y, 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &r);
    g_signal_connect_swapped(pop, "closed", G_CALLBACK(gtk_widget_destroy), pop);
    gtk_widget_show_all(pop);
    gtk_popover_popup(GTK_POPOVER(pop));
    gtk_label_select_region(GTK_LABEL(texto), 0, 0);
}

static int posicion(const punto *u, float margen) {
    return u->c && u->c->texto ? kv_texto_en_punto(u->c->texto, u->x, u->y, margen) : -1;
}

static void cursor_hoja(ventana *v, GdkCursorType tipo) {
    GdkWindow *w = gtk_widget_get_window(v->hoja);
    if (!w || tipo == v->cursor_actual) return;
    v->cursor_actual = tipo;
    GdkCursor *c = tipo == GDK_LEFT_PTR ? NULL : gdk_cursor_new_for_display(gdk_window_get_display(w), tipo);
    gdk_window_set_cursor(w, c);
    g_clear_object(&c);
}

void parar_seleccion(ventana *v) {
    if (v->auto_scroll) gtk_widget_remove_tick_callback(v->hoja, v->auto_scroll);
    v->auto_scroll = 0;
    v->dedo.moviendo = v->dedo.palabra = false;
    v->seleccionando = v->pulsado = false;
}

bool quitar_seleccion(ventana *v) {
    parar_seleccion(v);
    ocultar_acciones(v);
    v->dedo.tiradores = false;
    if (!v->seleccion) return false;
    v->seleccion = false;
    if (v->marco) gtk_widget_queue_draw(v->hoja);
    return true;
}

bool cancelar_copia(ventana *v) {
    if (!v->copia_pendiente) return false;
    g_cancellable_cancel(v->copia_pendiente);
    g_clear_object(&v->copia_pendiente);
    return true;
}

void cerrar_interaccion(ventana *v) {
    quitar_seleccion(v);
    cancelar_copia(v);
    if (v->recuperar_texto) g_source_remove(v->recuperar_texto);
    v->recuperar_texto = 0;
    if (v->marco) cursor_hoja(v, GDK_LEFT_PTR);
}

void seleccionar_documento(ventana *v) {
    if (!v->doc) return;
    quitar_seleccion(v);
    v->seleccion = true;
    v->ancla = (cursor){0, 0};
    /* El núcleo recorta el límite al final del texto. No hay que extraer
     * la última página para seleccionar ahora las que están en pantalla. */
    v->extremo = (cursor){v->doc->paginas-1, G_MAXINT};
    gtk_widget_queue_draw(v->hoja);
}

void seleccionar_pagina(ventana *v) {
    if (!v->doc) return;
    int p = kv_vista_pagina(v->doc->vista);
    const capa *c = capa_de(v->doc, p);
    if (!c) { pedir_capa(v, p); aviso(v, T("Preparando el texto de la página…")); return; }
    if (!c->texto || !kv_texto_n(c->texto)) { aviso(v, T("Esta página no tiene texto seleccionable.")); return; }
    quitar_seleccion(v);
    v->seleccion = true;
    v->ancla = (cursor){p, 0};
    v->extremo = (cursor){p, kv_texto_n(c->texto)};
    gtk_widget_queue_draw(v->hoja);
}

bool encuadrar_bloque(ventana *v, double x, double y) {
    punto u = localizar(v, x, y, false);
    kv_rect r;
    if (!u.c || !u.c->texto || !kv_texto_bloque(u.c->texto, u.x, u.y, &r)) return false;
    kv_vista_encuadrar(v->doc->vista, u.p, r, x*v->escala, y*v->escala);
    return true;
}

static bool seleccionar_palabra(ventana *v, punto u, bool linea) {
    if (!u.c || !u.c->texto) return false;
    int i = kv_texto_car_en_punto(u.c->texto, u.x, u.y, 3);
    if (i < 0) return false;
    int a, b;
    if (linea) kv_texto_linea(u.c->texto, i, &a, &b);
    else kv_texto_palabra(u.c->texto, i, &a, &b);
    v->ancla = (cursor){u.p, a};
    v->extremo = (cursor){u.p, b};
    v->seleccion = true;
    gtk_widget_queue_draw(v->hoja);
    return true;
}

void mantener_pulsado(ventana *v, double x, double y) {
    quitar_seleccion(v);
    punto u = localizar(v, x, y, false);
    if (coger_nota(v, u.p, u.nota, x, y, true)) return;
    if (!seleccionar_palabra(v, u, false)) return;
    v->dedo.inicio = v->ancla;
    v->dedo.fin = v->extremo;
    v->dedo.tiradores = v->dedo.moviendo = v->dedo.palabra = true;
    v->seleccionando = true;
    v->toque_x = x;
    v->toque_y = y;
}

bool tocar_seleccion(ventana *v, double x, double y) {
    cursor a, b;
    if (!v->dedo.tiradores || !limites_seleccion(v, &a, &b)) return false;
    punto u = localizar(v, x, y, false);
    int i = u.c && u.c->texto ? kv_texto_car_en_punto(u.c->texto, u.x, u.y, 3) : -1;
    cursor pos = {u.p, i};
    if (i < 0 || comparar(pos, a) < 0 || comparar(pos, b) >= 0) return false;
    mostrar_acciones(v);
    return true;
}

bool clic_texto(ventana *v, GdkEventButton *e) {
    if (e->button == 3 && v->seleccion) { menu_seleccion(v, (GdkEvent *)e); return true; }
    if (e->button != 1) return false;
    parar_seleccion(v);
    ocultar_acciones(v);
    v->dedo.tiradores = false;
    punto u = localizar(v, e->x, e->y, false);
    if (e->type == GDK_2BUTTON_PRESS || e->type == GDK_3BUTTON_PRESS) {
        bool ok = seleccionar_palabra(v, u, e->type == GDK_3BUTTON_PRESS);
        v->palabra_elegida = ok && !v->notas.activo;
        if (ok) aplicar_util(v);
        return ok;
    }
    bool ampliar = (e->state & GDK_SHIFT_MASK) && v->seleccion;
    if (!ampliar) quitar_seleccion(v);
    if (!ampliar && !v->notas.activo && (u.enlace || u.nota || u.campo || u.adjunto)) {
        if (coger_nota(v, u.p, u.nota, e->x, e->y, false)) return true;
        v->pulsado = true;
        v->pulsado_x = e->x;
        v->pulsado_y = e->y;
        return true;
    }
    int i = posicion(&u, ampliar ? -1 : 4);
    if (i < 0) return false;
    v->extremo = (cursor){u.p, i};
    if (!ampliar) v->ancla = v->extremo;
    v->seleccionando = v->seleccion = true;
    gtk_widget_queue_draw(v->hoja);
    return true;
}

static void extender(ventana *v, double x, double y) {
    punto u = localizar(v, x, y, true);
    int i = posicion(&u, -1);
    cursor b = {u.p, i};
    if (i < 0) return;
    if (v->dedo.palabra) {
        /* Al arrastrar desde una palabra se conserva entera, también al
         * cambiar de sentido. Los tiradores sí se ajustan por carácter. */
        bool antes = comparar(b, v->dedo.inicio) < 0;
        v->ancla = antes ? v->dedo.fin : v->dedo.inicio;
        if (!antes && comparar(b, v->dedo.fin) < 0) b = v->dedo.fin;
    }
    if (!comparar(v->extremo, b) || (v->dedo.moviendo && !comparar(v->ancla, b))) return;
    v->extremo = b;
    gtk_widget_queue_draw(v->hoja);
}

static double fuera(ventana *v, double pos, int limite) {
    /* En una pantalla táctil no siempre se puede salir de la ventana.
     * Reservar una franja interior para seguir seleccionando al borde. */
    double margen = v->dedo.moviendo || v->notas.seleccion_tactil ? MIN(26.*v->escala, limite*.25) : 0.;
    return pos < margen ? pos-margen : pos > limite-margen ? pos-limite+margen : 0.;
}

static gboolean al_borde(GtkWidget *w, GdkFrameClock *reloj, ventana *v) {
    (void)w; (void)reloj;
    double x = v->puntero_x, y = v->puntero_y;
    double dx = fuera(v, x*v->escala, v->ancho), dy = fuera(v, y*v->escala, v->alto);
    if (!v->seleccionando || (!dx && !dy)) {
        v->auto_scroll = 0;
        return G_SOURCE_REMOVE;
    }
    desplazar(v, CLAMP(.25*dx,-40.,40.), CLAMP(.25*dy,-40.,40.), false);
    extender(v, x, y);
    return G_SOURCE_CONTINUE;
}

bool mover_texto(ventana *v, GdkEventMotion *e) {
    if (arrastrar_nota(v, e->x, e->y, false)) {
        cursor_hoja(v, GDK_FLEUR);
        return true;
    }
    if (v->seleccionando) {
        v->puntero_x = e->x;
        v->puntero_y = e->y;
        extender(v, e->x, e->y);
        if (!v->auto_scroll && (fuera(v, e->x*v->escala, v->ancho) || fuera(v, e->y*v->escala, v->alto)))
            v->auto_scroll = gtk_widget_add_tick_callback(v->hoja, (GtkTickCallback)al_borde, v, NULL);
        return true;
    }
    punto u = localizar(v, e->x, e->y, false);
    GdkCursorType tipo = GDK_LEFT_PTR;
    if (colocando(v)) tipo = GDK_FLEUR;
    else if (v->notas.activo >= KV_NOTA_ICONO) tipo = GDK_CROSSHAIR;
    else if (v->notas.activo) tipo = GDK_XTERM;
    else if (v->mano) tipo = GDK_HAND1;
    else if (u.enlace || u.campo || u.nota || u.adjunto) tipo = GDK_HAND2;
    else if (posicion(&u, 2) >= 0) tipo = GDK_XTERM;
    cursor_hoja(v, tipo);
    return false;
}

bool soltar_texto(ventana *v, GdkEventButton *e) {
    if (e->button != 1) return false;
    if (arrastrar_nota(v, e->x, e->y, true)) return true;
    if (v->seleccionando) {
        extender(v, e->x, e->y);
        parar_seleccion(v);
        if (v->notas.activo) aplicar_util(v);
        else mostrar_acciones(v);
        return true;
    }
    if (v->palabra_elegida) {
        v->palabra_elegida = false;
        mostrar_acciones(v);
        return true;
    }
    if (!v->pulsado) return false;
    parar_seleccion(v);
    if (hypot(v->pulsado_x-e->x, v->pulsado_y-e->y) > 5) return true;
    abrir_elemento(v, e->x, e->y);
    return true;
}

bool abrir_elemento(ventana *v, double x, double y) {
    punto u = localizar(v, x, y, false);
    if (u.enlace) abrir_destino(v, &u.enlace->destino, u.enlace->uri);
    else if (u.nota && u.nota->id && v->doc->guardable == KV_OK) editar_nota(v, u.p, u.nota);
    else if (u.nota) nota(v, u.nota, x, y);
    else if (u.campo) editar_campo(v, u.c, u.campo);
    else if (u.adjunto) proponer_adjunto(v, u.adjunto);
    else return false;
    return true;
}

/* Una selección de varias páginas puede incluir páginas ya expulsadas.
 * Recuperar y componer el texto fuera del hilo de la interfaz. */
typedef struct copia {
    cursor a, b;
    char *texto;
    bool grande;
    GCancellable *cancelar;
} copia;

static void obtener_copia(documento *d, gpointer datos) {
    copia *e = datos;
    GString *s = g_string_new(NULL);
    for (int p = e->a.pagina; p <= e->b.pagina; p++) {
        if (g_cancellable_is_cancelled(e->cancelar)) { g_string_free(s, TRUE); return; }
        const kv_texto *t = kv_doc_texto(d->pdf, p);
        if (!t) { g_string_free(s, TRUE); return; }
        char *texto = kv_texto_utf8(t, p == e->a.pagina ? e->a.posicion : 0,
                                    p == e->b.pagina ? e->b.posicion : kv_texto_n(t));
        kv_texto_soltar(t);
        if (!texto) { g_string_free(s, TRUE); return; }
        if (s->len + strlen(texto) > 64*MIB) {
            free(texto);
            g_string_free(s, TRUE);
            e->grande = true;
            return;
        }
        if (*texto) {
            if (s->len && s->str[s->len-1] != '\n') g_string_append_c(s, '\n');
            g_string_append(s, texto);
        }
        free(texto);
    }
    e->texto = g_string_free(s, FALSE);
}

static void al_copiar(ventana *v, documento *d, gpointer datos) {
    (void)d;
    copia *e = datos;
    if (e->cancelar != v->copia_pendiente) return;
    g_clear_object(&v->copia_pendiente);
    if (e->grande) { aviso(v, T("La selección supera 64 MiB. Copia una sección más corta.")); return; }
    if (!e->texto || !*e->texto) { aviso(v, T("No se pudo copiar el texto.")); return; }
    GtkClipboard *portapapeles = gtk_widget_get_clipboard(v->hoja, GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(portapapeles, e->texto, -1);
    gtk_clipboard_set_can_store(portapapeles, NULL, 0);
    anunciar(v->hoja, T("Copiado"));
}

/* Busca en todo el documento lo que se ha seleccionado; de una selección larga, su comienzo. */
void buscar_seleccion(ventana *v) {
    cursor a, b;
    if (!v->doc || !limites_seleccion(v, &a, &b)) return;
    capa *c = capa_de(v->doc, a.pagina);
    if (!c || !c->texto) return;
    int hasta = a.pagina == b.pagina ? b.posicion : kv_texto_n(c->texto);
    char *s = kv_texto_utf8(c->texto, a.posicion, MIN(hasta, a.posicion+200));
    if (!s) return;
    char *limpio = g_strstrip(g_strdelimit(g_strdup(s), "\r\n\t", ' '));
    free(s);
    if (*limpio) {
        iniciar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), limpio);
        gtk_editable_set_position(GTK_EDITABLE(v->consulta), -1);
    }
    g_free(limpio);
}

static void liberar_copia(gpointer datos) {
    copia *e = datos;
    g_object_unref(e->cancelar);
    g_free(e->texto);
    g_free(e);
}

void copiar_seleccion(ventana *v) {
    cursor a, b;
    if (!v->doc || !limites_seleccion(v, &a, &b)) return;
    copia *e = g_new0(copia, 1);
    cancelar_copia(v);
    v->copia_pendiente = g_cancellable_new();
    e->cancelar = g_object_ref(v->copia_pendiente);
    e->a = a;
    e->b = b;
    tarea(v, v->doc, e, obtener_copia, al_copiar, liberar_copia);
}

static gboolean ayuda(GtkWidget *w, gint x, gint y, gboolean teclado, GtkTooltip *tip, ventana *v) {
    (void)w;
    if (teclado || !v->doc || v->seleccionando || v->arrastre || v->presentacion ||
        v->notas.editor || v->notas.activo || v->notas.pos) return FALSE;
    punto u = localizar(v, x, y, false);
    if (u.enlace && u.enlace->uri) gtk_tooltip_set_text(tip, u.enlace->uri);
    else if (u.enlace) {
        char texto[72];
        g_snprintf(texto, sizeof(texto), T("Ir a la página %d"), u.enlace->destino.pagina+1);
        gtk_tooltip_set_text(tip, texto);
    } else if (u.adjunto) {
        char *texto = g_strdup_printf(T("Guardar adjunto «%s»"), u.adjunto->nombre);
        gtk_tooltip_set_text(tip, texto);
        g_free(texto);
    } else if (u.nota && u.nota->texto) {
        char *texto = g_utf8_substring(u.nota->texto, 0, MIN(180, g_utf8_strlen(u.nota->texto, -1)));
        gtk_tooltip_set_text(tip, texto);
        g_free(texto);
    } else if (u.campo && permite_firma_visible(v->doc, u.campo))
        gtk_tooltip_set_text(tip, T("Dibujar una firma como imagen"));
    else if (u.campo) gtk_tooltip_set_text(tip, u.campo->rotulo ? u.campo->rotulo : u.campo->nombre);
    else return FALSE;
    return TRUE;
}

void instalar_interaccion(ventana *v) {
    v->cursor_actual = GDK_LEFT_PTR;
    gtk_widget_set_has_tooltip(v->hoja, TRUE);
    g_signal_connect(v->hoja, "query-tooltip", G_CALLBACK(ayuda), v);
}
