/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <math.h>
#include <string.h>

/* El núcleo busca desde la página actual hasta el final y vuelve al
 * principio. Los hallazgos añadidos al principio desplazan los índices:
 * conservar la página y el carácter para no saltar a otra coincidencia. */
static int posicion(kv_busqueda *b, int n, int pagina, int desde) {
    int i = 0;
    while (i < n) {
        int m = i+(n-i)/2;
        kv_hallazgo h;
        if (!kv_busqueda_leer(b, m, &h, 1)) return i;
        if (h.pagina < pagina || (h.pagina == pagina && h.desde < desde)) i = m+1;
        else n = m;
    }
    return i;
}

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
        gtk_widget_grab_focus(v->hoja);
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
    actualizar(v);
}

static void contador(ventana *v) {
    int n = v->total_resultados;
    bool hay = n > 0;
    gtk_widget_set_sensitive(v->previo, hay);
    gtk_widget_set_sensitive(v->proximo, hay);
    char texto[72];
    if (hay) g_snprintf(texto, sizeof(texto), "%d de %d%s", v->resultado_elegido+1, n, v->buscando ? "…" : "");
    else g_strlcpy(texto, v->buscando ? "Buscando…" : "Sin resultados", sizeof(texto));
    gtk_label_set_text(GTK_LABEL(v->resultado), texto);
    if (!v->buscando) {
        char mensaje[96];
        if (hay) g_snprintf(mensaje, sizeof(mensaje), "Resultado %d de %d, página %d",
                            v->resultado_elegido+1, n, v->actual.pagina+1);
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
    else ir_a(v, p);
    contador(v);
    gtk_widget_queue_draw(v->hoja);
}

void actualizar_busqueda(ventana *v) {
    if (!v->doc || !v->doc->busqueda || (!v->buscando && !v->pasos_pendientes)) return;
    kv_busqueda *b = v->doc->busqueda;
    /* Los resultados solo se añaden. Si el total cambió entre localizar y
     * leer, pudo insertarse una página por delante del resultado elegido.
     * Reintentar de forma acotada sin esperar al hilo de búsqueda. */
    for (int intento = 0; intento < 3; intento++) {
        bool fin;
        int n, i = -1;
        kv_busqueda_estado(b, &n, NULL, &fin);
        if (!fin && n == v->total_resultados && !v->pasos_pendientes) return;
        bool inicial = v->actual.pagina < 0;
        bool elegir = n && (inicial || v->pasos_pendientes);
        kv_hallazgo h = {0};
        if (n) {
            i = inicial ? posicion(b, n, v->origen_busqueda, 0) :
                          posicion(b, n, v->actual.pagina, v->actual.desde);
            i = (i + n + (inicial ? 0 : v->pasos_pendientes % n)) % n;
            if (elegir && !kv_busqueda_leer(b, i, &h, 1)) continue;
        }
        if (!fin) {
            int despues;
            kv_busqueda_estado(b, &despues, NULL, &fin);
            if (despues != n) continue;
        }
        v->buscando = !fin;
        v->total_resultados = n;
        v->resultado_elegido = i;
        v->pasos_pendientes = 0;
        if (elegir) elegir_resultado(v, h);
        else contador(v);
        return;
    }
    avisar_interfaz(v->doc->avisos);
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
        gtk_label_set_text(GTK_LABEL(v->resultado), "No disponible");
        anunciar(v->consulta, "No se pudo iniciar la búsqueda.");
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
        v->espera_busqueda = g_timeout_add(140, consultar, v);
    }
}

void iniciar_busqueda(ventana *v) {
    if (!v->doc) return;
    if (v->presentacion) presentar(v, false);
    if (!gtk_widget_get_visible(v->buscar)) {
        gtk_widget_show(v->buscar);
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
    if (v->doc->busqueda) {
        v->pasos_pendientes += paso;
        actualizar_busqueda(v);
    }
}

void resaltar_busqueda(ventana *v, cairo_t *cr, const capa *c) {
    kv_busqueda *b = v->doc->busqueda;
    int n = v->total_resultados;
    if (!n) return;
    int i = posicion(b, n, c->pagina, 0);
    /* Mantener acotado el coste de un fotograma al buscar una sola letra.
     * El resultado activo se pinta siempre y al final, también si es lejano. */
    kv_hallazgo lista[512];
    int m = kv_busqueda_leer(b, i, lista, G_N_ELEMENTS(lista));
    cairo_set_source_rgba(cr, 1., .82, .09, .43);
    for (int k = 0; k < m && lista[k].pagina == c->pagina; k++) {
        if (v->actual.pagina == c->pagina && lista[k].desde == v->actual.desde) continue;
        pintar_rango(v, cr, c, lista[k].desde, lista[k].hasta);
    }
    if (v->actual.pagina == c->pagina) {
        cairo_set_source_rgba(cr, 1., .37, .04, .56);
        pintar_rango(v, cr, c, v->actual.desde, v->actual.hasta);
    }
}

static void dejar_de_buscar(GtkWidget *w, ventana *v) {
    (void)w;
    cerrar_busqueda(v);
}

void instalar_busqueda(ventana *v, GtkWidget *contenedor) {
    v->buscar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(v->buscar), 6);
    gtk_box_pack_start(GTK_BOX(contenedor), v->buscar, FALSE, FALSE, 0);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_set_center_widget(GTK_BOX(v->buscar), fila);
    v->consulta = gtk_search_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(v->consulta), 24);
    gtk_entry_set_max_length(GTK_ENTRY(v->consulta), 1024);
    gtk_entry_set_placeholder_text(GTK_ENTRY(v->consulta), "Buscar en el documento");
    nombre_accesible(v->consulta, "Buscar en el documento");
    gtk_box_pack_start(GTK_BOX(fila), v->consulta, TRUE, TRUE, 0);
    v->resultado = gtk_label_new(NULL);
    gtk_label_set_width_chars(GTK_LABEL(v->resultado), 13);
    atk_object_set_role(gtk_widget_get_accessible(v->resultado), ATK_ROLE_STATUSBAR);
    gtk_style_context_add_class(gtk_widget_get_style_context(v->resultado), "dim-label");
    gtk_box_pack_start(GTK_BOX(fila), v->resultado, FALSE, FALSE, 0);
    GtkWidget *nav = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(nav), "linked");
    v->previo = boton(v, "go-up-symbolic", "Resultado anterior (Mayús+F3)", "anterior-resultado");
    v->proximo = boton(v, "go-down-symbolic", "Resultado siguiente (F3)", "siguiente-resultado");
    gtk_container_add(GTK_CONTAINER(nav), v->previo);
    gtk_container_add(GTK_CONTAINER(nav), v->proximo);
    gtk_box_pack_start(GTK_BOX(fila), nav, FALSE, FALSE, 0);
    GtkWidget *menu = gtk_menu_button_new();
    GtkWidget *icono = gtk_image_new_from_icon_name("view-more-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_image(GTK_BUTTON(menu), icono);
    nombre_accesible(menu, "Opciones de búsqueda");
    gtk_widget_set_tooltip_text(menu, "Opciones de búsqueda");
    GtkWidget *pop = gtk_popover_new(menu);
    GtkWidget *opciones = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(opciones), 12);
    gtk_container_add(GTK_CONTAINER(pop), opciones);
    const char *titulos[] = {"Distinguir mayúsculas", "Distinguir acentos", "Palabras completas"};
    for (guint i = 0; i < G_N_ELEMENTS(titulos); i++) {
        v->opciones[i] = gtk_check_button_new_with_label(titulos[i]);
        gtk_container_add(GTK_CONTAINER(opciones), v->opciones[i]);
        g_signal_connect(v->opciones[i], "toggled", G_CALLBACK(al_cambiar), v);
    }
    gtk_widget_show_all(opciones);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menu), pop);
    gtk_box_pack_start(GTK_BOX(fila), menu, FALSE, FALSE, 0);
    GtkWidget *cerrar = boton(v, "window-close-symbolic", "Cerrar búsqueda (Esc)", "cerrar-busqueda");
    gtk_button_set_relief(GTK_BUTTON(cerrar), GTK_RELIEF_NONE);
    gtk_box_pack_end(GTK_BOX(v->buscar), cerrar, FALSE, FALSE, 0);
    g_signal_connect(v->consulta, "changed", G_CALLBACK(al_cambiar), v);
    g_signal_connect(v->consulta, "stop-search", G_CALLBACK(dejar_de_buscar), v);
    gtk_widget_show_all(v->buscar);
    gtk_widget_hide(v->buscar);
    gtk_widget_set_no_show_all(v->buscar, TRUE);
}
