/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las coordenadas de la vista son píxeles físicos. Solo el límite con GTK
 * convierte a unidades lógicas, también en HiDPI y en el zoom del puntero. */
#include "lector.h"
#include <math.h>
#include <sys/resource.h>

static void *reservar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    (void)ctx;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        return NULL;
    }
    cairo_surface_flush(s);
    *px = cairo_image_surface_get_data(s);
    *paso = (size_t)cairo_image_surface_get_stride(s);
    return s;
}

static void terminar(void *ctx, void *tx) { (void)ctx; cairo_surface_mark_dirty(tx); }
static void soltar(void *ctx, void *tx) { (void)ctx; cairo_surface_destroy(tx); }

kv_plataforma plataforma_cairo(avisador *avisos) {
    return (kv_plataforma){ avisos, reservar, terminar, soltar, avisar_interfaz, KV_BGRA, true };
}

static void dibujar_pieza(cairo_t *cr, const kv_pieza *p) {
    cairo_surface_t *tx = p->textura;
    double w = cairo_image_surface_get_width(tx), h = cairo_image_surface_get_height(tx);
    double x = p->x, y = p->y;
    if (p->nitida) { x = round(x); y = round(y); }
    cairo_save(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    cairo_rectangle(cr, x, y, p->w, p->h);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    if (!p->nitida) cairo_scale(cr, p->w / (w * (p->u1-p->u0)), p->h / (h * (p->v1-p->v0)));
    cairo_set_source_surface(cr, tx, -round(p->u0*w), -round(p->v0*h));
    cairo_pattern_set_filter(cairo_get_source(cr), p->nitida ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_BILINEAR);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_restore(cr);
}

void color_papel(cairo_t *cr, kv_tema tema) {
    GdkRGBA papel_rgb = color_gdk(kv_tema_color(tema, 0xffffff));
    gdk_cairo_set_source_rgba(cr, &papel_rgb);
}

static void papel(cairo_t *cr, const kv_hoja *a, kv_tema tema, int escala) {
    double x = round(a->x), y = round(a->y);
    cairo_set_source_rgba(cr, 0, 0, 0, .05);
    for (int k = 3; k >= 1; k--) {
        double borde = k * escala;
        cairo_rectangle(cr, x-borde, y-borde+escala, a->ancho+2*borde, a->alto+2*borde);
        cairo_fill(cr);
    }
    color_papel(cr, tema);
    cairo_rectangle(cr, x, y, a->ancho, a->alto);
    cairo_fill(cr);
}

static void primera_pieza(ventana *v) {
    v->primera_pintura = false;
    if (!medir()) return;
    gint64 ahora = g_get_monotonic_time();
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    g_print("primera_pieza_ms=%.3f apertura_ms=%.3f rss_pico_kib=%ld\n",
            (ahora-inicio_programa())/1000., (ahora-v->t_apertura)/1000., ru.ru_maxrss);
}

void unir_visible(cairo_region_t *region, double x, double y, double w, double h, const kv_fotograma *f) {
    int a = (int)round(CLAMP(x, 0, f->ventana_w)), c = (int)round(CLAMP(x+w, 0, f->ventana_w));
    int z = (int)round(CLAMP(y, 0, f->ventana_h)), d = (int)round(CLAMP(y+h, 0, f->ventana_h));
    if (c <= a || d <= z) return;
    cairo_rectangle_int_t rect = {a, z, c-a, d-z};
    cairo_region_union_rectangle(region, &rect);
}

/* La primera tesela no basta. Al cambiar una anotación en la página
 * izquierda, por ejemplo, también debe seguir viéndose la derecha. Una
 * vista rápida tampoco: lo que se cambiaría ya está nítido. */
bool cubre_vista(const kv_fotograma *f, const kv_pieza *p, int n) {
    cairo_region_t *vista = cairo_region_create(), *listo = cairo_region_create();
    for (int i = 0; i < f->n_visibles; i++) {
        const kv_hoja *a = &f->hojas[i];
        unir_visible(vista, a->x, a->y, a->ancho, a->alto, f);
    }
    for (int i = 0; i < n; i++) if (p[i].nitida) unir_visible(listo, p[i].x, p[i].y, p[i].w, p[i].h, f);
    cairo_region_subtract(vista, listo);
    bool cubierto = cairo_region_is_empty(vista);
    cairo_region_destroy(vista);
    cairo_region_destroy(listo);
    return cubierto;
}

static gboolean decir_falta(gpointer datos) {
    ventana *v = datos;
    v->falta_id = 0;
    if (v->doc && v->doc->letras_dichas && !v->falta_memoria)
        aviso(v, T("Este documento no lleva dentro sus letras chinas, japonesas o coreanas, y en este equipo no hay ninguna fuente que las tenga. Instala una, como Noto Sans CJK."));
    else aviso(v, T("A esta página le falta contenido: no hay memoria suficiente."));
    v->falta_memoria = false;
    return G_SOURCE_REMOVE;
}

static gboolean pintar(GtkWidget *w, cairo_t *cr, ventana *v) {
    documento *d = v->doc;
    if (!d || v->ancho < 1 || v->alto < 1) return FALSE;
    kv_hoja hojas[64];
    kv_pieza piezas[256];
    if (!v->inercia && !v->arrastre && g_get_monotonic_time() - v->t_rueda > 90000) v->vy = 0;
    int visibles = 0;
    int n = kv_vista_fotograma(d->vista, v->en_gesto ? 0 : v->alto * 1.5, v->vy,
                               hojas, G_N_ELEMENTS(hojas), &visibles);
    kv_fotograma f = { .hojas = hojas, .n = n, .n_visibles = visibles, .ventana_w = v->ancho,
        .ventana_h = v->alto, .giro = kv_vista_giro_actual(d->vista), .tema = d->tema,
        .velocidad = v->vy, .en_gesto = v->en_gesto };
    int cantidad = d->relevo ? piezas_relevo(v, &f, piezas, G_N_ELEMENTS(piezas)) : -1;
    if (cantidad < 0) cantidad = kv_teselas_fotograma(d->teselas, &f, piezas, G_N_ELEMENTS(piezas));
    bool memoria = kv_teselas_avisar(d->teselas), letras = !d->letras_dichas && kv_doc_sin_letra(d->pdf);
    if (memoria) v->falta_memoria = true;
    if (letras) d->letras_dichas = true;
    if ((memoria || letras) && !v->falta_id) v->falta_id = g_idle_add(decir_falta, v); /* no se cambia la ventana a medio pintar */
    cairo_save(cr);
    cairo_scale(cr, 1./v->escala, 1./v->escala);
    GdkRGBA fondo;
    bool oscuro = gtk_style_context_lookup_color(gtk_widget_get_style_context(w), "theme_bg_color", &fondo) &&
                  fondo.red+fondo.green+fondo.blue < 1.5;
    const GdkRGBA *mesa = color_kv(v, "mesa");
    if (v->presentacion) cairo_set_source_rgb(cr, 0, 0, 0);
    else if (mesa) gdk_cairo_set_source_rgba(cr, mesa);
    else if (oscuro) cairo_set_source_rgb(cr, .045, .045, .055);
    else cairo_set_source_rgb(cr, .835, .843, .871);
    cairo_paint(cr);
    for (int i = 0; i < visibles; i++) papel(cr, hojas+i, d->tema, v->escala);
    for (int i = 0; i < cantidad; i++) dibujar_pieza(cr, piezas+i);
    solicitar_capas(v, cr, hojas, visibles);
    cairo_restore(cr);
    if (v->dedo.tiradores) pintar_tiradores(v, cr);
    if (!v->presentacion && gtk_widget_has_visible_focus(w))
        gtk_render_focus(gtk_widget_get_style_context(w), cr, 2, 2,
                         MAX(1, gtk_widget_get_allocated_width(w)-4), MAX(1, gtk_widget_get_allocated_height(w)-4));
    if (cantidad && v->primera_pintura) {
        primera_pieza(v);
        consultar_rasgos(v);
    }
    return TRUE;
}

static void cambiar_barra(GtkAdjustment *ajuste, ventana *v) {
    if (v->actualizando || !v->doc) return;
    v->mostrar_resultado = false;
    if (ajuste == v->y) {
        double y;
        kv_vista_posicion(v->doc->vista, NULL, &y, NULL, NULL);
        velocidad_rueda(v, gtk_adjustment_get_value(v->y) - y);
    }
    kv_vista_poner(v->doc->vista, gtk_adjustment_get_value(v->x), gtk_adjustment_get_value(v->y));
    actualizar(v);
    if (ajuste == v->y) mostrar_burbuja(v);
}

static gboolean mostrar_barras(gpointer datos);

static void dimensionar(GtkWidget *w, GtkAllocation *rect, ventana *v) {
    int escala = gtk_widget_get_scale_factor(w);
    int ancho = rect->width * escala, alto = rect->height * escala;
    double dpi = gdk_screen_get_resolution(gtk_widget_get_screen(w));
    if (!(dpi > 0. && dpi <= 768.)) dpi = 96.;
    float densidad = (float)(escala*dpi/72.);
    if (v->ancho == ancho && v->alto == alto && v->escala == escala && v->densidad == densidad) return;
    if (v->ancho != ancho && v->doc && !v->ajustar_barras) v->ajustar_barras = g_idle_add(mostrar_barras, v);
    v->ancho = ancho;
    v->alto = alto;
    v->escala = escala;
    v->densidad = densidad;
    if (v->doc) {
        kv_vista_ventana(v->doc->vista, ancho, alto, densidad);
        aplicar_disposicion(v, false);
        actualizar(v);
    }
}

static void cambiar_escala(GtkWidget *w, GParamSpec *propiedad, ventana *v) {
    (void)propiedad;
    GtkAllocation rect;
    gtk_widget_get_allocation(w, &rect);
    dimensionar(w, &rect, v);
}

void instalar_lienzo(ventana *v) {
    /* Al ajustar al ancho, restar la barra vertical puede hacer que una
     * página antes alta quepa entera. Mantener fijo el tamaño del lienzo. */
    GtkWidget *superpuesto = gtk_overlay_new();
    v->hoja = gtk_drawing_area_new();
    gtk_widget_set_can_focus(v->hoja, TRUE);
    gtk_widget_set_hexpand(v->hoja, TRUE);
    gtk_widget_set_vexpand(v->hoja, TRUE);
    nombre_accesible(v->hoja, T("Documento"));
    atk_object_set_role(gtk_widget_get_accessible(v->hoja), ATK_ROLE_DOCUMENT_FRAME);
    v->x = gtk_adjustment_new(0, 0, 1, 10, 100, 1);
    v->y = gtk_adjustment_new(0, 0, 1, 10, 100, 1);
    v->horizontal = gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL, v->x);
    v->vertical = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, v->y);
    gtk_widget_set_no_show_all(v->horizontal, TRUE);
    gtk_widget_set_no_show_all(v->vertical, TRUE);
    gtk_container_add(GTK_CONTAINER(superpuesto), v->hoja);
    gtk_widget_set_halign(v->vertical, GTK_ALIGN_END);
    gtk_widget_set_valign(v->horizontal, GTK_ALIGN_END);
    gtk_overlay_add_overlay(GTK_OVERLAY(superpuesto), v->vertical);
    gtk_overlay_add_overlay(GTK_OVERLAY(superpuesto), v->horizontal);
    instalar_flotante(v, GTK_OVERLAY(superpuesto));
    instalar_panel(v, superpuesto);
    g_signal_connect(v->x, "value-changed", G_CALLBACK(cambiar_barra), v);
    g_signal_connect(v->y, "value-changed", G_CALLBACK(cambiar_barra), v);
    g_signal_connect(v->hoja, "draw", G_CALLBACK(pintar), v);
    g_signal_connect(v->hoja, "size-allocate", G_CALLBACK(dimensionar), v);
    g_signal_connect(v->hoja, "notify::scale-factor", G_CALLBACK(cambiar_escala), v);
    g_signal_connect_object(gtk_widget_get_screen(v->hoja), "notify::resolution", G_CALLBACK(gtk_widget_queue_resize),
                            v->hoja, G_CONNECT_SWAPPED);
}

static void configurar_barra(GtkAdjustment *ajuste, double x, double ancho, int ventana_px, ventana *v) {
    gtk_adjustment_configure(ajuste, x, 0, MAX(ancho, ventana_px),
                             40 * v->escala, ventana_px * .9, ventana_px);
}

/* La visibilidad puede cambiar al redimensionar. No modificar la jerarquía
 * durante size-allocate y no añadir trabajo a los cuadros de desplazamiento. */
static gboolean mostrar_barras(gpointer datos) {
    ventana *v = datos;
    v->ajustar_barras = 0;
    if (!v->doc) return G_SOURCE_REMOVE;
    encajar_flotante(v);
    bool h = !v->presentacion && gtk_adjustment_get_upper(v->x) > v->ancho + 1.;
    bool b = !v->presentacion && gtk_adjustment_get_upper(v->y) > v->alto + 1.;
    gtk_widget_set_visible(v->vertical, b);
    gtk_widget_set_visible(v->horizontal, h);
    int esquina = 0;
    if (h && b) gtk_widget_get_preferred_width(v->vertical, &esquina, NULL);
    gtk_widget_set_margin_end(v->horizontal, esquina);
    return G_SOURCE_REMOVE;
}

void actualizar(ventana *v) {
    if (!v->doc || v->actualizando) return;
    v->actualizando = true;
    if (v->dedo.acciones) ocultar_acciones(v);
    documento *d = v->doc;
    double x, y, w, h;
    kv_vista_posicion(d->vista, &x, &y, &w, &h);
    configurar_barra(v->x, x, w, v->ancho, v);
    configurar_barra(v->y, y, h, v->alto, v);
    if (!v->ajustar_barras &&
        (gtk_widget_get_visible(v->horizontal) != (!v->presentacion && w > v->ancho+1.) ||
         gtk_widget_get_visible(v->vertical) != (!v->presentacion && h > v->alto+1.)))
        v->ajustar_barras = g_idle_add(mostrar_barras, v);
    int pagina = kv_vista_pagina(d->vista);
    char texto[128];
    if (pagina != v->pagina_anterior) {
        /* Como en el teléfono: «3 / 12» o, si el documento las llama de otra forma, «iv · 4 / 12». */
        char *nombre = nombre_pagina(d, pagina);
        g_snprintf(texto, sizeof(texto), "%d", pagina + 1);
        bool distinto = strcmp(nombre, texto) != 0;
        if (distinto) g_snprintf(texto, sizeof(texto), "· %d / %d", pagina + 1, d->paginas);
        else g_snprintf(texto, sizeof(texto), "/ %d", d->paginas);
        gtk_label_set_text(GTK_LABEL(v->total), texto);
        char *junto = g_strdup_printf("%s %s", nombre, texto);
        gtk_label_set_text(GTK_LABEL(v->etiqueta), junto);
        g_free(junto);
        int cifras = (int)CLAMP(g_utf8_strlen(nombre, -1)+1, d->paginas > 999 ? 5 : 3, 8);
        gtk_entry_set_width_chars(GTK_ENTRY(v->pagina), cifras);
        gtk_entry_set_max_width_chars(GTK_ENTRY(v->pagina), cifras);
        if (!gtk_widget_has_focus(v->pagina)) gtk_entry_set_text(GTK_ENTRY(v->pagina), nombre);
        g_free(nombre);
        g_snprintf(texto, sizeof(texto), T("Página %d de %d"), pagina + 1, d->paginas);
        nombre_accesible(v->hoja, texto);
        if (v->pagina_anterior < 0 && !v->ajustar_barras) v->ajustar_barras = g_idle_add(mostrar_barras, v);
        v->pagina_anterior = pagina;
        actualizar_panel(v, true);
        estado_marcador(v);
    }
    prever_apunte(v);
    g_snprintf(texto, sizeof(texto), T("%.0f %%"), kv_vista_zoom_actual(d->vista) * 100.);
    if (g_strcmp0(gtk_label_get_text(GTK_LABEL(v->zoom)), texto))
        gtk_label_set_text(GTK_LABEL(v->zoom), texto);
    v->actualizando = false;
    gtk_widget_queue_draw(v->hoja);
}

void ajustar(ventana *v, kv_ajuste a) {
    if (!v->doc) return;
    kv_vista_ajustar(v->doc->vista, a);
    actualizar(v);
}

void ir_a(ventana *v, int pagina) {
    if (!v->doc) return;
    v->mostrar_resultado = false;
    detener_gestos(v);
    int anterior = kv_vista_pagina(v->doc->vista);
    kv_vista_ir_pagina(v->doc->vista, CLAMP(pagina, 0, v->doc->paginas-1));
    actualizar(v);
    if (!v->lector && anterior != v->pagina_anterior &&
        (gtk_widget_has_focus(v->hoja) || gtk_widget_has_focus(v->miniaturas)))
        anunciar(v->hoja, atk_object_get_name(gtk_widget_get_accessible(v->hoja)));
}

void paso(ventana *v, int n) {
    if (!v->doc) return;
    documento *d = v->doc;
    int actual = kv_vista_pagina(d->vista);
    int saltar = d->columnas == 2 && (!d->portada || actual != 0) ? 2 : 1;
    ir_a(v, actual + n * saltar);
}

void desplazar(ventana *v, double dx, double dy, bool pasar) {
    if (!v->doc) return;
    if (dx || dy) v->mostrar_resultado = false;
    documento *d = v->doc;
    double ry = 0;
    kv_vista_desplazar(d->vista, dx, dy, NULL, &ry);
    if (pasar && d->modo == KV_PAGINA && fabs(ry) > .5 && fabs(ry-dy) < .5) {
        int p = kv_vista_pagina(d->vista);
        paso(v, dy > 0 ? 1 : -1);
        if (dy < 0 && p != kv_vista_pagina(d->vista)) {
            /* Desplazar se limita a la fila actual. Poner con el alto del
             * documento cambiaría a la última fila en vez de a la anterior. */
            double alto;
            kv_vista_posicion(d->vista, NULL, NULL, NULL, &alto);
            kv_vista_desplazar(d->vista, 0, alto, NULL, NULL);
        }
    }
    actualizar(v);
}
