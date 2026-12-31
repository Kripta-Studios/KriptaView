/* SPDX-License-Identifier: AGPL-3.0-only */
/* F7 presenta el texto de la página en un control nativo con cursor,
 * selección y AtkText. F8 ofrece enlaces, notas y campos sin añadir una
 * parada de tabulador por cada objeto del PDF. */
#include "lector.h"
#include <stdlib.h>
#include <string.h>

enum { ROTULO, NUMERO, COLUMNAS };

/* El texto visible y su nombre siguen disponibles con versiones antiguas
 * de ATK. No mover el foco para anunciar resultados ni errores. */
void anunciar(GtkWidget *w, const char *mensaje) {
    if (!gtk_widget_get_mapped(w) || !mensaje || !*mensaje) return;
    AtkObject *a = gtk_widget_get_accessible(w);
#if ATK_CHECK_VERSION(2, 50, 0)
    if (g_signal_lookup("notification", ATK_TYPE_OBJECT)) {
        g_signal_emit_by_name(a, "notification", mensaje, ATK_LIVE_POLITE);
        return;
    }
#endif
    if (g_signal_lookup("announcement", ATK_TYPE_OBJECT)) g_signal_emit_by_name(a, "announcement", mensaje);
}

/* El índice, las notas y los nombres de PDF son texto plano. La columna
 * de ayuda automática de GtkTreeView interpretaría sus signos como marcado.
 * Pedir solo la fila bajo el puntero o el foco evita duplicar el modelo. */
static gboolean ayuda_fila(GtkWidget *w, int x, int y, gboolean teclado, GtkTooltip *ayuda, gpointer datos) {
    GtkTreeView *arbol = GTK_TREE_VIEW(w);
    GtkTreeModel *m;
    GtkTreeIter fila;
    GtkTreePath *ruta;
    if (!gtk_tree_view_get_tooltip_context(arbol, &x, &y, teclado, &m, &ruta, &fila)) return FALSE;
    char *texto = NULL;
    gtk_tree_model_get(m, &fila, GPOINTER_TO_INT(datos), &texto, -1);
    bool si = texto && *texto;
    if (si) {
        gtk_tooltip_set_text(ayuda, texto);
        gtk_tree_view_set_tooltip_row(arbol, ayuda, ruta);
    }
    gtk_tree_path_free(ruta);
    g_free(texto);
    return si;
}

void ayuda_filas(GtkWidget *arbol, int columna) {
    gtk_widget_set_has_tooltip(arbol, TRUE);
    g_signal_connect(arbol, "query-tooltip", G_CALLBACK(ayuda_fila), GINT_TO_POINTER(columna));
}

struct lectura {
    ventana *v;
    GtkWidget *dialogo, *pila, *texto, *lista, *estado, *anterior, *siguiente, *modo, *usar;
    int pagina;
    bool elementos, nota;
    char *contenido;
    int *posiciones;
    capa *c;
    const kv_nota *notas;
    int n_notas;
    GCancellable *pendiente;
    guint continuar, refrescar;
    int proximo_campo, hasta_campo;
    int agregado;
    int puntos;
    size_t bytes;
};

typedef struct consulta_pagina {
    guint id;
    GCancellable *cancelar;
    bool extraer;
    capa *c;
    char *texto;
    int *posiciones;
} consulta_pagina;

static void cancelar_lote(lectura *l) {
    if (l->continuar) g_source_remove(l->continuar);
    if (l->refrescar) g_source_remove(l->refrescar);
    l->continuar = 0;
    l->refrescar = 0;
}

static void soltar_pagina(lectura *l) {
    cancelar_lote(l);
    if (l->pendiente) g_cancellable_cancel(l->pendiente);
    g_clear_object(&l->pendiente);
    g_clear_pointer(&l->c, soltar_capa);
    g_clear_pointer(&l->contenido, free);
    g_clear_pointer(&l->posiciones, free);
}

static void al_cerrar(GtkWidget *w, lectura *l) {
    (void)w;
    l->v->lector = NULL;
    soltar_pagina(l);
}

void cerrar_lectura(ventana *v) {
    if (v->lector) gtk_widget_destroy(v->lector->dialogo);
}

static void preparar(documento *d, gpointer datos) {
    consulta_pagina *p = datos;
    if (g_cancellable_is_cancelled(p->cancelar)) return;
    if (p->extraer) extraer_capa(d, p->c);
    if (g_cancellable_is_cancelled(p->cancelar)) return;
    const kv_texto *t = p->c->texto;
    if (t && kv_texto_n(t)) p->texto = kv_texto_utf8_mapa(t, 0, kv_texto_n(t), &p->posiciones);
}

static void soltar_consulta(gpointer datos) {
    consulta_pagina *p = datos;
    g_object_unref(p->cancelar);
    soltar_capa(p->c);
    free(p->texto);
    free(p->posiciones);
    g_free(p);
}

static int numero_elementos(lectura *l) {
    l->n_notas = notas_pagina(l->v->doc, l->c, &l->notas);
    return l->c->n_enlaces + l->n_notas + l->c->n_campos + l->c->n_adjuntos;
}

static char *rotulo(lectura *l, int i) {
    const capa *c = l->c;
    if (i < c->n_enlaces) {
        const kv_enlace *e = enlace_de(c, i);
        return e->uri ? g_strdup_printf(T("Enlace · %s"), e->uri) :
                        g_strdup_printf(T("Enlace · Ir a la página %d"), e->destino.pagina+1);
    }
    i -= c->n_enlaces;
    if (i < l->n_notas) {
        const kv_nota *n = l->notas+i;
        return g_strdup_printf("%s · %s%s%s", clase_nota(n), n->autor ? n->autor : "",
                               n->autor && *n->autor ? " · " : "", n->texto && *n->texto ? n->texto : T("Sin comentario"));
    }
    i -= l->n_notas;
    if (i < c->n_campos) return describir_campo(l->c, i, l->v->doc);
    const kv_adjunto *a = c->adjuntos+i-c->n_campos;
    return g_strdup_printf(T("Adjunto · %s%s%s"), a->nombre, a->descripcion ? " · " : "",
                           a->descripcion ? a->descripcion : "");
}

static void enfocar(lectura *l, GtkWidget *w) {
    gtk_stack_set_visible_child(GTK_STACK(l->pila), gtk_widget_get_parent(w));
    gtk_widget_grab_focus(w);
}

static void estado(lectura *l, const char *s) {
    gtk_label_set_text(GTK_LABEL(l->estado), s);
    gtk_stack_set_visible_child(GTK_STACK(l->pila), l->estado);
    gtk_widget_grab_focus(l->estado);
}

static GtkListStore *modelo(lectura *l) {
    return GTK_LIST_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(l->lista)));
}

/* La lista puede estar ya abierta cuando llegan los totales. Actualizar
 * las filas creadas sin perder la selección ni empezar otra vez por arriba. */
static gboolean refrescar_campos(gpointer datos) {
    lectura *l = datos;
    int fin = MIN(l->hasta_campo, l->proximo_campo+80);
    GtkTreeIter it;
    GtkListStore *tabla = modelo(l);
    if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(tabla), &it, NULL, l->proximo_campo)) {
        while (l->proximo_campo < fin) {
            char *s = rotulo(l, l->proximo_campo++);
            g_strdelimit(s, "\r\n\t", ' ');
            gtk_list_store_set(tabla, &it, ROTULO, s, -1);
            g_free(s);
            if (!gtk_tree_model_iter_next(GTK_TREE_MODEL(tabla), &it)) break;
        }
        if (l->proximo_campo < l->hasta_campo) return G_SOURCE_CONTINUE;
    }
    l->refrescar = 0;
    return G_SOURCE_REMOVE;
}

void refrescar_campos_lectura(ventana *v) {
    lectura *l = v->lector;
    if (!l || !l->c || !l->elementos || !l->c->n_campos) return;
    l->proximo_campo = l->c->n_enlaces+l->n_notas;
    l->hasta_campo = MIN(l->agregado, l->proximo_campo+l->c->n_campos);
    if (!l->refrescar && l->proximo_campo < l->hasta_campo)
        l->refrescar = g_idle_add(refrescar_campos, l);
}

/* Mantener interactiva la ventana también con una lista larga de enlaces
 * o con miles de líneas de texto. */
static gboolean agregar_filas(gpointer datos) {
    lectura *l = datos;
    int n = numero_elementos(l), fin = MIN(n, l->agregado+80);
    while (l->agregado < fin) {
        int i = l->agregado++;
        char *s = rotulo(l, i);
        g_strdelimit(s, "\r\n\t", ' ');
        gtk_list_store_insert_with_values(modelo(l), NULL, -1, ROTULO, s, NUMERO, i, -1);
        g_free(s);
    }
    if (l->agregado < n) return G_SOURCE_CONTINUE;
    l->continuar = 0;
    return G_SOURCE_REMOVE;
}

static gboolean agregar_texto(gpointer datos) {
    lectura *l = datos;
    GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(l->texto));
    const char *s = l->contenido + l->agregado;
    size_t n = l->bytes - (size_t)l->agregado;
    if (n > 8192) {
        n = 8192;
        while (n && (s[n] & 0xc0) == 0x80) n--;
    }
    GtkTextIter fin;
    gtk_text_buffer_get_end_iter(b, &fin);
    gtk_text_buffer_insert(b, &fin, s, (int)n);
    l->agregado += (int)n;
    if (n && (size_t)l->agregado < l->bytes) return G_SOURCE_CONTINUE;
    l->continuar = 0;
    return G_SOURCE_REMOVE;
}

static void leer_desde_el_principio(lectura *l) {
    GtkTextView *w = GTK_TEXT_VIEW(l->texto);
    GtkTextBuffer *b = gtk_text_view_get_buffer(w);
    GtkTextIter it;
    gtk_text_buffer_get_start_iter(b, &it);
    gtk_text_buffer_place_cursor(b, &it);
    gtk_text_view_scroll_to_mark(w, gtk_text_buffer_get_insert(b), 0, TRUE, 0., 0.);
    enfocar(l, l->texto);
}

static void presentar_pagina(lectura *l, bool elementos) {
    gtk_button_set_label(GTK_BUTTON(l->usar), T("_Abrir elemento"));
    if (l->nota && elementos && l->c) {
        l->nota = false;
        gtk_button_set_label(GTK_BUTTON(l->modo), T("Ver _texto (F7)"));
        gtk_widget_show(l->usar);
        enfocar(l, l->lista);
        return;
    }
    cancelar_lote(l);
    l->elementos = elementos;
    l->nota = false;
    l->agregado = 0;
    int n = l->c ? numero_elementos(l) : 0;
    gtk_button_set_label(GTK_BUTTON(l->modo), elementos ? T("Ver _texto (F7)") : T("Ver _elementos (F8)"));
    gtk_widget_set_visible(l->usar, elementos && n > 0);
    const char *clase = elementos ? T("Elementos") : T("Texto");
    char *s = g_strdup_printf(T("%s · Página %d de %d"), clase, l->pagina+1, l->v->doc->paginas);
    gtk_window_set_title(GTK_WINDOW(l->dialogo), s);
    nombre_accesible(elementos ? l->lista : l->texto, s);
    g_free(s);
    if (!l->c) { estado(l, T("Preparando la página…")); return; }
    if (elementos) {
        if (!n) { estado(l, T("Esta página no contiene enlaces, notas, campos ni adjuntos.")); return; }
        gtk_list_store_clear(modelo(l));
        if (agregar_filas(l)) l->continuar = g_idle_add(agregar_filas, l);
        GtkTreePath *ruta = gtk_tree_path_new_first();
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(l->lista), ruta, NULL, FALSE);
        gtk_tree_path_free(ruta);
        enfocar(l, l->lista);
    } else {
        if (!l->contenido || !*l->contenido) {
            estado(l, T("Esta página no tiene texto seleccionable."));
            return;
        }
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(l->texto)), "", 0);
        l->bytes = strlen(l->contenido);
        if (agregar_texto(l)) l->continuar = g_idle_add(agregar_texto, l);
        leer_desde_el_principio(l);
    }
}

static void recibir(ventana *v, documento *d, gpointer datos) {
    (void)d;
    consulta_pagina *p = datos;
    lectura *l = v->lector;
    if (!l || p->id != v->id_lectura) return;
    g_clear_object(&l->pendiente);
    l->c = g_steal_pointer(&p->c);
    l->contenido = g_steal_pointer(&p->texto);
    l->posiciones = g_steal_pointer(&p->posiciones);
    presentar_pagina(l, l->elementos);
}

static void cargar(lectura *l, int pagina) {
    ventana *v = l->v;
    documento *d = v->doc;
    if (pagina < 0 || pagina >= d->paginas) return;
    soltar_pagina(l);
    if (l->pagina >= 0) ir_a(v, pagina);
    l->pagina = pagina;
    gtk_widget_set_sensitive(l->anterior, pagina > 0);
    gtk_widget_set_sensitive(l->siguiente, pagina+1 < d->paginas);
    presentar_pagina(l, l->elementos);
    consulta_pagina *p = g_new0(consulta_pagina, 1);
    l->pendiente = g_cancellable_new();
    p->cancelar = g_object_ref(l->pendiente);
    p->id = ++v->id_lectura;
    p->c = capa_de(d, pagina);
    if (p->c) g_atomic_int_inc(&p->c->refs);
    else {
        p->extraer = true;
        p->c = g_new0(capa, 1);
        p->c->refs = 1;
        p->c->pagina = pagina;
    }
    tarea(v, d, p, preparar, recibir, soltar_consulta);
}

static void usar_elemento(lectura *l) {
    if (!l->c || !l->elementos) return;
    GtkTreeIter fila;
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(l->lista));
    if (!gtk_tree_selection_get_selected(sel, NULL, &fila)) return;
    int i;
    gtk_tree_model_get(GTK_TREE_MODEL(modelo(l)), &fila, NUMERO, &i, -1);
    capa *c = l->c;
    if (i < 0 || i >= numero_elementos(l)) return;
    if (i >= c->n_enlaces && i < c->n_enlaces+l->n_notas) {
        const kv_nota *n = l->notas+i-c->n_enlaces;
        bool editable = n->id && l->v->doc->guardable == KV_OK;
        if (l->nota) {
            if (!editable) return;
            ventana *v = l->v;
            g_atomic_int_inc(&c->refs);
            cerrar_lectura(v);
            editar_nota(v, c->pagina, n);
            soltar_capa(c);
            return;
        }
        l->nota = true;
        gtk_button_set_label(GTK_BUTTON(l->modo), T("_Volver a la lista"));
        gtk_button_set_label(GTK_BUTTON(l->usar), T("_Editar anotación…"));
        gtk_widget_set_visible(l->usar, editable);
        nombre_accesible(l->texto, n->autor && *n->autor ? n->autor : clase_nota(n));
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(l->texto)),
                                 n->texto && *n->texto ? n->texto : T("Sin comentario"), -1);
        leer_desde_el_principio(l);
        return;
    }
    ventana *v = l->v;
    int n_notas = l->n_notas;
    g_atomic_int_inc(&c->refs);
    cerrar_lectura(v);
    if (i < c->n_enlaces) {
        const kv_enlace *e = enlace_de(c, i);
        abrir_destino(v, &e->destino, e->uri);
    } else {
        i -= c->n_enlaces+n_notas;
        if (i < c->n_campos) editar_campo(v, c, c->campos+i);
        else proponer_adjunto(v, c->adjuntos+i-c->n_campos);
    }
    soltar_capa(c);
}

static void abrir_fila(GtkTreeView *w, GtkTreePath *ruta, GtkTreeViewColumn *col, lectura *l) {
    (void)w; (void)ruta; (void)col;
    usar_elemento(l);
}

static void pulsar(GtkButton *b, lectura *l) {
    GtkWidget *w = GTK_WIDGET(b);
    if (w == l->usar) usar_elemento(l);
    else if (w == l->modo) presentar_pagina(l, l->nota || !l->elementos);
    else cargar(l, l->pagina+(w == l->siguiente ? 1 : -1));
}

/* GtkTextIter cuenta puntos de código. El texto limpio puede omitir un guion
 * o contener un salto añadido, así que los dos extremos pasan por el mapa. */
static void anotar_lectura(lectura *l, kv_nota_clase clase) {
    if (!l->c || !l->posiciones || l->elementos || l->nota) return;
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(l->texto));
    GtkTextIter a, b;
    if (!gtk_text_buffer_get_selection_bounds(buf, &a, &b)) {
        anunciar(l->texto, T("Selecciona el texto que quieres anotar"));
        return;
    }
    int desde = l->posiciones[gtk_text_iter_get_offset(&a)], hasta = l->posiciones[gtk_text_iter_get_offset(&b)];
    if (desde == hasta) { anunciar(l->texto, T("Selecciona también alguna letra")); return; }
    ventana *v = l->v;
    if (v->doc->guardable != KV_OK) { anunciar(l->texto, T("Este documento no admite anotaciones")); return; }
    int p = l->pagina;
    cerrar_lectura(v);
    if (v->presentacion) presentar(v, false);
    quitar_seleccion(v);
    v->seleccion = true;
    v->ancla = (cursor){p, desde};
    v->extremo = (cursor){p, hasta};
    gtk_widget_queue_draw(v->hoja);
    elegir_util(v, clase);
}

static void anotar_desde_menu(GtkMenuItem *elemento, lectura *l) {
    int clase = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(elemento), "clase"));
    anotar_lectura(l, (kv_nota_clase)clase);
}

static void menu_lectura(GtkTextView *texto, GtkWidget *menu, lectura *l) {
    if (!GTK_IS_MENU(menu) || l->elementos || !l->posiciones || l->v->doc->guardable != KV_OK ||
        !gtk_text_buffer_get_has_selection(gtk_text_view_get_buffer(texto))) return;
    static const char *const acciones[] = {NULL, "Resaltar", "Subrayar", "Tachar", "Comentar"};
    GtkWidget *separador = gtk_separator_menu_item_new();
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), separador);
    gtk_widget_show(separador);
    for (int i = KV_NOTA_RESALTADO; i <= KV_NOTA_ICONO; i++) {
        GtkWidget *elemento = gtk_menu_item_new_with_label(T(acciones[i]));
        g_object_set_data(G_OBJECT(elemento), "clase", GINT_TO_POINTER(i));
        g_signal_connect(elemento, "activate", G_CALLBACK(anotar_desde_menu), l);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), elemento);
        gtk_widget_show(elemento);
    }
}

static gboolean al_teclear(GtkWidget *w, GdkEventKey *ev, lectura *l) {
    (void)w;
    guint k = gdk_keyval_to_lower(ev->keyval);
    bool ctrl = ev->state & GDK_CONTROL_MASK;
    if (ctrl && !(ev->state & GDK_MOD1_MASK)) {
        kv_nota_clase clase = tecla_anotar(k, !!(ev->state & GDK_SHIFT_MASK));
        if (clase && clase <= KV_NOTA_ICONO && !l->elementos) { anotar_lectura(l, clase); return TRUE; }
        if (k == GDK_KEY_e && l->nota) { usar_elemento(l); return TRUE; }
    }
    if (ctrl && (!l->elementos || l->nota) &&
        (k == GDK_KEY_plus || k == GDK_KEY_equal || k == GDK_KEY_KP_Add ||
         k == GDK_KEY_minus || k == GDK_KEY_KP_Subtract || k == GDK_KEY_0 || k == GDK_KEY_KP_0)) {
        int delta = k == GDK_KEY_minus || k == GDK_KEY_KP_Subtract ? -2 : 2;
        l->puntos = k == GDK_KEY_0 || k == GDK_KEY_KP_0 ? 13 : CLAMP(l->puntos+delta, 9, 55);
        char css[64];
        g_snprintf(css, sizeof(css), "textview {font-size: %dpt;}", l->puntos);
        GtkCssProvider *p = g_object_get_data(G_OBJECT(l->texto), "escala");
        gtk_css_provider_load_from_data(p, css, -1, NULL);
        GtkTextView *t = GTK_TEXT_VIEW(l->texto);
        gtk_text_view_scroll_mark_onscreen(t, gtk_text_buffer_get_insert(gtk_text_view_get_buffer(t)));
    } else if (ctrl && (k == GDK_KEY_Page_Down || k == GDK_KEY_Page_Up))
        cargar(l, l->pagina+(k == GDK_KEY_Page_Down ? 1 : -1));
    else if (k == GDK_KEY_Escape && l->nota) presentar_pagina(l, true);
    else if (k == GDK_KEY_Escape || (ctrl && k == GDK_KEY_w)) cerrar_lectura(l->v);
    else if (k == GDK_KEY_F7 || k == GDK_KEY_F8) {
        if (!l->nota && l->elementos == (k == GDK_KEY_F8)) cerrar_lectura(l->v);
        else presentar_pagina(l, k == GDK_KEY_F8);
    } else return FALSE;
    return TRUE;
}

static GtkWidget *boton_lector(lectura *l, const char *rotulo, const char *icono, const char *nombre) {
    GtkWidget *b = icono ? boton_simbolo(icono) :
                           gtk_button_new_with_mnemonic(rotulo);
    if (nombre) {
        nombre_accesible(b, nombre);
        gtk_widget_set_tooltip_text(b, nombre);
    }
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    g_signal_connect(b, "clicked", G_CALLBACK(pulsar), l);
    return b;
}

static void desplazable(lectura *l, GtkWidget *w) {
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), w);
    gtk_container_add(GTK_CONTAINER(l->pila), scroll);
}

void abrir_lectura(ventana *v, bool elementos) {
    if (!v->doc || v->lector) return;
    detener_gestos(v);
    lectura *l = v->lector = g_new0(lectura, 1);
    l->v = v;
    l->pagina = -1;
    l->elementos = elementos;
    GtkWidget *dlg = l->dialogo = gtk_dialog_new_with_buttons(T("Lectura"), GTK_WINDOW(v->marco),
            GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR, NULL, NULL);
    g_object_set_data_full(G_OBJECT(dlg), "lectura", l, g_free);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 640, 520);
    GtkHeaderBar *barra = GTK_HEADER_BAR(gtk_dialog_get_header_bar(GTK_DIALOG(dlg)));
    gtk_header_bar_set_show_close_button(barra, TRUE);
    l->anterior = boton_lector(l, NULL, "go-previous-symbolic", T("Página anterior (Ctrl+Re Pág)"));
    l->siguiente = boton_lector(l, NULL, "go-next-symbolic", T("Página siguiente (Ctrl+Av Pág)"));
    gtk_header_bar_pack_start(barra, l->anterior);
    gtk_header_bar_pack_start(barra, l->siguiente);
    l->modo = boton_lector(l, T("Ver _elementos (F8)"), NULL, NULL);
    gtk_header_bar_pack_end(barra, l->modo);
    gtk_widget_show_all(GTK_WIDGET(barra));
    GtkWidget *caja = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    l->pila = gtk_stack_new();
    gtk_stack_set_homogeneous(GTK_STACK(l->pila), FALSE);
    gtk_box_pack_start(GTK_BOX(caja), l->pila, TRUE, TRUE, 0);
    l->estado = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(l->estado), TRUE);
    gtk_widget_set_can_focus(l->estado, TRUE);
    gtk_container_add(GTK_CONTAINER(l->pila), l->estado);
    l->texto = gtk_text_view_new();
    g_signal_connect(l->texto, "populate-popup", G_CALLBACK(menu_lectura), l);
    GtkTextView *t = GTK_TEXT_VIEW(l->texto);
    gtk_text_view_set_editable(t, FALSE);
    gtk_text_view_set_cursor_visible(t, TRUE);
    gtk_text_view_set_accepts_tab(t, FALSE);
    gtk_text_view_set_wrap_mode(t, GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(t, 26);
    gtk_text_view_set_right_margin(t, 26);
    gtk_text_view_set_top_margin(t, 20);
    gtk_text_view_set_bottom_margin(t, 20);
    gtk_text_view_set_pixels_below_lines(t, 4);
    gtk_style_context_add_class(gtk_widget_get_style_context(l->texto), "kv-lectura");
    l->puntos = 13;
    GtkCssProvider *escala = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(l->texto), GTK_STYLE_PROVIDER(escala),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION+1);
    g_object_set_data_full(G_OBJECT(l->texto), "escala", escala, g_object_unref);
    desplazable(l, l->texto);
    GtkListStore *m = gtk_list_store_new(COLUMNAS, G_TYPE_STRING, G_TYPE_INT);
    l->lista = gtk_tree_view_new_with_model(GTK_TREE_MODEL(m));
    g_object_unref(m);
    GtkTreeView *lista = GTK_TREE_VIEW(l->lista);
    gtk_tree_view_set_headers_visible(lista, FALSE);
    gtk_tree_view_set_search_column(lista, ROTULO);
    GtkCellRenderer *celda = gtk_cell_renderer_text_new();
    g_object_set(celda, "ellipsize", PANGO_ELLIPSIZE_END, "xpad", 16, "ypad", 9, NULL);
    GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes(T("Elemento"), celda, "text", ROTULO, NULL);
    gtk_tree_view_column_set_sizing(col, GTK_TREE_VIEW_COLUMN_FIXED);
    gtk_tree_view_column_set_expand(col, TRUE);
    gtk_tree_view_append_column(lista, col);
    gtk_tree_view_set_fixed_height_mode(lista, TRUE);
    ayuda_filas(l->lista, ROTULO);
    g_signal_connect(lista, "row-activated", G_CALLBACK(abrir_fila), l);
    desplazable(l, l->lista);
    l->usar = boton_lector(l, T("_Abrir elemento"), NULL, NULL);
    gtk_widget_set_halign(l->usar, GTK_ALIGN_END);
    gtk_widget_set_margin_end(l->usar, 8);
    gtk_widget_set_margin_top(l->usar, 5);
    gtk_widget_set_margin_bottom(l->usar, 5);
    gtk_box_pack_start(GTK_BOX(caja), l->usar, FALSE, FALSE, 0);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(al_teclear), l);
    g_signal_connect(dlg, "destroy", G_CALLBACK(al_cerrar), l);
    g_signal_connect_swapped(dlg, "response", G_CALLBACK(gtk_widget_destroy), dlg);
    gtk_widget_show_all(caja);
    cargar(l, kv_vista_pagina(v->doc->vista));
    tema_ventana(v, dlg);
    gtk_widget_show(dlg);
}

void cambiar_foco(ventana *v, bool atras) {
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
    GtkWidget *zonas[] = {v->hoja, v->buscar, v->notas.barra, v->lateral, v->flotante, v->barra, v->aviso};
    GtkWidget *anotar = colocando(v) ? v->notas.aceptar : v->notas.util[KV_NOTA_RESALTADO];
    GtkWidget *destinos[] = {v->hoja, v->consulta, anotar, v->miniaturas,
                             v->alternar_panel, v->salir, gtk_widget_get_visible(v->reabrir) ? v->reabrir : v->abrir_copia};
    int n = (int)G_N_ELEMENTS(zonas), actual = 0;
    /* Con el teclado se llega a la barra de abajo aunque se haya apartado. */
    ver_flotante(v, true);
    for (int i = 0; i < n; i++)
        if (foco == zonas[i] || (foco && gtk_widget_is_ancestor(foco, zonas[i]))) actual = i;
    for (int i = 1; i <= n; i++) {
        int siguiente = (actual+(atras ? n-i : i))%n;
        if (zonas[siguiente] == v->lateral) {
            if (gtk_widget_get_mapped(v->indice)) destinos[siguiente] = v->indice;
            else if (gtk_widget_get_mapped(v->marcas)) destinos[siguiente] = v->marcas;
            else if (gtk_widget_get_mapped(v->opcionales.arbol)) destinos[siguiente] = v->opcionales.arbol;
            else if (gtk_widget_get_mapped(v->adjuntos.lista)) destinos[siguiente] = v->adjuntos.lista;
        }
        GtkWidget *w = destinos[siguiente];
        if (gtk_widget_get_mapped(w) && gtk_widget_is_sensitive(w)) {
            gtk_widget_grab_focus(w);
            return;
        }
    }
}

typedef struct tecla { const char *accion, *combinacion; } tecla;

static void grupo(GtkWidget *lista, const char *titulo, const tecla *teclas) {
    for (const tecla *p = teclas; p->accion; p++) {
        GtkWidget *fila = gtk_list_box_row_new();
        GtkWidget *contenido = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
        gtk_container_set_border_width(GTK_CONTAINER(contenido), 7);
        GtkWidget *nombre = gtk_label_new(T(p->accion));
        gtk_label_set_line_wrap(GTK_LABEL(nombre), TRUE);
        gtk_label_set_xalign(GTK_LABEL(nombre), 0);
        GtkWidget *atajo = gtk_label_new(T(p->combinacion));
        gtk_style_context_add_class(gtk_widget_get_style_context(atajo), "kv-tecla");
        gtk_box_pack_start(GTK_BOX(contenido), nombre, TRUE, TRUE, 3);
        gtk_box_pack_end(GTK_BOX(contenido), atajo, FALSE, FALSE, 3);
        gtk_container_add(GTK_CONTAINER(fila), contenido);
        char *s = g_strdup_printf("%s · %s", T(p->accion), T(p->combinacion));
        nombre_accesible(fila, s);
        g_object_set_data_full(G_OBJECT(fila), "busqueda", g_utf8_casefold(s, -1), g_free);
        g_object_set_data_full(G_OBJECT(fila), "grupo", g_strdup(T(titulo)), g_free);
        gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(fila), FALSE);
        gtk_container_add(GTK_CONTAINER(lista), fila);
        g_free(s);
    }
}

static void encabezado(GtkListBoxRow *fila, GtkListBoxRow *antes, gpointer datos) {
    (void)datos;
    const char *nombre = g_object_get_data(G_OBJECT(fila), "grupo");
    if (antes && !g_strcmp0(nombre, g_object_get_data(G_OBJECT(antes), "grupo"))) {
        gtk_list_box_row_set_header(fila, NULL);
        return;
    }
    if (gtk_list_box_row_get_header(fila)) return;
    GtkWidget *titulo = gtk_label_new(nombre);
    gtk_label_set_xalign(GTK_LABEL(titulo), 0);
    gtk_widget_set_margin_start(titulo, 10);
    gtk_widget_set_margin_top(titulo, 12);
    gtk_widget_set_margin_bottom(titulo, 5);
    gtk_style_context_add_class(gtk_widget_get_style_context(titulo), "heading");
    gtk_widget_show(titulo);
    gtk_list_box_row_set_header(fila, titulo);
}

static gboolean filtrar(GtkListBoxRow *fila, gpointer datos) {
    const char *q = g_object_get_data(G_OBJECT(datos), "consulta");
    return !q || !*q || strstr(g_object_get_data(G_OBJECT(fila), "busqueda"), q);
}

static void buscar_atajo(GtkEntry *e, GtkListBox *lista) {
    g_object_set_data_full(G_OBJECT(lista), "consulta", g_utf8_casefold(gtk_entry_get_text(e), -1), g_free);
    gtk_list_box_invalidate_filter(lista);
}

void atajos(ventana *v) {
    GtkWidget *w = gtk_dialog_new_with_buttons(T("Atajos de teclado"), GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR, NULL, NULL);
    gtk_window_set_default_size(GTK_WINDOW(w), 500, 530);
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(gtk_dialog_get_header_bar(GTK_DIALOG(w))), TRUE);
    g_signal_connect_swapped(w, "response", G_CALLBACK(gtk_widget_destroy), w);
    GtkWidget *caja = gtk_dialog_get_content_area(GTK_DIALOG(w));
    GtkWidget *entrada = gtk_search_entry_new();
    nombre_accesible(entrada, T("Buscar un atajo de teclado"));
    gtk_entry_set_placeholder_text(GTK_ENTRY(entrada), T("Buscar acción o tecla"));
    gtk_widget_set_margin_start(entrada, 10);
    gtk_widget_set_margin_end(entrada, 10);
    gtk_widget_set_margin_top(entrada, 8);
    gtk_widget_set_margin_bottom(entrada, 8);
    gtk_box_pack_start(GTK_BOX(caja), entrada, FALSE, FALSE, 0);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_box_pack_start(GTK_BOX(caja), scroll, TRUE, TRUE, 0);
    GtkWidget *s = gtk_list_box_new();
    gtk_container_add(GTK_CONTAINER(scroll), s);
    nombre_accesible(s, T("Atajos de teclado"));
    gtk_list_box_set_placeholder(GTK_LIST_BOX(s), gtk_label_new(T("Sin coincidencias")));
    gtk_list_box_set_header_func(GTK_LIST_BOX(s), encabezado, NULL, NULL);
    gtk_list_box_set_filter_func(GTK_LIST_BOX(s), filtrar, s, NULL);
    g_signal_connect(entrada, "changed", G_CALLBACK(buscar_atajo), s);
    g_signal_connect_swapped(entrada, "stop-search", G_CALLBACK(gtk_widget_destroy), w);
    grupo(s, "Moverse", (const tecla[]){
        {"Página anterior", "Ctrl+Re Pág"}, {"Página siguiente", "Ctrl+Av Pág"},
        {"Principio del documento", "Ctrl+Inicio"}, {"Final del documento", "Ctrl+Fin"},
        {"Ir a la página", "Ctrl+Alt+G"}, {"Volver a la página de antes", "Alt+←"}, {"Adelante", "Alt+→"},
        {"Páginas, índice y marcadores", "F4"}, {"Añadir o quitar marcador", "Ctrl+D"},
        {"Quitar el marcador elegido en la lista", "Supr"}, {NULL, NULL}});
    grupo(s, "Ver", (const tecla[]){
        {"Acercar", "Ctrl++"}, {"Alejar", "Ctrl+-"}, {"Tamaño real", "Ctrl+0"},
        {"Ajustar al ancho", "Ctrl+9"}, {"Ajustar a la página", "Ctrl+8"},
        {"Girar a la derecha", "r"}, {"Girar a la izquierda", "Mayús+R"},
        {"Continua o por páginas", "c"}, {"Doble", "d"}, {"Primera página sola", "Mayús+D"}, {"Colores de la página", "i"},
        {"Pantalla completa", "F11"}, {"Presentación", "F5"}, {NULL, NULL}});
    grupo(s, "Documento", (const tecla[]){
        {"Abrir un PDF", "Ctrl+O"}, {"Volver a los recientes", "Alt+Inicio"},
        {"Guardar", "Ctrl+S"}, {"Guardar una copia", "Ctrl+Mayús+S"}, {"Imprimir", "Ctrl+P"},
        {"Organizar páginas y unir PDF", "Ctrl+Mayús+O"}, {"Comprobar firmas digitales", "F12"},
        {"Propiedades", "Ctrl+I"}, {"Volver a cargar", "Ctrl+R"}, {"Cerrar", "Ctrl+W"},
        {"Ver atajos", "F1"}, {NULL, NULL}});
    grupo(s, "Leer con el teclado", (const tecla[]){
        {"Recorrer zonas", "F6"}, {"Recorrer en sentido inverso", "Mayús+F6"},
        {"Leer el texto", "F7"}, {"Enlaces, notas, campos y adjuntos", "F8"},
        {"Volver al documento", "Escape"}, {NULL, NULL}});
    grupo(s, "Buscar y seleccionar", (const tecla[]){
        {"Buscar", "Ctrl+F"}, {"Siguiente resultado", "F3"}, {"Resultado anterior", "Mayús+F3"},
        {"Seleccionar todo", "Ctrl+A"}, {"Toda la página", "Ctrl+Mayús+A"}, {"Copiar", "Ctrl+C"},
        {"Menú de la selección", "Mayús+F10"},
        {"Herramienta de mano", "h"}, {"Seleccionar texto", "s"}, {NULL, NULL}});
    grupo(s, "Anotar", (const tecla[]){
        {"Resaltar", "Ctrl+Mayús+H"}, {"Subrayar", "Ctrl+U"}, {"Tachar", "Ctrl+Mayús+X"},
        {"Comentar o poner una nota", "Ctrl+Mayús+M"}, {"Dibujar", "Ctrl+Mayús+P"},
        {"Insertar imagen", "Ctrl+Mayús+I"}, {"Dibujar firma", "Ctrl+Mayús+D"},
        {"Colocar la nota en el centro", "Intro"}, {"Confirmar comentario", "Ctrl+Intro"},
        {"Editar la anotación abierta en F8", "Ctrl+E"},
        {"Mover la anotación", "Flechas"}, {"Mover diez puntos", "Mayús+Flechas"},
        {"Tamaño del sello", "+ / −"}, {"Confirmar posición", "Intro"},
        {"Salir de la herramienta", "Escape"},
        {"Deshacer", "Ctrl+Z"}, {"Rehacer", "Ctrl+Mayús+Z"}, {NULL, NULL}});
    tema_ventana(v, w);
    gtk_widget_show_all(w);
    gtk_widget_grab_focus(entrada);
}
