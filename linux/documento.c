/* SPDX-License-Identifier: AGPL-3.0-only */
/* Propiedades e impresión. La interfaz administra los diálogos y el
 * contexto de la impresora. La lectura del PDF se hace fuera de GTK. */
#include "lector.h"
#include "kv_hilo.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <glib/gstdio.h>

static const struct { const char *clave, *rotulo; } campos[] = {
    {"Title", "Título"}, {"Author", "Autor"}, {"Subject", "Asunto"}, {"Keywords", "Palabras clave"},
    {"CreationDate", "Creado"}, {"ModDate", "Modificado"}, {"Creator", "Aplicación"},
    {"Producer", "Productor"}, {"Version", "Versión PDF"}
};

typedef struct informe {
    int pagina;
    char *valores[G_N_ELEMENTS(campos)];
    char *nombre, *ubicacion, *tamano, *hoja;
} informe;

static void obtener_propiedades(documento *d, gpointer datos) {
    informe *e = datos;
    e->nombre = nombre_del_pdf(d);
    e->ubicacion = g_filename_display_name(d->ruta);
    GStatBuf estado;
    if (d->version_firmada) e->tamano = g_format_size_full(d->version_firmada, G_FORMAT_SIZE_LONG_FORMAT);
    else if (!g_stat(d->ruta, &estado)) e->tamano = g_format_size_full(estado.st_size, G_FORMAT_SIZE_LONG_FORMAT);
    float w, h;
    kv_doc_tam(d->pdf, e->pagina, &w, &h);
    e->hoja = g_strdup_printf("%.1f × %.1f mm  ·  %.1f × %.1f pt", w*25.4/72., h*25.4/72., w, h);
    for (guint i = 0; i < G_N_ELEMENTS(campos); i++) {
        char *s = kv_doc_meta(d->pdf, campos[i].clave);
        if (s && *s) {
            char *texto = g_utf8_make_valid(s, -1);
            if (g_utf8_strlen(texto, -1) > 4096) {
                char *inicio = g_utf8_substring(texto, 0, 4095);
                g_free(texto);
                texto = g_strconcat(inicio, "…", NULL);
                g_free(inicio);
            }
            e->valores[i] = texto;
        }
        free(s);
    }
}

void fila_de_datos(GtkGrid *g, int i, const char *titulo, const char *texto) {
    if (!texto || !*texto) return;
    GtkWidget *nombre = gtk_label_new(titulo);
    gtk_widget_set_halign(nombre, GTK_ALIGN_END);
    gtk_widget_set_valign(nombre, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(nombre), "dim-label");
    GtkWidget *valor = gtk_label_new(texto);
    gtk_label_set_selectable(GTK_LABEL(valor), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(valor), 52);
    gtk_label_set_line_wrap(GTK_LABEL(valor), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(valor), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(valor), 0);
    gtk_widget_set_hexpand(valor, TRUE);
    atk_object_add_relationship(gtk_widget_get_accessible(valor), ATK_RELATION_LABELLED_BY,
                                gtk_widget_get_accessible(nombre));
    gtk_grid_attach(g, nombre, 0, i, 1, 1);
    gtk_grid_attach(g, valor, 1, i, 1, 1);
}

static void mostrar_informe(ventana *v, documento *d, gpointer datos) {
    informe *e = datos;
    GtkWidget *dlg = gtk_dialog_new_with_buttons("Propiedades del documento", GTK_WINDOW(v->marco),
        GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_MODAL, "_Cerrar", GTK_RESPONSE_CLOSE, NULL);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 440);
    gtk_widget_set_size_request(scroll, 420, -1);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), scroll, TRUE, TRUE, 0);
    GtkGrid *g = GTK_GRID(gtk_grid_new());
    gtk_grid_set_row_spacing(g, 9);
    gtk_grid_set_column_spacing(g, 16);
    gtk_container_set_border_width(GTK_CONTAINER(g), 22);
    gtk_container_add(GTK_CONTAINER(scroll), GTK_WIDGET(g));
    char paginas[48], medidas[64];
    g_snprintf(paginas, sizeof(paginas), "%d", d->paginas);
    g_snprintf(medidas, sizeof(medidas), "Página %d", e->pagina+1);
    fila_de_datos(g, 0, "Archivo", e->nombre);
    fila_de_datos(g, 1, "Ubicación", e->ubicacion);
    fila_de_datos(g, 2, "Tamaño", e->tamano);
    fila_de_datos(g, 3, "Páginas", paginas);
    fila_de_datos(g, 4, medidas, e->hoja);
    for (guint i = 0; i < G_N_ELEMENTS(campos); i++) fila_de_datos(g, 5+i, campos[i].rotulo, e->valores[i]);
    g_signal_connect_swapped(dlg, "response", G_CALLBACK(gtk_widget_destroy), dlg);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE));
}

static void soltar_informe(gpointer datos) {
    informe *e = datos;
    for (guint i = 0; i < G_N_ELEMENTS(campos); i++) g_free(e->valores[i]);
    g_free(e->nombre);
    g_free(e->ubicacion);
    g_free(e->tamano);
    g_free(e->hoja);
    g_free(e);
}

void propiedades(ventana *v) {
    if (!v->doc) return;
    informe *e = g_new0(informe, 1);
    e->pagina = kv_vista_pagina(v->doc->vista);
    tarea(v, v->doc, e, obtener_propiedades, mostrar_informe, soltar_informe);
}

/* La operación conserva el documento que estaba abierto al pulsar Imprimir.
 * Puede terminar aunque el lector cambie de archivo o cierre la ventana. */
typedef struct impresion {
    ventana *v;
    documento *d;
    foto_edicion *foto;
    GArray *capas;
    kv_doc *copia;
    GMutex mu;
    int giro;
    bool fallo;
} impresion;

typedef struct pagina_impresa {
    GtkPrintOperation *op;
    GtkPrintContext *contexto;
    impresion *trabajo;
    kv_pintar p;
    cairo_surface_t *superficie;
} pagina_impresa;

static void cerrar_pdf_impreso(documento *d, gpointer datos) {
    (void)d;
    kv_doc_cerrar(datos);
}

static void soltar_impresion(gpointer datos) {
    impresion *i = datos;
    i->v->impresiones--;
    if (i->copia) tarea(NULL, NULL, i->copia, cerrar_pdf_impreso, NULL, NULL);
    soltar_foto(i->foto);
    if (i->capas) g_array_unref(i->capas);
    g_mutex_clear(&i->mu);
    dejar_documento(i->d);
    dejar_ventana(i->v);
    g_free(i);
    g_application_release(g_application_get_default());
}

static void tam_pagina(impresion *i, int pagina, float *w, float *h) {
    if (i->giro%180) kv_doc_tam(i->d->pdf, pagina, h, w);
    else kv_doc_tam(i->d->pdf, pagina, w, h);
}

static void orientar(GtkPrintOperation *op, GtkPrintContext *ctx, int pagina, GtkPageSetup *papel, impresion *i) {
    (void)op; (void)ctx;
    float w, h;
    tam_pagina(i, pagina, &w, &h);
    gtk_page_setup_set_orientation(papel, w > h ? GTK_PAGE_ORIENTATION_LANDSCAPE : GTK_PAGE_ORIENTATION_PORTRAIT);
}

/* La primera página compone el PDF que se guardaría. No crear nada hasta
 * que la persona haya aceptado el diálogo de impresión. */
static kv_doc *pdf_para_imprimir(impresion *i) {
    if (!i->foto) return i->d->pdf;
    g_mutex_lock(&i->mu);
    if (!i->copia) {
        kv_err e;
        i->copia = abrir_foto(i->d, i->foto, &e);
        if (i->copia && !aplicar_visibilidad(i->copia, i->capas)) {
            kv_doc_cerrar(i->copia);
            i->copia = NULL;
        }
    }
    kv_doc *pdf = i->copia;
    g_mutex_unlock(&i->mu);
    return pdf;
}

static void preparar_hoja(pagina_impresa *e) {
    kv_doc *pdf = pdf_para_imprimir(e->trabajo);
    if (!pdf) return;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, e->p.w, e->p.h);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); return; }
    cairo_surface_flush(s);
    uint8_t *px = cairo_image_surface_get_data(s);
    int paso = cairo_image_surface_get_stride(s);
    if (kv_doc_pintar(pdf, &e->p, px, (size_t)paso)) { cairo_surface_destroy(s); return; }
    cairo_surface_mark_dirty(s);
    if (!completar_campos_impresos(pdf, &e->p, s)) { cairo_surface_destroy(s); return; }
    e->superficie = s;
}

static gboolean terminar_hoja(gpointer datos) {
    pagina_impresa *e = datos;
    if (e->superficie) {
        cairo_t *cr = gtk_print_context_get_cairo_context(e->contexto);
        double w = gtk_print_context_get_width(e->contexto), h = gtk_print_context_get_height(e->contexto);
        double z = fmin(w/e->p.w, h/e->p.h);
        cairo_save(cr);
        cairo_translate(cr, (w-z*e->p.w)/2., (h-z*e->p.h)/2.);
        cairo_scale(cr, z, z);
        cairo_set_source_surface(cr, e->superficie, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        cairo_surface_destroy(e->superficie);
    } else {
        e->trabajo->fallo = true;
        gtk_print_operation_cancel(e->op);
    }
    gtk_print_operation_draw_page_finish(e->op);
    g_object_unref(e->contexto);
    g_object_unref(e->op);
    g_free(e);
    return G_SOURCE_REMOVE;
}

static void *dibujar_hoja(void *datos) {
    preparar_hoja(datos);
    g_idle_add_full(G_PRIORITY_DEFAULT, terminar_hoja, datos, NULL);
    return NULL;
}

static void imprimir_hoja(GtkPrintOperation *op, GtkPrintContext *ctx, int pagina, impresion *i) {
    float w, h;
    tam_pagina(i, pagina, &w, &h);
    double escala = fmin(gtk_print_context_get_width(ctx)/w, gtk_print_context_get_height(ctx)/h);
    /* El controlador PDF puede declarar 72 ppp aunque admita más. Limitar
     * cada hoja a 6 Mpx para no acumular los buffers de todo el documento. */
    double ppp = CLAMP(gtk_print_context_get_dpi_x(ctx), 200., 300.);
    double z = fmin(escala*ppp/72., sqrt(6000000./((double)w*h)));
    z = fmin(z, 8192./fmax(w, h));
    int ancho = MAX(1, (int)round(w*z)), alto = MAX(1, (int)round(h*z));
    pagina_impresa *e = g_new0(pagina_impresa, 1);
    e->op = g_object_ref(op);
    e->contexto = g_object_ref(ctx);
    e->trabajo = i;
    e->p = (kv_pintar){.pagina = pagina, .ancho = ancho, .alto = alto, .w = ancho, .h = alto,
                        .giro = i->giro, .tema = KV_CLARO, .pixel = KV_BGRA, .hilos = 4};
    gtk_print_operation_set_defer_drawing(op);
    /* GTask hereda la pila por omisión del proceso, a veces de solo 512 KiB.
     * La operación retiene el documento hasta entregar el dibujo en GTK. */
    pthread_t hilo;
    if (kv_hilo(&hilo, dibujar_hoja, e)) pthread_detach(hilo);
    else g_idle_add_full(G_PRIORITY_DEFAULT, terminar_hoja, e, NULL);
}

static void fin_impresion(GtkPrintOperation *op, GtkPrintOperationResult resultado, impresion *i) {
    (void)op;
    if (!i->v->marco) return;
    if (i->fallo) aviso(i->v, "No se pudo dibujar una página para imprimir.");
    else if (resultado == GTK_PRINT_OPERATION_RESULT_ERROR) aviso(i->v, "No se pudo completar la impresión.");
}

void imprimir(ventana *v, const char *salida) {
    if (!v->doc || preparando_anotacion(v)) return;
    impresion *i = g_new0(impresion, 1);
    i->d = v->doc;
    g_mutex_init(&i->mu);
    if (i->d->revision) {
        i->foto = tomar_foto(i->d);
        i->capas = tomar_visibilidad(i->d);
    }
    i->d->refs++;
    i->v = v;
    v->refs++;
    v->impresiones++;
    i->giro = kv_vista_giro_actual(v->doc->vista);
    g_application_hold(g_application_get_default());
    GtkPrintOperation *op = gtk_print_operation_new();
    g_object_set_data_full(G_OBJECT(op), "impresion", i, soltar_impresion);
    char *nombre = g_filename_display_basename(i->d->ruta);
    gtk_print_operation_set_job_name(op, nombre);
    g_free(nombre);
    gtk_print_operation_set_unit(op, GTK_UNIT_POINTS);
    gtk_print_operation_set_current_page(op, kv_vista_pagina(i->d->vista));
    gtk_print_operation_set_n_pages(op, i->d->paginas);
    gtk_print_operation_set_allow_async(op, TRUE);
    gtk_print_operation_set_embed_page_setup(op, TRUE);
    gtk_print_operation_set_show_progress(op, !salida);
    g_signal_connect(op, "request-page-setup", G_CALLBACK(orientar), i);
    g_signal_connect(op, "draw-page", G_CALLBACK(imprimir_hoja), i);
    g_signal_connect(op, "done", G_CALLBACK(fin_impresion), i);
    GtkPrintOperationAction accion = GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG;
    if (salida) {
        accion = GTK_PRINT_OPERATION_ACTION_EXPORT;
        gtk_print_operation_set_export_filename(op, salida);
    }
    GError *error = NULL;
    gtk_print_operation_run(op, accion, GTK_WINDOW(v->marco), &error);
    if (error && v->marco) aviso(v, error->message);
    g_clear_error(&error);
    g_object_unref(op);
}
