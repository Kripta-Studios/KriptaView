/* SPDX-License-Identifier: AGPL-3.0-only */
/* Al abrir el lateral solo se consulta el catálogo. Las anotaciones de las
 * demás páginas se buscan mientras la pestaña Adjuntos esté a la vista. */
#include "lector.h"

enum { ROTULO, NOMBRE, AYUDA, ID, TAM, COLUMNAS };

typedef struct grupo_adjuntos {
    kv_adjunto *lista;
    int pagina, n;
} grupo_adjuntos;

enum { FILAS_POR_LOTE = 64 };
typedef struct lote_adjuntos {
    GCancellable *consulta;
    int refs, siguiente, grupos, actual, hasta;
    grupo_adjuntos grupo[FILAS_POR_LOTE];
} lote_adjuntos;

static void soltar_lote(gpointer datos) {
    lote_adjuntos *l = datos;
    if (--l->refs) return;
    for (int i = 0; i < l->grupos; i++)
        kv_adjuntos_liberar(l->grupo[i].lista, l->grupo[i].n);
    g_object_unref(l->consulta);
    g_free(l);
}

static GtkListStore *modelo(panel_adjuntos *p) {
    return GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(p->lista)));
}

static bool activa(ventana *v) {
    return gtk_widget_get_visible(v->lateral) &&
           gtk_stack_get_visible_child(GTK_STACK(v->paneles)) == v->adjuntos.panel;
}

static void estado(ventana *v) {
    panel_adjuntos *p = &v->adjuntos;
    gint64 ahora = g_get_monotonic_time();
    if (!p->terminado && ahora < p->proximo_aviso) return;
    p->proximo_aviso = ahora + 80000;
    char mensaje[96];
    if (!p->terminado) {
        if (p->siguiente <= 0) g_strlcpy(mensaje, T("Buscando adjuntos…"), sizeof(mensaje));
        else g_snprintf(mensaje, sizeof(mensaje), T("Buscando… %d de %d"), p->siguiente, v->doc->paginas);
    } else if (p->total == 0) g_strlcpy(mensaje, T("No hay adjuntos"), sizeof(mensaje));
    else g_snprintf(mensaje, sizeof(mensaje), T(p->total == 1 ? "%d adjunto" : "%d adjuntos"), p->total);
    gtk_label_set_text(GTK_LABEL(p->estado), mensaje);
    if (p->terminado && activa(v)) anunciar(p->lista, mensaje);
}

void ofrecer_adjuntos(ventana *v) {
    if (gtk_widget_get_visible(v->adjuntos.panel)) return;
    gtk_widget_show(v->adjuntos.panel);
    ajustar_pestanas(v);
}

static void leer(documento *d, gpointer datos) {
    lote_adjuntos *l = datos;
    gint64 fin = g_get_monotonic_time()+4000;
    /* El catálogo se lee por separado. Agrupar páginas para no despertar
     * a GTK por cada clip. Si una página trae muchas filas, GTK las
     * entregará por partes. Cada grupo contiene al menos una fila. */
    int filas = 0;
    for (int i = 0; i < 256 && l->siguiente < d->paginas; i++) {
        if (g_cancellable_is_cancelled(l->consulta)) return;
        int pagina = l->siguiente++;
        kv_adjunto *lista = NULL;
        int n = kv_doc_adjuntos(d->pdf, pagina, &lista);
        if (n) {
            l->grupo[l->grupos++] = (grupo_adjuntos){lista, pagina, n};
            filas += n;
        } else kv_adjuntos_liberar(lista, 0);
        if (pagina < 0 || filas >= FILAS_POR_LOTE || g_get_monotonic_time() >= fin) break;
    }
}

static void fila(panel_adjuntos *p, const kv_adjunto *a, int pagina) {
    char origen[48];
    if (pagina < 0) g_strlcpy(origen, T("Documento"), sizeof(origen));
    else g_snprintf(origen, sizeof(origen), T("Página %d"), pagina+1);
    char *tam = a->tam >= 0 ? g_format_size(a->tam) : NULL;
    char *rotulo = g_markup_printf_escaped("%s\n<small>%s%s%s</small>", a->nombre,
                                            origen, tam ? " · " : "", tam ? tam : "");
    char *ayuda = g_markup_printf_escaped("%s%s%s", a->nombre, a->descripcion ? "\n" : "",
                                          a->descripcion ? a->descripcion : "");
    gtk_list_store_insert_with_values(modelo(p), NULL, -1, ROTULO, rotulo, NOMBRE, a->nombre,
                                       AYUDA, ayuda, ID, a->id, TAM, (gint64)a->tam, -1);
    g_free(ayuda);
    g_free(rotulo);
    g_free(tam);
    if (!p->total++) {
        GtkTreePath *primera = gtk_tree_path_new_first();
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(p->lista), primera, NULL, FALSE);
        gtk_tree_path_free(primera);
    }
}

/* Una sola entrada del catálogo puede dar miles de filas. Ceder el hilo
 * de GTK entre bloques y conservar la posición al cerrar el panel. */
static gboolean completar(gpointer datos) {
    ventana *v = datos;
    panel_adjuntos *p = &v->adjuntos;
    lote_adjuntos *l = p->lote;
    if (activa(v)) {
        gint64 fin = g_get_monotonic_time()+2500;
        for (int i = 0; i < 80 && l->actual < l->grupos; i++) {
            grupo_adjuntos *g = &l->grupo[l->actual];
            fila(p, &g->lista[l->hasta++], g->pagina);
            if (l->hasta == g->n) {
                l->actual++;
                l->hasta = 0;
            }
            if (g_get_monotonic_time() >= fin) break;
        }
        if (l->actual < l->grupos) return G_SOURCE_CONTINUE;
        g_clear_pointer(&p->lote, soltar_lote);
    }
    p->completar = 0;
    cargar_adjuntos(v);
    return G_SOURCE_REMOVE;
}

static void entregar(ventana *v, documento *d, gpointer datos) {
    (void)d;
    panel_adjuntos *p = &v->adjuntos;
    lote_adjuntos *l = datos;
    if (p->consulta != l->consulta) return;
    g_clear_object(&p->consulta);
    p->siguiente = l->siguiente;
    if (l->grupos) {
        l->refs++;
        p->lote = l;
        ofrecer_adjuntos(v);
    }
    cargar_adjuntos(v);
}

void cargar_adjuntos(ventana *v) {
    panel_adjuntos *p = &v->adjuntos;
    if (!v->doc || !gtk_widget_get_visible(v->lateral) || p->terminado || p->consulta || p->completar) return;
    if (p->siguiente >= 0 && !activa(v)) return;
    if (p->lote) {
        p->completar = g_idle_add(completar, v);
        return;
    }
    p->terminado = p->siguiente >= v->doc->paginas;
    estado(v);
    if (p->terminado) return;
    lote_adjuntos *l = g_new0(lote_adjuntos, 1);
    p->consulta = g_cancellable_new();
    l->consulta = g_object_ref(p->consulta);
    l->refs = 1;
    l->siguiente = p->siguiente;
    tarea(v, v->doc, l, leer, entregar, soltar_lote);
}

void limpiar_adjuntos(ventana *v, bool recomenzar) {
    panel_adjuntos *p = &v->adjuntos;
    if (p->consulta) g_cancellable_cancel(p->consulta);
    g_clear_object(&p->consulta);
    if (p->completar) g_source_remove(p->completar);
    p->completar = 0;
    g_clear_pointer(&p->lote, soltar_lote);
    p->siguiente = -1;
    p->total = 0;
    p->proximo_aviso = 0;
    p->terminado = false;
    if (!v->marco) return;
    gtk_list_store_clear(modelo(p));
    if (gtk_widget_get_visible(p->panel) && !(recomenzar && activa(v))) {
        gtk_widget_hide(p->panel);
        ajustar_pestanas(v);
    }
    if (recomenzar) cargar_adjuntos(v);
}

void abrir_adjuntos(ventana *v) {
    if (!v->doc) return;
    if (v->presentacion) presentar(v, false);
    if (!gtk_widget_get_visible(v->lateral)) alternar_panel(v);
    ofrecer_adjuntos(v);
    gtk_stack_set_visible_child(GTK_STACK(v->paneles), v->adjuntos.panel);
    gtk_widget_grab_focus(v->adjuntos.lista);
    cargar_adjuntos(v);
}

static void al_seleccionar(GtkTreeSelection *sel, GtkWidget *guardar) {
    gtk_widget_set_sensitive(guardar, gtk_tree_selection_count_selected_rows(sel) > 0);
}

static void guardar(GtkButton *boton, ventana *v) {
    (void)boton;
    GtkTreeIter fila;
    GtkTreeModel *m;
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(v->adjuntos.lista));
    if (!gtk_tree_selection_get_selected(sel, &m, &fila)) return;
    kv_adjunto a = {0};
    gtk_tree_model_get(m, &fila, ID, &a.id, NOMBRE, &a.nombre, TAM, &a.tam, -1);
    proponer_adjunto(v, &a);
    g_free(a.nombre);
}

static void activar_fila(GtkTreeView *lista, GtkTreePath *ruta, GtkTreeViewColumn *col, ventana *v) {
    (void)lista; (void)ruta; (void)col;
    guardar(NULL, v);
}

void instalar_adjuntos(ventana *v) {
    panel_adjuntos *p = &v->adjuntos;
    p->siguiente = -1;
    p->panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkListStore *m = gtk_list_store_new(COLUMNAS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                         G_TYPE_INT, G_TYPE_INT64);
    p->lista = gtk_tree_view_new_with_model(GTK_TREE_MODEL(m));
    g_object_unref(m);
    GtkTreeView *lista = GTK_TREE_VIEW(p->lista);
    gtk_tree_view_set_headers_visible(lista, FALSE);
    gtk_tree_view_set_search_column(lista, NOMBRE);
    gtk_tree_view_set_tooltip_column(lista, AYUDA);
    nombre_accesible(p->lista, T("Archivos adjuntos"));
    GtkCellRenderer *texto = gtk_cell_renderer_text_new();
    g_object_set(texto, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, "xpad", 10, "ypad", 7, NULL);
    gtk_tree_view_insert_column_with_attributes(lista, -1, T("Adjunto"), texto, "markup", ROTULO, NULL);
    GtkTreeViewColumn *col = gtk_tree_view_get_column(lista, 0);
    gtk_tree_view_column_set_sizing(col, GTK_TREE_VIEW_COLUMN_FIXED);
    gtk_tree_view_column_set_expand(col, TRUE);
    gtk_tree_view_set_fixed_height_mode(lista, TRUE);
    g_signal_connect(lista, "row-activated", G_CALLBACK(activar_fila), v);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), p->lista);
    gtk_box_pack_start(GTK_BOX(p->panel), scroll, TRUE, TRUE, 0);
    p->estado = gtk_label_new(T("Buscando adjuntos…"));
    gtk_label_set_ellipsize(GTK_LABEL(p->estado), PANGO_ELLIPSIZE_END);
    gtk_style_context_add_class(gtk_widget_get_style_context(p->estado), "dim-label");
    gtk_box_pack_start(GTK_BOX(p->panel), p->estado, FALSE, FALSE, 0);
    p->guardar = gtk_button_new_with_label(T("Guardar adjunto…"));
    gtk_widget_set_margin_start(p->guardar, 8);
    gtk_widget_set_margin_end(p->guardar, 8);
    gtk_widget_set_margin_bottom(p->guardar, 8);
    gtk_widget_set_sensitive(p->guardar, FALSE);
    g_signal_connect(p->guardar, "clicked", G_CALLBACK(guardar), v);
    g_signal_connect_object(gtk_tree_view_get_selection(lista), "changed", G_CALLBACK(al_seleccionar),
                            p->guardar, 0);
    gtk_box_pack_end(GTK_BOX(p->panel), p->guardar, FALSE, FALSE, 0);
    gtk_stack_add_titled(GTK_STACK(v->paneles), p->panel, "adjuntos", T("Adjuntos"));
    gtk_widget_show_all(p->panel);
    gtk_widget_hide(p->panel);
    gtk_widget_set_no_show_all(p->panel, TRUE);
}
