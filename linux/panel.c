/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <math.h>
#include <string.h>

/* El panel no crea un widget ni una textura por página. Su tamaño depende
 * de la pantalla aunque se esté leyendo un documento de miles de hojas. */
enum { FILA = 182, ANCHO = 122, ALTO = 143 };
enum { TITULO, DESTINO, COLUMNAS };

static char *ruta_marcas(const documento *d) {
    char *id = g_compute_checksum_for_string(G_CHECKSUM_SHA256, d->ruta, -1);
    if (d->version_firmada) {
        char *propio = g_strdup_printf("%s-%" G_GINT64_FORMAT, id, (gint64)d->version_firmada);
        g_free(id);
        id = propio;
    }
    char *ruta = g_build_filename(g_get_user_data_dir(), "kriptaview", "marcadores", id, NULL);
    g_free(id);
    return ruta;
}

void leer_marcas(documento *d) {
    d->marcas = g_array_new(FALSE, FALSE, sizeof(int));
    char *ruta = ruta_marcas(d);
    GKeyFile *datos = g_key_file_new();
    if (g_key_file_load_from_file(datos, ruta, G_KEY_FILE_NONE, NULL)) {
        gsize n = 0;
        int *paginas = g_key_file_get_integer_list(datos, "lector", "paginas", &n, NULL);
        int anterior = -1;
        for (gsize i = 0; i < n; i++) {
            /* Una recarga durante la escritura de un PDF puede mostrar
             * temporalmente menos páginas que la versión anterior. */
            if (paginas[i] > anterior) {
                anterior = paginas[i];
                g_array_append_val(d->marcas, anterior);
            }
        }
        g_free(paginas);
    }
    g_key_file_unref(datos);
    g_free(ruta);
}

/* Una cola por archivo, compartida por sus ventanas. Solo el hilo de GTK
 * modifica la lista. El escritor recibe una copia y no espera al cierre
 * para guardar. Una edición durante la escritura sustituye a la pendiente. */
struct marcadores {
    char *archivo;
    GArray *paginas;
    GSList *ventanas;
    bool en_curso, pendiente, fallo;
};

typedef struct escritura_marcas {
    struct marcadores *grupo;
    GArray *paginas;
    bool guardado;
} escritura_marcas;

static GSList *abiertos;

void conectar_marcas(ventana *v) {
    documento *d = v->doc;
    char *archivo = ruta_marcas(d);
    for (GSList *p = abiertos; p; p = p->next) {
        struct marcadores *m = p->data;
        if (strcmp(m->archivo, archivo)) continue;
        g_free(archivo);
        g_array_unref(d->marcas);
        d->marcas = g_array_ref(m->paginas);
        d->registro = m;
        m->ventanas = g_slist_prepend(m->ventanas, v);
        return;
    }
    struct marcadores *m = d->registro = g_new0(struct marcadores, 1);
    m->archivo = archivo;
    m->paginas = g_array_ref(d->marcas);
    m->ventanas = g_slist_prepend(NULL, v);
    abiertos = g_slist_prepend(abiertos, m);
}

static void escribir_marcas(documento *d, gpointer datos) {
    (void)d;
    escritura_marcas *e = datos;
    const char *ruta = e->grupo->archivo;
    char *carpeta = g_path_get_dirname(ruta);
    if (!g_mkdir_with_parents(carpeta, 0700)) {
        GKeyFile *clave = g_key_file_new();
        if (e->paginas->len)
            g_key_file_set_integer_list(clave, "lector", "paginas", (int *)e->paginas->data, e->paginas->len);
        else g_key_file_set_string(clave, "lector", "paginas", "");
        e->guardado = g_key_file_save_to_file(clave, ruta, NULL);
        g_key_file_unref(clave);
    }
    g_free(carpeta);
}

static void guardar_pendientes(struct marcadores *m);

static void fin_marcas(gpointer datos) {
    escritura_marcas *e = datos;
    struct marcadores *m = e->grupo;
    m->en_curso = false;
    m->fallo = !e->guardado;
    if (m->fallo && !m->pendiente) {
        for (GSList *p = m->ventanas; p; p = p->next)
            aviso(p->data, "No se pudieron guardar los marcadores en el equipo.");
        if (!m->ventanas) g_warning("No se pudieron guardar los marcadores.");
    }
    g_array_unref(e->paginas);
    g_free(e);
    guardar_pendientes(m);
}

static void guardar_pendientes(struct marcadores *m) {
    if (m->en_curso) return;
    if (m->pendiente) {
        m->pendiente = false;
        m->en_curso = true;
        escritura_marcas *e = g_new0(escritura_marcas, 1);
        e->grupo = m;
        e->paginas = g_array_sized_new(FALSE, FALSE, sizeof(int), m->paginas->len);
        if (m->paginas->len) g_array_append_vals(e->paginas, m->paginas->data, m->paginas->len);
        tarea(NULL, NULL, e, escribir_marcas, NULL, fin_marcas);
    } else if (!m->ventanas) {
        abiertos = g_slist_remove(abiertos, m);
        g_array_unref(m->paginas);
        g_free(m->archivo);
        g_free(m);
    }
}

void desconectar_marcas(ventana *v) {
    struct marcadores *m = v->doc->registro;
    if (!m) return;
    v->doc->registro = NULL;
    m->ventanas = g_slist_remove(m->ventanas, v);
    if (m->fallo && !m->ventanas && !m->en_curso) m->pendiente = true;
    guardar_pendientes(m);
}

static int posicion_marca(documento *d, int pag) {
    guint i = 0, fin = d->marcas->len;
    while (i < fin) {
        guint medio = i + (fin - i)/2;
        if (g_array_index(d->marcas, int, medio) < pag) i = medio + 1;
        else fin = medio;
    }
    return (int)i;
}

static bool es_marca(documento *d, int pag, int i) {
    return i >= 0 && (guint)i < d->marcas->len && g_array_index(d->marcas, int, i) == pag;
}

bool pagina_marcada(documento *d, int p) {
    return es_marca(d, p, posicion_marca(d, p));
}

static GtkTreeStore *modelo(GtkWidget *arbol) {
    return GTK_TREE_STORE(gtk_tree_view_get_model(GTK_TREE_VIEW(arbol)));
}

static void listar_marcas(ventana *v) {
    documento *d = v->doc;
    GtkTreeStore *m = modelo(v->marcas);
    gtk_tree_store_clear(m);
    for (guint i = 0; i < d->marcas->len; i++) {
        int p = g_array_index(d->marcas, int, i);
        if (p >= d->paginas) break;
        char linea[64];
        g_snprintf(linea, sizeof(linea), "Página %d", p + 1);
        GtkTreeIter fila;
        gtk_tree_store_insert_with_values(m, &fila, NULL, -1, TITULO, linea, DESTINO, p, -1);
    }
    gtk_widget_set_visible(v->sin_marcas, !d->marcas->len || g_array_index(d->marcas, int, 0) >= d->paginas);
}

void marcar_pagina(ventana *v) {
    documento *d = v->doc;
    if (!d) return;
    int p = kv_vista_pagina(d->vista), i = posicion_marca(d, p);
    if (es_marca(d, p, i)) g_array_remove_index(d->marcas, i);
    else g_array_insert_val(d->marcas, i, p);
    struct marcadores *m = d->registro;
    m->pendiente = true;
    guardar_pendientes(m);
    for (GSList *item = m->ventanas; item; item = item->next) {
        listar_marcas(item->data);
        actualizar_panel(item->data, false);
    }
}

static void confirmar_enlace(GtkDialog *dlg, int respuesta, gpointer datos) {
    (void)datos;
    if (respuesta == GTK_RESPONSE_ACCEPT) {
        const char *uri = g_object_get_data(G_OBJECT(dlg), "uri");
        g_app_info_launch_default_for_uri_async(uri, NULL, NULL, NULL, NULL);
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

void abrir_destino(ventana *v, const kv_destino *destino, const char *uri) {
    if (!v->doc) return;
    if (uri) {
        char *esquema = g_uri_parse_scheme(uri);
        bool permitido = esquema && (!g_ascii_strcasecmp(esquema, "https") || !g_ascii_strcasecmp(esquema, "http")
                                     || !g_ascii_strcasecmp(esquema, "mailto"));
        g_free(esquema);
        if (!permitido || strlen(uri) > 4096 || !g_utf8_validate(uri, -1, NULL)) {
            aviso(v, "No se puede abrir este tipo de enlace.");
            return;
        }
        GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(v->marco),
            GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
            "¿Abrir el enlace en otra aplicación?");
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", uri);
        gtk_dialog_add_buttons(GTK_DIALOG(dlg), "_Cancelar", GTK_RESPONSE_CANCEL, "_Abrir", GTK_RESPONSE_ACCEPT, NULL);
        gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_CANCEL);
        g_object_set_data_full(G_OBJECT(dlg), "uri", g_strdup(uri), g_free);
        g_signal_connect(dlg, "response", G_CALLBACK(confirmar_enlace), NULL);
        tema_ventana(v, dlg);
        gtk_widget_show(dlg);
    } else if (destino && destino->pagina >= 0 && destino->pagina < v->doc->paginas) {
        v->mostrar_resultado = false;
        kv_vista_ir(v->doc->vista, destino);
        gtk_widget_grab_focus(v->hoja);
        actualizar(v);
    }
}

static void elegir_fila(GtkTreeView *arbol, GtkTreePath *ruta, GtkTreeViewColumn *col, ventana *v) {
    (void)col;
    GtkTreeIter fila;
    GtkTreeModel *m = gtk_tree_view_get_model(arbol);
    if (!v->doc || !gtk_tree_model_get_iter(m, &fila, ruta)) return;
    int i;
    gtk_tree_model_get(m, &fila, DESTINO, &i, -1);
    if (GTK_WIDGET(arbol) == v->marcas) ir_a(v, i);
    else if (i >= 0 && i < v->doc->n_indice) {
        const kv_entrada *e = &v->doc->indice[i];
        abrir_destino(v, &e->destino, e->uri);
    }
}

static gboolean completar_indice(gpointer datos) {
    ventana *v = datos;
    documento *d = v->doc;
    GtkTreeStore *m = modelo(v->indice);
    int fin = MIN(v->indice_hasta + 80, d->n_indice);
    while (v->indice_hasta < fin) {
        int i = v->indice_hasta++;
        const kv_entrada *e = d->indice + i;
        int k = CLAMP(e->nivel, 0, MIN(63, v->nivel_anterior + 1));
        char *texto = g_utf8_make_valid(e->titulo ? e->titulo : "Sin título", -1);
        gtk_tree_store_insert_with_values(m, v->niveles+k, k ? v->niveles+k-1 : NULL, -1,
                                           TITULO, texto, DESTINO, i, -1);
        v->nivel_anterior = k;
        g_free(texto);
    }
    if (fin < d->n_indice) return G_SOURCE_CONTINUE;
    v->completar_indice = 0;
    return G_SOURCE_REMOVE;
}

typedef struct entradas {
    kv_entrada *lista;
    int n;
} entradas;

static void obtener_indice(documento *d, gpointer datos) {
    entradas *e = datos;
    e->n = kv_doc_indice(d->pdf, &e->lista);
}

static void liberar_indice(gpointer datos) {
    entradas *e = datos;
    if (e->lista) kv_indice_liberar(e->lista, e->n);
    g_free(e);
}

static void mostrar_indice(ventana *v, documento *d, gpointer datos) {
    entradas *e = datos;
    d->indice = e->lista;
    d->n_indice = e->n;
    e->lista = NULL;
    if (d->n_indice > 0) {
        gtk_widget_hide(v->sin_indice);
        v->nivel_anterior = -1;
        v->completar_indice = g_idle_add(completar_indice, v);
    } else gtk_label_set_text(GTK_LABEL(v->sin_indice), "El documento no tiene índice.");
}

static void solicitar_indice(ventana *v) {
    if (!v->doc || v->doc->indice_pedido || !gtk_widget_get_visible(v->lateral)) return;
    v->doc->indice_pedido = true;
    solicitar_capas_pdf(v);
    tarea(v, v->doc, g_new0(entradas, 1), obtener_indice, mostrar_indice, liberar_indice);
}

void limpiar_panel(ventana *v) {
    limpiar_panel_capas(v);
    limpiar_adjuntos(v, false);
    if (v->completar_indice) g_source_remove(v->completar_indice);
    v->completar_indice = 0;
    v->indice_hasta = 0;
    if (!v->marco) return;
    gtk_tree_store_clear(modelo(v->indice));
    gtk_tree_store_clear(modelo(v->marcas));
    gtk_label_set_text(GTK_LABEL(v->sin_indice), "Cargando índice…");
    gtk_widget_show(v->sin_indice);
}

void actualizar_indice(ventana *v) {
    listar_marcas(v);
    solicitar_indice(v);
    cargar_adjuntos(v);
}

static void ajustar_tira(ventana *v, int alto, bool seguir) {
    if (!v->doc || alto < 1) return;
    double y = gtk_adjustment_get_value(v->mini_y);
    double total = (double)v->doc->paginas * FILA;
    if (seguir) {
        double objetivo = (double)kv_vista_pagina(v->doc->vista) * FILA;
        if (objetivo < y || objetivo + FILA > y + alto) y = objetivo - (alto - FILA)/2.;
    }
    gtk_adjustment_configure(v->mini_y, y, 0, MAX(alto, total), 54, MAX(1, alto-30), alto);
}

void actualizar_panel(ventana *v, bool seguir) {
    if (!v->doc || !gtk_widget_get_visible(v->lateral)) return;
    int p = kv_vista_pagina(v->doc->vista);
    bool si = pagina_marcada(v->doc, p);
    gtk_button_set_label(GTK_BUTTON(v->boton_marca), si ? "Quitar marcador" : "Añadir marcador");
    ajustar_tira(v, gtk_widget_get_allocated_height(v->miniaturas), seguir);
    char texto[96];
    g_snprintf(texto, sizeof(texto), "Miniaturas. Página %d de %d", p+1, v->doc->paginas);
    nombre_accesible(v->miniaturas, texto);
    gtk_widget_queue_draw(v->miniaturas);
}

void alternar_panel(ventana *v) {
    if (!v->doc) return;
    if (v->presentacion) presentar(v, false);
    bool mostrar = !gtk_widget_get_visible(v->lateral);
    gtk_widget_set_visible(v->lateral, mostrar);
    if (mostrar) {
        solicitar_indice(v);
        cargar_adjuntos(v);
        actualizar_panel(v, true);
    }
    gtk_widget_grab_focus(v->hoja);
}

static void redimensionar(GtkWidget *w, GtkAllocation *rect, ventana *v) {
    (void)w;
    ajustar_tira(v, rect->height, true);
}

static gboolean rueda_mini(GtkWidget *w, GdkEventScroll *e, ventana *v) {
    (void)w;
    double dy = 0;
    if (!gdk_event_get_scroll_deltas((GdkEvent *)e, NULL, &dy))
        dy = (e->direction == GDK_SCROLL_DOWN) - (e->direction == GDK_SCROLL_UP);
    gtk_adjustment_set_value(v->mini_y, gtk_adjustment_get_value(v->mini_y) + dy * 54);
    return TRUE;
}

static gboolean elegir_mini(GtkWidget *w, GdkEventButton *e, ventana *v) {
    if (e->button != 1 || !v->doc) return FALSE;
    int p = (int)((gtk_adjustment_get_value(v->mini_y) + e->y)/FILA);
    if (p < 0 || p >= v->doc->paginas) return FALSE;
    gtk_widget_grab_focus(w);
    ir_a(v, p);
    return TRUE;
}

static gboolean tecla_mini(GtkWidget *w, GdkEventKey *e, ventana *v) {
    (void)w;
    if (!v->doc) return FALSE;
    switch (e->keyval) {
    case GDK_KEY_Up: case GDK_KEY_Left: paso(v, -1); break;
    case GDK_KEY_Down: case GDK_KEY_Right: paso(v, 1); break;
    case GDK_KEY_Home: ir_a(v, 0); break;
    case GDK_KEY_End: ir_a(v, v->doc->paginas-1); break;
    case GDK_KEY_Return: case GDK_KEY_Escape: gtk_widget_grab_focus(v->hoja); break;
    default: return FALSE;
    }
    return TRUE;
}

static gboolean pintar_mini(GtkWidget *w, cairo_t *cr, ventana *v) {
    documento *d = v->doc;
    if (!d) return FALSE;
    int ancho = gtk_widget_get_allocated_width(w), alto = gtk_widget_get_allocated_height(w);
    double inicio = gtk_adjustment_get_value(v->mini_y);
    int desde = MAX(0, (int)floor(inicio/FILA));
    int hasta = MIN(d->paginas, (int)ceil((inicio+alto)/FILA));
    int giro = kv_vista_giro_actual(d->vista);
    bool lado = giro % 180 != 0;
    int pagina = kv_vista_pagina(d->vista);
    GtkStyleContext *estilo = gtk_widget_get_style_context(w);
    GdkRGBA fg, acento;
    gtk_style_context_get_color(estilo, gtk_style_context_get_state(estilo), &fg);
    if (!gtk_style_context_lookup_color(estilo, "theme_selected_bg_color", &acento))
        gdk_rgba_parse(&acento, "#4a50a8");
    PangoLayout *numero = gtk_widget_create_pango_layout(w, NULL);
    for (int p = hasta - 1; p >= desde; p--) {
        double y = round((double)p*FILA - inicio);
        float a, b;
        kv_doc_tam(d->pdf, p, &a, &b);
        /* La caché guarda la página sin el giro de la vista. Hay que pedir
         * el ancho del original incluso si se ve de costado. */
        double z = fmin(ANCHO / (double)(lado ? b : a), ALTO / (double)(lado ? a : b));
        int w0 = MAX(1, (int)round(a*z)), h0 = MAX(1, (int)round(b*z));
        int ww = lado ? h0 : w0, hh = lado ? w0 : h0;
        int tw = 0, th = 0;
        cairo_surface_t *s = kv_teselas_miniatura_tema(d->teselas, p, w0 * v->escala, d->tema, &tw, &th);
        double izq = floor((ancho-ww)*.5), sup = y + 9 + floor((ALTO-hh)*.5);
        if (p == pagina) {
            cairo_set_source_rgba(cr, acento.red, acento.green, acento.blue, .12);
            cairo_rectangle(cr, 4, y+1, ancho-8, FILA-2);
            cairo_fill(cr);
        }
        cairo_set_source_rgba(cr, 0, 0, 0, .13);
        cairo_rectangle(cr, izq - 1, sup, ww + 2, hh + 2);
        cairo_fill(cr);
        cairo_save(cr);
        cairo_rectangle(cr, izq, sup, ww, hh);
        cairo_clip(cr);
        if (s && tw > 0 && th > 0) {
            cairo_translate(cr, izq + ww*.5, sup + hh*.5);
            cairo_rotate(cr, giro*G_PI/180.);
            cairo_scale(cr, (double)w0/tw, (double)h0/th);
            cairo_translate(cr, -tw*.5, -th*.5);
            cairo_set_source_surface(cr, s, 0, 0);
            cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
        } else color_papel(cr, d->tema);
        cairo_paint(cr);
        cairo_restore(cr);
        if (p == pagina) {
            gdk_cairo_set_source_rgba(cr, &acento);
            cairo_set_line_width(cr, 2);
            cairo_rectangle(cr, izq-2, sup-2, ww+4, hh+4);
            cairo_stroke(cr);
            if (gtk_widget_has_visible_focus(w)) gtk_render_focus(estilo, cr, 5, y+2, ancho-10, FILA-4);
        }
        char texto[48];
        g_snprintf(texto, sizeof(texto), pagina_marcada(d, p) ? "★  %d" : "%d", p+1);
        pango_layout_set_text(numero, texto, -1);
        int num_w;
        pango_layout_get_pixel_size(numero, &num_w, NULL);
        cairo_move_to(cr, floor((ancho-num_w)*.5), y+ALTO+14);
        gdk_cairo_set_source_rgba(cr, &fg);
        pango_cairo_show_layout(cr, numero);
    }
    g_object_unref(numero);
    return TRUE;
}

static GtkWidget *lista(ventana *v, bool marcas) {
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *vacio = gtk_label_new(marcas ? "Aún no hay marcadores." : "Cargando índice…");
    gtk_label_set_line_wrap(GTK_LABEL(vacio), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(vacio), 20);
    gtk_widget_set_margin_top(vacio, 14);
    gtk_style_context_add_class(gtk_widget_get_style_context(vacio), "dim-label");
    GtkTreeStore *m = gtk_tree_store_new(COLUMNAS, G_TYPE_STRING, G_TYPE_INT);
    GtkWidget *arbol = gtk_tree_view_new_with_model(GTK_TREE_MODEL(m));
    g_object_unref(m);
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(arbol), FALSE);
    gtk_tree_view_set_activate_on_single_click(GTK_TREE_VIEW(arbol), TRUE);
    ayuda_filas(arbol, TITULO);
    GtkCellRenderer *texto = gtk_cell_renderer_text_new();
    g_object_set(texto, "ellipsize", PANGO_ELLIPSIZE_END, "ypad", 7, NULL);
    gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(arbol), -1, "Página", texto, "text", TITULO, NULL);
    nombre_accesible(arbol, marcas ? "Marcadores" : "Índice del documento");
    g_signal_connect(arbol, "row-activated", G_CALLBACK(elegir_fila), v);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scroll), arbol);
    gtk_box_pack_start(GTK_BOX(caja), vacio, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(caja), scroll, TRUE, TRUE, 0);
    if (marcas) { v->marcas = arbol; v->sin_marcas = vacio; }
    else { v->indice = arbol; v->sin_indice = vacio; }
    return caja;
}

static void anotar(GtkButton *b, ventana *v) {
    (void)b;
    marcar_pagina(v);
}

/* Mantener los rótulos en documentos sencillos. Con más secciones,
 * usar los iconos del tema sin ocupar más ancho ni cambiar el zoom. */
void ajustar_pestanas(ventana *v) {
    static const char *const paginas[] = {"mini", "indice", "marcas", "capas", "adjuntos"};
    static const char *const iconos[] = {"view-grid-symbolic", "view-list-bullet-symbolic",
                                         "user-bookmarks-symbolic", "view-reveal-symbolic",
                                         "mail-attachment-symbolic"};
    static const char *const titulos[] = {"Páginas", "Índice", "Marcadores", "Capas", "Adjuntos"};
    static const char *const breves[] = {"Pág.", "Índ.", "★", "Cap.", "Adj."};
    bool compactar = gtk_widget_get_visible(v->opcionales.panel) || gtk_widget_get_visible(v->adjuntos.panel);
    GtkStyleContext *estilo = gtk_widget_get_style_context(v->pestanas);
    if (compactar) gtk_style_context_add_class(estilo, "kv-compactas");
    else gtk_style_context_remove_class(estilo, "kv-compactas");
    GList *botones = gtk_container_get_children(GTK_CONTAINER(v->pestanas));
    for (guint i = 0; i < G_N_ELEMENTS(paginas); i++) {
        GtkWidget *pagina = gtk_stack_get_child_by_name(GTK_STACK(v->paneles), paginas[i]);
        const char *titulo = !compactar && i == 2 ? "Marcas" : titulos[i];
        bool icono = compactar && hay_icono(iconos[i]);
        if (compactar && !icono) titulo = breves[i];
        gtk_container_child_set(GTK_CONTAINER(v->paneles), pagina, "title", titulo,
                                "icon-name", icono ? iconos[i] : NULL, NULL);
        GtkWidget *boton = g_list_nth_data(botones, i);
        if (boton) {
            gtk_widget_set_tooltip_text(boton, titulos[i]);
            nombre_accesible(boton, titulos[i]);
        }
    }
    g_list_free(botones);
}

static void al_cambiar_pestana(GtkStack *pila, GParamSpec *propiedad, ventana *v) {
    (void)propiedad;
    if (!v->marco) return;
    GtkWidget *activa = gtk_stack_get_visible_child(pila);
    gtk_widget_set_visible(v->boton_marca, activa != v->opcionales.panel && activa != v->adjuntos.panel);
    if (activa == v->adjuntos.panel) cargar_adjuntos(v);
}

void instalar_panel(ventana *v, GtkWidget *contenido) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    v->lateral = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(v->lateral, 218, -1);
    v->paneles = gtk_stack_new();
    GtkWidget *pestanas = v->pestanas = gtk_stack_switcher_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(pestanas), "kv-pestanas");
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(pestanas), GTK_STACK(v->paneles));
    gtk_widget_set_halign(pestanas, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(pestanas, 8);
    gtk_widget_set_margin_start(pestanas, 6);
    gtk_widget_set_margin_end(pestanas, 6);
    GtkWidget *mini = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    v->miniaturas = gtk_drawing_area_new();
    v->mini_y = gtk_adjustment_new(0, 0, 1, 54, 160, 1);
    GtkWidget *barra = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, v->mini_y);
    gtk_widget_set_can_focus(v->miniaturas, TRUE);
    gtk_widget_add_events(v->miniaturas, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_BUTTON_PRESS_MASK);
    g_signal_connect(v->miniaturas, "draw", G_CALLBACK(pintar_mini), v);
    g_signal_connect(v->miniaturas, "size-allocate", G_CALLBACK(redimensionar), v);
    g_signal_connect(v->miniaturas, "scroll-event", G_CALLBACK(rueda_mini), v);
    g_signal_connect(v->miniaturas, "button-press-event", G_CALLBACK(elegir_mini), v);
    g_signal_connect(v->miniaturas, "key-press-event", G_CALLBACK(tecla_mini), v);
    g_signal_connect_swapped(v->mini_y, "value-changed", G_CALLBACK(gtk_widget_queue_draw), v->miniaturas);
    gtk_box_pack_start(GTK_BOX(mini), v->miniaturas, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(mini), barra, FALSE, FALSE, 0);
    gtk_stack_add_titled(GTK_STACK(v->paneles), mini, "mini", "Páginas");
    gtk_stack_add_titled(GTK_STACK(v->paneles), lista(v, false), "indice", "Índice");
    gtk_stack_add_titled(GTK_STACK(v->paneles), lista(v, true), "marcas", "Marcas");
    instalar_capas_pdf(v);
    instalar_adjuntos(v);
    gtk_box_pack_start(GTK_BOX(v->lateral), pestanas, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(v->lateral), v->paneles, TRUE, TRUE, 0);
    v->boton_marca = gtk_button_new_with_label("Añadir marcador");
    gtk_widget_set_margin_start(v->boton_marca, 8);
    gtk_widget_set_margin_end(v->boton_marca, 8);
    gtk_widget_set_margin_bottom(v->boton_marca, 8);
    g_signal_connect(v->boton_marca, "clicked", G_CALLBACK(anotar), v);
    gtk_box_pack_end(GTK_BOX(v->lateral), v->boton_marca, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fila), v->lateral, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fila), contenido, TRUE, TRUE, 0);
    gtk_widget_show_all(v->lateral);
    ajustar_pestanas(v);
    g_signal_connect(v->paneles, "notify::visible-child", G_CALLBACK(al_cambiar_pestana), v);
    gtk_widget_hide(v->lateral);
    gtk_widget_set_no_show_all(v->lateral, TRUE);
    gtk_stack_add_named(GTK_STACK(v->pila), fila, "documento");
}
