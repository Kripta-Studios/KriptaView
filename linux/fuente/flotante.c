/* SPDX-License-Identifier: AGPL-3.0-only */
/* La barra de abajo: páginas, por dónde se va, ajustes de lectura y tamaño. Al desplazarse se aparta y queda una etiqueta
 * con la página; vuelve al mover el ratón, al tocar la página o al pedirla con el teclado. Encima, «Volver a la página» un
 * rato después de cada salto. */
#include "lector.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ==================== Etiquetas de página ==================== */

typedef struct etiquetas { char **lista; } etiquetas;

static void leer_etiquetas(documento *d, gpointer datos) {
    char **s = g_new0(char *, (gsize)d->paginas+1);
    bool distintas = false;
    for (int i = 0; i < d->paginas; i++) {
        char *e = kv_doc_etiqueta(d->pdf, i), numero[16];
        g_snprintf(numero, sizeof(numero), "%d", i+1);
        if (!e && !i) break;
        s[i] = e && *e && g_utf8_validate(e, -1, NULL) ? g_strdup(e) : g_strdup(numero);
        distintas |= strcmp(s[i], numero) != 0;
        free(e);
    }
    if (distintas) ((etiquetas *)datos)->lista = s;
    else g_strfreev(s);
}

static void poner_etiquetas(ventana *v, documento *d, gpointer datos) {
    g_strfreev(d->etiquetas);
    d->etiquetas = g_steal_pointer(&((etiquetas *)datos)->lista);
    if (!d->etiquetas) return;
    v->pagina_anterior = -1;
    actualizar(v);
    renombrar_paginas(v);
}

static void soltar_etiquetas(gpointer datos) {
    g_strfreev(((etiquetas *)datos)->lista);
    g_free(datos);
}

void pedir_etiquetas(ventana *v) {
    tarea_previa(v, v->doc, g_new0(etiquetas, 1), leer_etiquetas, poner_etiquetas, soltar_etiquetas);
}

/* «iv» o «4»: como llama el documento a esa página. */
char *nombre_pagina(const documento *d, int p) {
    if (d->etiquetas && p >= 0 && p < d->paginas) return g_strdup(d->etiquetas[p]);
    return g_strdup_printf("%d", p+1);
}

/* Un número o la etiqueta de la página, sin distinguir mayúsculas. -1 si no hay ninguna así. */
int pagina_pedida(const documento *d, const char *s) {
    char *limpio = g_strstrip(g_strdup(s)), *plano = g_utf8_casefold(limpio, -1);
    int p = -1;
    for (int i = 0; d->etiquetas && i < d->paginas && p < 0; i++) {
        char *e = g_utf8_casefold(d->etiquetas[i], -1);
        if (!strcmp(e, plano)) p = i;
        g_free(e);
    }
    if (p < 0) {
        char *fin;
        gint64 n = g_ascii_strtoll(limpio, &fin, 10);
        if (*limpio && !*fin && n >= 1 && n <= d->paginas) p = (int)n-1;
    }
    g_free(plano);
    g_free(limpio);
    return p;
}

/* ==================== Aparecer y apartarse ==================== */

static bool ocupada(ventana *v) {
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
    if (foco && gtk_widget_is_ancestor(foco, v->flotante)) return true;
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(v->boton_zoom));
}

void estado_flotante(ventana *v) {
    if (!v->marco || !v->flotante) return;
    bool abajo = gtk_widget_get_visible(v->notas.barra) && gtk_widget_get_valign(v->notas.barra) == GTK_ALIGN_END;
    bool buscando = gtk_widget_get_visible(v->buscar) && gtk_widget_get_valign(v->buscar) == GTK_ALIGN_END;
    bool hueco = v->doc && !v->presentacion && !abajo && !buscando;
    bool barra = hueco && !v->flotante_oculta;
    if (gtk_revealer_get_reveal_child(GTK_REVEALER(v->flotante)) != barra) {
        if (barra) gtk_widget_show(v->flotante);
        gtk_revealer_set_reveal_child(GTK_REVEALER(v->flotante), barra);
    }
    gtk_widget_set_visible(v->etiqueta, hueco && !barra);
}

/* Con poco sitio, como al abrir el panel en una ventana estrecha, se queda con lo que quepa. Lo primero, el botón del panel. */
void encajar_flotante(ventana *v) {
    static const int desde[] = {8, 4, 3, 1}; /* sin escala, sin ajustes y sin número de página */
    int sitio = v->ancho/MAX(1, v->escala)-16, natural = 0;
    GList *partes = gtk_container_get_children(GTK_CONTAINER(v->herramientas));
    bool completa = true, pasos = v->doc && v->doc->modo == KV_PAGINA;
    for (int i = 0; i < 2; i++) {
        partes = g_list_remove(partes, v->pasos[i]);
        gtk_widget_set_visible(v->pasos[i], pasos);
    }
    for (GList *l = partes; l; l = l->next) completa &= gtk_widget_get_visible(l->data);
    for (int k = 0; k < (int)G_N_ELEMENTS(desde) && !(completa && sitio > 700); k++) {
        int i = 0;
        for (GList *l = partes; l; l = l->next, i++) gtk_widget_set_visible(l->data, i < desde[k]);
        for (i = 0; i < 2; i++) gtk_widget_set_visible(v->pasos[i], pasos && k < 2);
        gtk_widget_get_preferred_width(v->herramientas, NULL, &natural);
        if (natural <= sitio) break;
    }
    g_list_free(partes);
    /* Arriba tampoco sobra: el lápiz está también en «Más opciones», y así se lee el nombre del documento. */
    int marco = gtk_widget_get_allocated_width(v->marco);
    gtk_widget_set_visible(v->notas.alternar, v->doc && v->doc->guardable == KV_OK && (marco < 2 || marco >= 560));
}

void ver_flotante(ventana *v, bool si) {
    if (!si && ocupada(v)) return;
    if (v->flotante_oculta == !si) return;
    v->flotante_oculta = !si;
    estado_flotante(v);
}

/* Al quedar la hoja quieta bajo el puntero, GDK también avisa de un movimiento. Solo cuenta si el ratón se ha movido. */
void raton_en_hoja(ventana *v, double x, double y) {
    bool lejos = hypot(x-v->raton_x, y-v->raton_y) > 3;
    if (!v->flotante_oculta || lejos) { v->raton_x = x; v->raton_y = y; }
    if (lejos && v->flotante_oculta && !v->seleccionando && !v->notas.trazo && !v->notas.goma) ver_flotante(v, true);
}

static void al_plegar(GtkRevealer *r, GParamSpec *propiedad, ventana *v) {
    (void)propiedad;
    if (v->marco && !gtk_revealer_get_child_revealed(r) && !gtk_revealer_get_reveal_child(r)) gtk_widget_hide(GTK_WIDGET(r));
}

/* ==================== Saltos ==================== */

void quitar_volver(ventana *v) {
    if (v->volver_id) g_source_remove(v->volver_id);
    v->volver_id = 0;
    if (v->marco && v->volver) gtk_widget_hide(v->volver);
}

static gboolean caduca_volver(gpointer datos) {
    ventana *v = datos;
    /* Quien ha llegado hasta el botón con el teclado no lo pierde. */
    if (gtk_widget_has_focus(v->volver)) return G_SOURCE_CONTINUE;
    v->volver_id = 0;
    quitar_volver(v);
    return G_SOURCE_REMOVE;
}

void avisar_salto(ventana *v, int desde) {
    if (!v->doc || v->presentacion || desde == kv_vista_pagina(v->doc->vista)) return;
    quitar_volver(v);
    char *n = nombre_pagina(v->doc, desde), *s = g_strdup_printf(T("Volver a la página %s"), n);
    gtk_label_set_text(GTK_LABEL(v->volver_texto), s);
    nombre_accesible(v->volver, s);
    gtk_widget_show(v->volver);
    v->volver_id = g_timeout_add_seconds(6, caduca_volver, v);
    g_free(s);
    g_free(n);
}

static void volver(GtkButton *b, ventana *v) {
    (void)b;
    if (!v->doc) return;
    gtk_widget_grab_focus(v->hoja);
    quitar_volver(v);
    detener_gestos(v);
    kv_vista_atras(v->doc->vista);
    v->mostrar_resultado = false;
    actualizar(v);
}

void saltar_a(ventana *v, const kv_destino *destino) {
    if (!v->doc || destino->pagina < 0 || destino->pagina >= v->doc->paginas) return;
    v->mostrar_resultado = false;
    detener_gestos(v);
    int de = kv_vista_pagina(v->doc->vista);
    kv_vista_ir(v->doc->vista, destino);
    actualizar(v);
    avisar_salto(v, de);
}

void saltar_a_pagina(ventana *v, int pagina) {
    if (!v->doc || pagina == kv_vista_pagina(v->doc->vista)) return;
    saltar_a(v, &(kv_destino){.pagina=pagina, .x=NAN, .y=NAN});
}

/* ==================== Burbuja junto a la barra de desplazamiento ==================== */

static gboolean caduca_burbuja(gpointer datos) {
    ventana *v = datos;
    v->burbuja_id = 0;
    gtk_widget_hide(v->burbuja);
    return G_SOURCE_REMOVE;
}

void mostrar_burbuja(ventana *v) {
    if (!v->doc || v->presentacion) return;
    char *n = nombre_pagina(v->doc, kv_vista_pagina(v->doc->vista)), *s = g_strdup_printf(T("Página %s"), n);
    gtk_label_set_text(GTK_LABEL(v->burbuja), s);
    g_free(s);
    g_free(n);
    double alto = gtk_adjustment_get_page_size(v->y), total = gtk_adjustment_get_upper(v->y);
    double y = total > alto ? (gtk_adjustment_get_value(v->y)+alto/2)/total : 0;
    int h = gtk_widget_get_allocated_height(v->hoja), suyo;
    gtk_widget_get_preferred_height(v->burbuja, NULL, &suyo);
    gtk_widget_set_margin_top(v->burbuja, CLAMP((int)(y*h)-suyo/2, 0, MAX(0, h-suyo)));
    gtk_widget_show(v->burbuja);
    if (v->burbuja_id) g_source_remove(v->burbuja_id);
    v->burbuja_id = g_timeout_add(900, caduca_burbuja, v);
}

/* ==================== Montaje ==================== */

static void flotar(GtkOverlay *encima, GtkWidget *w, int margen) {
    gtk_widget_set_halign(w, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(w, GTK_ALIGN_END);
    gtk_widget_set_margin_bottom(w, margen);
    gtk_widget_set_no_show_all(w, TRUE);
    gtk_overlay_add_overlay(encima, w);
}

/* `v->herramientas` ya trae los controles: los monta cabecera(). */
void instalar_flotante(ventana *v, GtkOverlay *encima) {
    v->etiqueta = gtk_label_new(NULL);
    dar_clase(v->etiqueta, "kv-flota");
    dar_clase(v->etiqueta, "kv-chica");
    dar_clase(v->etiqueta, "kv-detalle");
    flotar(encima, v->etiqueta, 10);
    gtk_overlay_set_overlay_pass_through(encima, v->etiqueta, TRUE);
    v->flotante = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(v->flotante), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_revealer_set_transition_duration(GTK_REVEALER(v->flotante), 160);
    GtkWidget *fondo = gtk_event_box_new(); /* los clics en la barra no llegan a la página */
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(fondo), FALSE);
    gtk_widget_add_events(fondo, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_SCROLL_MASK);
    gtk_container_add(GTK_CONTAINER(fondo), v->herramientas);
    gtk_container_add(GTK_CONTAINER(v->flotante), fondo);
    gtk_widget_show_all(fondo);
    flotar(encima, v->flotante, 10);
    g_signal_connect(v->flotante, "notify::child-revealed", G_CALLBACK(al_plegar), v);
    v->volver = gtk_button_new();
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_add(GTK_CONTAINER(fila), icono("volver", 22));
    v->volver_texto = gtk_label_new(NULL);
    gtk_container_add(GTK_CONTAINER(fila), v->volver_texto);
    gtk_container_add(GTK_CONTAINER(v->volver), fila);
    gtk_widget_show_all(fila);
    dar_clase(v->volver, "kv-flota");
    dar_clase(v->volver, "kv-acento");
    g_signal_connect(v->volver, "clicked", G_CALLBACK(volver), v);
    flotar(encima, v->volver, 72);
    v->burbuja = gtk_label_new(NULL);
    dar_clase(v->burbuja, "kv-flota");
    dar_clase(v->burbuja, "kv-chica");
    dar_clase(v->burbuja, "kv-burbuja");
    flotar(encima, v->burbuja, 0);
    gtk_widget_set_halign(v->burbuja, GTK_ALIGN_END);
    gtk_widget_set_valign(v->burbuja, GTK_ALIGN_START);
    gtk_widget_set_margin_end(v->burbuja, 22);
    gtk_overlay_set_overlay_pass_through(encima, v->burbuja, TRUE);
}

/* ==================== Disposición ==================== */

/* Dos páginas porque se han elegido o porque la ventana es ancha y así se ha pedido. */
void aplicar_disposicion(ventana *v, bool siempre) {
    documento *d = v->doc;
    if (!d || v->presentacion) return;
    bool ancha = v->ancho > v->alto*1.2 && v->ancho >= 560*v->escala;
    int columnas = d->doble || (ancha && ajustes_de(v)->doble_ancha && d->paginas > 1) ? 2 : 1;
    if (!siempre && columnas == d->columnas) return;
    d->columnas = columnas;
    kv_vista_modo(d->vista, d->modo, d->columnas, d->portada);
    encajar_flotante(v);
}
