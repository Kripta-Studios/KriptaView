/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir, interactuar, recargar, exportar y cerrar en una aplicación GTK
 * real. Pantalla aislada con Xvfb o un compositor Wayland de pruebas. */
#include "pruebas_gtk.h"
#include <glib/gstdio.h>
#include <locale.h>

typedef struct guion {
    char *carpeta, *entrada, *salida, *copia, *marcas, *adjunto;
    GBytes *original;
    ventana *v, *otra;
    documento *antes;
    int paso, espera_boton, ancho, alto, espera_barra, intento, id_adjunto;
    float zoom;
    kv_rect caja_texto;
    double x, y;
    gint64 inicio, arranque, marca;
    int paso_anterior;
} guion;

/* KV_TRAZA_GTK=1 imprime los cambios de paso. Si se detiene una espera,
 * la última línea identifica el paso aún en curso. */
static void trazar(guion *g, const char *fase) {
    if (!g->arranque || (!fase && g->paso_anterior == g->paso)) return;
    gint64 ahora = g_get_monotonic_time();
    char paso[32];
    g_snprintf(paso, sizeof(paso), "paso %d", g->paso);
    g_printerr("GTK %8.1f ms | anterior %7.1f ms | %s\n", (ahora-g->arranque)/1000.,
               (ahora-g->marca)/1000., fase ? fase : paso);
    g->marca = ahora;
    g->paso_anterior = fase ? -1 : g->paso;
}

static void preparar(guion *g) {
    const char *dibujo = "q .1 .3 .8 rg 0 0 520 520 re f Q\n/OC /Norte BDC BT /F1 14 Tf 40 95 Td (Puerto azul) Tj ET EMC\n"
                         "/OC /Sur BDC q 0 1 0 rg 190 180 40 40 re f Q BT /F1 14 Tf 40 95 Td (Costa sur) Tj ET EMC\n"
                         "BT /F1 14 Tf 235 465 Td (Cumbre) Tj ET\n"
                         "BT /F1 12 Tf 35 245 Td (www.ejemplo.org) Tj ET";
    char *stream = g_strdup_printf("<< /Length %zu >>\nstream\n%s\nendstream", strlen(dibujo), dibujo);
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /Outlines 9 0 R /AcroForm << /Fields [12 0 R 13 0 R] >>"
        " /Names << /EmbeddedFiles << /Names [(Tabla) 17 0 R] >> >>"
        " /OCProperties << /OCGs [14 0 R 15 0 R 16 0 R] /D << /OFF [15 0 R] /Locked [16 0 R]"
        " /Order [14 0 R 15 0 R 16 0 R 14 0 R] /RBGroups [[14 0 R 15 0 R]] >> >> >>",
        "<< /Type /Pages /Count 3 /Kids [3 0 R 4 0 R 5 0 R] /Resources << /Font << /F1 7 0 R >>"
        " /Properties << /Norte 14 0 R /Sur 15 0 R >> >> >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 480] /Contents 6 0 R"
        " /Annots [8 0 R 11 0 R 12 0 R 13 0 R 21 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 500 320] /Contents 6 0 R >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 480] /Rotate 180 /Contents 6 0 R /Annots [23 0 R] >>",
        stream,
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /FirstChar 32 /LastChar 122 /Widths ["
        "280 300 300 300 300 300 300 300 300 300 300 300 300 300 300 300 "
        "500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 "
        "600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 "
        "600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 600 "
        "500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 500 "
        "500 500 500 500 500 500 500 500 500 500 500] >>",
        "<< /Type /Annot /Subtype /Link /OC 14 0 R /Rect [20 35 185 50] /Dest [5 0 R /Fit] >>",
        "<< /Type /Outlines /First 10 0 R /Last 10 0 R /Count 1 >>",
        "<< /Title (Puerto final) /Parent 9 0 R /Dest [5 0 R /Fit] >>",
        "<< /Type /Annot /Subtype /Text /Rect [195 280 220 310] /Contents (Marea alta) >>",
        "<< /Type /Annot /Subtype /Widget /FT /Tx /Rect [30 340 248 375] /T (Ciudad) /V (Oviedo) /P 3 0 R >>",
        "<< /Type /Annot /Subtype /Widget /FT /Btn /Rect [250 340 285 375] /T (Listo) /V /Off /AS /Off /P 3 0 R >>",
        "<< /Type /OCG /Name (Costa norte) >>",
        "<< /Type /OCG /Name (Costa sur) >>",
        "<< /Type /OCG /Name (Texto & fondo) >>",
        "<< /Type /Filespec /F (mareas.csv) /Desc (Tabla & horarios) /EF << /F 18 0 R >> >>",
        "<< /Type /EmbeddedFile /Length 12 /Params << /Size 12 >> >>\nstream\nhola archivo\nendstream",
        "<< /Type /Filespec /F (aviso.txt) /EF << /F 20 0 R >> >>",
        "<< /Type /EmbeddedFile /Length 12 >>\nstream\naviso de hoy\nendstream",
        "<< /Type /Annot /Subtype /FileAttachment /Rect [230 285 250 305] /FS 19 0 R /OC 14 0 R >>",
        "<< /Type /Filespec /F (ruta.csv) /EF << /F 18 0 R >> >>",
        "<< /Type /Annot /Subtype /FileAttachment /Rect [225 185 245 205] /FS 22 0 R /OC 14 0 R >>"
    };
    size_t n;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &n);
    g->entrada = g_build_filename(g->carpeta, "puertos.pdf", NULL);
    g->salida = g_build_filename(g->carpeta, "impreso.pdf", NULL);
    g->copia = g_build_filename(g->carpeta, "copia.pdf", NULL);
    g->adjunto = g_build_filename(g->carpeta, "aviso.txt", NULL);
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
        if (!p) {
            int rojos = 0;
            for (int i = 0; i < a*b; i++)
                rojos += px[4*i] > 145 && px[4*i+1] < 95 && px[4*i+2] < 95;
            COMPROBAR(rojos > 3, "la impresión ha de incluir el trazo rojo de la copia");
            int verdes = 0;
            for (int i = 0; i < a*b; i++)
                verdes += px[4*i] < 60 && px[4*i+1] > 170 && px[4*i+2] < 60;
            COMPROBAR(verdes > 15, "la impresión debe incluir la capa que se activó, en verde");
        }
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
    kv_adjunto *a = NULL;
    for (int p = -1; p < 1; p++) {
        int adjuntos = kv_doc_adjuntos(d, p, &a);
        COMPROBAR(adjuntos == 1 && !strcmp(a->nombre, p < 0 ? "mareas.csv" : "aviso.txt"), "mantener adjuntos en la copia");
        kv_adjuntos_liberar(a, adjuntos);
    }
    kv_campo *v = NULL;
    int total = kv_doc_campos(d, 0, &v);
    COMPROBAR(total == 2 && !g_strcmp0(v[0].valor, "A Coruña") && v[1].marcado, "valores al reabrir");
    kv_campos_liberar(v, total);
    kv_nota *notas = NULL;
    total = kv_doc_notas(d, 0, &notas);
    int clases[KV_NOTA_TRAZO + 1] = {0};
    bool anterior = false, nueva = false;
    for (int i = 0; i < total; i++) {
        const kv_nota *q = notas+i;
        if (q->clase <= KV_NOTA_TRAZO) clases[q->clase]++;
        if (q->clase == KV_NOTA_TEXTO) {
            kv_rect r = g->caja_texto;
            COMPROBAR(fabsf(q->caja.x0-r.x0) < .02f && fabsf(q->caja.x1-r.x1) < .02f &&
                      fabsf(q->caja.y0-r.y0) < .02f && fabsf(q->caja.y1-r.y1) < .02f,
                      "la caja del texto en la copia coincide con la prevista");
        }
        if (q->clase == KV_NOTA_TRAZO)
            COMPROBAR(q->n_puntos == 3 && fabsf(q->puntos[1].x-95) < .02f &&
                      fabsf(q->puntos[1].y-308) < .02f && fabsf(q->grosor-9) < .02f,
                      "conservar los puntos y el grosor del trazo");
        if (q->id == 11 && !g_strcmp0(q->texto, "Marea viva")) anterior = true;
        if (q->clase == KV_NOTA_RESALTADO && !g_strcmp0(q->texto, "Revisar el puerto") &&
            !g_strcmp0(q->autor, "Inés") && q->color == 0x7ed87e && fabsf(q->opacidad-.45f) < .001f) nueva = true;
    }
    COMPROBAR(total == 7 && anterior && nueva, "copia con notas nuevas y anteriores, total %d", total);
    for (int i = KV_NOTA_RESALTADO; i <= KV_NOTA_TRAZO; i++)
        COMPROBAR(clases[i] == 1 + (i == KV_NOTA_ICONO), "clase de anotación %d", i);
    kv_notas_liberar(notas, total);
    kv_doc_cerrar(d);
}

static void comprobar_resaltado(ventana *v) {
    documento *d = v->doc;
    COMPROBAR(d->apuntes && d->apuntes->len == 3 && !v->seleccion, "resaltar las tres páginas del documento");
    foto_edicion *f = tomar_foto(d);
    activar(v, "deshacer");
    COMPROBAR(!hay_cambios(d), "un solo paso para deshacer la selección multipágina");

    kv_err error;
    kv_doc *copia = abrir_foto(d, f, &error);
    soltar_foto(f);
    COMPROBAR(copia, "guardar el resaltado después de deshacerlo en la ventana");
    if (!copia) return;
    for (int p = 0; p < 3; p++) {
        const kv_texto *t = kv_doc_texto(d->pdf, p);
        int n = t ? kv_texto_cajas(t, 0, kv_texto_n(t), NULL, 0) : 0;
        kv_nota *notas = NULL;
        int total = kv_doc_notas(copia, p, &notas);
        const kv_nota *marca = NULL;
        for (int i = 0; i < total; i++)
            if (notas[i].clase == KV_NOTA_RESALTADO) marca = notas+i;
        COMPROBAR(marca && n > 0 && marca->n_cuadros == n, "líneas resaltadas en la página %d", p+1);
        if (marca && n > 0 && marca->n_cuadros == n) {
            kv_cuad *lineas = g_new(kv_cuad, n);
            kv_texto_cajas(t, 0, kv_texto_n(t), lineas, n);
            for (int i = 0; i < n; i++)
                for (int j = 0; j < 4; j++)
                    COMPROBAR(fabsf(marca->cuadros[i].x[j]-lineas[i].x[j]) < .02f &&
                              fabsf(marca->cuadros[i].y[j]-lineas[i].y[j]) < .02f,
                              "página %d, línea %d, esquina %d del resaltado", p+1, i+1, j);
            g_free(lineas);
        }
        kv_notas_liberar(notas, total);
        if (t) kv_texto_soltar(t);
    }
    kv_doc_cerrar(copia);
}

static void comprobar_edicion(ventana *v, capa *c) {
    documento *d = v->doc;
    const kv_nota *lista;
    const kv_cuad zona = {{40, 121, 121, 40}, {373, 373, 389, 389}};
    const kv_punto trazo[] = {{30, 290}, {95, 308}, {165, 272}};
    kv_nota_nueva notas[] = {
        {.clase=KV_NOTA_RESALTADO, .cuadros=&zona, .n_cuadros=1, .opacidad=.45f, .color=0xffdc38, .autor="Inés"},
        {.clase=KV_NOTA_SUBRAYADO, .cuadros=&zona, .n_cuadros=1, .color=0x2866cd},
        {.clase=KV_NOTA_TACHADO, .cuadros=&zona, .n_cuadros=1, .color=0xc43830},
        {.clase=KV_NOTA_ICONO, .caja={162, 50, 186, 74}, .texto="Un comentario", .color=0xffd85c},
        {.clase=KV_NOTA_TEXTO, .caja={40, 153, 170, 190}, .cuerpo=12, .color=0x325c92,
         .texto="Bahía de Cádiz\nGolfo de Vizcaya\nConsultar con el puerto la hora de entrada"},
        {.clase=KV_NOTA_TRAZO, .puntos=trazo, .n_puntos=3, .grosor=9, .color=0xe22719}
    };
    agregar_notas(v, notas, G_N_ELEMENTS(notas));
    int n = notas_pagina(d, c, &lista);
    COMPROBAR(n == 7 && lista[1].id < 0 && lista[0].id > 0, "fusionar anotaciones nuevas y anteriores");
    if (n != 7) return;
    int id = lista[1].id, viejo = lista[0].id;
    modificar_nota(v, 0, id, "Revisar el puerto", 0x7ed87e, false);
    modificar_nota(v, 0, id, NULL, -1, true);
    COMPROBAR(notas_pagina(d, c, &lista) == 6, "quitar una nota nueva");
    activar(v, "deshacer");
    COMPROBAR(notas_pagina(d, c, &lista) == 7 && lista[1].color == 0x7ed87e &&
              !g_strcmp0(lista[1].autor, "Inés"), "deshacer el borrado y conservar el autor");
    modificar_nota(v, 0, viejo, NULL, -1, true);
    COMPROBAR(notas_pagina(d, c, &lista) == 6 && lista[0].id < 0, "borrar la nota que venía en el PDF");
    activar(v, "deshacer");
    modificar_nota(v, 0, viejo, "Marea viva", 0xffd85c, false);
    COMPROBAR(notas_pagina(d, c, &lista) == 7 && !g_strcmp0(lista[0].texto, "Marea viva"),
              "cambiar el comentario original");
}

GtkWidget *foco_dialogo(ventana *v) {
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

void pulsar_tecla(GtkWidget *w, guint tecla, guint estado) {
    GdkEvent *e = gdk_event_new(GDK_KEY_PRESS);
    e->key.window = g_object_ref(gtk_widget_get_window(w));
    e->key.keyval = tecla;
    e->key.state = estado;
    GdkSeat *s = gdk_display_get_default_seat(gtk_widget_get_display(w));
    gdk_event_set_device(e, gdk_seat_get_keyboard(s));
    gboolean usado = FALSE;
    g_signal_emit_by_name(w, "key-press-event", e, &usado);
    COMPROBAR(usado, "atajo %s", gdk_keyval_name(tecla));
    gdk_event_free(e);
}

static void tecla_capa(ventana *v, int pos) {
    gtk_stack_set_visible_child_name(GTK_STACK(v->paneles), "capas");
    GtkWidget *arbol = v->opcionales.arbol;
    gtk_widget_grab_focus(v->hoja);
    cambiar_foco(v, false);
    if (gtk_widget_get_visible(v->buscar)) cambiar_foco(v, false);
    COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == arbol, "F6 llega a la lista de capas");
    GtkTreePath *ruta = gtk_tree_path_new_from_indices(pos, -1);
    gtk_tree_view_set_cursor(GTK_TREE_VIEW(arbol), ruta, NULL, FALSE);
    gtk_tree_path_free(ruta);
    pulsar_tecla(arbol, GDK_KEY_space, 0);
}

static bool sur_visible(kv_doc *pdf) {
    if (!pdf) return false;
    kv_capa *lista = NULL;
    int n = kv_doc_capas(pdf, &lista);
    bool vale = n == 4 && !lista[0].encendida && lista[1].encendida && lista[2].encendida && !lista[3].encendida;
    kv_capas_liberar(lista, n);
    return vale;
}

static void comprobar_relevo(void) {
    /* El margen entre páginas no requiere textura. Los solapes no deben
     * contarse dos veces ni compensar una franja sin dibujar. */
    const kv_hoja caras[] = {{0,-10.4,-12,110,180},{1,114,10,110,95},{2,0,180,90,90}};
    const kv_fotograma f = {.hojas=caras, .n=3, .n_visibles=2, .ventana_w=202, .ventana_h=120};
    kv_pieza p[] = {{.x=-10,.w=110,.h=120}, {.x=114,.y=10,.w=60,.h=95}, {.x=155,.y=10,.w=46,.h=95}};
    COMPROBAR(!cubre_vista(&f, NULL, 0), "esperar al primer dibujo del fondo");
    COMPROBAR(!cubre_vista(&f, p, 1), "esperar también la página derecha");
    COMPROBAR(!cubre_vista(&f, p, 3), "un píxel sin cubrir al borde derecho");
    p[2].w += 1;
    COMPROBAR(cubre_vista(&f, p, 3), "las dos páginas cubiertas, sin contar las de fuera");
}

static void comprobar_geometria(void) {
    comprobar_relevo();
    kv_cuad lineas[] = {{{0, 20, 20, 0}, {1, 1, 10, 10}}, {{5, 15, 20, 10}, {20, 15, 25, 30}}};
    kv_nota marca = {.caja={0, 0, 20, 30}, .cuadros=lineas, .n_cuadros=2};
    COMPROBAR(sobre_nota(&marca, 8, 6, 1) && sobre_nota(&marca, 11, 21, 1), "líneas recta e inclinada");
    COMPROBAR(!sobre_nota(&marca, 8, 13, 1) && !sobre_nota(&marca, 19, 17, 1), "huecos del resaltado");
    kv_punto puntos[] = {{0, 0}, {20, 0}, {20, 30}, {0, 30}};
    int tramos[] = {2, 2};
    kv_nota lapiz = {.caja={0, 0, 20, 30}, .puntos=puntos, .n_puntos=4, .tramos=tramos, .n_tramos=2, .grosor=2};
    COMPROBAR(sobre_nota(&lapiz, 12, 31, 1) && !sobre_nota(&lapiz, 20, 15, 1), "dos trazos sin puente entre ellos");
}

GtkWidget *buscar_hijo(GtkWidget *w, GType tipo) {
    if (G_TYPE_CHECK_INSTANCE_TYPE(w, tipo)) return w;
    if (!GTK_IS_CONTAINER(w)) return NULL;
    GList *hijos = gtk_container_get_children(GTK_CONTAINER(w));
    GtkWidget *r = NULL;
    for (GList *p = hijos; p && !r; p = p->next) r = buscar_hijo(p->data, tipo);
    g_list_free(hijos);
    return r;
}

static void comprobar_texto_libre(ventana *v, capa *c) {
    const kv_nota *lista;
    kv_nota ajena = {.id=11, .clase=KV_NOTA_TRAZO, .texto="Sin puntos", .recolorea=false};
    editar_nota(v, 0, &ajena);
    GtkWidget *dlg = v->notas.editor;
    GtkWidget *color = dlg ? buscar_hijo(dlg, GTK_TYPE_COLOR_BUTTON) : NULL;
    COMPROBAR(color && !gtk_widget_get_sensitive(color), "no recolorear una nota que no se puede redibujar");
    if (dlg) gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_CANCEL);

    guint64 revision = v->doc->revision;
    kv_nota sello = {.id=12, .clase=KV_NOTA_SELLO, .caja={75,120,160,144}, .color=-1};
    editar_nota(v, 0, &sello);
    dlg = v->notas.editor;
    COMPROBAR(dlg && !buscar_hijo(dlg, GTK_TYPE_COLOR_BUTTON), "sello sin selector de color");
    if (dlg) gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    COMPROBAR(v->doc->revision == revision, "aceptar un sello sin cambios respeta su dibujo");

    nueva_nota(v, 0, 85, 477, KV_NOTA_TEXTO);
    dlg = v->notas.editor;
    GtkWidget *texto = dlg ? gtk_window_get_focus(GTK_WINDOW(dlg)) : NULL;
    COMPROBAR(GTK_IS_TEXT_VIEW(texto), "diálogo de texto sobre la página");
    if (!GTK_IS_TEXT_VIEW(texto)) return;
    color = buscar_hijo(dlg, GTK_TYPE_COLOR_BUTTON);
    COMPROBAR(color && gtk_widget_get_sensitive(color), "selector disponible para un texto nuevo");
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(texto));
    gtk_text_buffer_set_text(buf, "Marea 水", -1);
    pulsar_tecla(dlg, GDK_KEY_Return, GDK_CONTROL_MASK);
    COMPROBAR(v->notas.editor == dlg && !hay_cambios(v->doc), "avisar de las letras que faltan antes de guardar");
    char *larga = g_strnfill(100, '\n');
    larga[0] = 'Z';
    larga[99] = 'Z';
    gtk_text_buffer_set_text(buf, larga, -1);
    g_free(larga);
    pulsar_tecla(dlg, GDK_KEY_Return, GDK_CONTROL_MASK);
    COMPROBAR(v->notas.editor == dlg && !hay_cambios(v->doc), "detectar un texto más alto que la página");
    if (v->notas.editor != dlg) return;
    gtk_text_buffer_set_text(buf, "Primera línea\nSegunda línea\nTercera línea\nCuarta línea", -1);
    pulsar_tecla(dlg, GDK_KEY_Return, GDK_CONTROL_MASK);
    int n = notas_pagina(v->doc, c, &lista);
    COMPROBAR(!v->notas.editor && n == 2, "texto con cuatro renglones");
    if (n != 2) return;
    kv_rect r = lista[1].caja;
    COMPROBAR(r.y0 < 430 && fabsf(r.y1-480) < .02f && sobre_nota(&lista[1], r.x0+5, r.y1-5, 0),
              "subir el texto y poder pulsar su última línea: %.1f a %.1f", r.y0, r.y1);
    activar(v, "deshacer");
    COMPROBAR(!hay_cambios(v->doc), "retirar un texto en un solo paso");
}

static void comprobar_utiles(ventana *v, capa *c) {
    documento *d = v->doc;
    const kv_nota *lista;
    guint ctrl = GDK_CONTROL_MASK, ambos = ctrl | GDK_SHIFT_MASK;
    comprobar_geometria();
    comprobar_texto_libre(v, c);
    gtk_button_clicked(GTK_BUTTON(v->notas.alternar));
    COMPROBAR(gtk_widget_get_visible(v->notas.barra), "mostrar las herramientas de anotación");
    gtk_button_clicked(GTK_BUTTON(v->notas.mover));
    COMPROBAR(gtk_widget_get_valign(v->notas.barra) == GTK_ALIGN_START, "dejar libre el pie de página");
    int margen = gtk_widget_get_margin_top(v->notas.barra);
    iniciar_busqueda(v);
    COMPROBAR(gtk_widget_get_margin_top(v->notas.barra) > margen, "dejar sitio a la búsqueda");
    cerrar_busqueda(v);
    COMPROBAR(gtk_widget_get_margin_top(v->notas.barra) == margen, "recuperar el margen al cerrar");
    gtk_button_clicked(GTK_BUTTON(v->notas.mover));
    COMPROBAR(gtk_widget_get_valign(v->notas.barra) == GTK_ALIGN_END, "dejar libre la cabecera");
    cambiar_foco(v, false);
    COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->notas.util[KV_NOTA_RESALTADO],
              "F6 llega a la barra de anotación");
    gtk_widget_grab_focus(v->hoja);
    seleccionar_pagina(v);
    pulsar_tecla(v->marco, GDK_KEY_u, ctrl);
    COMPROBAR(notas_pagina(d, c, &lista) == 2 && lista[1].clase == KV_NOTA_SUBRAYADO &&
              lista[1].color == 0x2866cd && lista[1].n_cuadros > 1, "subrayar toda la página con teclado");
    gtk_button_clicked(GTK_BUTTON(v->notas.deshacer));
    COMPROBAR(!hay_cambios(d) && gtk_widget_get_sensitive(v->notas.rehacer), "estado de deshacer y rehacer");
    seleccionar_pagina(v);
    pulsar_tecla(v->marco, GDK_KEY_M, ambos);
    GtkWidget *dlg = v->notas.editor;
    GtkWidget *texto = dlg ? gtk_window_get_focus(GTK_WINDOW(dlg)) : NULL;
    COMPROBAR(GTK_IS_TEXT_VIEW(texto), "foco al comentar el texto seleccionado");
    if (GTK_IS_TEXT_VIEW(texto)) {
        gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
        COMPROBAR(v->notas.editor == dlg, "no aceptar un comentario nuevo vacío");
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(texto)), "Pleamar · 水", -1);
        pulsar_tecla(dlg, GDK_KEY_Return, ctrl);
        COMPROBAR(!v->notas.editor && notas_pagina(d, c, &lista) == 2 &&
                  !g_strcmp0(lista[1].texto, "Pleamar · 水"), "comentario Unicode con Ctrl+Intro");
        pulsar_tecla(v->marco, GDK_KEY_z, ctrl);
    }
    pulsar_tecla(v->marco, GDK_KEY_M, ambos);
    pulsar_tecla(v->marco, GDK_KEY_Return, 0);
    COMPROBAR(v->notas.editor && v->notas.activo == KV_NOTA_OTRA, "colocar una nota sin ratón");
    if (v->notas.editor) gtk_dialog_response(GTK_DIALOG(v->notas.editor), GTK_RESPONSE_CANCEL);
    COMPROBAR(!hay_cambios(d), "cancelar no es una edición");

    /* Puntos calculados en la página, pasando por una vista a 90 grados. */
    double x, y, x1, y1;
    kv_vista_a_pantalla(d->vista, 0, 65, 155, &x, &y);
    kv_vista_a_pantalla(d->vista, 0, 110, 170, &x1, &y1);
    x /= v->escala; y /= v->escala;
    x1 /= v->escala; y1 /= v->escala;
    pulsar_tecla(v->marco, GDK_KEY_P, ambos);
    COMPROBAR(v->notas.activo == KV_NOTA_TRAZO && !v->impresiones, "el lápiz y la impresión tienen atajos distintos");
    g_signal_emit_by_name(v->deslizar, "drag-begin", x, y);
    g_signal_emit_by_name(v->deslizar, "drag-update", x1-x, y1-y);
    COMPROBAR(v->notas.trazo && v->notas.trazo->len > 1, "muestra del lápiz antes de levantar el dedo");
    pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
    COMPROBAR(!v->notas.trazo && !hay_cambios(d), "cancelar un trazo en curso");
    g_signal_emit_by_name(v->deslizar, "drag-begin", x, y);
    g_signal_emit_by_name(v->deslizar, "drag-end", x1-x, y1-y);
    COMPROBAR(notas_pagina(d, c, &lista) == 2 && lista[1].n_puntos == 2 &&
              fabs(lista[1].puntos[1].x-110) < .1 && fabs(lista[1].puntos[1].y-170) < .1,
              "lápiz táctil en las coordenadas del PDF");
    pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
    COMPROBAR(v->notas.activo == KV_NOTA_OTRA && abrir_elemento(v, x, y), "abrir el trazo con un toque");
    if (v->notas.editor) gtk_dialog_response(GTK_DIALOG(v->notas.editor), 1);
    COMPROBAR(!hay_cambios(d) && notas_pagina(d, c, &lista) == 1, "eliminar la anotación recién creada");
    pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
    COMPROBAR(!gtk_widget_get_visible(v->notas.barra), "ocultar la barra de notas");
    seleccionar_documento(v);
    pulsar_tecla(v->marco, GDK_KEY_X, ambos);
    COMPROBAR(v->notas.pendiente, "tachar tres páginas va en segundo plano");
    COMPROBAR(gtk_widget_get_visible(v->notas.barra) && gtk_widget_get_visible(v->notas.indicacion) &&
              !gtk_widget_get_sensitive(v->notas.color), "progreso del marcado y bloqueo de la paleta");
    presentar(v, true);
    COMPROBAR(!v->presentacion && v->notas.pendiente, "la presentación respeta la tarea pendiente");
    gtk_button_clicked(GTK_BUTTON(v->notas.alternar));
    COMPROBAR(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(v->notas.alternar)) && v->notas.pendiente,
              "el botón de la cabecera sigue indicando que hay una tarea pendiente");
    gtk_button_clicked(GTK_BUTTON(v->notas.cerrar));
    COMPROBAR(!v->notas.pendiente && !gtk_widget_get_visible(v->notas.barra), "cancelar por botón");
    pulsar_tecla(v->marco, GDK_KEY_X, ambos);
    pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
    COMPROBAR(!v->notas.pendiente && !hay_cambios(d), "cancelar el marcado de varias páginas");
    pulsar_tecla(v->marco, GDK_KEY_H, ambos);
}

/* Dos ventanas del mismo archivo pueden leer en temas distintos. Indicar
 * alto contraste en los ajustes de este proceso debe retirar el estilo
 * local y conservar tanto el tema del papel como la posición de lectura. */
static bool fondo(GtkWidget *w, GdkRGBA *c) {
    return gtk_style_context_lookup_color(gtk_widget_get_style_context(w), "theme_bg_color", c);
}

static void comprobar_tema(ventana *v, ventana *otra) {
    GtkSettings *s = gtk_widget_get_settings(v->marco);
    kv_tema original = v->doc->tema;
    int pagina = kv_vista_pagina(otra->doc->vista);
    gboolean oscuro, despues;
    g_object_get(s, "gtk-application-prefer-dark-theme", &oscuro, NULL);
    GdkRGBA inicio = {0}, actual = {0};
    bool comparar = fondo(v->barra, &inicio);
    activar(otra, "t2");
    g_object_get(s, "gtk-application-prefer-dark-theme", &despues, NULL);
    COMPROBAR(otra->doc->tema == KV_OSCURO && v->doc->tema == original && oscuro == despues,
              "oscurecer solo una ventana del archivo");
    COMPROBAR(!comparar || (fondo(v->barra, &actual) && gdk_rgba_equal(&inicio, &actual)),
              "el color de la otra cabecera se mantiene");
    if (!g_getenv("GTK_THEME")) {
        g_object_set(s, "gtk-theme-name", "Adwaita", NULL);
        GtkWidget *pop = GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(otra->menu)));
        GtkWidget *controles[] = {otra->barra, otra->pagina, otra->miniaturas, pop};
        for (guint i = 0; i < G_N_ELEMENTS(controles); ++i) {
            GtkWidget *w = controles[i];
            COMPROBAR(w && fondo(w, &actual) && actual.red < .5 && actual.green < .5 && actual.blue < .5,
                      "oscurecer el control %u de la ventana activa", i);
        }
        g_object_set(s, "gtk-theme-name", "HighContrast", NULL);
        COMPROBAR(!g_object_get_data(G_OBJECT(otra->barra), "kv-estilo") &&
                  !g_object_get_data(G_OBJECT(otra->pagina), "kv-estilo") &&
                  otra->doc->tema == KV_OSCURO, "respetar el alto contraste con el documento oscuro");
        g_object_set(s, "gtk-theme-name", "Adwaita", NULL);
        COMPROBAR(fondo(otra->barra, &actual) && actual.red < .5, "retomar el tema de lectura");
        gtk_settings_reset_property(s, "gtk-theme-name");
    }
    activar(otra, "tema");
    COMPROBAR(otra->doc->tema == KV_CLARO && kv_vista_pagina(otra->doc->vista) == pagina &&
              !g_object_get_data(G_OBJECT(otra->miniaturas), "kv-estilo"),
              "volver al papel claro sin mover la página");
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

static void comprobar_selector(ventana *v, const char *nombre) {
    GList *ventanas = gtk_window_list_toplevels();
    GtkWidget *dlg = NULL;
    for (GList *p = ventanas; p; p = p->next)
        if (GTK_IS_FILE_CHOOSER_DIALOG(p->data) &&
            gtk_window_get_transient_for(GTK_WINDOW(p->data)) == GTK_WINDOW(v->marco)) {
            dlg = p->data;
            break;
        }
    g_list_free(ventanas);
    COMPROBAR(dlg, "abrir el diálogo para guardar %s", nombre);
    if (!dlg) return;
    GtkFileChooser *s = GTK_FILE_CHOOSER(dlg);
    char *propuesta = gtk_file_chooser_get_current_name(s);
    COMPROBAR(!g_strcmp0(propuesta, nombre) && gtk_file_chooser_get_do_overwrite_confirmation(s) &&
              gtk_file_chooser_get_extra_widget(s), "nombre, confirmación y límite al guardar %s", nombre);
    g_free(propuesta);
    gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_CANCEL);
    COMPROBAR(!v->doc->extrayendo, "cancelar no escribe el adjunto");
}

static void comprobar_adjunto(guion *g, const char *previsto) {
    char *leido = NULL;
    gsize n = 0;
    COMPROBAR(g_file_get_contents(g->adjunto, &leido, &n, NULL) && n == strlen(previsto) &&
              !memcmp(leido, previsto, n), "contenido del adjunto guardado");
    g_free(leido);
    GDir *dir = g_dir_open(g->carpeta, 0, NULL);
    if (dir) {
        const char *nombre;
        while ((nombre = g_dir_read_name(dir)))
            COMPROBAR(!g_str_has_prefix(nombre, ".kriptaview-"), "no debe quedar un archivo parcial");
        g_dir_close(dir);
    }
}

/* El PDF de prueba se deja leer, pero su adjunto pide la contraseña del
 * documento. Una descarga cancelada no debe cambiar el destino existente. */
static bool adjunto_protegido(guion *g) {
    ventana *v = g->otra;
    if (!v) {
        char *bytes = NULL;
        gsize n = 0;
        char *ruta = g_build_filename(g->carpeta, "protegido.pdf", NULL);
        bool listo = g_file_get_contents(KV_PDF_ADJUNTO, &bytes, &n, NULL) &&
                     g_file_set_contents(ruta, bytes, n, NULL);
        COMPROBAR(listo, "preparar un documento con adjuntos protegidos");
        if (listo) g->otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(g->v->marco)), ruta);
        g_free(bytes);
        g_free(ruta);
        return !listo;
    }
    if (!v->doc || v->primera_pintura || v->doc->extrayendo) return false;
    if (!g->intento) {
        /* El lector tiene que usar el original abierto, aunque el nombre
         * ya no exista cuando llegue la contraseña. */
        COMPROBAR(!g_remove(v->doc->ruta), "retirar la copia efímera del PDF de prueba");
        g->antes = v->doc;
        kv_adjunto *a = NULL;
        int n = kv_doc_adjuntos(v->doc->pdf, -1, &a);
        COMPROBAR(n == 1, "listar el fichero protegido sin pedir contraseña");
        if (n) {
            g->id_adjunto = a->id;
            extraer_adjunto(v, g->id_adjunto, g->adjunto, 100);
        }
        kv_adjuntos_liberar(a, n);
        g->intento++;
        if (n) return false;
    } else if (g->intento <= 2) {
        GtkWidget *w = foco_dialogo(v);
        COMPROBAR(GTK_IS_ENTRY(w) && !gtk_entry_get_visibility(GTK_ENTRY(w)) &&
                  gtk_entry_get_input_purpose(GTK_ENTRY(w)) == GTK_INPUT_PURPOSE_PASSWORD,
                  "entrada de contraseña con el foco y el texto oculto");
        if (GTK_IS_ENTRY(w)) {
            GtkDialog *dlg = GTK_DIALOG(gtk_widget_get_toplevel(w));
            if (g->intento == 1) {
                gtk_dialog_response(dlg, GTK_RESPONSE_CANCEL);
                comprobar_adjunto(g, "hola archivo");
                extraer_adjunto(v, g->id_adjunto, g->adjunto, 100);
            } else {
                gtk_entry_set_text(GTK_ENTRY(w), "clavé");
                gtk_dialog_response(dlg, GTK_RESPONSE_OK);
            }
            g->intento++;
            return false;
        }
    } else if (g->intento == 3) {
        comprobar_adjunto(g, "secreto");
        COMPROBAR(g->antes == v->doc && !foco_dialogo(v), "el documento conserva su vista tras guardar el adjunto");
        extraer_adjunto(v, g->id_adjunto, g->adjunto, 100);
        g->intento++;
        return false;
    } else {
        COMPROBAR(GTK_IS_ENTRY(foco_dialogo(v)), "cerrar la ventana con la petición de contraseña abierta");
    }
    gtk_widget_destroy(v->marco);
    if (g->intento == 4) comprobar_adjunto(g, "secreto");
    g->otra = NULL;
    g->antes = NULL;
    return true;
}

static void comprobar_panel_adjuntos(ventana *v) {
    panel_adjuntos *p = &v->adjuntos;
    GtkTreeModel *m = gtk_tree_view_get_model(GTK_TREE_VIEW(p->lista));
    COMPROBAR(p->total == 3 && gtk_tree_model_iter_n_children(m, NULL) == 3 &&
              gtk_widget_get_sensitive(p->guardar), "adjuntos del catálogo y de páginas no consecutivas");
    const char *nombres[] = {"mareas.csv", "aviso.txt", "ruta.csv"};
    int columna = gtk_tree_view_get_search_column(GTK_TREE_VIEW(p->lista));
    GtkTreeIter fila;
    for (int i = 0; i < 3 && gtk_tree_model_iter_nth_child(m, &fila, NULL, i); i++) {
        char *nombre = NULL;
        gtk_tree_model_get(m, &fila, columna, &nombre, -1);
        COMPROBAR(!g_strcmp0(nombre, nombres[i]), "orden de los adjuntos al reanudar la lista, fila %d", i+1);
        g_free(nombre);
    }
    gtk_widget_grab_focus(v->hoja);
    cambiar_foco(v, false);
    COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == p->lista, "F6 llega a los adjuntos");
    gtk_button_clicked(GTK_BUTTON(p->guardar));
    comprobar_selector(v, "mareas.csv");
    const capa *c = capa_de(v->doc, 0);
    if (!c || !c->n_adjuntos) { COMPROBAR(false, "falta el clip"); return; }
    kv_rect r = c->adjuntos[0].caja;
    double x, y;
    kv_vista_a_pantalla(v->doc->vista, 0, (r.x0+r.x1)/2, (r.y0+r.y1)/2, &x, &y);
    COMPROBAR(abrir_elemento(v, x/v->escala, y/v->escala), "pulsar el clip de la página");
    comprobar_selector(v, "aviso.txt");
}

static gboolean continuar(gpointer datos) {
    guion *g = datos;
    ventana *v = g->v;
    documento *d = v->doc;
    if (g_get_monotonic_time()-g->inicio > 45000000) {
        COMPROBAR(false, "espera agotada en el paso %d", g->paso);
        if (g->otra) gtk_widget_destroy(g->otra->marco);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    trazar(g, NULL);
    switch (g->paso) {
    case 0: {
        if (!d || v->primera_pintura || !capa_de(d, 0)) break;
        const capa *c = capa_de(d, 0);
        COMPROBAR(d->paginas == 3 && c->texto && kv_texto_n(c->texto), "contenido de la primera página");
        COMPROBAR(c->n_notas == 1 && c->n_pdf == 1 && c->n_campos == 2, "anotaciones, enlaces y formulario");
        COMPROBAR(c->n_adjuntos == 1 && c->adjuntos->id == 20 && !strcmp(c->adjuntos->nombre, "aviso.txt"),
                  "datos del clip de la página");
        COMPROBAR(!v->adjuntos.consulta && v->adjuntos.siguiente == -1, "no recorrer el catálogo al abrir el PDF");
        COMPROBAR(c->n_enlaces == 2 && enlace_de(c, 1)->uri && strstr(enlace_de(c, 1)->uri, "www.ejemplo.org"),
                  "reconocer un enlace escrito en el texto");
        seleccionar_pagina(v);
        copiar_seleccion(v);
        guardar_en(v, g->copia, false);
        activar(v, "panel");
        g->paso++;
        break;
    }
    case 1: {
        if (v->copia_pendiente || d->guardando || !d->n_indice || v->completar_indice ||
            !d->opcionales || v->opcionales.completar || v->adjuntos.consulta) break;
        COMPROBAR(v->opcionales.hasta == 4 && gtk_widget_get_visible(v->opcionales.panel), "cuatro filas de capas");
        gchar *bytes = NULL;
        gsize longitud = 0;
        COMPROBAR(g_file_get_contents(g->copia, &bytes, &longitud, NULL) &&
                  longitud == g_bytes_get_size(g->original) && !memcmp(bytes, g_bytes_get_data(g->original, NULL), longitud),
                  "guardar desde la interfaz una copia idéntica cuando no hay cambios");
        g_free(bytes);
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
        COMPROBAR(v->adjuntos.siguiente == 0 && !v->adjuntos.total && !v->adjuntos.terminado,
                  "abrir el panel solo consulta el catálogo");
        activar(v, "adjuntos");
        activar(v, "panel");
        g->paso = 50;
        break;
    }
    case 50:
        if (v->adjuntos.completar) break;
        COMPROBAR(!v->adjuntos.terminado && !v->adjuntos.total,
                  "aplazar la lista al ocultar el panel");
        activar(v, "adjuntos");
        g->paso++;
        break;
    case 51:
        if (!v->adjuntos.terminado) break;
        comprobar_panel_adjuntos(v);
        extraer_adjunto(v, 20, g->adjunto, 12);
        g->paso++;
        break;
    case 52:
        if (d->extrayendo) break;
        comprobar_adjunto(g, "aviso de hoy");
        extraer_adjunto(v, 18, g->adjunto, 2);
        g->paso++;
        break;
    case 53:
        if (d->extrayendo) break;
        comprobar_adjunto(g, "aviso de hoy");
        COMPROBAR(strstr(gtk_label_get_text(GTK_LABEL(v->mensaje)), "supera el límite"), "explicar el límite");
        extraer_adjunto(v, 18, g->adjunto, -1);
        g->paso++;
        break;
    case 54:
        if (d->extrayendo) break;
        comprobar_adjunto(g, "hola archivo");
        extraer_adjunto(v, 18, g->entrada, 256);
        g->paso++;
        break;
    case 55: {
        if (d->extrayendo) break;
        COMPROBAR(strstr(gtk_label_get_text(GTK_LABEL(v->mensaje)), "conservar el PDF"), "proteger el original");
        if (!adjunto_protegido(g)) break;
        g->paso = 171;
        break;
    }
    case 171: {
        int prueba = prueba_guardado(v, &g->otra, g->carpeta);
        if (!prueba) break;
        COMPROBAR(prueba > 0, "editar y recargar documentos protegidos");
        g->paso = 172;
        break;
    }
    case 172: {
        int prueba = prueba_calculos(v, &g->otra, g->carpeta);
        if (!prueba) break;
        COMPROBAR(prueba > 0, "formatos y cálculos de formularios");
        g->paso = 173;
        break;
    }
    case 173: {
        int prueba = prueba_posicion(v, &g->otra, g->carpeta);
        if (!prueba) break;
        COMPROBAR(prueba > 0, "movimiento de anotaciones");
        g->paso = 174;
        break;
    }
    case 174: {
        int prueba = prueba_imagenes(v, &g->otra, g->carpeta);
        if (!prueba) break;
        COMPROBAR(prueba > 0, "insertar y conservar imágenes");
        g->paso = 175;
        break;
    }
    case 175: {
        int prueba = prueba_organizar(v, &g->otra, g->carpeta);
        if (!prueba) break;
        COMPROBAR(prueba > 0, "organizar páginas a partir del estado actual");
        g->paso = 176;
        break;
    }
    case 176: {
        int prueba = prueba_firmas(v, &g->otra);
        if (!prueba) break;
        COMPROBAR(prueba > 0, "comprobar firmas y abrir una revisión anterior");
        abrir_destino(v, &d->indice[0].destino, NULL);
        COMPROBAR(kv_vista_pagina(d->vista) == 2, "destino del índice");
        iniciar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "puerto");
        g->paso = 2;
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
        seleccionar_documento(v);
        tecla_capa(v, 2);
        COMPROBAR(kv_doc_version(d->pdf) == 0 && v->seleccion, "la capa bloqueada no cambia");
        tecla_capa(v, 1);
        COMPROBAR(sur_visible(d->pdf) && !v->seleccion && !hay_cambios(d), "exclusión, duplicados y selección");
        COMPROBAR(!capa_de(d, 2) && v->espera_busqueda, "retirar el texto anterior y repetir la búsqueda");
        g->paso = 30;
        break;
    case 30:
        if (v->espera_busqueda || v->buscando || !capa_de(d, 2)) break;
        COMPROBAR(!v->total_resultados, "el texto de la capa oculta ya no se encuentra");
        activar(v, "adjuntos");
        g->paso = 56;
        break;
    case 56:
        if (!v->adjuntos.terminado) break;
        COMPROBAR(v->adjuntos.total == 1, "quitar los adjuntos de la capa oculta");
        gtk_button_clicked(GTK_BUTTON(v->opcionales.reponer));
        COMPROBAR(!sur_visible(d->pdf) && !gtk_widget_get_sensitive(v->opcionales.reponer), "restablecer capas");
        gtk_stack_set_visible_child_name(GTK_STACK(v->paneles), "mini");
        g->paso = 31;
        break;
    case 31:
        if (v->espera_busqueda || v->buscando || v->mostrar_resultado) break;
        COMPROBAR(v->total_resultados == 3, "recuperar el texto oculto");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(v->opciones[0]), TRUE);
        g->paso = 3;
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
        g->paso = 40;
        break;
    case 40: {
        capa *c = capa_de(d, 0);
        if (!c) break;
        comprobar_utiles(v, c);
        g->paso = 41;
        break;
    }
    case 41:
        if (v->notas.pendiente) break;
        comprobar_resaltado(v);
        g->paso = 5;
        break;
    case 5: {
        capa *c = capa_de(d, 0);
        if (!c || c->n_campos < 2 || !d->opcionales || v->opcionales.completar) break;
        cambiar_campo(v, c->campos, "A Coruña");
        editar_campo(v, c, c->campos+1);
        activar(v, "deshacer");
        activar(v, "deshacer");
        COMPROBAR(!hay_cambios(d), "deshacer el formulario entero");
        activar(v, "rehacer");
        activar(v, "rehacer");
        comprobar_edicion(v, c);
        const kv_nota *lista;
        int n_notas = notas_pagina(d, c, &lista);
        for (int i = 0; i < n_notas; i++)
            if (lista[i].clase == KV_NOTA_TEXTO) g->caja_texto = lista[i].caja;
        COMPROBAR(g->caja_texto.y1 > 190, "ampliar la altura del texto antes de guardar");
        tecla_capa(v, 1);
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
    case 6: {
        if (d->guardando || d->preparando_fondo || !capa_de(d, 0)) break;
        COMPROBAR(d->fondo && d->aspecto_visible == d->aspecto, "actualizar el dibujo de la nota original");
        COMPROBAR(sur_visible(d->fondo) && !capa_de(d, 0)->n_pdf, "conservar las capas en el fondo y en los enlaces");
        COMPROBAR(hay_cambios(d), "se debe rechazar sobrescribir el original");
        if (gtk_widget_get_allocated_width(v->guardar) <= 1 && g->espera_boton++ < 80) break;
        COMPROBAR(gtk_widget_get_mapped(v->guardar) && gtk_widget_get_allocated_width(v->guardar) >= 16 &&
                  gtk_widget_get_allocated_height(v->guardar) >= 16, "el botón de guardar debe quedar visible");
        guardar_en(v, g->copia, false);
        capa *c = capa_de(d, 0);
        cambiar_campo(v, c->campos, "Oviedo");
        g->paso++;
        break;
    }
    case 7:
        if (d->guardando) break;
        COMPROBAR(hay_cambios(d), "volver al valor inicial durante el guardado deja un cambio pendiente");
        COMPROBAR(!gtk_widget_get_mapped(v->abrir_copia), "no ofrecer la copia si hubo cambios posteriores");
        activar(v, "deshacer");
        COMPROBAR(!hay_cambios(d), "deshacer hasta la revisión guardada");
        imprimir(v, g->salida);
        g->paso++;
        break;
    case 8:
        if (v->impresiones) break;
        gtk_button_clicked(GTK_BUTTON(v->opcionales.reponer));
        COMPROBAR(!sur_visible(d->pdf) && !sur_visible(d->fondo), "restablecer también el fondo de las anotaciones");
        gtk_stack_set_visible_child_name(GTK_STACK(v->paneles), "mini");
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
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w));
        GtkTextIter inicio, desde, hasta;
        gtk_text_buffer_get_start_iter(buf, &inicio);
        bool ok = gtk_text_iter_forward_search(&inicio, "Puerto azul", 0, &desde, &hasta, NULL);
        COMPROBAR(ok, "selección en la vista de lectura");
        if (ok) {
            gtk_text_buffer_select_range(buf, &desde, &hasta);
            pulsar_tecla(gtk_widget_get_toplevel(w), GDK_KEY_X, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
        } else cerrar_lectura(v);
        g->paso = 42;
        break;
    }
    case 42: {
        if (v->notas.pendiente) break;
        capa *c = capa_de(d, 0);
        const kv_nota *notas;
        int n = c ? notas_pagina(d, c, &notas) : 0;
        COMPROBAR(!v->lector && n == 8 && notas[7].clase == KV_NOTA_TACHADO && notas[7].n_cuadros == 1 &&
                  notas[7].caja.x0 < 41 && notas[7].caja.x1 > 90 && notas[7].caja.y0 > 360,
                  "la selección de F7 se sitúa sobre las palabras de la página");
        activar(v, "deshacer");
        COMPROBAR(!hay_cambios(d), "deshacer la edición de F7 hasta la revisión guardada");
        activar(v, "elementos");
        g->paso = 11;
        break;
    }
    case 11: {
        GtkWidget *w = foco_dialogo(v);
        if (!GTK_IS_TREE_VIEW(w)) break;
        GtkTreeView *lista = GTK_TREE_VIEW(w);
        COMPROBAR(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(lista), NULL) == 12,
                  "dos enlaces, siete anotaciones, dos campos y un clip accesibles");
        GtkTreePath *nota = gtk_tree_path_new_from_indices(2, -1);
        gtk_tree_view_set_cursor(lista, nota, NULL, FALSE);
        gtk_tree_view_row_activated(lista, nota, gtk_tree_view_get_column(lista, 0));
        gtk_tree_path_free(nota);
        GtkWidget *comentario = foco_dialogo(v);
        COMPROBAR(GTK_IS_TEXT_VIEW(comentario), "leer el comentario de F8");
        if (comentario) pulsar_tecla(gtk_widget_get_toplevel(comentario), GDK_KEY_e, GDK_CONTROL_MASK);
        COMPROBAR(!v->lector && v->notas.editor && GTK_IS_TEXT_VIEW(foco_dialogo(v)), "editar desde F8");
        if (v->notas.editor) gtk_dialog_response(GTK_DIALOG(v->notas.editor), GTK_RESPONSE_CANCEL);
        activar(v, "elementos");
        g->paso = 57;
        break;
    }
    case 57: {
        GtkWidget *w = foco_dialogo(v);
        if (!GTK_IS_TREE_VIEW(w)) break;
        GtkTreeView *lista = GTK_TREE_VIEW(w);
        GtkTreePath *ruta = gtk_tree_path_new_from_indices(11, -1);
        gtk_tree_view_set_cursor(lista, ruta, NULL, FALSE);
        gtk_tree_view_row_activated(lista, ruta, gtk_tree_view_get_column(lista, 0));
        gtk_tree_path_free(ruta);
        COMPROBAR(!v->lector, "salir de F8 para elegir el destino del adjunto");
        comprobar_selector(v, "aviso.txt");
        activar(v, "elementos");
        g->paso = 43;
        break;
    }
    case 43: {
        GtkWidget *w = foco_dialogo(v);
        if (!GTK_IS_TREE_VIEW(w)) break;
        GtkTreeView *lista = GTK_TREE_VIEW(w);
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
        g->paso = 12;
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
        COMPROBAR(v->actual.pagina == 0, "origen %d, resultado en página %d de %d hallazgos",
                  v->origen_busqueda, v->actual.pagina, v->total_resultados);
        COMPROBAR(!tapado, "resultado en %.1f,%.1f tapado por la barra en %d,%d de %d×%d, alineación %d",
                  a, b, x, y, gtk_widget_get_allocated_width(v->buscar), gtk_widget_get_allocated_height(v->buscar),
                  gtk_widget_get_valign(v->buscar));
        /* Reabrir arriba cuando la barra sigue asignada abajo y entregar
         * el resultado antes del siguiente ciclo de distribución de GTK. */
        kv_hallazgo h = v->actual;
        cerrar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "");
        iniciar_busqueda(v);
        COMPROBAR(gtk_widget_get_valign(v->buscar) == GTK_ALIGN_START, "la búsqueda se abre arriba");
        v->actual = h;
        v->mostrar_resultado = true;
        mostrar_hallazgo(v, capa_de(d, 0));
        COMPROBAR(gtk_widget_get_valign(v->buscar) == GTK_ALIGN_END, "resultado inmediato al reabrir la búsqueda");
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
    case 17:
        if (!capa_de(d, 0)) break;
        comprobar_navegacion(v);
        g->paso = 170;
        break;
    case 170: {
        int tacto = prueba_tactil(v);
        if (!tacto) break;
        COMPROBAR(tacto > 0, "gestos táctiles en el lienzo");
        if (v->barra_oculta) pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
        COMPROBAR(gtk_widget_get_visible(v->barra), "recuperar la cabecera con Esc");
        comprobar_toque(v);
        COMPROBAR(marcas_en_disco(g), "guardar las marcas antes del cierre");
        g->otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(v->marco)), g->entrada);
        g->paso = 18;
        break;
    }
    case 18: {
        ventana *otra = g->otra;
        if (!otra->doc || otra->primera_pintura) break;
        capa *c = capa_de(otra->doc, 0);
        if (!c) break;
        comprobar_tema(v, otra);
        ir_a(otra, 2);
        marcar_pagina(otra);
        COMPROBAR(pagina_marcada(d, 2), "compartir los cambios de marcas entre ventanas");
        ir_a(v, 2);
        marcar_pagina(v);
        COMPROBAR(!pagina_marcada(otra->doc, 2), "quitar desde otra ventana la marca recién puesta");
        gtk_widget_hide(otra->hoja);
        if (c->n_notas) modificar_nota(otra, 0, c->notas[0].id, "Fondo provisional", -1, false);
        g->paso++;
        break;
    }
    case 19: {
        documento *nuevo = g->otra->doc;
        if (nuevo->preparando_fondo && !nuevo->relevo) break;
        COMPROBAR(nuevo->relevo || nuevo->fondo, "preparar un fondo fuera de pantalla");
        activar(g->otra, "deshacer");
        COMPROBAR(!nuevo->relevo && !hay_cambios(nuevo), "invalidar el relevo si se deshace antes de dibujar");
        activar(g->otra, "rehacer");
        g->paso++;
        break;
    }
    case 20: {
        documento *nuevo = g->otra->doc;
        if (nuevo->preparando_fondo && !nuevo->relevo) break;
        COMPROBAR(nuevo->relevo || nuevo->fondo, "fondo restaurado con rehacer");
        gtk_widget_destroy(g->otra->marco);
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

static void comprobar_iconos(void) {
    COMPROBAR(g_resources_get_info(KV_ICONO, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL, NULL, NULL),
              "el icono está disponible mientras la aplicación está abierta");
    instalar_icono("/com/kriptastudios/KriptaView/ausente.svg");
    GtkWidget *b = g_object_ref_sink(boton_simbolo("document-open-symbolic"));
    GtkWidget *f = g_object_ref_sink(simbolo("go-down-symbolic", GTK_ICON_SIZE_BUTTON));
    COMPROBAR(!g_strcmp0(gtk_button_get_label(GTK_BUTTON(b)), "Abrir") && GTK_IS_LABEL(f) &&
              !g_strcmp0(gtk_label_get_text(GTK_LABEL(f)), "↓"), "lectura sin cargador de iconos SVG");
    g_object_unref(b);
    g_object_unref(f);
    instalar_icono(KV_ICONO);
    b = g_object_ref_sink(boton_simbolo("go-down-symbolic"));
    if (hay_icono("go-down-symbolic"))
        COMPROBAR(GTK_IS_IMAGE(gtk_button_get_image(GTK_BUTTON(b))), "usar los símbolos del escritorio");
    else
        COMPROBAR(!g_strcmp0(gtk_button_get_label(GTK_BUTTON(b)), "↓"), "flecha de reserva para un tema incompleto");
    g_object_unref(b);
}

static void comenzar(GtkApplication *app, guion *g) {
    COMPROBAR(!strcmp(localeconv()->decimal_point, "."), "el motor necesita el punto decimal de PDF");
    COMPROBAR(!g_strcmp0(g_get_prgname(), KV_ID), "identificador de la ventana de Wayland");
    comprobar_iconos();
    trazar(g, "crear ventana");
    g->inicio = g_get_monotonic_time();
    g->v = crear_ventana(app, g->entrada);
    g_timeout_add(20, continuar, g);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--salida")) return prueba_salida();
    const char *backend = g_getenv("GDK_BACKEND");
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") ||
        (g_strcmp0(backend, "x11") && g_strcmp0(backend, "wayland"))) {
        g_printerr("Se requiere una pantalla aislada. Ejecuta ctest --test-dir build -R '^gtk$' -V.\n");
        return 1;
    }
    guion g = {0};
    if (!g_strcmp0(g_getenv("KV_TRAZA_GTK"), "1")) g.arranque = g.marca = g_get_monotonic_time();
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
    trazar(&g, "iniciar aplicacion");
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), argc, argv);
    COMPROBAR(!g_resources_get_info(KV_ICONO, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL, NULL, NULL),
              "soltar los recursos al cerrar la aplicación");
    g_object_unref(app);
    trazar(&g, "comprobar archivos");
    if (!r && g.paso == 20) { comprobar_impresion(&g); comprobar_copia(&g); }
    else COMPROBAR(false, "terminó antes de imprimir, paso %d", g.paso);
    g_remove(g.adjunto);
    g_free(g.adjunto);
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
    trazar(&g, "fin");
    if (!fallos) puts("GTK: búsqueda, copia, índice, recarga, impresión y cierre correctos.");
    return fallos ? 1 : 0;
}
