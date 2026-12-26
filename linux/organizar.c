/* SPDX-License-Identifier: AGPL-3.0-only */
/* El usuario manipula posiciones de una copia. Las páginas de origen,
 * sus campos y sus anotaciones se conservan en el documento abierto. */
#include "organizacion.h"
#include <string.h>

/* Las filas no contienen imágenes. Para una obra extensa se mantiene
 * una ventana de posiciones, con salto directo a cualquier otra. */
enum { POSICION, ORIGINAL, GIRO, DOCUMENTO };

static int primera(const orden *o) {
    for (int i = 0; i < o->n; i++) if (o->sel[i]) return i;
    return 0;
}

void mensaje_organizador(organizador *a, const char *texto) {
    gtk_label_set_text(GTK_LABEL(a->error), texto ? texto : "");
    gtk_widget_set_visible(a->error, texto != NULL);
    if (texto) anunciar(a->dialogo, texto);
}

static void advertencias(organizador *a) {
    const orden *o = a->modelo;
    int rasgos = a->primero->rasgos;
    bool varios = a->usados > 1;
    if (varios) {
        int n = numero_pdfs(a);
        for (int i = 0; i < n; ++i) {
            origen_orden *f = g_ptr_array_index(a->pdfs, i);
            if (f->destino >= 0) rasgos |= f->rasgos;
        }
    }
    bool omitidas = a->primero->paginas > o->n-o->repetidas;
    const char *firma = rasgos & KV_DOC_FIRMADO ? T("Las firmas digitales pierden su validez. ") : "";
    const char *etiquetas = "";
    if (rasgos & KV_DOC_ETIQUETADO) {
        if (varios) etiquetas = T("Solo el primer PDF puede conservar su estructura de accesibilidad "
                                 "y requiere todas sus páginas. ");
        else if (omitidas) etiquetas = T("Al quitar páginas se pierde la estructura de accesibilidad. ");
    }
    const char *repetidas = o->repetidas ?
        T("Las copias de una página comparten sus campos y se actualizan a la vez. "
          "Los enlaces apuntan a la primera copia.") : "";
    const char *estructura = o->repetidas && !varios && !omitidas && (rasgos & KV_DOC_ETIQUETADO) ?
        T(" Solo la primera conserva las etiquetas de accesibilidad.") : "";
    char *union_pdf = varios ? g_strdup_printf(
        T("La copia usa las propiedades y la protección del PDF %d. Los campos con el mismo nombre se separan. "
          "Los formularios XFA no se conservan. "), a->primero->indice+1) : NULL;
    char *s = g_strconcat(union_pdf ? union_pdf : "", firma, etiquetas, repetidas, estructura, NULL);
    g_free(union_pdf);
    g_strchomp(s);
    if (g_strcmp0(s, gtk_label_get_text(GTK_LABEL(a->avisos)))) {
        gtk_label_set_text(GTK_LABEL(a->avisos), s);
        gtk_widget_set_visible(a->avisos, *s != 0);
        if (*s) anunciar(a->dialogo, s);
    }
    g_free(s);
}

void estado_organizador(organizador *a) {
    const orden *o = a->modelo;
    int k = a->cantidad;
    int pos = primera(o);
    int ultimo = o->n - 1;
    while (ultimo >= 0 && !o->sel[ultimo]) ultimo--;
    char *s = g_strdup_printf(T(k == 1 ? "%d seleccionada de %d" : "%d seleccionadas de %d"), k, o->n);
    gtk_label_set_text(GTK_LABEL(a->resumen), s);
    g_free(s);
    GtkWidget *cancelar = gtk_dialog_get_widget_for_response(GTK_DIALOG(a->dialogo), GTK_RESPONSE_CANCEL);
    gtk_button_set_label(GTK_BUTTON(cancelar), a->escribiendo ? T("_Cerrar") : T("_Cancelar"));
    bool libre = !a->cargando && !a->escribiendo;
    gtk_widget_set_sensitive(a->contenido, libre);
    gtk_widget_set_sensitive(a->agregar, a->listo);
    gtk_widget_set_sensitive(a->guardar, a->listo && libre);
    gtk_widget_set_sensitive(a->deshacer, a->historia.actual > 0 && libre);
    gtk_widget_set_sensitive(a->rehacer, a->historia.actual + 1 < a->historia.n && libre);
    for (int i = 0; i <= OR_ANTIHORARIO; i++) gtk_widget_set_sensitive(a->acciones[i], k > 0);
    gtk_widget_set_sensitive(a->acciones[OR_QUITAR], k > 0 && k < o->n);
    gtk_widget_set_sensitive(a->acciones[OR_EXTRAER], k > 0 && k < o->n);
    gtk_widget_set_sensitive(a->acciones[OR_SUBIR], k > 0 && ultimo + 1 > k);
    gtk_widget_set_sensitive(a->acciones[OR_BAJAR], k > 0 && pos < o->n - k);
    gtk_widget_set_sensitive(a->acciones[OR_MOVER], k > 0 && k < o->n);
    gtk_widget_set_sensitive(a->destino, k > 0 && k < o->n);
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(a->destino), 1, MIN(o->n, o->n-k+1));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->destino), pos+1);
    gtk_widget_set_visible(a->tramos, o->n > TRAMO);
    gtk_widget_set_sensitive(a->anterior, a->base > 0);
    gtk_widget_set_sensitive(a->siguiente, a->base + TRAMO < o->n);
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(a->ir), 1, o->n);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->ir), a->indice+1);
    /* con algo que perder, cada PDF grande queda copiado: guardar ya no depende de que nadie lo cambie */
    for (guint i = 0; a->historia.actual > 0 && i < a->pdfs->len; i++) {
        origen_orden *f = g_ptr_array_index(a->pdfs, i);
        kv_doc *pdf = f->pdf ? f->pdf : a->compuesto ? a->compuesto : a->v->doc->pdf;
        if (pdf) kv_doc_asegurar(pdf, g_get_user_cache_dir());
    }
    advertencias(a);
    pedir_muestra(a);
}

static void marcar(GtkTreeModel *m, GtkTreePath *ruta, GtkTreeIter *fila, gpointer datos) {
    (void)m; (void)fila;
    organizador *a = datos;
    int i = a->base + gtk_tree_path_get_indices(ruta)[0];
    a->modelo->sel[i] = 1;
}

static void seleccion(GtkTreeSelection *sel, organizador *a) {
    if (a->ajustando || !a->dialogo || a->escribiendo || a->cargando) return;
    orden *o = a->modelo;
    GdkModifierType estado = 0;
    gtk_get_current_event_state(&estado);
    if (estado & GDK_CONTROL_MASK) memset(o->sel + a->base, 0, MIN(TRAMO, o->n - a->base));
    else memset(o->sel, 0, (size_t)o->n);
    gtk_tree_selection_selected_foreach(sel, marcar, a);
    int k = 0;
    for (int i = 0; i < o->n; i++) k += !!o->sel[i];
    a->cantidad = k;
    GtkTreePath *p = NULL;
    gtk_tree_view_get_cursor(GTK_TREE_VIEW(a->lista), &p, NULL);
    int i = p ? a->base + gtk_tree_path_get_indices(p)[0] : -1;
    if (p) gtk_tree_path_free(p);
    a->indice = i >= 0 && i < o->n && o->sel[i] ? i : primera(o);
    mensaje_organizador(a, NULL);
    estado_organizador(a);
}

static void presentar_lista(organizador *a, int indice) {
    orden *o = a->modelo;
    a->ajustando = true;
    a->indice = CLAMP(indice, 0, o->n-1);
    int anterior = a->base;
    a->base = a->indice / TRAMO * TRAMO;
    int n = MIN(TRAMO, o->n - a->base);
    a->cantidad = 0;
    for (int i = 0; i < o->n; i++) a->cantidad += !!o->sel[i];
    GtkTreeView *t = GTK_TREE_VIEW(a->lista);
    GtkTreeSelection *sel = gtk_tree_view_get_selection(t);
    GtkListStore *filas = GTK_LIST_STORE(gtk_tree_view_get_model(t));
    bool nueva = !filas || gtk_tree_model_iter_n_children(GTK_TREE_MODEL(filas), NULL) != n;
    bool varios = numero_pdfs(a) > 1;
    gtk_tree_view_column_set_visible(a->columna_pdf, varios);
    gtk_widget_set_size_request(gtk_widget_get_parent(a->lista), varios ? 390 : 314, 180);
    gtk_widget_set_has_tooltip(a->lista, varios);
    if (nueva) filas = gtk_list_store_new(4, G_TYPE_INT, G_TYPE_INT, G_TYPE_STRING, G_TYPE_STRING);
    GtkTreeIter it;
    if (!nueva) gtk_tree_model_get_iter_first(GTK_TREE_MODEL(filas), &it);
    for (int i = 0; i < n; i++) {
        int p = a->base + i;
        kv_copiada h = o->hojas[p];
        static const char *const giro[] = {"0°", "90°", "180°", "270°"};
        if (nueva) gtk_list_store_append(filas, &it);
        else if (i) gtk_tree_model_iter_next(GTK_TREE_MODEL(filas), &it);
        if (!nueva && anterior == a->base && a->filas[i].pagina == h.pagina && a->filas[i].giro == h.giro)
            continue;
        a->filas[i] = h;
        origen_orden *f = origen_de(a, h.pagina);
        gtk_list_store_set(filas, &it, POSICION, p+1, ORIGINAL, h.pagina-f->base+1,
                           GIRO, giro[h.giro/90], DOCUMENTO, f->rotulo, -1);
    }
    if (nueva) {
        gtk_tree_view_set_model(t, GTK_TREE_MODEL(filas));
        g_object_unref(filas);
    }
    GtkTreePath *ruta = gtk_tree_path_new_from_indices(a->indice - a->base, -1);
    gtk_tree_view_set_cursor(t, ruta, NULL, FALSE);
    gtk_tree_selection_unselect_all(sel);
    for (int i = 0; i < n;) {
        if (!o->sel[a->base+i]) { i++; continue; }
        int inicio = i;
        while (i < n && o->sel[a->base+i]) i++;
        GtkTreePath *de = gtk_tree_path_new_from_indices(inicio, -1);
        GtkTreePath *hasta = gtk_tree_path_new_from_indices(i - 1, -1);
        gtk_tree_selection_select_range(sel, de, hasta);
        gtk_tree_path_free(de);
        gtk_tree_path_free(hasta);
    }
    gtk_tree_view_scroll_to_cell(t, ruta, NULL, FALSE, 0, 0);
    gtk_tree_path_free(ruta);
    a->ajustando = false;
    mensaje_organizador(a, NULL);
    estado_organizador(a);
}

void registrar_orden(organizador *a, orden *o, const char *error) {
    if (!o) { mensaje_organizador(a, T(error)); return; }
    if (!orden_recordar(&a->historia, o)) { mensaje_organizador(a, NULL); return; }
    a->modelo = o;
    g_ptr_array_set_size(a->pdfs, numero_pdfs(a));
    actualizar_origenes(a);
    presentar_lista(a, primera(o));
    gtk_widget_grab_focus(a->lista);
}

static void aplicar(organizador *a, paso_orden paso) {
    if (a->escribiendo || a->cargando || !gtk_widget_get_sensitive(a->acciones[paso])) return;
    GtkSpinButton *destino = GTK_SPIN_BUTTON(a->destino);
    if (paso == OR_MOVER) gtk_spin_button_update(destino);
    const char *error = NULL;
    orden *o = orden_cambiar(a->modelo, paso, gtk_spin_button_get_value_as_int(destino)-1, &error);
    registrar_orden(a, o, error);
}

static void recuperar(organizador *a, int paso) {
    if (a->escribiendo || a->cargando) return;
    orden *o = orden_recuperar(&a->historia, paso);
    if (!o) return;
    a->modelo = o;
    actualizar_origenes(a);
    presentar_lista(a, primera(o));
    gtk_widget_grab_focus(a->lista);
}

static void usar_intervalos(organizador *a, bool agregar) {
    if (a->escribiendo || a->cargando) return;
    int i = gtk_combo_box_get_active(GTK_COMBO_BOX(a->elegir_pdf));
    if (i < 0 || i >= numero_pdfs(a)) return;
    origen_orden *f = g_ptr_array_index(a->pdfs, i);
    const char *error = NULL;
    const char *s = gtk_entry_get_text(GTK_ENTRY(a->numeros));
    orden *o = orden_desde_pdf(a->modelo, f->base, f->paginas, s, agregar, &error);
    if (o) {
        gtk_popover_popdown(GTK_POPOVER(a->intervalos));
        registrar_orden(a, o, NULL);
        gtk_widget_grab_focus(a->lista);
    } else {
        GtkWidget *nota = g_object_get_data(G_OBJECT(a->numeros), "nota");
        gtk_label_set_text(GTK_LABEL(nota), T(error));
        gtk_widget_grab_focus(a->numeros);
        anunciar(a->numeros, T(error));
    }
}

static void ir(organizador *a, int i) {
    orden *o = a->modelo;
    if (a->escribiendo || a->cargando || i < 0 || i >= o->n) return;
    memset(o->sel, 0, (size_t)o->n);
    o->sel[i] = 1;
    presentar_lista(a, i);
    gtk_widget_grab_focus(a->lista);
}

static void pulsar(GtkButton *b, organizador *a) {
    GtkWidget *w = GTK_WIDGET(b);
    if (w == a->agregar) elegir_pdf_orden(a);
    else if (w == a->deshacer || w == a->rehacer) recuperar(a, w == a->deshacer ? -1 : 1);
    else if (w == a->anterior) ir(a, a->base - TRAMO);
    else if (w == a->siguiente) ir(a, a->base + TRAMO);
    else for (int i = 0; i <= OR_ANTIHORARIO; i++)
        if (w == a->acciones[i]) { aplicar(a, (paso_orden)i); break; }
}

static void ir_numero(organizador *a) {
    gtk_spin_button_update(GTK_SPIN_BUTTON(a->ir));
    ir(a, gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(a->ir)) - 1);
}

static void mover_numero(organizador *a) {
    aplicar(a, OR_MOVER);
}

static gboolean atajo(GtkWidget *dlg, GdkEventKey *ev, organizador *a) {
    if (a->escribiendo || a->cargando || (ev->state & GDK_MOD1_MASK)) return FALSE;
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(dlg));
    guint k = gdk_keyval_to_lower(ev->keyval);
    bool ctrl = ev->state & GDK_CONTROL_MASK, may = ev->state & GDK_SHIFT_MASK;
    if (ctrl && k == GDK_KEY_o) { elegir_pdf_orden(a); return TRUE; }
    if (ctrl && k == GDK_KEY_l) {
        gtk_popover_popup(GTK_POPOVER(a->intervalos));
        gtk_widget_grab_focus(a->numeros);
        gtk_editable_select_region(GTK_EDITABLE(a->numeros), 0, -1);
        return TRUE;
    }
    if (GTK_IS_EDITABLE(foco)) return FALSE;
    if (ctrl && k == GDK_KEY_z) recuperar(a, may ? 1 : -1);
    else if (ctrl && k == GDK_KEY_y) recuperar(a, 1);
    else if (ctrl && k == GDK_KEY_s && a->listo) gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    else if (ctrl && k == GDK_KEY_a) {
        memset(a->modelo->sel, 1, (size_t)a->modelo->n);
        presentar_lista(a, a->indice);
    } else if (foco != a->lista) return FALSE;
    else if (ctrl && k == GDK_KEY_d) aplicar(a, OR_DUPLICAR);
    else if (ctrl && k == GDK_KEY_Up) aplicar(a, OR_SUBIR);
    else if (ctrl && k == GDK_KEY_Down) aplicar(a, OR_BAJAR);
    else if (!ctrl && k == GDK_KEY_r) aplicar(a, may ? OR_ANTIHORARIO : OR_HORARIO);
    else if (!ctrl && k == GDK_KEY_Delete) aplicar(a, OR_QUITAR);
    else if (ctrl && k == GDK_KEY_Page_Down) ir(a, a->base + TRAMO);
    else if (ctrl && k == GDK_KEY_Page_Up) ir(a, a->base - TRAMO);
    else if (ctrl && k == GDK_KEY_Home) ir(a, 0);
    else if (ctrl && k == GDK_KEY_End) ir(a, a->modelo->n - 1);
    else return FALSE;
    return TRUE;
}

static void destino_elegido(GtkDialog *dlg, int respuesta, organizador *a) {
    if (respuesta == GTK_RESPONSE_ACCEPT && a->dialogo) {
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        copiar_orden_en(a, ruta);
        g_free(ruta);
    }
    cerrar_selector(dlg);
}

static void respuesta(GtkDialog *dlg, int codigo, organizador *a) {
    if (codigo != GTK_RESPONSE_ACCEPT) { gtk_widget_destroy(GTK_WIDGET(dlg)); return; }
    if (!a->listo || a->escribiendo || a->cargando) return;
    GtkWidget *w = selector_copia(GTK_WINDOW(dlg), a->v->doc->ruta, T("Guardar las páginas organizadas"), T("páginas"));
    g_signal_connect(w, "response", G_CALLBACK(destino_elegido), a);
    gtk_widget_show_all(w);
}

static GtkWidget *etiqueta(const char *s, int ancho) {
    GtkWidget *l = gtk_label_new(s);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), ancho);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    return l;
}

static GtkWidget *boton_orden(organizador *a, const char *texto, const char *icono, const char *ayuda) {
    GtkWidget *b = icono ? boton_simbolo(icono) :
                           gtk_button_new_with_mnemonic(texto);
    if (icono) nombre_accesible(b, ayuda);
    gtk_widget_set_tooltip_text(b, ayuda);
    g_signal_connect(b, "clicked", G_CALLBACK(pulsar), a);
    return b;
}

static void reemplazar(organizador *a) { usar_intervalos(a, false); }
static void agregar_tramo(organizador *a) { usar_intervalos(a, true); }

static void actualizar_rango(organizador *a) {
    int i = gtk_combo_box_get_active(GTK_COMBO_BOX(a->elegir_pdf));
    if (i < 0 || i >= numero_pdfs(a)) return;
    const origen_orden *f = g_ptr_array_index(a->pdfs, i);
    int n = f->paginas;
    char *t = g_strdup_printf(T("Páginas del PDF, de 1 a %d"), n);
    gtk_label_set_text(GTK_LABEL(a->rango), t);
    nombre_accesible(a->numeros, t);
    g_free(t);
    gtk_entry_set_placeholder_text(GTK_ENTRY(a->numeros), n == 1 ? "1, 1" : n == 2 ? "2, 1" :
                                   n < 11 ? "3-1, 2" : "1-3, 8, 11-9");
    GtkWidget *nota = g_object_get_data(G_OBJECT(a->numeros), "nota");
    gtk_label_set_text(GTK_LABEL(nota), T("Intro reemplaza la lista y los giros. Ctrl+Z deshace el cambio."));
}

static void elegir_origen(organizador *a) {
    GtkComboBoxText *c = GTK_COMBO_BOX_TEXT(a->elegir_pdf);
    gtk_combo_box_text_remove_all(c);
    int n = numero_pdfs(a);
    for (int i = 0; i < n; ++i) {
        origen_orden *f = g_ptr_array_index(a->pdfs, i);
        gtk_combo_box_text_append_text(c, f->rotulo);
    }
    const origen_orden *f = origen_de(a, a->modelo->hojas[a->indice].pagina);
    gtk_combo_box_set_active(GTK_COMBO_BOX(c), f->indice);
    gtk_widget_set_visible(a->elegir_pdf, n > 1);
}

static GtkWidget *intervalos(organizador *a) {
    GtkWidget *b = gtk_menu_button_new();
    gtk_button_set_label(GTK_BUTTON(b), T("Intervalos…"));
    gtk_widget_set_tooltip_text(b, T("Indicar páginas e intervalos de un PDF (Ctrl+L)"));
    a->intervalos = gtk_popover_new(b);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(b), a->intervalos);
    GtkWidget *c = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(c), 12);
    a->elegir_pdf = gtk_combo_box_text_new();
    nombre_accesible(a->elegir_pdf, T("PDF de origen"));
    GList *celdas = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(a->elegir_pdf));
    for (GList *p = celdas; p; p = p->next) if (GTK_IS_CELL_RENDERER_TEXT(p->data))
        g_object_set(p->data, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, "max-width-chars", 34, NULL);
    g_list_free(celdas);
    gtk_container_add(GTK_CONTAINER(c), a->elegir_pdf);
    a->rango = etiqueta(NULL, 38);
    gtk_container_add(GTK_CONTAINER(c), a->rango);
    a->numeros = gtk_entry_new();
    gtk_container_add(GTK_CONTAINER(c), a->numeros);
    GtkWidget *nota = etiqueta(NULL, 37);
    gtk_container_add(GTK_CONTAINER(c), nota);
    g_object_set_data(G_OBJECT(a->numeros), "nota", nota);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *usar = gtk_button_new_with_mnemonic(T("_Reemplazar lista"));
    GtkWidget *sumar = gtk_button_new_with_mnemonic(T("Añadir al _final"));
    gtk_container_add(GTK_CONTAINER(fila), usar);
    gtk_container_add(GTK_CONTAINER(fila), sumar);
    gtk_container_add(GTK_CONTAINER(c), fila);
    g_signal_connect_swapped(a->elegir_pdf, "changed", G_CALLBACK(actualizar_rango), a);
    g_signal_connect_swapped(a->intervalos, "show", G_CALLBACK(elegir_origen), a);
    g_signal_connect_swapped(a->numeros, "activate", G_CALLBACK(reemplazar), a);
    g_signal_connect_swapped(usar, "clicked", G_CALLBACK(reemplazar), a);
    g_signal_connect_swapped(sumar, "clicked", G_CALLBACK(agregar_tramo), a);
    gtk_container_add(GTK_CONTAINER(a->intervalos), c);
    gtk_widget_show_all(c);
    elegir_origen(a);
    return b;
}

static GtkWidget *herramientas(organizador *a) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    a->agregar = boton_orden(a, T("_Añadir PDF…"), NULL, T("Incorporar otro documento al final (Ctrl+O)"));
    gtk_container_add(GTK_CONTAINER(fila), a->agregar);
    gtk_container_add(GTK_CONTAINER(fila), intervalos(a));
    struct accion { paso_orden paso; const char *texto, *icono, *ayuda; };
    static const struct accion acciones[] = {
        {OR_EXTRAER, "_Extraer", NULL, "Conservar en la copia solo la selección"},
        {OR_QUITAR, "_Quitar", NULL, "Quitar de la copia las páginas seleccionadas (Supr)"},
        {OR_DUPLICAR, "_Duplicar", NULL, "Duplicar cada bloque seleccionado (Ctrl+D)"},
        {OR_SUBIR, NULL, "go-up-symbolic", "Subir una posición (Ctrl+↑)"},
        {OR_BAJAR, NULL, "go-down-symbolic", "Bajar una posición (Ctrl+↓)"},
        {OR_ANTIHORARIO, NULL, "object-rotate-left-symbolic", "Girar 90° a la izquierda (Mayús+R)"},
        {OR_HORARIO, NULL, "object-rotate-right-symbolic", "Girar 90° a la derecha (R)"}
    };
    for (guint i = 0; i < G_N_ELEMENTS(acciones); i++) {
        const struct accion *p = acciones+i;
        GtkWidget *b = a->acciones[p->paso] = boton_orden(a, T(p->texto), p->icono, T(p->ayuda));
        if (p->paso == OR_SUBIR || p->paso == OR_ANTIHORARIO) gtk_widget_set_margin_start(b, 5);
        gtk_container_add(GTK_CONTAINER(fila), b);
    }
    return fila;
}

static GtkWidget *numero(const char *nombre) {
    GtkWidget *s = gtk_spin_button_new_with_range(1, 1, 1);
    nombre_accesible(s, nombre);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(s), 4);
    gtk_entry_set_max_width_chars(GTK_ENTRY(s), 8);
    return s;
}

static GtkWidget *lista(organizador *a) {
    GtkWidget *c = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    a->resumen = gtk_label_new(NULL);
    gtk_widget_set_tooltip_text(a->resumen, T("Páginas seleccionadas del total de la copia"));
    gtk_container_add(GTK_CONTAINER(fila), a->resumen);
    a->acciones[OR_MOVER] = boton_orden(a, T("_Mover a"), NULL, T("Mover la selección a la posición indicada"));
    a->destino = numero(T("Posición de la primera página de la selección"));
    g_signal_connect_swapped(a->destino, "activate", G_CALLBACK(mover_numero), a);
    gtk_box_pack_end(GTK_BOX(fila), a->destino, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(fila), a->acciones[OR_MOVER], FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(c), fila);
    GtkWidget *t = a->lista = gtk_tree_view_new();
    nombre_accesible(t, T("Páginas de la copia"));
    gtk_style_context_add_class(gtk_widget_get_style_context(t), "kv-orden");
    ayuda_filas(t, DOCUMENTO);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(t), FALSE);
    gtk_tree_view_set_headers_clickable(GTK_TREE_VIEW(t), FALSE);
    const char *titulos[] = {"Posición", "Original", "Giro", "PDF de origen"};
    const int columnas[] = {POSICION, DOCUMENTO, ORIGINAL, GIRO};
    const int anchos[] = {89, 84, 64, 130};
    for (guint j = 0; j < G_N_ELEMENTS(columnas); j++) {
        int i = columnas[j];
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        g_object_set(r, "xalign", i == DOCUMENTO ? 0.f : .5f, "ypad", 5u, NULL);
        GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes(T(titulos[i]), r, "text", i, NULL);
        if (i == DOCUMENTO) {
            a->columna_pdf = col;
            g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_MIDDLE, NULL);
        }
        gtk_tree_view_column_set_alignment(col, i == DOCUMENTO ? 0.f : .5f);
        gtk_tree_view_column_set_expand(col, TRUE);
        gtk_tree_view_column_set_sizing(col, GTK_TREE_VIEW_COLUMN_FIXED);
        gtk_tree_view_column_set_fixed_width(col, anchos[i]);
        gtk_tree_view_append_column(GTK_TREE_VIEW(t), col);
    }
    gtk_tree_view_set_fixed_height_mode(GTK_TREE_VIEW(t), TRUE);
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(t));
    gtk_tree_selection_set_mode(sel, GTK_SELECTION_MULTIPLE);
    g_signal_connect(sel, "changed", G_CALLBACK(seleccion), a);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_widget_set_size_request(scroll, 314, 180);
    gtk_container_add(GTK_CONTAINER(scroll), t);
    gtk_box_pack_start(GTK_BOX(c), scroll, TRUE, TRUE, 0);
    a->tramos = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    a->anterior = boton_orden(a, NULL, "go-previous-symbolic", T("Tramo anterior (Ctrl+Re Pág)"));
    a->siguiente = boton_orden(a, NULL, "go-next-symbolic", T("Tramo siguiente (Ctrl+Av Pág)"));
    a->ir = numero(T("Ir a la posición de la copia"));
    g_signal_connect_swapped(a->ir, "activate", G_CALLBACK(ir_numero), a);
    gtk_container_add(GTK_CONTAINER(a->tramos), a->anterior);
    gtk_container_add(GTK_CONTAINER(a->tramos), gtk_label_new(T("Ir a")));
    gtk_box_pack_start(GTK_BOX(a->tramos), a->ir, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(a->tramos), a->siguiente);
    gtk_container_add(GTK_CONTAINER(c), a->tramos);
    gtk_container_add(GTK_CONTAINER(c), etiqueta(T("Usa Ctrl o Mayús para seleccionar varias."), 44));
    return c;
}

static void al_cerrar(GtkWidget *dlg, organizador *a) {
    (void)dlg;
    a->v->organizador = a->dialogo = NULL;
    if (a->espera) { g_source_remove(a->espera); a->espera = 0; }
}

void organizar_paginas(ventana *v) {
    if (!v->doc || v->organizador || v->presentacion || preparando_anotacion(v)) return;
    if (v->doc->guardando) { aviso(v, T("Ya se está guardando una copia.")); return; }
    int pagina = kv_vista_pagina(v->doc->vista);
    const char *error = NULL;
    orden *o = orden_inicial(v->doc->paginas, pagina, &error);
    if (!o) { aviso(v, T(error)); return; }
    detener_gestos(v);
    organizador *a = g_new0(organizador, 1);
    a->refs = 1;
    a->v = v;
    a->pintada = -1;
    a->modelo = o;
    orden_recordar(&a->historia, o);
    iniciar_origenes(a);
    GtkWidget *dlg = a->dialogo = v->organizador = gtk_dialog_new_with_buttons(T("Organizar páginas"),
        GTK_WINDOW(v->marco), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR,
        T("_Cancelar"), GTK_RESPONSE_CANCEL, T("_Guardar copia…"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 764, 562);
    g_object_set_data_full(G_OBJECT(dlg), "organizador", a, soltar_organizador);
    g_signal_connect(dlg, "destroy", G_CALLBACK(al_cerrar), a);
    g_signal_connect(dlg, "response", G_CALLBACK(respuesta), a);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(atajo), a);
    a->guardar = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    gtk_style_context_add_class(gtk_widget_get_style_context(a->guardar), "suggested-action");
    GtkHeaderBar *barra = GTK_HEADER_BAR(gtk_dialog_get_header_bar(GTK_DIALOG(dlg)));
    a->deshacer = boton_orden(a, NULL, "edit-undo-symbolic", T("Deshacer (Ctrl+Z)"));
    a->rehacer = boton_orden(a, NULL, "edit-redo-symbolic", T("Rehacer (Ctrl+Mayús+Z)"));
    gtk_header_bar_pack_start(barra, a->deshacer);
    gtk_header_bar_pack_start(barra, a->rehacer);
    gtk_widget_show_all(GTK_WIDGET(barra));
    GtkWidget *c = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(c), 12);
    gtk_box_set_spacing(GTK_BOX(c), 8);
    a->contenido = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_box_pack_start(GTK_BOX(c), a->contenido, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(a->contenido), herramientas(a));
    GtkWidget *columnas = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_box_pack_start(GTK_BOX(a->contenido), columnas, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(columnas), lista(a), FALSE, FALSE, 0);
    GtkWidget *derecha = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_box_pack_start(GTK_BOX(columnas), derecha, TRUE, TRUE, 0);
    a->papel = gtk_drawing_area_new();
    gtk_widget_set_size_request(a->papel, 212, 200);
    atk_object_set_role(gtk_widget_get_accessible(a->papel), ATK_ROLE_IMAGE);
    g_signal_connect(a->papel, "draw", G_CALLBACK(mostrar_muestra), a);
    gtk_box_pack_start(GTK_BOX(derecha), a->papel, TRUE, TRUE, 0);
    a->pie = gtk_label_new(T("Preparando la vista previa…"));
    gtk_label_set_ellipsize(GTK_LABEL(a->pie), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(a->pie), 36);
    gtk_container_add(GTK_CONTAINER(derecha), a->pie);
    a->avisos = etiqueta(NULL, 78);
    a->error = etiqueta(NULL, 78);
    gtk_widget_set_no_show_all(a->avisos, TRUE);
    gtk_widget_set_no_show_all(a->error, TRUE);
    gtk_container_add(GTK_CONTAINER(c), a->avisos);
    gtk_container_add(GTK_CONTAINER(c), a->error);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    presentar_lista(a, pagina);
    gtk_widget_grab_focus(a->lista);
    preparar_organizador(a);
}
