/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include "recursos.h"
#include <locale.h>
#include <stdlib.h>
#include <string.h>

static gint64 t_inicio;
static bool metricas;

bool medir(void) { return metricas; }
gint64 inicio_programa(void) { return t_inicio; }

void nombre_accesible(GtkWidget *w, const char *nombre) {
    atk_object_set_name(gtk_widget_get_accessible(w), nombre);
}

static void clase(GtkWidget *w, const char *nombre) {
    gtk_style_context_add_class(gtk_widget_get_style_context(w), nombre);
}

static gboolean ocultar(gpointer datos) {
    ventana *v = datos;
    if (gtk_widget_get_mapped(v->abrir_copia) &&
        gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->abrir_copia) return G_SOURCE_CONTINUE;
    v->ocultar_id = 0;
    gtk_widget_hide(v->aviso);
    return G_SOURCE_REMOVE;
}

static void mostrar_aviso(ventana *v, const char *mensaje, bool copia) {
    if (v->ocultar_id) g_source_remove(v->ocultar_id);
    bool visible = gtk_widget_get_mapped(v->aviso);
    gtk_widget_set_visible(v->abrir_copia, copia);
    gtk_label_set_text(GTK_LABEL(v->mensaje), mensaje);
    gtk_widget_show(v->aviso);
    /* Al aparecer, la propia barra de información ya se anuncia. */
    if (visible) anunciar(v->marco, mensaje);
    v->ocultar_id = g_timeout_add_seconds(copia ? 12 : 6, ocultar, v);
}

/* Preparar también las ventanas hijas, sin que un show_all del padre
 * reserve espacio para el control hasta el momento de necesitarlo. */
void preparar_oculto(GtkWidget *w) {
    gtk_widget_show_all(w);
    gtk_widget_hide(w);
    gtk_widget_set_no_show_all(w, TRUE);
}

void aviso(ventana *v, const char *mensaje) {
    mostrar_aviso(v, mensaje, false);
}

void aviso_copia(ventana *v) {
    mostrar_aviso(v, v->doc && v->doc->copia_aparte ?
        "Copia guardada. Puedes abrirla en otra ventana." : "Se ha guardado la copia.", true);
}

/* Examinar el catálogo después de la primera imagen. Leer todas las
 * firmas y sus certificados requiere una acción explícita del usuario. */
static void leer_rasgos(documento *d, gpointer datos) {
    *(int *)datos = kv_doc_rasgos(d->pdf);
}

static void indicar_rasgos(ventana *v, documento *d, gpointer datos) {
    (void)d;
    int rasgos = *(int *)datos;
    if (rasgos & KV_DOC_FIRMADO) {
        gtk_widget_show(v->boton_firmas);
        gtk_widget_queue_allocate(v->barra);
    }
    if ((rasgos & KV_DOC_XFA) && !gtk_widget_get_mapped(v->abrir_copia)) {
        aviso(v, "Este formulario XFA es dinámico. KriptaView solo muestra sus páginas estáticas. "
                 "Para rellenarlo necesitas un lector compatible con XFA.");
        if (v->ocultar_id) { g_source_remove(v->ocultar_id); v->ocultar_id = 0; }
    }
}

void consultar_rasgos(ventana *v) {
    tarea_previa(v, v->doc, g_new0(int, 1), leer_rasgos, indicar_rasgos, g_free);
}

static void responder_aviso(GtkInfoBar *barra, int respuesta, ventana *v) {
    bool abrir_ahora = respuesta == GTK_RESPONSE_APPLY && gtk_widget_get_mapped(v->abrir_copia);
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
    if (v->doc && foco && gtk_widget_is_ancestor(foco, GTK_WIDGET(barra))) gtk_widget_grab_focus(v->hoja);
    gtk_widget_hide(GTK_WIDGET(barra));
    if (!abrir_ahora || !v->doc || !v->doc->ultima_copia || v->doc->guardando) return;
    if (v->doc->copia_aparte) abrir_copia_aparte(v);
    else if (!hay_cambios(v->doc)) abrir(v, v->doc->ultima_copia, NULL);
}

static void pulsado(GtkButton *b, ventana *v) {
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(b), GTK_TYPE_POPOVER);
    if (pop) gtk_popover_popdown(GTK_POPOVER(pop));
    if (v->doc) gtk_widget_grab_focus(v->hoja);
    activar(v, g_object_get_data(G_OBJECT(b), "accion"));
}

static void asociar_accion(GtkWidget *b, ventana *v, const char *accion) {
    g_object_set_data_full(G_OBJECT(b), "accion", g_strdup(accion), g_free);
    g_signal_connect(b, "clicked", G_CALLBACK(pulsado), v);
}

GtkWidget *boton(ventana *v, const char *icono, const char *ayuda, const char *accion) {
    GtkWidget *b = boton_simbolo(icono);
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(b, ayuda);
    nombre_accesible(b, ayuda);
    asociar_accion(b, v, accion);
    return b;
}

typedef struct opcion { const char *texto, *accion, *atajo; } opcion;

static void elegir_escala(GtkEntry *e, ventana *v) {
    if (!v->doc) return;
    char *s = g_strdup(gtk_entry_get_text(e));
    g_strstrip(s);
    g_strdelimit(s, ",", '.');
    char *fin;
    double porcentaje = g_ascii_strtod(s, &fin);
    while (g_ascii_isspace(*fin)) fin++;
    if (*fin == '%') fin++;
    bool valido = !*fin && porcentaje >= 5. && porcentaje <= 6400.;
    g_free(s);
    if (!valido) {
        const char *mensaje = "Indica un valor entre 5 y 6400 %.";
        if (hay_icono("dialog-warning-symbolic")) {
            gtk_entry_set_icon_from_icon_name(e, GTK_ENTRY_ICON_SECONDARY, "dialog-warning-symbolic");
            gtk_entry_set_icon_tooltip_text(e, GTK_ENTRY_ICON_SECONDARY, mensaje);
        } else {
            clase(GTK_WIDGET(e), GTK_STYLE_CLASS_ERROR);
            gtk_widget_set_tooltip_text(GTK_WIDGET(e), mensaje);
        }
        gtk_editable_select_region(GTK_EDITABLE(e), 0, -1);
        anunciar(GTK_WIDGET(e), "Indica un valor entre 5 y 6400 por ciento.");
        return;
    }
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(e), GTK_TYPE_POPOVER);
    gtk_popover_popdown(GTK_POPOVER(pop));
    gtk_widget_grab_focus(v->hoja);
    kv_vista_zoom(v->doc->vista, (float)(porcentaje/100.), v->ancho/2.f, v->alto/2.f);
    actualizar(v);
}

static void llenar_escala(GtkWidget *e, ventana *v) {
    if (!v->doc) return;
    char s[32];
    g_snprintf(s, sizeof(s), "%.2f", kv_vista_zoom_actual(v->doc->vista)*100.);
    char *fin = s+strlen(s);
    while (fin > s && fin[-1] == '0') *--fin = 0;
    if (fin > s && (fin[-1] == ',' || fin[-1] == '.')) *--fin = 0;
    gtk_entry_set_text(GTK_ENTRY(e), s);
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(e), GTK_ENTRY_ICON_SECONDARY, NULL);
    GtkStyleContext *estilo = gtk_widget_get_style_context(e);
    if (gtk_style_context_has_class(estilo, GTK_STYLE_CLASS_ERROR)) {
        gtk_style_context_remove_class(estilo, GTK_STYLE_CLASS_ERROR);
        gtk_widget_set_tooltip_text(e, NULL);
    }
    gtk_editable_select_region(GTK_EDITABLE(e), 0, -1);
}

static void estado_opcion(GtkWidget *fila, ventana *v) {
    documento *d = v->doc;
    if (!d) return;
    const char *accion = g_object_get_data(G_OBJECT(fila), "accion");
    GtkWidget *texto = g_object_get_data(G_OBJECT(fila), "texto");
    const char *s = NULL;
    if (!strcmp(accion, "modo")) s = d->modo == KV_PAGINA ? "Ver en continuo" : "Ver página a página";
    if (!strcmp(accion, "doble")) s = d->columnas == 2 ? "Ver una página" : "Ver dos páginas";
    if (!strcmp(accion, "portada")) s = d->portada ? "Emparejar desde la primera" : "Separar la portada";
    if (!strcmp(accion, "panel")) s = gtk_widget_get_visible(v->lateral) ? "Ocultar panel lateral" : "Mostrar panel lateral";
    if (!strcmp(accion, "marcar")) s = pagina_marcada(d, kv_vista_pagina(d->vista)) ? "Quitar marcador" : "Añadir marcador";
    if (s) {
        gtk_label_set_text(GTK_LABEL(texto), s);
        nombre_accesible(fila, s);
    }
    GtkWidget *marca = g_object_get_data(G_OBJECT(fila), "marca");
    if (marca) {
        bool activo = d->tema == (kv_tema)(accion[1]-'0');
        gtk_widget_set_opacity(marca, activo ? 1. : 0.);
        atk_object_set_description(gtk_widget_get_accessible(fila), activo ? "Tema en uso" : "");
    }
}

static GtkWidget *pagina_menu(ventana *v, const opcion *lista, bool escala) {
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 520);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 6);
    clase(caja, "kv-menu");
    gtk_container_add(GTK_CONTAINER(scroll), caja);
    if (escala) {
        GtkWidget *e = gtk_entry_new();
        gtk_entry_set_width_chars(GTK_ENTRY(e), 8);
        gtk_entry_set_max_length(GTK_ENTRY(e), 12);
        gtk_entry_set_input_purpose(GTK_ENTRY(e), GTK_INPUT_PURPOSE_NUMBER);
        gtk_widget_set_margin_bottom(e, 6);
        gtk_widget_set_tooltip_text(e, "Porcentaje entre 5 y 6400. Pulsa Intro para aplicar.");
        nombre_accesible(e, "Zoom en porcentaje");
        g_signal_connect(e, "map", G_CALLBACK(llenar_escala), v);
        g_signal_connect(e, "activate", G_CALLBACK(elegir_escala), v);
        gtk_container_add(GTK_CONTAINER(caja), e);
    }
    for (const opcion *p = lista; p->texto; p++) {
        if (!p->accion) {
            GtkWidget *linea = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
            gtk_widget_set_margin_top(linea, 4);
            gtk_widget_set_margin_bottom(linea, 4);
            gtk_container_add(GTK_CONTAINER(caja), linea);
            continue;
        }
        if (*p->accion == '>') {
            GtkWidget *boton_menu = gtk_model_button_new();
            bool atras = !strcmp(p->accion+1, "main");
            g_object_set(boton_menu, "text", p->texto, "menu-name", p->accion+1,
                         "inverted", atras, "centered", atras, NULL);
            gtk_container_add(GTK_CONTAINER(caja), boton_menu);
            continue;
        }
        GtkWidget *fila = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(fila), GTK_RELIEF_NONE);
        GtkWidget *contenido = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 28);
        GtkWidget *etiqueta = gtk_label_new(p->texto);
        gtk_widget_set_halign(etiqueta, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(contenido), etiqueta, TRUE, TRUE, 0);
        if (p->atajo) {
            GtkWidget *atajo = gtk_label_new(p->atajo);
            clase(atajo, "dim-label");
            gtk_box_pack_end(GTK_BOX(contenido), atajo, FALSE, FALSE, 0);
        }
        if (*p->accion == 't' && g_ascii_isdigit(p->accion[1])) {
            GtkWidget *marca = simbolo("object-select-symbolic", GTK_ICON_SIZE_BUTTON);
            gtk_box_pack_end(GTK_BOX(contenido), marca, FALSE, FALSE, 0);
            g_object_set_data(G_OBJECT(fila), "marca", marca);
        }
        gtk_container_add(GTK_CONTAINER(fila), contenido);
        nombre_accesible(fila, p->texto);
        g_object_set_data(G_OBJECT(fila), "texto", etiqueta);
        asociar_accion(fila, v, p->accion);
        g_signal_connect(fila, "map", G_CALLBACK(estado_opcion), v);
        gtk_container_add(GTK_CONTAINER(caja), fila);
    }
    gtk_widget_show_all(scroll);
    return scroll;
}

static GtkWidget *opciones(ventana *v, const opcion *lista, const opcion *vista, const char *nombre) {
    GtkWidget *b = gtk_menu_button_new();
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    GtkWidget *pop = gtk_popover_menu_new();
    GtkWidget *principal = pagina_menu(v, lista, !vista);
    gtk_container_add(GTK_CONTAINER(pop), principal);
    gtk_container_child_set(GTK_CONTAINER(pop), principal, "submenu", "main", NULL);
    if (vista) {
        GtkWidget *detalle = pagina_menu(v, vista, false);
        gtk_container_add(GTK_CONTAINER(pop), detalle);
        gtk_container_child_set(GTK_CONTAINER(pop), detalle, "submenu", "vista", NULL);
    }
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(b), pop);
    gtk_widget_set_tooltip_text(b, nombre);
    nombre_accesible(b, nombre);
    return b;
}

static void solicitar_pagina(GtkEntry *e, ventana *v) {
    const char *s = gtk_entry_get_text(e);
    char *fin;
    gint64 n = g_ascii_strtoll(s, &fin, 10);
    bool valido = *s && !*fin;
    gtk_widget_grab_focus(v->hoja);
    if (!v->doc) return;
    if (valido && n >= 1 && n <= v->doc->paginas) ir_a(v, (int)n-1);
    else { aviso(v, "Indica un número de página del documento."); actualizar(v); }
}

static gboolean restaurar_pagina(GtkWidget *w, GdkEventFocus *ev, ventana *v) {
    (void)ev;
    if (v->doc && v->doc->vista) {
        char texto[32];
        g_snprintf(texto, sizeof(texto), "%d", kv_vista_pagina(v->doc->vista)+1);
        gtk_entry_set_text(GTK_ENTRY(w), texto);
    }
    return FALSE;
}

static void cabecera(ventana *v) {
    static const opcion zoom[] = {
        { "Ajustar ancho", "ancho", "Ctrl+9" }, { "Ajustar página", "pagina", "Ctrl+8" },
        { "Automático", "auto", NULL }, { "", NULL, NULL }, { "50 %", "z50", NULL },
        { "75 %", "z75", NULL }, { "100 %", "z100", "Ctrl+0" }, { "125 %", "z125", NULL },
        { "150 %", "z150", NULL }, { "200 %", "z200", NULL }, { NULL, NULL, NULL }
    };
    static const opcion opciones_doc[] = {
        { "Guardar una copia…", "guardar", "Ctrl+S" },
        { "Organizar páginas y unir PDF…", "organizar", "Ctrl+Mayús+O" },
        { "Imprimir…", "imprimir", "Ctrl+P" }, { "Propiedades…", "propiedades", "Ctrl+I" },
        { "Firmas digitales…", "firmas", "F12" },
        { "", NULL, NULL },
        { "Añadir o quitar marcador", "marcar", "Ctrl+D" },
        { "Leer el texto", "leer", "F7" }, { "Elementos de la página", "elementos", "F8" },
        { "Archivos adjuntos", "adjuntos", NULL },
        { "Panel lateral", "panel", "F4" }, { "", NULL, NULL },
        { "Vista y tema", ">vista", NULL },
        { "Pantalla completa", "completa", "F11" }, { "Presentación", "presentar", "F5" },
        { "", NULL, NULL }, { "Volver a cargar", "recargar", "Ctrl+R" },
        { "Atajos de teclado", "atajos", "F1" }, { "Cerrar", "cerrar", "Ctrl+W" }, { NULL, NULL, NULL }
    };
    static const opcion vista[] = {
        { "Vista y tema", ">main", NULL }, { "", NULL, NULL },
        { "Girar a la derecha", "girar", "R" }, { "Girar a la izquierda", "antigiro", "Mayús+R" },
        { "", NULL, NULL }, { "Ver página a página", "modo", "C" }, { "Ver dos páginas", "doble", "D" },
        { "Separar la portada", "portada", "Mayús+D" }, { "", NULL, NULL },
        { "Papel claro", "t0", NULL }, { "Papel sepia", "t1", NULL }, { "Papel oscuro", "t2", NULL },
        { NULL, NULL, NULL }
    };
    v->barra = gtk_header_bar_new();
    GtkHeaderBar *barra = GTK_HEADER_BAR(v->barra);
    gtk_header_bar_set_show_close_button(barra, TRUE);
    gtk_header_bar_set_has_subtitle(barra, FALSE);
    gtk_header_bar_set_title(barra, "KriptaView");
    GtkWidget *abrir_pdf = boton(v, "document-open-symbolic", "Abrir un PDF (Ctrl+O)", "abrir");
    gtk_header_bar_pack_start(barra, abrir_pdf);
    v->alternar_panel = boton(v, "view-list-symbolic", "Panel del documento (F4)", "panel");
    gtk_header_bar_pack_start(barra, v->alternar_panel);
    v->guardar = boton(v, "document-save-as-symbolic", "Guardar una copia con los cambios (Ctrl+S)", "guardar");
    gtk_widget_show_all(v->guardar);
    gtk_widget_hide(v->guardar);
    gtk_widget_set_no_show_all(v->guardar, TRUE);
    gtk_header_bar_pack_start(barra, v->guardar);
    v->espera = gtk_spinner_new();
    gtk_widget_set_no_show_all(v->espera, TRUE);
    nombre_accesible(v->espera, "Abriendo documento");
    gtk_header_bar_pack_start(barra, v->espera);

    GtkWidget *centro = v->herramientas = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    v->atras = boton(v, "go-previous-symbolic", "Página anterior (P)", "anterior");
    v->adelante = boton(v, "go-next-symbolic", "Página siguiente (N)", "siguiente");
    v->pagina = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(v->pagina), 3);
    gtk_entry_set_max_width_chars(GTK_ENTRY(v->pagina), 8);
    gtk_entry_set_max_length(GTK_ENTRY(v->pagina), 10);
    gtk_entry_set_alignment(GTK_ENTRY(v->pagina), .5f);
    gtk_entry_set_input_purpose(GTK_ENTRY(v->pagina), GTK_INPUT_PURPOSE_DIGITS);
    gtk_widget_set_tooltip_text(v->pagina, "Ir a página (Ctrl+Alt+G)");
    nombre_accesible(v->pagina, "Ir a página");
    g_signal_connect(v->pagina, "activate", G_CALLBACK(solicitar_pagina), v);
    g_signal_connect(v->pagina, "focus-out-event", G_CALLBACK(restaurar_pagina), v);
    v->total = gtk_label_new(NULL);
    clase(v->total, "dim-label");
    gtk_container_add(GTK_CONTAINER(centro), v->atras);
    gtk_container_add(GTK_CONTAINER(centro), v->pagina);
    gtk_container_add(GTK_CONTAINER(centro), v->total);
    gtk_container_add(GTK_CONTAINER(centro), v->adelante);
    GtkWidget *grupo = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(grupo, 12);
    gtk_container_add(GTK_CONTAINER(grupo), boton(v, "zoom-out-symbolic", "Alejar (Ctrl+−)", "menos"));
    GtkWidget *escala = opciones(v, zoom, NULL, "Escala de la página");
    GtkWidget *anterior = gtk_bin_get_child(GTK_BIN(escala));
    if (anterior) gtk_container_remove(GTK_CONTAINER(escala), anterior);
    GtkWidget *valor = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3);
    v->zoom = gtk_label_new("100 %");
    gtk_label_set_width_chars(GTK_LABEL(v->zoom), 6);
    gtk_container_add(GTK_CONTAINER(valor), v->zoom);
    gtk_container_add(GTK_CONTAINER(valor), simbolo("pan-down-symbolic", GTK_ICON_SIZE_MENU));
    gtk_container_add(GTK_CONTAINER(escala), valor);
    gtk_container_add(GTK_CONTAINER(grupo), escala);
    gtk_container_add(GTK_CONTAINER(grupo), boton(v, "zoom-in-symbolic", "Acercar (Ctrl++)", "mas"));
    gtk_container_add(GTK_CONTAINER(centro), grupo);
    gtk_header_bar_set_custom_title(barra, centro);
    v->menu = opciones(v, opciones_doc, vista, "Opciones del documento");
    gtk_button_set_image(GTK_BUTTON(v->menu), simbolo("open-menu-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_header_bar_pack_end(barra, v->menu);
    v->lupa = boton(v, "edit-find-symbolic", "Buscar en el documento (Ctrl+F)", "buscar");
    gtk_header_bar_pack_end(barra, v->lupa);
    v->boton_firmas = boton(v, "application-certificate-symbolic", "Comprobar firmas digitales (F12)", "firmas");
    preparar_oculto(v->boton_firmas);
    gtk_header_bar_pack_end(barra, v->boton_firmas);
    gtk_widget_set_sensitive(v->menu, FALSE);
    gtk_window_set_titlebar(GTK_WINDOW(v->marco), v->barra);
}

static void bienvenida(ventana *v) {
    GtkWidget *inicio = v->inicio = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_halign(inicio, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(inicio, GTK_ALIGN_CENTER);
    gtk_container_set_border_width(GTK_CONTAINER(inicio), 24);
    GdkPixbuf *pix = gdk_pixbuf_new_from_resource_at_scale(KV_ICONO, 96, 96, TRUE, NULL);
    if (pix) {
        gtk_container_add(GTK_CONTAINER(inicio), gtk_image_new_from_pixbuf(pix));
        g_object_unref(pix);
    }
    GtkWidget *titulo = gtk_label_new("KriptaView");
    clase(titulo, "kv-titulo");
    gtk_container_add(GTK_CONTAINER(inicio), titulo);
    GtkWidget *subtitulo = gtk_label_new("Arrastra un PDF aquí para leerlo con KriptaPDF.");
    clase(subtitulo, "dim-label");
    gtk_container_add(GTK_CONTAINER(inicio), subtitulo);
    GtkWidget *b = gtk_button_new_with_mnemonic("_Abrir un PDF…");
    clase(b, GTK_STYLE_CLASS_SUGGESTED_ACTION);
    clase(b, "kv-abrir");
    gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(b, 12);
    asociar_accion(b, v, "abrir");
    gtk_container_add(GTK_CONTAINER(inicio), b);
    v->recientes = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_top(v->recientes, 12);
    gtk_container_add(GTK_CONTAINER(inicio), v->recientes);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), inicio);
    gtk_stack_add_named(GTK_STACK(v->pila), scroll, "inicio");
}

static void soltar_archivo(GtkWidget *w, GdkDragContext *ctx, int x, int y, GtkSelectionData *datos,
                            guint info, guint tiempo, ventana *v) {
    (void)w; (void)x; (void)y; (void)info;
    char **uris = gtk_selection_data_get_uris(datos);
    char *ruta = uris && uris[0] ? g_filename_from_uri(uris[0], NULL, NULL) : NULL;
    if (ruta) abrir(v, ruta, NULL);
    else aviso(v, "Arrastra un archivo PDF local.");
    gtk_drag_finish(ctx, ruta != NULL, FALSE, tiempo);
    g_free(ruta);
    g_strfreev(uris);
}

static void al_cerrar(GtkWidget *w, ventana *v) {
    (void)w;
    permitir_reposo(v);
    /* Al desmontar la cabecera el foco de la entrada puede cambiar después
     * de que se haya liberado la última referencia de la ventana. */
    g_signal_handlers_disconnect_by_data(v->pagina, v);
    g_signal_handlers_disconnect_by_data(v->paneles, v);
    v->marco = NULL;
    if (v->ocultar_id) g_source_remove(v->ocultar_id);
    desconectar(v);
    g_clear_object(&v->pinza);
    g_clear_object(&v->toque);
    g_clear_object(&v->deslizar);
    g_clear_object(&v->dedo.larga);
    dejar_ventana(v);
}

ventana *crear_ventana(GtkApplication *app, const char *ruta) {
    ventana *v = g_new0(ventana, 1);
    v->refs = 1;
    v->ancho = 1040;
    v->alto = 700;
    v->escala = 1;
    v->densidad = 96.f/72.f;
    v->marco = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(v->marco), "KriptaView");
    gtk_window_set_default_size(GTK_WINDOW(v->marco), v->ancho, v->alto);
    clase(v->marco, "kv");
    cabecera(v);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(v->marco), caja);
    v->aviso = gtk_info_bar_new();
    gtk_info_bar_set_message_type(GTK_INFO_BAR(v->aviso), GTK_MESSAGE_INFO);
    gtk_info_bar_set_show_close_button(GTK_INFO_BAR(v->aviso), TRUE);
    v->abrir_copia = gtk_info_bar_add_button(GTK_INFO_BAR(v->aviso), "_Abrir copia", GTK_RESPONSE_APPLY);
    gtk_widget_set_no_show_all(v->abrir_copia, TRUE);
    g_signal_connect(v->aviso, "response", G_CALLBACK(responder_aviso), v);
    v->mensaje = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(v->mensaje), TRUE);
    gtk_container_add(GTK_CONTAINER(gtk_info_bar_get_content_area(GTK_INFO_BAR(v->aviso))), v->mensaje);
    gtk_box_pack_start(GTK_BOX(caja), v->aviso, FALSE, FALSE, 0);
    GtkWidget *superpuesto = gtk_overlay_new();
    gtk_box_pack_start(GTK_BOX(caja), superpuesto, TRUE, TRUE, 0);
    v->pila = gtk_stack_new();
    gtk_stack_set_homogeneous(GTK_STACK(v->pila), FALSE);
    gtk_container_add(GTK_CONTAINER(superpuesto), v->pila);
    instalar_busqueda(v, superpuesto);
    instalar_anotador(v, superpuesto);
    bienvenida(v);
    instalar_lienzo(v);
    instalar_interaccion(v);
    configurar_entrada(v);
    gtk_drag_dest_set(v->marco, GTK_DEST_DEFAULT_ALL, NULL, 0, GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(v->marco);
    g_signal_connect(v->marco, "drag-data-received", G_CALLBACK(soltar_archivo), v);
    g_signal_connect(v->marco, "destroy", G_CALLBACK(al_cerrar), v);
    g_signal_connect(v->marco, "delete-event", G_CALLBACK(confirmar_cierre), v);
    gtk_widget_show_all(caja);
    gtk_widget_show_all(v->barra);
    gtk_widget_hide(v->aviso);
    gtk_widget_hide(v->herramientas);
    gtk_widget_hide(v->alternar_panel);
    gtk_widget_hide(v->lupa);
    gtk_widget_hide(v->notas.alternar);
    if (ruta) abrir(v, ruta, NULL);
    else cargar_recientes(v);
    gtk_widget_show(v->marco);
    return v;
}

static void iniciar(GtkApplication *app, gpointer ctx) {
    (void)app; (void)ctx;
    /* GTK ha activado el idioma del escritorio. Los números que lee y
     * escribe el motor siguen la sintaxis de PDF, siempre con punto. */
    setlocale(LC_NUMERIC, "C");
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        ".kv .kv-titulo {font-size: 24pt; font-weight: 700; letter-spacing: -0.5px;}"
        ".kv .kv-abrir {padding: 9px 22px; font-weight: bold;}"
        ".kv .kv-seccion {font-weight: bold; margin-top: 6px;}"
        ".kv-lectura {font-size: 13pt;}"
        ".kv-sepia .kv-lectura, .kv-sepia .kv-lectura text {background-color: #f4ecd8; color: #30261a;"
        "    caret-color: #30261a;}"
        ".kv-tecla {padding: 2px 6px; border-radius: 4px; background-color: alpha(currentColor,0.07);}"
        ".kv-orden header button, .kv-orden header button:disabled {color: @theme_fg_color; opacity: 1;}"
        ".kv .kv-pestanas button {min-width: 46px; padding: 5px 6px;}"
        ".kv .kv-pestanas.kv-compactas button {min-width: 22px; padding: 6px 6px;}"
        ".kv headerbar {min-height: 44px;}"
        ".kv headerbar entry:not(:focus):not(:hover) {background-color: transparent; background-image: none;"
        "    border-color: alpha(currentColor,0.17); box-shadow: none;}"
        ".kv-menu button {padding: 3px 8px; min-height: 23px;}"
        ".kv-busqueda {background-color: @theme_bg_color; color: @theme_fg_color;"
        "    border: 1px solid alpha(currentColor,0.24); border-radius: 9px;}"
        ".kv-busqueda button {min-width: 22px; min-height: 24px; padding: 3px 5px;}"
        ".kv headerbar entry {padding: 3px 4px;}", -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    recursos_register_resource();
    instalar_icono(KV_ICONO);
}

static void finalizar(GApplication *app, gpointer ctx) {
    (void)app; (void)ctx;
    recursos_unregister_resource();
}

GtkApplication *nueva_aplicacion(void) {
    t_inicio = g_get_monotonic_time();
    metricas = g_strcmp0(g_getenv("KV_METRICAS"), "1") == 0;
    g_set_prgname(KV_ID);
    g_set_application_name("KriptaView");
    GtkApplication *app = gtk_application_new(KV_ID, G_APPLICATION_HANDLES_OPEN);
    g_signal_connect(app, "startup", G_CALLBACK(iniciar), NULL);
    g_signal_connect(app, "shutdown", G_CALLBACK(finalizar), NULL);
    return app;
}
