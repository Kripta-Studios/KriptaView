/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir, interactuar, recargar, exportar y cerrar en una aplicación GTK
 * real. Pantalla aislada: KV_PRUEBA_GTK=1 xvfb-run -a ctest -R '^gtk$' -V */
#include "lector.h"
#include "prueba.h"
#include <glib/gstdio.h>

typedef struct guion {
    char *carpeta, *entrada, *salida, *copia;
    GBytes *original;
    ventana *v;
    documento *antes;
    int paso, espera_boton;
    gint64 inicio;
} guion;

static void preparar(guion *g) {
    const char *dibujo = "q .1 .3 .8 rg 0 0 520 520 re f Q\nBT /F1 14 Tf 40 95 Td (Puerto azul) Tj ET";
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
    g_free(stream);
    free(pdf);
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
        if (gtk_widget_get_mapped(GTK_WIDGET(w)) && gtk_window_get_transient_for(w) == GTK_WINDOW(v->marco)) {
            foco = gtk_window_get_focus(w);
            break;
        }
    }
    g_list_free(ventanas);
    return foco;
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
        COMPROBAR(c->n_notas == 1 && c->n_enlaces == 1 && c->n_campos == 2, "anotaciones, enlaces y formulario");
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
        marcar_pagina(v);
        COMPROBAR(d->marcas->len == 1, "marcador de la página 1");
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
        cerrar_busqueda(v);
        activar(v, "girar");
        activar(v, "tema");
        g->antes = d;
        activar(v, "recargar");
        g->paso++;
        break;
    case 4:
        if (d == g->antes || v->primera_pintura) break;
        COMPROBAR(kv_vista_pagina(d->vista) == 2 && kv_vista_giro_actual(d->vista) == 90, "posición y giro al recargar");
        COMPROBAR(d->tema == KV_SEPIA && d->marcas->len == 1, "tema y marcadores al recargar");
        ir_a(v, 0);
        g->paso++;
        break;
    case 5: {
        capa *c = capa_de(d, 0);
        if (!c || c->n_campos < 2) break;
        cambiar_campo(v, c->campos, "A Coruña");
        editar_campo(v, c, c->campos+1);
        COMPROBAR(hay_cambios(d) && gtk_widget_get_visible(v->guardar), "hay cambios sin guardar");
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
        COMPROBAR(gtk_tree_model_iter_n_children(gtk_tree_view_get_model(lista), NULL) == 4,
                  "un enlace, una nota y dos campos accesibles");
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
        /* Las peticiones anteriores no deben actualizar un diálogo nuevo. */
        for (int i = 0; i < 3; i++) {
            abrir_lectura(v, i%2);
            cerrar_lectura(v);
        }
        /* Cierre con la extracción y la búsqueda aún en curso. */
        iniciar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "azul");
        recorrer_busqueda(v, 1);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    }
    return G_SOURCE_CONTINUE;
}

static void comenzar(GtkApplication *app, guion *g) {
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
    if (!r && g.paso == 12) { comprobar_impresion(&g); comprobar_copia(&g); }
    else COMPROBAR(false, "terminó antes de imprimir, paso %d", g.paso);
    g_remove(g.salida);
    g_remove(g.copia);
    g_remove(g.entrada);
    char *id = g_compute_checksum_for_string(G_CHECKSUM_SHA256, g.entrada, -1);
    char *marcas = g_build_filename(g.carpeta, "kriptaview", "marcadores", id, NULL);
    char *sub = g_path_get_dirname(marcas);
    char *datos = g_path_get_dirname(sub);
    char *recientes = g_build_filename(g.carpeta, "recently-used.xbel", NULL);
    g_remove(marcas);
    g_remove(recientes);
    g_rmdir(sub);
    g_rmdir(datos);
    g_rmdir(g.carpeta);
    g_free(id); g_free(marcas); g_free(sub); g_free(datos); g_free(recientes);
    g_free(g.entrada); g_free(g.salida); g_free(g.carpeta); g_free(g.copia);
    g_bytes_unref(g.original);
    if (!fallos) puts("GTK: búsqueda, copia, índice, recarga, impresión y cierre correctos.");
    return fallos ? 1 : 0;
}
