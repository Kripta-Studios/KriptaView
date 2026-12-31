/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include "recursos.h"
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

static gint64 t_inicio;
static bool metricas;

bool medir(void) { return metricas; }
gint64 inicio_programa(void) { return t_inicio; }

void nombre_accesible(GtkWidget *w, const char *nombre) {
    atk_object_set_name(gtk_widget_get_accessible(w), nombre);
}

void dar_clase(GtkWidget *w, const char *nombre) {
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

/* Dura `segundos`; con 0, hasta que lo cierren. `boton`: el que lleva, o NULL. */
static void mostrar_aviso(ventana *v, const char *mensaje, GtkWidget *boton, guint segundos) {
    if (v->ocultar_id) g_source_remove(v->ocultar_id);
    bool visible = gtk_widget_get_mapped(v->aviso);
    gtk_widget_set_visible(v->abrir_copia, boton == v->abrir_copia);
    gtk_widget_set_visible(v->reabrir, boton == v->reabrir);
    gtk_label_set_text(GTK_LABEL(v->mensaje), mensaje);
    gtk_widget_show(v->aviso);
    /* Al aparecer, la propia barra de información ya se anuncia. */
    if (visible) anunciar(v->marco, mensaje);
    v->ocultar_id = segundos ? g_timeout_add_seconds(segundos, ocultar, v) : 0;
}

/* Preparar también las ventanas hijas, sin que un show_all del padre
 * reserve espacio para el control hasta el momento de necesitarlo. */
void preparar_oculto(GtkWidget *w) {
    gtk_widget_show_all(w);
    gtk_widget_hide(w);
    gtk_widget_set_no_show_all(w, TRUE);
}

void aviso(ventana *v, const char *mensaje) {
    mostrar_aviso(v, mensaje, NULL, 6);
}

void aviso_copia(ventana *v) {
    mostrar_aviso(v, v->doc && v->doc->copia_aparte ?
        T("Copia guardada. Puedes abrirla en otra ventana.") : T("Se ha guardado la copia."), v->abrir_copia, 12);
}

/* Si otro programa ha cambiado el fichero y se nota al leer sus páginas. Una vez por apertura. */
void aviso_cambiado(ventana *v) {
    documento *d = v->doc;
    if (!d || d->cambio_dicho || !kv_doc_cambiado(d->pdf)) return;
    d->cambio_dicho = true;
    mostrar_aviso(v, T("Otro programa ha cambiado este fichero. Vuelve a abrirlo para ver la versión nueva."), v->reabrir, 0);
}

/* Examinar el catálogo después de la primera imagen. Leer todas las
 * firmas y sus certificados requiere una acción explícita del usuario. */
typedef struct rasgos { int marcas; bool adjuntos; } rasgos;

static void leer_rasgos(documento *d, gpointer datos) {
    rasgos *r = datos;
    r->marcas = kv_doc_rasgos(d->pdf);
    kv_adjunto *lista = NULL;
    int n = kv_doc_adjuntos(d->pdf, -1, &lista);
    r->adjuntos = n > 0;
    kv_adjuntos_liberar(lista, MAX(n, 0));
}

static void indicar_rasgos(ventana *v, documento *d, gpointer datos) {
    (void)d;
    int marcas = ((rasgos *)datos)->marcas;
    if (((rasgos *)datos)->adjuntos) ofrecer_adjuntos(v);
    if (marcas & KV_DOC_FIRMADO) {
        gtk_widget_show(v->boton_firmas);
        gtk_widget_queue_allocate(v->barra);
    }
    if ((marcas & KV_DOC_XFA) && !gtk_widget_get_mapped(v->abrir_copia)) {
        aviso(v, T("Este formulario XFA es dinámico. KriptaView solo muestra sus páginas estáticas. "
                   "Para rellenarlo necesitas un lector compatible con XFA."));
        if (v->ocultar_id) { g_source_remove(v->ocultar_id); v->ocultar_id = 0; }
    }
}

void consultar_rasgos(ventana *v) {
    tarea_previa(v, v->doc, g_new0(rasgos, 1), leer_rasgos, indicar_rasgos, g_free);
    solicitar_capas_pdf(v); /* para el menú: solo se ofrecen si las hay */
}

static void responder_aviso(GtkInfoBar *barra, int respuesta, ventana *v) {
    bool abrir_ahora = respuesta == GTK_RESPONSE_APPLY && gtk_widget_get_mapped(v->abrir_copia);
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
    if (v->doc && foco && gtk_widget_is_ancestor(foco, GTK_WIDGET(barra))) gtk_widget_grab_focus(v->hoja);
    gtk_widget_hide(GTK_WIDGET(barra));
    if (respuesta == GTK_RESPONSE_YES && v->doc) { activar(v, "recargar"); return; }
    if (!abrir_ahora || !v->doc || !v->doc->ultima_copia || v->doc->guardando) return;
    if (v->doc->copia_aparte) abrir_copia_aparte(v);
    else if (!hay_cambios(v->doc)) abrir(v, v->doc->ultima_copia, NULL);
}

static void pulsado(GtkButton *b, ventana *v) {
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(b), GTK_TYPE_POPOVER);
    if (pop) gtk_popover_popdown(GTK_POPOVER(pop));
    if (v->doc && !gtk_widget_get_visible(v->velo)) gtk_widget_grab_focus(v->hoja);
    activar(v, g_object_get_data(G_OBJECT(b), "accion"));
}

void asociar_accion(GtkWidget *b, ventana *v, const char *accion) {
    g_object_set_data_full(G_OBJECT(b), "accion", g_strdup(accion), g_free);
    g_signal_connect(b, "clicked", G_CALLBACK(pulsado), v);
}

static GtkWidget *preparar_boton(ventana *v, GtkWidget *b, const char *ayuda, const char *accion) {
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text(b, T(ayuda));
    nombre_accesible(b, T(ayuda));
    asociar_accion(b, v, accion);
    return b;
}

GtkWidget *boton(ventana *v, const char *nombre, const char *ayuda, const char *accion) {
    return preparar_boton(v, boton_simbolo(nombre), ayuda, accion);
}

GtkWidget *boton_icono(ventana *v, const char *nombre, const char *ayuda, const char *accion) {
    GtkWidget *b = gtk_button_new();
    gtk_container_add(GTK_CONTAINER(b), icono(nombre, 24));
    dar_clase(b, "kv-icono");
    return preparar_boton(v, b, ayuda, accion);
}

/* Los dos botones con dibujo y texto: «Abrir PDF» y «Abrir otro documento». */
GtkWidget *boton_accion(ventana *v, const char *nombre, const char *rotulo, const char *ayuda, const char *accion) {
    GtkWidget *b = gtk_button_new(), *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_add(GTK_CONTAINER(fila), icono(nombre, 24));
    gtk_container_add(GTK_CONTAINER(fila), gtk_label_new(rotulo));
    gtk_container_add(GTK_CONTAINER(b), fila);
    gtk_widget_set_tooltip_text(b, ayuda);
    nombre_accesible(b, rotulo);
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
        const char *mensaje = T("Indica un valor entre 5 y 6400 %.");
        if (hay_icono("dialog-warning-symbolic")) {
            gtk_entry_set_icon_from_icon_name(e, GTK_ENTRY_ICON_SECONDARY, "dialog-warning-symbolic");
            gtk_entry_set_icon_tooltip_text(e, GTK_ENTRY_ICON_SECONDARY, mensaje);
        } else {
            dar_clase(GTK_WIDGET(e), GTK_STYLE_CLASS_ERROR);
            gtk_widget_set_tooltip_text(GTK_WIDGET(e), mensaje);
        }
        gtk_editable_select_region(GTK_EDITABLE(e), 0, -1);
        anunciar(GTK_WIDGET(e), T("Indica un valor entre 5 y 6400 por ciento."));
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
    if (!strcmp(accion, "completa")) s = v->completa ? T("Salir de la pantalla completa") : T("Pantalla completa");
    if (!strcmp(accion, "capas")) gtk_widget_set_visible(fila, gtk_widget_get_visible(v->opcionales.panel));
    if (!strcmp(accion, "adjuntos")) gtk_widget_set_visible(fila, gtk_widget_get_visible(v->adjuntos.panel));
    if (!strcmp(accion, "dibujar") || !strcmp(accion, "nota")) gtk_widget_set_visible(fila, d->guardable == KV_OK);
    if (s) {
        gtk_label_set_text(GTK_LABEL(texto), s);
        nombre_accesible(fila, s);
    }
}

static GtkWidget *pagina_menu(ventana *v, const opcion *lista, bool escala) {
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 6);
    dar_clase(caja, "kv-menu");
    gtk_container_add(GTK_CONTAINER(scroll), caja);
    if (escala) {
        GtkWidget *e = gtk_entry_new();
        gtk_entry_set_width_chars(GTK_ENTRY(e), 8);
        gtk_entry_set_max_length(GTK_ENTRY(e), 12);
        gtk_entry_set_input_purpose(GTK_ENTRY(e), GTK_INPUT_PURPOSE_NUMBER);
        gtk_widget_set_margin_bottom(e, 6);
        gtk_widget_set_tooltip_text(e, T("Porcentaje entre 5 y 6400. Pulsa Intro para aplicar."));
        nombre_accesible(e, T("Zoom en porcentaje"));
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
        GtkWidget *fila = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(fila), GTK_RELIEF_NONE);
        GtkWidget *contenido = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 28);
        GtkWidget *etiqueta = gtk_label_new(T(p->texto));
        gtk_widget_set_halign(etiqueta, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(contenido), etiqueta, TRUE, TRUE, 0);
        if (p->atajo) {
            GtkWidget *atajo = gtk_label_new(T(p->atajo));
            dar_clase(atajo, "dim-label");
            gtk_box_pack_end(GTK_BOX(contenido), atajo, FALSE, FALSE, 0);
        }
        gtk_container_add(GTK_CONTAINER(fila), contenido);
        nombre_accesible(fila, T(p->texto));
        g_object_set_data(G_OBJECT(fila), "texto", etiqueta);
        asociar_accion(fila, v, p->accion);
        gtk_container_add(GTK_CONTAINER(caja), fila);
    }
    gtk_widget_show_all(scroll);
    g_object_set_data(G_OBJECT(scroll), "filas", caja);
    return scroll;
}

/* Cada vez que se abre, también las que estaban ocultas: lo que admite el documento se va sabiendo después de abrirlo. */
static void poner_filas(GtkWidget *pop, ventana *v) {
    GList *filas = gtk_container_get_children(GTK_CONTAINER(g_object_get_data(G_OBJECT(pop), "filas")));
    for (GList *l = filas; l; l = l->next)
        if (g_object_get_data(G_OBJECT(l->data), "accion")) estado_opcion(l->data, v);
    g_list_free(filas);
}

/* Un botón que abre `pop`, con el icono `nombre` o, si es NULL, sin nada dentro todavía. */
static GtkWidget *boton_menu(const char *nombre, GtkWidget *pop, const char *ayuda) {
    GtkWidget *b = gtk_menu_button_new(), *flecha = gtk_bin_get_child(GTK_BIN(b));
    if (flecha) gtk_container_remove(GTK_CONTAINER(b), flecha);
    if (nombre) gtk_container_add(GTK_CONTAINER(b), icono(nombre, 24));
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    dar_clase(b, "kv-icono");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(b), pop);
    gtk_widget_set_tooltip_text(b, T(ayuda));
    nombre_accesible(b, T(ayuda));
    return b;
}

/* Entero si cabe en la ventana. Si no, se desplaza. */
static void medir_menu(GtkWidget *pop, GtkScrolledWindow *lista) {
    int alto = gtk_widget_get_allocated_height(gtk_widget_get_toplevel(pop))-130;
    gtk_scrolled_window_set_max_content_height(lista, MAX(alto, 200));
}

static GtkWidget *menu_opciones(ventana *v, const opcion *lista, bool escala) {
    GtkWidget *pop = gtk_popover_menu_new(), *pagina = pagina_menu(v, lista, escala);
    gtk_container_add(GTK_CONTAINER(pop), pagina);
    g_object_set_data(G_OBJECT(pop), "filas", g_object_get_data(G_OBJECT(pagina), "filas"));
    g_signal_connect(pop, "show", G_CALLBACK(poner_filas), v);
    g_signal_connect(pop, "show", G_CALLBACK(medir_menu), pagina);
    return pop;
}

static void solicitar_pagina(GtkEntry *e, ventana *v) {
    char *s = g_strdup(gtk_entry_get_text(e));
    int p = v->doc ? pagina_pedida(v->doc, s) : -1;
    g_free(s);
    gtk_widget_grab_focus(v->hoja);
    if (!v->doc) return;
    if (p >= 0) saltar_a_pagina(v, p);
    else aviso(v, T("No existe esa página"));
    actualizar(v);
}

static gboolean restaurar_pagina(GtkWidget *w, GdkEventFocus *ev, ventana *v) {
    (void)ev;
    if (v->doc && v->doc->vista) {
        char *s = nombre_pagina(v->doc, kv_vista_pagina(v->doc->vista));
        gtk_entry_set_text(GTK_ENTRY(w), s);
        g_free(s);
    }
    return FALSE;
}

static void barra_documento(ventana *v) {
    static const opcion opciones_doc[] = {
        { "Dibujar", "dibujar", "Ctrl+Mayús+P" }, { "Añadir una nota", "nota", "Ctrl+Mayús+M" },
        { "Mostrar en la carpeta", "carpeta", NULL }, { "Imprimir", "imprimir", "Ctrl+P" },
        { "Capas", "capas", NULL }, { "Adjuntos", "adjuntos", NULL },
        { "Propiedades", "propiedades", "Ctrl+I" }, { "Pantalla completa", "completa", "F11" },
        { "Abrir otro documento", "abrir", "Ctrl+O" }, { "", NULL, NULL },
        { "Guardar una copia…", "guardar-copia", "Ctrl+Mayús+S" },
        { "Organizar páginas y unir PDF…", "organizar", "Ctrl+Mayús+O" },
        { "Firmas digitales…", "firmas", "F12" }, { "", NULL, NULL },
        { "Leer el texto", "leer", "F7" }, { "Elementos de la página", "elementos", "F8" },
        { "Presentación", "presentar", "F5" }, { "Volver a cargar", "recargar", "Ctrl+R" }, { "", NULL, NULL },
        { "Atajos de teclado", "atajos", "F1" }, { "Acerca de", "acerca", NULL },
        { "Cerrar", "cerrar", "Ctrl+W" }, { NULL, NULL, NULL }
    };
    GtkHeaderBar *barra = GTK_HEADER_BAR(v->barra);
    v->salir = boton_icono(v, "atras", "Atrás: volver a los recientes (Alt+Inicio)", "inicio");
    nombre_accesible(v->salir, T("Atrás"));
    gtk_header_bar_pack_start(barra, v->salir);
    v->rotulo = gtk_label_new("KriptaView");
    dar_clase(v->rotulo, "kv-titulo");
    atk_object_set_role(gtk_widget_get_accessible(v->rotulo), ATK_ROLE_HEADING);
    gtk_widget_set_margin_start(v->rotulo, 14);
    gtk_header_bar_pack_start(barra, v->rotulo);
    v->titulo = gtk_label_new(NULL);
    dar_clase(v->titulo, "kv-documento");
    gtk_label_set_ellipsize(GTK_LABEL(v->titulo), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_xalign(GTK_LABEL(v->titulo), 0);
    gtk_header_bar_pack_start(barra, v->titulo);
    v->menu = boton_menu("mas", menu_opciones(v, opciones_doc, false), "Más opciones");
    gtk_header_bar_pack_end(barra, v->menu);
    v->lupa = boton_icono(v, "buscar", "Buscar (Ctrl+F)", "buscar");
    gtk_header_bar_pack_end(barra, v->lupa);
    v->marcador = boton_icono(v, "marcador", "Añadir marcador (Ctrl+D)", "marcar");
    gtk_header_bar_pack_end(barra, v->marcador);
    v->guardar = gtk_button_new_with_label(T("Guardar"));
    dar_clase(v->guardar, "kv-plano");
    dar_clase(v->guardar, "kv-texto-acento");
    asociar_accion(v->guardar, v, "guardar");
    preparar_oculto(v->guardar);
    gtk_header_bar_pack_end(barra, v->guardar);
    v->boton_firmas = boton(v, "application-certificate-symbolic", "Comprobar firmas digitales (F12)", "firmas");
    dar_clase(v->boton_firmas, "kv-icono");
    preparar_oculto(v->boton_firmas);
    gtk_header_bar_pack_end(barra, v->boton_firmas);
}

static void cabecera(ventana *v) {
    v->barra = gtk_header_bar_new();
    GtkHeaderBar *barra = GTK_HEADER_BAR(v->barra);
    gtk_header_bar_set_show_close_button(barra, TRUE);
    gtk_header_bar_set_has_subtitle(barra, FALSE);
    /* El nombre va a la izquierda, junto a «Atrás». Sin esto GTK repetiría el título en el centro. */
    gtk_header_bar_set_custom_title(barra, gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
    barra_documento(v);
    v->acerca = boton_icono(v, "info", "Acerca de", "acerca");
    gtk_header_bar_pack_end(barra, v->acerca);
    v->boton_aspecto = boton_menu("ajustes", menu_aspecto(v), "Aspecto");
    gtk_header_bar_pack_end(barra, v->boton_aspecto);
    v->espera = gtk_spinner_new();
    gtk_widget_set_no_show_all(v->espera, TRUE);
    nombre_accesible(v->espera, T("Abriendo documento"));
    gtk_header_bar_pack_end(barra, v->espera);
    gtk_window_set_titlebar(GTK_WINDOW(v->marco), v->barra);
}

/* Lo que va en la barra de abajo. instalar_flotante() la coloca sobre la página. */
static void barra_inferior(ventana *v) {
    static const opcion zoom[] = {
        { "Ajustar al ancho", "ancho", "Ctrl+9" }, { "Ajustar a la página", "pagina", "Ctrl+8" },
        { "Automático", "auto", NULL }, { "", NULL, NULL }, { "50 %", "z50", NULL },
        { "75 %", "z75", NULL }, { "100 %", "z100", "Ctrl+0" }, { "125 %", "z125", NULL },
        { "150 %", "z150", NULL }, { "200 %", "z200", NULL }, { NULL, NULL, NULL }
    };
    GtkWidget *fila = v->herramientas = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    dar_clase(fila, "kv-flota");
    atk_object_set_role(gtk_widget_get_accessible(fila), ATK_ROLE_TOOL_BAR);
    nombre_accesible(fila, T("Barra de lectura"));
    v->alternar_panel = boton_icono(v, "paginas", "Páginas, índice y marcadores (F4)", "panel");
    gtk_container_add(GTK_CONTAINER(fila), v->alternar_panel);
    v->pagina = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(v->pagina), 3);
    gtk_entry_set_max_width_chars(GTK_ENTRY(v->pagina), 3);
    gtk_entry_set_max_length(GTK_ENTRY(v->pagina), 24);
    gtk_entry_set_alignment(GTK_ENTRY(v->pagina), 1.f);
    gtk_widget_set_valign(v->pagina, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(v->pagina, T("Ir a la página (Ctrl+Alt+G)"));
    nombre_accesible(v->pagina, T("Ir a la página"));
    g_signal_connect(v->pagina, "activate", G_CALLBACK(solicitar_pagina), v);
    g_signal_connect(v->pagina, "focus-out-event", G_CALLBACK(restaurar_pagina), v);
    v->total = gtk_label_new(NULL);
    gtk_widget_set_margin_end(v->total, 6);
    /* Solo por páginas: en continuo se va con la rueda o la barra de desplazamiento. */
    v->pasos[0] = boton_icono(v, "subir", "Página anterior (Ctrl+Re Pág)", "anterior");
    v->pasos[1] = boton_icono(v, "bajar", "Página siguiente (Ctrl+Av Pág)", "siguiente");
    gtk_container_add(GTK_CONTAINER(fila), v->pasos[0]);
    gtk_container_add(GTK_CONTAINER(fila), v->pagina);
    gtk_container_add(GTK_CONTAINER(fila), v->total);
    gtk_container_add(GTK_CONTAINER(fila), v->pasos[1]);
    gtk_container_add(GTK_CONTAINER(fila), boton_icono(v, "ajustes", "Ajustes de lectura", "ajustes"));
    GtkWidget *linea = gtk_separator_new(GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_margin_top(linea, 8);
    gtk_widget_set_margin_bottom(linea, 8);
    gtk_container_add(GTK_CONTAINER(fila), linea);
    GtkWidget *menos = boton_icono(v, "alejar", "Alejar (Ctrl+−)", "menos"), *mas = boton_icono(v, "acercar", "Acercar (Ctrl++)", "mas");
    v->boton_zoom = boton_menu(NULL, menu_opciones(v, zoom, true), "Escala de la página");
    v->zoom = gtk_label_new(T("100 %"));
    gtk_label_set_width_chars(GTK_LABEL(v->zoom), 6);
    gtk_container_add(GTK_CONTAINER(v->boton_zoom), v->zoom);
    gtk_container_add(GTK_CONTAINER(fila), menos);
    gtk_container_add(GTK_CONTAINER(fila), v->boton_zoom);
    gtk_container_add(GTK_CONTAINER(fila), mas);
}

static void soltar_archivo(GtkWidget *w, GdkDragContext *ctx, int x, int y, GtkSelectionData *datos,
                            guint info, guint tiempo, ventana *v) {
    (void)w; (void)x; (void)y; (void)info;
    char **uris = gtk_selection_data_get_uris(datos);
    char *ruta = uris && uris[0] ? g_filename_from_uri(uris[0], NULL, NULL) : NULL;
    if (ruta) abrir(v, ruta, NULL);
    else aviso(v, T("Arrastra un archivo PDF local."));
    gtk_drag_finish(ctx, ruta != NULL, FALSE, tiempo);
    g_free(ruta);
    g_strfreev(uris);
}

static void al_cerrar(GtkWidget *w, ventana *v) {
    g_object_set_data(G_OBJECT(w), "kv-ventana", NULL);
    bool leia = v->doc != NULL;
    permitir_reposo(v);
    /* Al desmontar la cabecera el foco de la entrada puede cambiar después
     * de que se haya liberado la última referencia de la ventana. */
    g_signal_handlers_disconnect_by_data(v->pagina, v);
    g_signal_handlers_disconnect_by_data(v->paneles, v);
    v->marco = NULL;
    guint *relojes[] = {&v->ocultar_id, &v->volver_id, &v->burbuja_id, &v->espera_id, &v->retirar_hoja};
    for (guint i = 0; i < G_N_ELEMENTS(relojes); i++) {
        if (*relojes[i]) g_source_remove(*relojes[i]);
        *relojes[i] = 0;
    }
    parar_vigilia(v);
    if (v->foco_antes) g_object_remove_weak_pointer(G_OBJECT(v->foco_antes), (gpointer *)&v->foco_antes);
    v->foco_antes = NULL;
    desconectar(v);
    g_clear_pointer(&v->carpeta, g_free);
    g_clear_object(&v->pinza);
    g_clear_object(&v->toque);
    g_clear_object(&v->deslizar);
    g_clear_object(&v->dedo.larga);
    if (leia) en_los_inicios(v, cargar_recientes); /* por dónde se ha quedado */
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
    g_object_set_data(G_OBJECT(v->marco), "kv-ventana", v);
    gtk_window_set_title(GTK_WINDOW(v->marco), "KriptaView");
    gtk_window_set_default_size(GTK_WINDOW(v->marco), v->ancho, v->alto);
    dar_clase(v->marco, "kv");
    cabecera(v);
    barra_inferior(v);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(v->marco), caja);
    v->aviso = gtk_info_bar_new();
    gtk_info_bar_set_message_type(GTK_INFO_BAR(v->aviso), GTK_MESSAGE_INFO);
    gtk_info_bar_set_show_close_button(GTK_INFO_BAR(v->aviso), TRUE);
    v->abrir_copia = gtk_info_bar_add_button(GTK_INFO_BAR(v->aviso), T("_Abrir copia"), GTK_RESPONSE_APPLY);
    gtk_widget_set_no_show_all(v->abrir_copia, TRUE);
    v->reabrir = gtk_info_bar_add_button(GTK_INFO_BAR(v->aviso), T("_Volver a abrir"), GTK_RESPONSE_YES);
    gtk_widget_set_no_show_all(v->reabrir, TRUE);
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
    instalar_hoja(v, GTK_OVERLAY(superpuesto));
    gtk_stack_add_named(GTK_STACK(v->pila), pantalla_inicio(v), "inicio");
    gtk_stack_add_named(GTK_STACK(v->pila), pantalla_error(v), "error");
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
    tema_ventana(v, v->marco);
    gtk_widget_hide(v->aviso);
    if (ruta) {
        ver_inicio(v);
        abrir(v, ruta, NULL);
    } else mostrar_inicio(v);
    gtk_widget_show(v->marco);
    return v;
}

/* Lo que se abre desde fuera ocupa la ventana que esté en el inicio, si no espera ya otra cosa. */
static void abrir_archivos(GApplication *app, GFile **archivos, int n, const char *pista, gpointer ctx) {
    (void)pista; (void)ctx;
    for (int i = 0; i < n; i++) {
        char *ruta = g_file_get_path(archivos[i]);
        ventana *v = ruta ? inicio_libre(GTK_APPLICATION(app)) : NULL;
        if (v) {
            abrir(v, ruta, NULL);
            gtk_window_present(GTK_WINDOW(v->marco));
        } else v = crear_ventana(GTK_APPLICATION(app), ruta);
        if (!ruta) aviso(v, T("Selecciona un documento local."));
        g_free(ruta);
    }
}

static void iniciar(GtkApplication *app, gpointer ctx) {
    (void)ctx;
    iniciar_colores(app);
    /* GTK ha activado el idioma del escritorio. Los números que lee y
     * escribe el motor siguen la sintaxis de PDF, siempre con punto. */
    setlocale(LC_NUMERIC, "C");
    cargar_estilo();
    recursos_register_resource();
    instalar_icono(KV_ICONO);
}

static void finalizar(GApplication *app, gpointer ctx) {
    (void)app; (void)ctx;
    recursos_unregister_resource();
}

/* El tar se puede mover entero, con cualquier directorio de trabajo. */
static void fuentes_del_lector(void) {
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (!exe) return;
    char *dir = g_path_get_dirname(exe);
    char *ruta = g_canonicalize_filename("../share/kriptaview/fuentes", dir);
    kv_fuentes(ruta);
    g_free(ruta);
    g_free(dir);
    g_free(exe);
}

GtkApplication *nueva_aplicacion(void) {
    t_inicio = g_get_monotonic_time();
#ifdef __GLIBC__
    /* Con una zona de memoria por hilo, hasta ocho por núcleo, lo que suelta un PDF cerrado no lo aprovecha el siguiente. */
    if (!g_getenv("MALLOC_ARENA_MAX")) (void)mallopt(M_ARENA_MAX, 4);
#endif
    fuentes_del_lector();
    letras_del_sistema();
    metricas = g_strcmp0(g_getenv("KV_METRICAS"), "1") == 0;
    g_set_prgname(KV_ID);
    g_set_application_name("KriptaView");
    GtkApplication *app = gtk_application_new(KV_ID, G_APPLICATION_HANDLES_OPEN);
    g_signal_connect(app, "startup", G_CALLBACK(iniciar), NULL);
    g_signal_connect(app, "shutdown", G_CALLBACK(finalizar), NULL);
    g_signal_connect(app, "open", G_CALLBACK(abrir_archivos), NULL);
    return app;
}
