/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir, interactuar, recargar, exportar y cerrar en una aplicación GTK
 * real. Pantalla aislada: KV_PRUEBA_GTK=1 xvfb-run -a ctest -R '^gtk$' -V */
#include "lector.h"
#include "prueba.h"
#include <glib/gstdio.h>
#include <locale.h>

typedef struct guion {
    char *carpeta, *entrada, *salida, *copia, *marcas;
    GBytes *original;
    ventana *v, *otra;
    documento *antes;
    int paso, espera_boton, ancho, alto, espera_barra;
    float zoom;
    double x, y;
    gint64 inicio;
} guion;

static void preparar(guion *g) {
    const char *dibujo = "q .1 .3 .8 rg 0 0 520 520 re f Q\nBT /F1 14 Tf 40 95 Td (Puerto azul) Tj ET\n"
                         "BT /F1 14 Tf 235 465 Td (Cumbre) Tj ET\n"
                         "BT /F1 12 Tf 35 245 Td (www.ejemplo.org) Tj ET";
    char *stream = g_strdup_printf("<< /Length %zu >>\nstream\n%s\nendstream", strlen(dibujo), dibujo);
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /Outlines 9 0 R /AcroForm << /Fields [12 0 R 13 0 R] >> >>",
        "<< /Type /Pages /Count 3 /Kids [3 0 R 4 0 R 5 0 R] /Resources << /Font << /F1 7 0 R >> >> >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 480] /Contents 6 0 R /Annots [8 0 R 11 0 R 12 0 R 13 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 500 320] /Contents 6 0 R >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 480] /Rotate 180 /Contents 6 0 R >>",
        stream,
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /FirstChar 32 /LastChar 122 /Widths ["
        "280 300 300 300 300 300 300 300 300 300 300 300 300 300 300 300 "
        "500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 "
        "600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 "
        "600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 "
        "500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 "
        "500 500 500 500 500 500 500 500 500 500 500] >>",
        "<< /Type /Annot /Subtype /Link /Rect [20 35 185 50] /Dest [5 0 R /Fit] >>",
        "<< /Type /Outlines /First 10 0 R /Last 10 0 R /Count 1 >>",
        "<< /Title (Puerto final) /Parent 9 0 R /Dest [5 0 R /Fit] >>",
        "<< /Type /Annot /Subtype /Text /Rect [195 280 220 310] /Contents (Marea alta) >>",
        "<< /Type /Annot /Subtype /Widget /FT /Tx /Rect [30 340 248 375] /T (Ciudad) /V (Oviedo) /P 3 0 R >>",
        "<< /Type /Annot /Subtype /Widget /FT /Btn /Rect [250 340 285 375] /T (Listo) /V /Off /AS /Off /P 3 0 R >>"
    };
    size_t n;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &n);
    g->entrada = g_build_filename(g->carpeta, "puertos.pdf", NULL);
    g->salida = g_build_filename(g->carpeta, "impreso.pdf", NULL);
    g->copia = g_build_filename(g->carpeta, "copia.pdf", NULL);
    g->original = g_bytes_new(pdf, n);
    COMPROBAR(g_file_set_contents(g->entrada, (const char *)pdf, (gssize)n, NULL), "escribir el PDF de prueba");
    /* La versión de ayer tenía más páginas. La marca ausente se conserva
     * en disco, sin ofrecer un destino inexistente en el panel. */
    char *id = g_compute_checksum_for_string(G_CHECKSUM_SHA256, g->entrada, -1);
    g->marcas = g_build_filename(g->carpeta, "kriptaview", "marcadores", id, NULL);
    char *sub = g_path_get_dirname(g->marcas);
    COMPROBAR(!g_mkdir_with_parents(sub, 0700) && g_file_set_contents(g->marcas, "[lector]\npaginas=6;\n", -1, NULL),
              "preparar un marcador en una página posterior");
    g_free(id);
    g_free(sub);
    g_free(stream);
    free(pdf);
}

static bool marcas_en_disco(guion *g) {
    GKeyFile *f = g_key_file_new();
    gsize n = 0;
    int *p = NULL;
    if (g_key_file_load_from_file(f, g->marcas, G_KEY_FILE_NONE, NULL))
        p = g_key_file_get_integer_list(f, "lector", "paginas", &n, NULL);
    bool bien = n == 2 && p && p[0] == 0 && p[1] == 6;
    g_free(p);
    g_key_file_unref(f);
    return bien;
}

static void comprobar_impresion(guion *g) {
    kv_err error;
    kv_doc *d = kv_doc_abrir(g->salida, &error);
    COMPROBAR(d, "abrir la salida de impresión, error %d", error);
    if (!d) return;
    COMPROBAR(kv_doc_paginas(d) == 3, "contar las hojas impresas");
    for (int p = 0; p < kv_doc_paginas(d); p++) {
        float w, h;
        kv_doc_tam(d, p, &w, &h);
        COMPROBAR((w > h) == (p != 1), "orientación de la página %d: %.1f × %.1f", p+1, w, h);
        int a = (int)round(w/4), b = (int)round(h/4);
        kv_pintar q = {.pagina=p, .ancho=a, .alto=b, .w=a, .h=b, .hilos=2, .pixel=KV_RGBA};
        guint8 *px = g_malloc0_n((gsize)a*b, 4);
        COMPROBAR(!kv_doc_pintar(d, &q, px, 4u*a), "dibujar página %d", p+1);
        guint8 *color = px+4*(b/2*a+a/2);
        COMPROBAR(color[2] > 150 && color[0] < 80, "color en la página %d: %u,%u,%u",
                  p+1, color[0], color[1], color[2]);
        g_free(px);
    }
    kv_doc_cerrar(d);
}

static void comprobar_copia(guion *g) {
    char *datos;
    gsize n;
    if (g_file_get_contents(g->entrada, &datos, &n, NULL)) {
        GBytes *ahora = g_bytes_new_take(datos, n);
        COMPROBAR(g_bytes_equal(g->original, ahora), "el original cambió al guardar");
        g_bytes_unref(ahora);
    } else COMPROBAR(false, "leer el documento de partida");
    kv_err error;
    kv_doc *d = kv_doc_abrir(g->copia, &error);
    COMPROBAR(d, "abrir la copia guardada, error %d", error);
    if (!d) return;
    kv_campo *v = NULL;
    int total = kv_doc_campos(d, 0, &v);
    COMPROBAR(total == 2 && !g_strcmp0(v[0].valor, "A Coruña") && v[1].marcado, "valores al reabrir");
    kv_campos_liberar(v, total);
    kv_doc_cerrar(d);
}

static GtkWidget *foco_dialogo(ventana *v) {
    GList *ventanas = gtk_window_list_toplevels();
    GtkWidget *foco = NULL;
    for (GList *p = ventanas; p; p = p->next) {
        GtkWindow *w = GTK_WINDOW(p->data);
        /* Una ayuda emergente bajo el puntero también es una ventana
         * transitoria del lector, pero nunca tiene el foco del diálogo. */
        if (GTK_IS_DIALOG(w) && gtk_widget_get_mapped(GTK_WIDGET(w)) &&
            gtk_window_get_transient_for(w) == GTK_WINDOW(v->marco)) {
            foco = gtk_window_get_focus(w);
            break;
        }
    }
    g_list_free(ventanas);
    return foco;
}

static void tecla_miniatura(ventana *v, guint tecla) {
    GdkEvent *e = gdk_event_new(GDK_KEY_PRESS);
    e->key.window = g_object_ref(gtk_widget_get_window(v->miniaturas));
    e->key.keyval = tecla;
    gboolean atendido = FALSE;
    g_signal_emit_by_name(v->miniaturas, "key-press-event", e, &atendido);
    COMPROBAR(atendido, "tecla de navegación de las miniaturas");
    gdk_event_free(e);
}

static void comprobar_navegacion(ventana *v) {
    documento *d = v->doc;
    kv_vista *a = d->vista;
    COMPROBAR(d->modo == KV_PAGINA && d->columnas == 1, "vista por páginas");
    ir_a(v, 1);
    desplazar(v, 0, -48, true);
    COMPROBAR(kv_vista_pagina(a) == 0, "retroceder desde el principio de la segunda página");
    GdkEvent *e = gdk_event_new(GDK_SCROLL);
    e->scroll.window = g_object_ref(gtk_widget_get_window(v->hoja));
    e->scroll.direction = GDK_SCROLL_SMOOTH;
    e->scroll.delta_y = 1.;
    GdkSeat *asiento = gdk_display_get_default_seat(gtk_widget_get_display(v->hoja));
    gdk_event_set_device(e, gdk_seat_get_pointer(asiento));
    gboolean atendido = FALSE;
    g_signal_emit_by_name(v->hoja, "scroll-event", e, &atendido);
    COMPROBAR(atendido && kv_vista_pagina(a) == 1, "pasar de página con una rueda suave");
    gdk_event_free(e);
    ir_a(v, 0);
    activar(v, "doble");
    tecla_miniatura(v, GDK_KEY_Down);
    COMPROBAR(kv_vista_pagina(a) == 2, "avanzar una pareja en el panel");
    tecla_miniatura(v, GDK_KEY_Left);
    COMPROBAR(kv_vista_pagina(a) == 0, "retroceder una pareja en el panel");
    activar(v, "doble");
    v->mostrar_resultado = true;
    ir_a(v, 1);
    COMPROBAR(!v->mostrar_resultado, "cancelar un salto pendiente al cambiar de página");
    ir_a(v, 0);
    presentar(v, true);
    e = gdk_event_new(GDK_2BUTTON_PRESS);
    e->button.window = g_object_ref(gtk_widget_get_window(v->hoja));
    e->button.button = 1;
    g_signal_emit_by_name(v->hoja, "button-press-event", e, &atendido);
    COMPROBAR(kv_vista_pagina(a) == 0, "el aviso de doble clic no debe avanzar otra página");
    gdk_event_free(e);
    e = gdk_event_new(GDK_WINDOW_STATE);
    e->window_state.window = g_object_ref(gtk_widget_get_window(v->marco));
    e->window_state.changed_mask = GDK_WINDOW_STATE_FULLSCREEN;
    e->window_state.new_window_state = 0;
    g_signal_emit_by_name(v->marco, "window-state-event", e, &atendido);
    COMPROBAR(!v->presentacion && !v->completa && !v->inhibicion && gtk_widget_get_visible(v->barra),
              "salida de pantalla completa por el gestor de ventanas");
    gdk_event_free(e);
}

static void comprobar_toque(ventana *v) {
    kv_vista *a = v->doc->vista;
    double x, y;
    kv_vista_a_pantalla(a, 0, 40, 440, &x, &y);
    x /= v->escala; y /= v->escala;
    g_signal_emit_by_name(v->toque, "pressed", 1, x, y);
    g_signal_emit_by_name(v->toque, "released", 1, x+40., y);
    COMPROBAR(kv_vista_pagina(a) == 0, "arrastrar sobre un enlace no debe seguirlo");
    g_signal_emit_by_name(v->toque, "pressed", 1, x, y);
    g_signal_emit_by_name(v->toque, "released", 1, x, y);
    COMPROBAR(kv_vista_pagina(a) == 2, "seguir con un toque el enlace interno");
}

static gboolean continuar(gpointer datos) {
    guion *g = datos;
    ventana *v = g->v;
    documento *d = v->doc;
    if (g_get_monotonic_time()-g->inicio > 45000000) {
        COMPROBAR(false, "espera agotada en el paso %d", g->paso);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    switch (g->paso) {
    case 0: {
        if (!d || v->primera_pintura || !capa_de(d, 0)) break;
        const capa *c = capa_de(d, 0);
        COMPROBAR(d->paginas == 3 && c->texto && kv_texto_n(c->texto), "contenido de la primera página");
        COMPROBAR(c->n_notas == 1 && c->n_pdf == 1 && c->n_campos == 2, "anotaciones, enlaces y formulario");
        COMPROBAR(c->n_enlaces == 2 && enlace_de(c, 1)->uri && strstr(enlace_de(c, 1)->uri, "www.ejemplo.org"),
                  "reconocer un enlace escrito en el texto");
        seleccionar_pagina(v);
        copiar_seleccion(v);
        activar(v, "panel");
        g->paso++;
        break;
    }
    case 1: {
        if (v->copia_pendiente || !d->n_indice || v->completar_indice) break;
        GtkClipboard *cb = gtk_widget_get_clipboard(v->hoja, GDK_SELECTION_CLIPBOARD);
        char *texto = gtk_clipboard_wait_for_text(cb);
        COMPROBAR(texto && strstr(texto, "Puerto azul"), "portapapeles: %s", texto ? texto : "(vacío)");
        g_free(texto);
        quitar_seleccion(v);
        COMPROBAR(gtk_widget_get_visible(v->lateral) && d->n_indice == 1, "panel lateral");
        for (int i = 0; i < 5; i++) marcar_pagina(v);
        COMPROBAR(d->marcas->len == 2 && pagina_marcada(d, 0) && pagina_marcada(d, 6),
                  "marcador de la página 1 y otro en una página pendiente de recuperar");
        COMPROBAR(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(GTK_TREE_VIEW(v->marcas)), NULL) == 1,
                  "ocultar los marcadores que no se pueden seguir");
        abrir_destino(v, &d->indice[0].destino, NULL);
        COMPROBAR(kv_vista_pagina(d->vista) == 2, "destino del índice");
        iniciar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "puerto");
        g->paso++;
        break;
    }
    case 2:
        if (v->espera_busqueda || v->buscando || v->mostrar_resultado) break;
        COMPROBAR(v->total_resultados == 3 && v->actual.pagina == 2, "búsqueda desde el final: %d en p%d",
                  v->total_resultados, v->actual.pagina+1);
        recorrer_busqueda(v, 1);
        COMPROBAR(v->actual.pagina == 0, "del último al primero");
        recorrer_busqueda(v, -1);
        COMPROBAR(v->actual.pagina == 2, "del primero al último");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(v->opciones[0]), TRUE);
        g->paso++;
        break;
    case 3:
        if (v->espera_busqueda || v->buscando) break;
        COMPROBAR(!v->total_resultados, "distinguir mayúsculas");
        activar(v, "girar");
        activar(v, "tema");
        /* Recargar mientras la búsqueda sigue abierta y la caja de página
         * tiene el foco. La vista se traspasa al documento nuevo. */
        gtk_widget_grab_focus(v->pagina);
        gtk_entry_set_text(GTK_ENTRY(v->pagina), "1");
        g->antes = d;
        activar(v, "recargar");
        g->paso++;
        break;
    case 4:
        if (d == g->antes || v->primera_pintura) break;
        COMPROBAR(kv_vista_pagina(d->vista) == 2 && kv_vista_giro_actual(d->vista) == 90, "posición y giro al recargar");
        COMPROBAR(d->tema == KV_SEPIA && d->marcas->len == 2, "tema y marcadores al recargar");
        gtk_widget_grab_focus(v->pagina);
        gtk_entry_set_text(GTK_ENTRY(v->pagina), "1");
        gtk_widget_activate(v->pagina);
        COMPROBAR(kv_vista_pagina(d->vista) == 0, "ir a la página escrita al perder el foco");
        g->paso++;
        break;
    case 5: {
        capa *c = capa_de(d, 0);
        if (!c || c->n_campos < 2) break;
        cambiar_campo(v, c->campos, "A Coruña");
        editar_campo(v, c, c->campos+1);
        COMPROBAR(hay_cambios(d) && gtk_widget_get_visible(v->guardar), "hay cambios sin guardar");
        GtkApplication *app = gtk_window_get_application(GTK_WINDOW(v->marco));
        guint n = g_list_length(gtk_application_get_windows(app)), id = v->abrir_id;
        activar(v, "recargar");
        COMPROBAR(g_list_length(gtk_application_get_windows(app)) == n && v->abrir_id == id,
                  "la recarga con cambios pendientes debe avisar sin abrir otra ventana");
        guardar_en(v, g->entrada, false);
        g->paso++;
        break;
    }
    case 6:
        if (d->guardando) break;
        COMPROBAR(hay_cambios(d), "se debe rechazar sobrescribir el original");
        if (gtk_widget_get_allocated_width(v->guardar) <= 1 && g->espera_boton++ < 80) break;
        COMPROBAR(gtk_widget_get_mapped(v->guardar) && gtk_widget_get_allocated_width(v->guardar) >= 16 &&
                  gtk_widget_get_allocated_height(v->guardar) >= 16, "el botón de guardar debe quedar visible");
        guardar_en(v, g->copia, false);
        g->paso++;
        break;
    case 7:
        if (d->guardando) break;
        COMPROBAR(!hay_cambios(d), "guardar copia del formulario");
        imprimir(v, g->salida);
        g->paso++;
        break;
    case 8:
        if (v->impresiones) break;
        seleccionar_documento(v);
        copiar_seleccion(v);
        COMPROBAR(cancelar_copia(v), "cancelar la copia en curso");
        copiar_seleccion(v);
        g->paso++;
        break;
    case 9: {
        if (v->copia_pendiente) break;
        GtkClipboard *cb = gtk_widget_get_clipboard(v->hoja, GDK_SELECTION_CLIPBOARD);
        char *texto = gtk_clipboard_wait_for_text(cb);
        char **partes = g_strsplit(texto ? texto : "", "Puerto azul", -1);
        COMPROBAR(g_strv_length(partes) == 4, "copiar el texto de las tres páginas");
        g_strfreev(partes);
        g_free(texto);
        quitar_seleccion(v);
        activar(v, "leer");
        g->paso++;
        break;
    }
    case 10: {
        GtkWidget *w = foco_dialogo(v);
        if (!GTK_IS_TEXT_VIEW(w)) break;
        AtkObject *a = gtk_widget_get_accessible(w);
        char *s = ATK_IS_TEXT(a) ? atk_text_get_text(ATK_TEXT(a), 0, -1) : NULL;
        COMPROBAR(s && strstr(s, "Puerto azul"), "la página se lee a través de AtkText");
        g_free(s);
        cerrar_lectura(v);
        activar(v, "elementos");
        g->paso++;
        break;
    }
    case 11: {
        GtkWidget *w = foco_dialogo(v);
        if (!GTK_IS_TREE_VIEW(w)) break;
        GtkTreeView *lista = GTK_TREE_VIEW(w);
        COMPROBAR(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(lista), NULL) == 5,
                  "dos enlaces, una nota y dos campos accesibles");
        GtkTreePath *ruta = gtk_tree_path_new_first();
        gtk_tree_view_row_activated(lista, ruta, gtk_tree_view_get_column(lista, 0));
        gtk_tree_path_free(ruta);
        COMPROBAR(!v->lector && kv_vista_pagina(d->vista) == 2, "seguir el enlace con teclado");
        ir_a(v, 0);
        activar(v, "modo");
        activar(v, "doble");
        paso(v, 1);
        COMPROBAR(d->portada && kv_vista_pagina(d->vista) == 1, "doble página con portada");
        ir_a(v, 0);
        activar(v, "portada");
        paso(v, 1);
        COMPROBAR(!d->portada && kv_vista_pagina(d->vista) == 2, "doble página sin portada");
        presentar(v, true);
        presentar(v, false);
        COMPROBAR(!v->inhibicion && d->columnas == 2 && !d->portada, "restaurar tras la presentación");
        atajos(v);
        g->paso++;
        break;
    }
    case 12: {
        GtkWidget *w = foco_dialogo(v);
        if (!GTK_IS_SEARCH_ENTRY(w)) break;
        gtk_entry_set_text(GTK_ENTRY(w), "lectura");
        gtk_widget_destroy(gtk_widget_get_toplevel(w));
        activar(v, "antigiro");
        activar(v, "doble");
        activar(v, "pagina");
        ir_a(v, 0);
        gtk_widget_hide(v->aviso);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(v->opciones[0]), FALSE);
        g->paso++;
        break;
    }
    case 13:
        if (++g->espera_barra < 4) break;
        g->ancho = v->ancho;
        g->alto = v->alto;
        g->zoom = kv_vista_zoom_actual(d->vista);
        kv_vista_posicion(d->vista, &g->x, &g->y, NULL, NULL);
        iniciar_busqueda(v);
        g->paso++;
        break;
    case 14: {
        if (gtk_widget_get_allocated_width(v->buscar) < 20) break;
        double x, y;
        kv_vista_posicion(d->vista, &x, &y, NULL, NULL);
        COMPROBAR(v->ancho == g->ancho && v->alto == g->alto && g->zoom == kv_vista_zoom_actual(d->vista) &&
                  x == g->x && y == g->y, "la barra de búsqueda no debe mover la página");
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "cumbre");
        g->paso++;
        break;
    }
    case 15: {
        if (v->espera_busqueda || v->buscando || v->mostrar_resultado) break;
        int x, y;
        if (!gtk_widget_translate_coordinates(v->buscar, v->hoja, 0, 0, &x, &y)) break;
        double a, b;
        kv_vista_a_pantalla(d->vista, 0, 253, 10, &a, &b);
        a /= v->escala; b /= v->escala;
        bool tapado = x <= a && a < x+gtk_widget_get_allocated_width(v->buscar) &&
                      y <= b && b < y+gtk_widget_get_allocated_height(v->buscar);
        if (tapado && ++g->espera_barra < 80) break;
        COMPROBAR(v->actual.pagina == 0 && !tapado, "el resultado debe quedar a la vista");
        cerrar_busqueda(v);
        GtkWidget *menu = gtk_widget_get_ancestor(v->zoom, GTK_TYPE_MENU_BUTTON);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(menu), TRUE);
        g->paso++;
        break;
    }
    case 16: {
        GtkWidget *e = gtk_window_get_focus(GTK_WINDOW(v->marco));
        if (!GTK_IS_ENTRY(e) || !gtk_widget_get_ancestor(e, GTK_TYPE_POPOVER)) break;
        float inicial = kv_vista_zoom_actual(d->vista);
        const char *mal[] = {"0", "nan", "93,4.2", "6401"};
        for (guint i = 0; i < G_N_ELEMENTS(mal); i++) {
            gtk_entry_set_text(GTK_ENTRY(e), mal[i]);
            gtk_widget_activate(e);
            COMPROBAR(kv_vista_zoom_actual(d->vista) == inicial, "no admitir el porcentaje %s", mal[i]);
        }
        gtk_entry_set_text(GTK_ENTRY(e), "137,5 %");
        gtk_widget_activate(e);
        COMPROBAR(kv_vista_zoom_actual(d->vista) == 1.375f, "zoom con coma decimal");
        activar(v, "pagina");
        ir_a(v, 0);
        g->paso++;
        break;
    }
    case 17: {
        if (!capa_de(d, 0)) break;
        comprobar_navegacion(v);
        comprobar_toque(v);
        COMPROBAR(marcas_en_disco(g), "guardar las marcas antes del cierre");
        g->otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(v->marco)), g->entrada);
        g->paso++;
        break;
    }
    case 18: {
        ventana *otra = g->otra;
        if (!otra->doc || otra->primera_pintura) break;
        ir_a(otra, 2);
        marcar_pagina(otra);
        COMPROBAR(pagina_marcada(d, 2), "compartir los cambios de marcas entre ventanas");
        ir_a(v, 2);
        marcar_pagina(v);
        COMPROBAR(!pagina_marcada(otra->doc, 2), "quitar desde otra ventana la marca recién puesta");
        gtk_widget_destroy(otra->marco);
        /* Las peticiones anteriores no deben actualizar un diálogo nuevo. */
        for (int i = 0; i < 3; i++) {
            abrir_lectura(v, i%2);
            cerrar_lectura(v);
        }
        /* Cierre con la extracción y la búsqueda aún en curso. */
        iniciar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "azul");
        recorrer_busqueda(v, 1);
        gtk_widget_grab_focus(v->pagina);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    }
    return G_SOURCE_CONTINUE;
}

static void comenzar(GtkApplication *app, guion *g) {
    COMPROBAR(!strcmp(localeconv()->decimal_point, "."), "el motor necesita el punto decimal de PDF");
    COMPROBAR(!g_strcmp0(g_get_prgname(), KV_ID), "identificador de la ventana de Wayland");
    g->inicio = g_get_monotonic_time();
    g->v = crear_ventana(app, g->entrada);
    g_timeout_add(20, continuar, g);
}

int main(int argc, char **argv) {
    /* Evitar abrir ventanas o cambiar el portapapeles de una sesión personal. */
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1")) {
        puts("Prueba gráfica: KV_PRUEBA_GTK=1 xvfb-run -a ctest -R '^gtk$' -V");
        return 77;
    }
    guion g = {0};
    const char *idioma = g_getenv("KV_IDIOMA_PRUEBA");
    if (idioma) {
        g_setenv("LC_ALL", idioma, TRUE);
        COMPROBAR(setlocale(LC_ALL, "") && !strcmp(localeconv()->decimal_point, ","),
                  "la prueba de idioma requiere una configuración con coma decimal");
    }
    g.carpeta = g_dir_make_tmp("kriptaview-XXXXXX", NULL);
    if (!g.carpeta) return 1;
    g_setenv("XDG_DATA_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CONFIG_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CACHE_HOME", g.carpeta, TRUE);
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    preparar(&g);
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    if (!r && g.paso == 18) { comprobar_impresion(&g); comprobar_copia(&g); }
    else COMPROBAR(false, "terminó antes de imprimir, paso %d", g.paso);
    g_remove(g.salida);
    g_remove(g.copia);
    g_remove(g.entrada);
    COMPROBAR(marcas_en_disco(&g), "la última operación debe quedar escrita al cerrar las dos ventanas");
    char *sub = g_path_get_dirname(g.marcas);
    char *datos = g_path_get_dirname(sub);
    char *recientes = g_build_filename(g.carpeta, "recently-used.xbel", NULL);
    g_remove(g.marcas);
    g_remove(recientes);
    g_rmdir(sub);
    g_rmdir(datos);
    g_rmdir(g.carpeta);
    g_free(g.marcas); g_free(sub); g_free(datos); g_free(recientes);
    g_free(g.entrada); g_free(g.salida); g_free(g.carpeta); g_free(g.copia);
    g_bytes_unref(g.original);
    if (!fallos) puts("GTK: búsqueda, copia, índice, recarga, impresión y cierre correctos.");
    return fallos ? 1 : 0;
}
