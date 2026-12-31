/* SPDX-License-Identifier: AGPL-3.0-only */
/* Capas de contenido opcional del PDF. No son las capas de interacción
 * de la vista, que se descartan al cambiar lo que se ve. */
#include "lector.h"

typedef struct cambio_capa { int id; bool encendida; } cambio_capa;

struct capas_pdf {
    kv_capa *lista;
    int n;
    bool *inicial;
    GArray *cambios;  /* instantánea inmutable para impresión y notas */
};

enum { NOMBRE, POSICION, ACTIVA, ELEGIBLE, CASILLA, GRUPO, PESO, AYUDA, COLUMNAS };

static void liberar(gpointer datos) {
    capas_pdf *p = datos;
    if (!p) return;
    kv_capas_liberar(p->lista, p->n);
    g_free(p->inicial);
    if (p->cambios) g_array_unref(p->cambios);
    g_free(p);
}

void soltar_capas_pdf(documento *d) {
    liberar(d->opcionales);
}

GArray *tomar_visibilidad(documento *d) {
    capas_pdf *p = d->opcionales;
    return p && p->cambios ? g_array_ref(p->cambios) : NULL;
}

/* Solo para un PDF recién abierto. Si dos capas se excluyen entre sí,
 * apagar antes de encender evita depender de su orden en el árbol. */
bool aplicar_visibilidad(kv_doc *pdf, const GArray *cambios) {
    if (!cambios) return true;
    for (int estado = 0; estado <= 1; estado++) {
        for (guint i = 0; i < cambios->len; i++) {
            const cambio_capa *c = &g_array_index(cambios, cambio_capa, i);
            if (c->encendida == estado && kv_doc_capa_poner(pdf, c->id, c->encendida) != KV_OK) return false;
        }
    }
    return true;
}

static GtkTreeStore *modelo(panel_capas *p) {
    return GTK_TREE_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(p->arbol)));
}

static void actualizar_filas(ventana *v) {
    capas_pdf *c = v->doc->opcionales;
    panel_capas *p = &v->opcionales;
    kv_capa *lista = NULL;
    int n = kv_doc_capas(v->doc->pdf, &lista);
    if (n != c->n) {
        kv_capas_liberar(lista, n);
        aviso(v, T("No se pudo actualizar la lista de capas."));
        return;
    }
    GArray *cambios = g_array_new(FALSE, FALSE, sizeof(cambio_capa));
    for (int i = 0; i < n; i++) {
        if (!lista[i].id) continue;
        if (lista[i].encendida != c->inicial[i]) {
            cambio_capa cambio = {lista[i].id, lista[i].encendida};
            g_array_append_val(cambios, cambio);
        }
        if (i < p->hasta && lista[i].encendida != c->lista[i].encendida)
            gtk_tree_store_set(modelo(p), &p->filas[i], ACTIVA, lista[i].encendida, -1);
    }
    kv_capas_liberar(c->lista, c->n);
    c->lista = lista;
    if (c->cambios) g_array_unref(c->cambios);
    c->cambios = cambios;
    gtk_widget_set_sensitive(p->reponer, cambios->len > 0);
}

static void cambiar(ventana *v, const kv_capa *c) {
    documento *d = v->doc;
    if (!d || !d->opcionales || preparando_anotacion(v)) return;
    if (v->impresiones) { aviso(v, T("Espera a que termine la impresión para cambiar las capas.")); return; }
    if (c && c->bloqueada) { anunciar(v->opcionales.arbol, T("Capa bloqueada por el documento")); return; }
    int id = c ? c->id : 0;
    bool activa = c && !c->encendida;
    unsigned version = kv_doc_version(d->pdf);
    if (id) {
        if (kv_doc_capa_poner(d->pdf, id, activa) != KV_OK) {
            aviso(v, T("El documento no permite cambiar esta capa o una de las de su grupo."));
            return;
        }
    } else kv_doc_capas_reponer(d->pdf);
    if (version == kv_doc_version(d->pdf)) return;
    cambiar_capa_fondo(d, id, activa);
    char *estado = id ? g_strdup_printf("%s, %s", *c->nombre ? c->nombre : T("Capa"),
                                          activa ? T("visible") : T("oculta")) : g_strdup(T("Capas restablecidas"));
    actualizar_filas(v);
    cerrar_lectura(v);
    cerrar_interaccion(v);
    cancelar_trazo(v);
    v->notas.seleccion_tactil = false;
    soltar_capas(d);
    limpiar_adjuntos(v, true);
    reiniciar_busqueda(v);
    gtk_widget_queue_draw(v->hoja);
    gtk_widget_queue_draw(v->miniaturas);
    anunciar(v->opcionales.arbol, estado);
    g_free(estado);
}

static void reponer(GtkButton *boton, ventana *v) {
    (void)boton;
    cambiar(v, NULL);
    gtk_widget_grab_focus(v->opcionales.arbol);
}

static void elegir_capa(ventana *v, GtkTreePath *ruta) {
    if (!v->doc || !v->doc->opcionales || !ruta) return;
    GtkTreeView *arbol = GTK_TREE_VIEW(v->opcionales.arbol);
    GtkTreeModel *m = gtk_tree_view_get_model(arbol);
    GtkTreeIter fila;
    if (!gtk_tree_model_get_iter(m, &fila, ruta)) return;
    int i;
    gtk_tree_model_get(m, &fila, POSICION, &i, -1);
    capas_pdf *capas = v->doc->opcionales;
    if (i >= 0 && i < capas->n && capas->lista[i].id) cambiar(v, capas->lista+i);
    else if (gtk_tree_view_row_expanded(arbol, ruta)) gtk_tree_view_collapse_row(arbol, ruta);
    else gtk_tree_view_expand_row(arbol, ruta, FALSE);
}

static void alternar(GtkCellRendererToggle *casilla, const char *s, ventana *v) {
    (void)casilla;
    GtkTreePath *ruta = gtk_tree_path_new_from_string(s);
    elegir_capa(v, ruta);
    gtk_tree_path_free(ruta);
}

static void activar_fila(GtkTreeView *arbol, GtkTreePath *ruta, GtkTreeViewColumn *col, ventana *v) {
    /* La casilla emite su propia señal. El rótulo también es clicable. */
    if (col != gtk_tree_view_get_column(arbol, 0)) elegir_capa(v, ruta);
}

static gboolean al_teclear(GtkTreeView *arbol, GdkEventKey *ev, ventana *v) {
    if (ev->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;
    if (ev->keyval != GDK_KEY_space && ev->keyval != GDK_KEY_Return && ev->keyval != GDK_KEY_KP_Enter) return FALSE;
    GtkTreePath *ruta;
    gtk_tree_view_get_cursor(arbol, &ruta, NULL);
    if (!ruta) return FALSE;
    elegir_capa(v, ruta);
    gtk_tree_path_free(ruta);
    return TRUE;
}

static void agregar(panel_capas *p, const kv_capa *c, int i) {
    GtkTreeStore *m = modelo(p);
    if (c->aparte && !p->aparte) {
        gtk_tree_store_insert_with_values(m, &p->otras, NULL, -1, NOMBRE, T("Otras capas"),
                                          POSICION, -1, PESO, PANGO_WEIGHT_BOLD, -1);
        p->aparte = true;
    }
    int nivel = CLAMP(c->nivel, 0, MIN(p->nivel+1, (int)G_N_ELEMENTS(p->niveles)-1));
    GtkTreeIter *padre = c->aparte ? &p->otras : nivel ? p->niveles+nivel-1 : NULL;
    char *nombre = *c->nombre ? g_strdup(c->nombre) : g_strdup_printf(T("Capa %d"), i+1);
    char *rotulo = c->bloqueada ? g_strdup_printf(T("%s (bloqueada)"), nombre) : g_strdup(nombre);
    char *ayuda = g_markup_escape_text(rotulo, -1);
    gtk_tree_store_insert_with_values(m, &p->filas[i], padre, -1, NOMBRE, rotulo, POSICION, i,
        ACTIVA, c->encendida, CASILLA, c->id != 0, ELEGIBLE, !c->bloqueada && c->id != 0, GRUPO, c->grupo != 0,
        PESO, c->id ? PANGO_WEIGHT_NORMAL : PANGO_WEIGHT_BOLD, AYUDA, ayuda, -1);
    p->niveles[nivel] = p->filas[i];
    p->nivel = nivel;
    g_free(ayuda);
    g_free(rotulo);
    g_free(nombre);
}

static gboolean completar(gpointer datos) {
    ventana *v = datos;
    panel_capas *p = &v->opcionales;
    capas_pdf *c = v->doc->opcionales;
    gint64 fin = g_get_monotonic_time()+2500;
    while (p->hasta < c->n) {
        agregar(p, &c->lista[p->hasta], p->hasta);
        p->hasta++;
        if (g_get_monotonic_time() >= fin) return G_SOURCE_CONTINUE;
    }
    if (p->hasta <= 80) gtk_tree_view_expand_all(GTK_TREE_VIEW(p->arbol));
    p->completar = 0;
    return G_SOURCE_REMOVE;
}

static void leer(documento *d, gpointer datos) {
    capas_pdf *c = datos;
    c->n = kv_doc_capas(d->pdf, &c->lista);
    c->inicial = g_new(bool, c->n);
    for (int i = 0; i < c->n; i++) c->inicial[i] = c->lista[i].encendida;
}

static void mostrar(ventana *v, documento *d, gpointer datos) {
    capas_pdf *c = datos;
    if (!c->n) return;
    d->opcionales = g_new(capas_pdf, 1);
    *d->opcionales = *c;
    *c = (capas_pdf){0};
    panel_capas *p = &v->opcionales;
    p->nivel = -1;
    p->filas = g_new(GtkTreeIter, d->opcionales->n);
    gtk_widget_set_sensitive(p->reponer, FALSE);
    gtk_widget_show(p->panel);
    ajustar_pestanas(v);
    p->completar = g_idle_add(completar, v);
}

void solicitar_capas_pdf(ventana *v) {
    documento *d = v->doc;
    if (!d || d->capas_pedidas) return;
    d->capas_pedidas = true;
    tarea(v, d, g_new0(capas_pdf, 1), leer, mostrar, liberar);
}

void limpiar_panel_capas(ventana *v) {
    panel_capas *p = &v->opcionales;
    if (p->completar) g_source_remove(p->completar);
    p->completar = 0;
    p->hasta = 0;
    p->aparte = false;
    g_clear_pointer(&p->filas, g_free);
    if (!v->marco) return;
    gtk_tree_store_clear(modelo(p));
    if (gtk_widget_get_visible(p->panel)) {
        gtk_widget_hide(p->panel);
        ajustar_pestanas(v);
    }
}

void instalar_capas_pdf(ventana *v) {
    panel_capas *p = &v->opcionales;
    p->panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkTreeStore *m = gtk_tree_store_new(COLUMNAS, G_TYPE_STRING, G_TYPE_INT, G_TYPE_BOOLEAN,
        G_TYPE_BOOLEAN, G_TYPE_BOOLEAN, G_TYPE_BOOLEAN, G_TYPE_INT, G_TYPE_STRING);
    p->arbol = gtk_tree_view_new_with_model(GTK_TREE_MODEL(m));
    g_object_unref(m);
    GtkTreeView *arbol = GTK_TREE_VIEW(p->arbol);
    gtk_tree_view_set_headers_visible(arbol, FALSE);
    gtk_tree_view_set_activate_on_single_click(arbol, TRUE);
    gtk_tree_view_set_tooltip_column(arbol, AYUDA);
    gtk_tree_view_set_search_column(arbol, NOMBRE);
    nombre_accesible(p->arbol, T("Capas del documento"));
    GtkCellRenderer *casilla = gtk_cell_renderer_toggle_new();
    gtk_tree_view_insert_column_with_attributes(arbol, -1, T("Visible"), casilla, "active", ACTIVA,
        "activatable", ELEGIBLE, "sensitive", ELEGIBLE, "visible", CASILLA, "radio", GRUPO, NULL);
    GtkCellRenderer *texto = gtk_cell_renderer_text_new();
    g_object_set(texto, "ellipsize", PANGO_ELLIPSIZE_END, "ypad", 7, NULL);
    gtk_tree_view_insert_column_with_attributes(arbol, -1, T("Capa"), texto, "text", NOMBRE, "weight", PESO, NULL);
    gtk_tree_view_column_set_expand(gtk_tree_view_get_column(arbol, 1), TRUE);
    g_signal_connect(casilla, "toggled", G_CALLBACK(alternar), v);
    g_signal_connect(arbol, "row-activated", G_CALLBACK(activar_fila), v);
    g_signal_connect(arbol, "key-press-event", G_CALLBACK(al_teclear), v);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), p->arbol);
    gtk_box_pack_start(GTK_BOX(p->panel), scroll, TRUE, TRUE, 0);
    p->reponer = gtk_button_new_with_label(T("Dejarlas como estaban"));
    gtk_widget_set_margin_start(p->reponer, 8);
    gtk_widget_set_margin_end(p->reponer, 8);
    gtk_widget_set_margin_bottom(p->reponer, 8);
    g_signal_connect(p->reponer, "clicked", G_CALLBACK(reponer), v);
    gtk_box_pack_end(GTK_BOX(p->panel), p->reponer, FALSE, FALSE, 0);
    gtk_stack_add_titled(GTK_STACK(v->paneles), p->panel, "capas", T("Capas"));
    gtk_widget_show_all(p->panel);
    gtk_widget_hide(p->panel);
    gtk_widget_set_no_show_all(p->panel, TRUE);
}
