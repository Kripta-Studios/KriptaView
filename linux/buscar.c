/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <math.h>
#include <string.h>

static void parar(documento *d, gpointer datos) {
    (void)d;
    kv_busqueda_cerrar(datos);
}

static void cancelar(ventana *v) {
    if (v->espera_busqueda) g_source_remove(v->espera_busqueda);
    v->espera_busqueda = 0;
    v->mostrar_resultado = v->buscando = false;
    v->total_resultados = 0;
    v->pasos_pendientes = 0;
    v->actual.pagina = v->resultado_elegido = -1;
    documento *d = v->doc;
    if (d && d->busqueda) {
        kv_busqueda *b = d->busqueda;
        d->busqueda = NULL;
        tarea(NULL, d, b, parar, NULL, NULL);
    }
    if (v->marco) {
        gtk_label_set_text(GTK_LABEL(v->resultado), "");
        gtk_widget_set_sensitive(v->previo, FALSE);
        gtk_widget_set_sensitive(v->proximo, FALSE);
        gtk_widget_queue_draw(v->hoja);
    }
}

void cerrar_busqueda(ventana *v) {
    cancelar(v);
    if (!v->marco) return;
    if (gtk_widget_get_visible(v->buscar)) {
        gtk_widget_hide(v->buscar);
        situar_anotador(v);
        estado_flotante(v);
        gtk_widget_grab_focus(v->hoja);
    }
}

/* La barra no debe cambiar la escala ni tapar la coincidencia elegida.
 * Si no hay margen de desplazamiento (por ejemplo, con la página entera
 * encajada), se traslada la barra al otro extremo de la ventana. */
static void apartar_barra(ventana *v, int pagina, kv_rect r) {
    GtkWidget *b = v->buscar;
    if (!gtk_widget_get_visible(b)) return;
    kv_vista *a = v->doc->vista;
    double x0, y0, x1, y1;
    kv_vista_a_pantalla(a, pagina, r.x0, r.y0, &x0, &y0);
    kv_vista_a_pantalla(a, pagina, r.x1, r.y1, &x1, &y1);
    /* Al abrir y pulsar Intro en el mismo ciclo, la asignación de GTK
     * todavía es 1×1 o la del extremo anterior. Calcular la posición que
     * va a darle GtkOverlay con su alineación y sus márgenes actuales. */
    GtkRequisition minima, natural;
    gtk_widget_get_preferred_size(b, &minima, &natural);
    int z = v->escala, w = v->ancho/z, h = v->alto/z;
    int inicio = gtk_widget_get_margin_start(b), fin = gtk_widget_get_margin_end(b);
    int sup = gtk_widget_get_margin_top(b), inf = gtk_widget_get_margin_bottom(b);
    int ancho = CLAMP(w, minima.width, natural.width)-inicio-fin;
    int alto = CLAMP(h, minima.height, natural.height)-sup-inf;
    bool arriba = gtk_widget_get_valign(b) == GTK_ALIGN_START;
    int x = gtk_widget_get_direction(b) == GTK_TEXT_DIR_RTL ? fin : w-ancho-fin;
    int y = arriba ? sup : h-alto-inf;
    if (fmax(x0,x1) < x*z || fmin(x0,x1) > (x+ancho)*z ||
        fmax(y0,y1) < y*z || fmin(y0,y1) > (y+alto)*z) return;
    double dy = arriba ? fmin(y0,y1)-(y+alto+8)*z : fmax(y0,y1)-(y-8)*z;
    double resto;
    kv_vista_desplazar(a, 0., dy, NULL, &resto);
    if (fabs(resto) > .5) {
        kv_vista_desplazar(a, 0., resto-dy, NULL, NULL);
        gtk_widget_set_valign(b, arriba ? GTK_ALIGN_END : GTK_ALIGN_START);
        situar_anotador(v);
        estado_flotante(v);
    }
}

void mostrar_hallazgo(ventana *v, const capa *c) {
    if (!v->mostrar_resultado || !c || c->pagina != v->actual.pagina || !c->texto) return;
    v->mostrar_resultado = false;
    kv_cuad q;
    if (!kv_texto_cajas(c->texto, v->actual.desde, v->actual.hasta, &q, 1)) return;
    kv_rect r = {q.x[0], q.y[0], q.x[0], q.y[0]};
    for (int i = 1; i < 4; i++) {
        r.x0 = fminf(r.x0, q.x[i]);
        r.y0 = fminf(r.y0, q.y[i]);
        r.x1 = fmaxf(r.x1, q.x[i]);
        r.y1 = fmaxf(r.y1, q.y[i]);
    }
    kv_vista_mostrar(v->doc->vista, c->pagina, r);
    apartar_barra(v, c->pagina, r);
    actualizar(v);
}

static void contador(ventana *v) {
    int n = v->total_resultados;
    bool hay = n > 0, faltan = !v->buscando && v->doc && kv_busqueda_sin_leer(v->doc->busqueda);
    gtk_widget_set_sensitive(v->previo, hay);
    gtk_widget_set_sensitive(v->proximo, hay);
    char texto[72];
    if (hay) g_snprintf(texto, sizeof(texto), T("%d de %d%s"), v->resultado_elegido+1, n, v->buscando ? "…" : faltan ? "+" : "");
    else g_strlcpy(texto, v->buscando ? "…" : faltan ? T("Búsqueda incompleta") : T("Sin resultados"), sizeof(texto));
    gtk_label_set_text(GTK_LABEL(v->resultado), texto);
    if (!v->buscando) {
        char mensaje[160];
        if (hay) g_snprintf(mensaje, sizeof(mensaje), T("Resultado %d de %d, página %d"),
                            v->resultado_elegido+1, n, v->actual.pagina+1);
        if (hay && faltan) {
            g_strlcat(mensaje, ". ", sizeof(mensaje));
            g_strlcat(mensaje, T("Búsqueda incompleta"), sizeof(mensaje));
        }
        anunciar(v->consulta, hay ? mensaje : texto);
    }
}

static void elegir_resultado(ventana *v, kv_hallazgo resultado) {
    documento *d = v->doc;
    v->actual = resultado;
    v->mostrar_resultado = true;
    detener_gestos(v);
    quitar_seleccion(v);
    int p = v->actual.pagina;
    const capa *c = capa_de(d, p);
    if (c) mostrar_hallazgo(v, c);
    else {
        ir_a(v, p);
        v->mostrar_resultado = true;
    }
    contador(v);
    gtk_widget_queue_draw(v->hoja);
}

void actualizar_busqueda(ventana *v) {
    if (!v->doc || !v->doc->busqueda || (!v->buscando && !v->pasos_pendientes)) return;
    kv_busqueda *b = v->doc->busqueda;
    bool fin;
    int n, i;
    kv_busqueda_estado(b, &n, NULL, &fin);
    if (!fin && n == v->total_resultados && !v->pasos_pendientes) return;

    /* Al dar la vuelta, las páginas añadidas por delante cambian la
     * numeración. Pedir el hallazgo y su número en una sola consulta. */
    bool inicial = v->actual.pagina < 0;
    kv_hallazgo h;
    kv_busqueda_cercano(b, inicial ? v->origen_busqueda : v->actual.pagina,
                        inicial ? 0 : v->actual.desde, 0, &h, &i, &n);
    bool elegir = inicial && n;
    if (fin) v->pasos_pendientes = n ? v->pasos_pendientes % n : 0;
    int pasos = 0;
    while (n && v->pasos_pendientes && pasos < 64) {
        int sentido = v->pasos_pendientes > 0 ? 1 : -1;
        kv_hallazgo nuevo;
        int j, m;
        /* Si aún faltan páginas entre el punto de partida y el destino,
         * esperar al siguiente aviso sin volver al primer resultado. */
        if (kv_busqueda_cercano(b, h.pagina, h.desde+(sentido > 0), sentido,
                                &nuevo, &j, &m) != KV_CERCA_SEGURO) break;
        h = nuevo;
        n = m;
        i = j;
        elegir = true;
        v->pasos_pendientes -= sentido;
        pasos++;
    }
    v->buscando = !fin;
    v->total_resultados = n;
    v->resultado_elegido = i;
    if (elegir) elegir_resultado(v, h);
    else contador(v);
    if (pasos == 64 && v->pasos_pendientes) avisar_interfaz(v->doc->avisos);
}

static gboolean consultar(gpointer datos) {
    ventana *v = datos;
    v->espera_busqueda = 0;
    documento *d = v->doc;
    const char *s = gtk_entry_get_text(GTK_ENTRY(v->consulta));
    if (!d || !*s || !gtk_widget_get_visible(v->buscar)) return G_SOURCE_REMOVE;
    unsigned op = 0;
    static const unsigned opciones[] = {KV_BUSCAR_MAYUSCULAS, KV_BUSCAR_ACENTOS, KV_BUSCAR_PALABRA};
    for (guint i = 0; i < G_N_ELEMENTS(opciones); i++)
        if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(v->opciones[i]))) op |= opciones[i];
    d->busqueda = kv_busqueda_nueva(d->pdf, s, op, v->origen_busqueda, avisar_interfaz, d->avisos);
    if (!d->busqueda) {
        gtk_label_set_text(GTK_LABEL(v->resultado), T("No disponible"));
        anunciar(v->consulta, T("No se pudo iniciar la búsqueda."));
        return G_SOURCE_REMOVE;
    }
    v->buscando = true;
    contador(v);
    actualizar_busqueda(v);
    return G_SOURCE_REMOVE;
}

static void al_cambiar(GtkWidget *w, ventana *v) {
    (void)w;
    cancelar(v);
    if (v->doc && gtk_widget_get_visible(v->buscar) && *gtk_entry_get_text(GTK_ENTRY(v->consulta))) {
        v->origen_busqueda = kv_vista_pagina(v->doc->vista);
        v->espera_busqueda = g_timeout_add(200, consultar, v);
    }
}

void reiniciar_busqueda(ventana *v) {
    al_cambiar(v->consulta, v);
}

void iniciar_busqueda(ventana *v) {
    if (!v->doc) return;
    if (v->presentacion) presentar(v, false);
    if (!gtk_widget_get_visible(v->buscar)) {
        gtk_widget_set_valign(v->buscar, GTK_ALIGN_START);
        gtk_widget_show(v->buscar);
        situar_anotador(v);
        al_cambiar(v->consulta, v);
    }
    gtk_widget_grab_focus(v->consulta);
    gtk_editable_select_region(GTK_EDITABLE(v->consulta), 0, -1);
}

void recorrer_busqueda(ventana *v, int paso) {
    if (!v->doc) return;
    if (!gtk_widget_get_visible(v->buscar)) { iniciar_busqueda(v); return; }
    if (v->espera_busqueda) {
        g_source_remove(v->espera_busqueda);
        consultar(v);
        return;
    }
    if (v->doc->busqueda && !v->buscando && !v->total_resultados && kv_busqueda_sin_leer(v->doc->busqueda)) {
        cancelar(v); /* puede que ahora sí haya memoria */
        consultar(v);
        return;
    }
    if (v->doc->busqueda) {
        v->pasos_pendientes += paso;
        actualizar_busqueda(v);
    }
}

void resaltar_busqueda(ventana *v, cairo_t *cr, const capa *c) {
    kv_busqueda *b = v->doc->busqueda;
    int n = v->total_resultados;
    if (!n) return;
    /* Mantener acotado el coste de un fotograma al buscar una sola letra.
     * El resultado activo se pinta siempre y al final, también si es lejano. */
    kv_hallazgo lista[512];
    int m = kv_busqueda_pagina(b, c->pagina, lista, G_N_ELEMENTS(lista));
    cairo_set_source_rgba(cr, 1., .77, 0., kv_tema_es_oscuro(v->doc->tema) ? .32 : .40);
    for (int k = 0; k < m; k++) {
        if (v->actual.pagina == c->pagina && lista[k].desde == v->actual.desde) continue;
        pintar_rango(v, cr, c, lista[k].desde, lista[k].hasta);
    }
    if (v->actual.pagina == c->pagina) {
        cairo_set_source_rgba(cr, 1., .48, 0., kv_tema_es_oscuro(v->doc->tema) ? .49 : .60);
        pintar_rango(v, cr, c, v->actual.desde, v->actual.hasta);
    }
}

static void dejar_de_buscar(GtkWidget *w, ventana *v) {
    (void)w;
    cerrar_busqueda(v);
}

void instalar_busqueda(ventana *v, GtkWidget *contenedor) {
    v->buscar = gtk_event_box_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(v->buscar), "kv-busqueda");
    gtk_widget_set_halign(v->buscar, GTK_ALIGN_END);
    gtk_widget_set_valign(v->buscar, GTK_ALIGN_START);
    gtk_widget_set_margin_top(v->buscar, 10);
    gtk_widget_set_margin_end(v->buscar, 22);
    gtk_widget_set_margin_bottom(v->buscar, 18);
    gtk_overlay_add_overlay(GTK_OVERLAY(contenedor), v->buscar);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
    gtk_container_set_border_width(GTK_CONTAINER(fila), 7);
    gtk_container_add(GTK_CONTAINER(v->buscar), fila);
    v->consulta = gtk_search_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(v->consulta), 19);
    gtk_entry_set_max_length(GTK_ENTRY(v->consulta), 1024);
    gtk_entry_set_placeholder_text(GTK_ENTRY(v->consulta), T("Buscar en el documento"));
    nombre_accesible(v->consulta, T("Buscar en el documento"));
    gtk_box_pack_start(GTK_BOX(fila), v->consulta, TRUE, TRUE, 0);
    v->resultado = gtk_label_new(NULL);
    gtk_label_set_width_chars(GTK_LABEL(v->resultado), 11);
    atk_object_set_role(gtk_widget_get_accessible(v->resultado), ATK_ROLE_STATUSBAR);
    gtk_style_context_add_class(gtk_widget_get_style_context(v->resultado), "dim-label");
    gtk_box_pack_start(GTK_BOX(fila), v->resultado, FALSE, FALSE, 0);
    GtkWidget *nav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    v->previo = boton(v, "go-up-symbolic", "Resultado anterior (Mayús+F3)", "anterior-resultado");
    v->proximo = boton(v, "go-down-symbolic", "Resultado siguiente (F3)", "siguiente-resultado");
    gtk_container_add(GTK_CONTAINER(nav), v->previo);
    gtk_container_add(GTK_CONTAINER(nav), v->proximo);
    gtk_box_pack_start(GTK_BOX(fila), nav, FALSE, FALSE, 0);
    GtkWidget *menu = gtk_menu_button_new();
    gtk_button_set_relief(GTK_BUTTON(menu), GTK_RELIEF_NONE);
    GtkWidget *icono = simbolo("view-more-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_image(GTK_BUTTON(menu), icono);
    nombre_accesible(menu, T("Opciones de búsqueda"));
    gtk_widget_set_tooltip_text(menu, T("Opciones de búsqueda"));
    GtkWidget *pop = gtk_popover_new(menu);
    GtkWidget *opciones = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(opciones), 12);
    gtk_container_add(GTK_CONTAINER(pop), opciones);
    const char *titulos[] = {"Distinguir mayúsculas", "Distinguir acentos", "Palabras enteras"};
    for (guint i = 0; i < G_N_ELEMENTS(titulos); i++) {
        v->opciones[i] = gtk_check_button_new_with_label(T(titulos[i]));
        gtk_container_add(GTK_CONTAINER(opciones), v->opciones[i]);
        g_signal_connect(v->opciones[i], "toggled", G_CALLBACK(al_cambiar), v);
    }
    gtk_widget_show_all(opciones);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menu), pop);
    gtk_box_pack_start(GTK_BOX(fila), menu, FALSE, FALSE, 0);
    GtkWidget *cerrar = boton(v, "window-close-symbolic", "Cerrar búsqueda (Esc)", "cerrar-busqueda");
    gtk_button_set_relief(GTK_BUTTON(cerrar), GTK_RELIEF_NONE);
    gtk_box_pack_end(GTK_BOX(fila), cerrar, FALSE, FALSE, 0);
    g_signal_connect(v->consulta, "changed", G_CALLBACK(al_cambiar), v);
    g_signal_connect(v->consulta, "stop-search", G_CALLBACK(dejar_de_buscar), v);
    gtk_widget_show_all(v->buscar);
    gtk_widget_hide(v->buscar);
    gtk_widget_set_no_show_all(v->buscar, TRUE);
}
