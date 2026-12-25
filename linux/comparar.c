/* SPDX-License-Identifier: AGPL-3.0-only */
/* Una sola tarea por diálogo. Entre dos lotes tiene preferencia la vista
 * que acaba de pedir el usuario, aun si ha avanzado varias posiciones. */
#include "lector.h"
#include "diferencias.h"
#include <math.h>

typedef struct comparacion {
    int refs;
    ventana *v;
    GtkWidget *dialogo, *resumen, *avance, *progreso, *pausa, *resultados;
    GtkWidget *titulo, *anterior, *siguiente, *numero, *cantidad, *marco, *ampliar;
    GtkWidget *abrir[2], *papel[2], *pie[2];
    int64_t largo;
    kv_doc *antes, *copia;
    bool restablecer_capas;
    gint cancelar, parar;
    int total, hasta, indice, pintada, errores;
    bool trabajando, ajustando, ampliada;
    GArray *filas;
    cairo_surface_t *vista[2];
} comparacion;

typedef struct operacion {
    comparacion *c;
    enum { PREPARAR, COMPARAR, PINTAR } modo;
    kv_doc *antes, *copia;
    int total, desde;
    lote_diferencias lote;
    diferencia fila;
    bool ampliar;
    cairo_surface_t *vista[2];
} operacion;

static void continuar(comparacion *c);

static void cerrar_pdf(documento *d, gpointer datos) {
    (void)d;
    kv_doc_cerrar(datos);
}

static void retirar(kv_doc *pdf) {
    if (pdf) tarea_previa(NULL, NULL, pdf, cerrar_pdf, NULL, NULL);
}

static void soltar_vistas(cairo_surface_t **v) {
    for (int i = 0; i < 2; ++i) g_clear_pointer(&v[i], cairo_surface_destroy);
}

static void soltar(gpointer datos) {
    comparacion *c = datos;
    if (--c->refs) return;
    retirar(c->antes);
    retirar(c->copia);
    soltar_vistas(c->vista);
    g_array_unref(c->filas);
    g_free(c);
}

static void soltar_operacion(gpointer datos) {
    operacion *o = datos;
    retirar(o->antes);
    retirar(o->copia);
    soltar_vistas(o->vista);
    soltar(o->c);
    g_free(o);
}

static void ejecutar(documento *d, gpointer datos) {
    operacion *o = datos;
    comparacion *c = o->c;
    if (g_atomic_int_get(&c->cancelar)) return;
    if (o->modo == PREPARAR) {
        kv_err e;
        o->antes = abrir_firmado(d, c->largo, &e);
        if (!o->antes || g_atomic_int_get(&c->cancelar)) return;
        /* Los cambios de visibilidad de las capas pertenecen al visor.
         * Solo en ese caso se necesita también una copia del PDF actual. */
        if (c->restablecer_capas) {
            o->copia = abrir_foto(d, NULL, &e);
            if (!o->copia) return;
        }
        o->total = MAX(kv_doc_paginas(o->antes), d->paginas);
        return;
    }
    kv_doc *actual = c->copia ? c->copia : d->pdf;
    if (o->modo == COMPARAR) {
        comparar_lote(c->antes, actual, o->desde, &c->parar, &o->lote);
        return;
    }
    kv_rect zona = o->ampliar ? ampliar_cambio(o->fila.zona) : (kv_rect){0, 0, 1, 1};
    if (o->fila.clase != SOLO_AHORA)
        o->vista[0] = muestra_pagina(c->antes, o->fila.pagina, &zona);
    if (o->fila.clase != SOLO_ANTES && !g_atomic_int_get(&c->cancelar))
        o->vista[1] = muestra_pagina(actual, o->fila.pagina, &zona);
}

static diferencia elegida(comparacion *c) {
    return g_array_index(c->filas, diferencia, c->indice);
}

static bool marcar(comparacion *c) {
    return c->filas->len && elegida(c).clase == CAMBIO_VISIBLE;
}

static bool detalle(comparacion *c) {
    if (!marcar(c) || !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c->ampliar))) return false;
    kv_rect r = ampliar_cambio(elegida(c).zona);
    return r.x1-r.x0 < .999f || r.y1-r.y0 < .999f;
}

static bool a_la_vista(comparacion *c) {
    return c->filas->len && c->pintada == elegida(c).pagina && c->ampliada == detalle(c);
}

static gboolean pintar(GtkWidget *w, cairo_t *cr, comparacion *c) {
    int k = w == c->papel[1];
    double ancho = gtk_widget_get_allocated_width(w), alto = gtk_widget_get_allocated_height(w);
    cairo_set_source_rgba(cr, .2, .24, .28, .12);
    cairo_paint(cr);
    if (!a_la_vista(c) || !c->vista[k] || ancho < 26 || alto < 26) return TRUE;
    double x = cairo_image_surface_get_width(c->vista[k]), y = cairo_image_surface_get_height(c->vista[k]);
    double z = MIN((ancho-24)/x, (alto-24)/y);
    cairo_translate(cr, (ancho-x*z)/2, (alto-y*z)/2);
    cairo_set_source_rgba(cr, 0, 0, 0, .13);
    cairo_rectangle(cr, -1, -1, x*z+2, y*z+3);
    cairo_fill(cr);
    cairo_save(cr);
    cairo_scale(cr, z, z);
    cairo_set_source_surface(cr, c->vista[k], 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_rectangle(cr, 0, 0, x, y);
    cairo_fill(cr);
    cairo_restore(cr);
    if (marcar(c) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(c->marco))) {
        kv_rect p = elegida(c).zona, r = c->ampliada ? ampliar_cambio(p) : (kv_rect){0, 0, 1, 1};
        double dx = x*z/(r.x1-r.x0), dy = y*z/(r.y1-r.y0);
        cairo_rectangle(cr, (p.x0-r.x0)*dx-3, (p.y0-r.y0)*dy-3, (p.x1-p.x0)*dx+6, (p.y1-p.y0)*dy+6);
        cairo_set_line_width(cr, 5);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_stroke_preserve(cr);
        cairo_set_line_width(cr, 2.5);
        cairo_set_source_rgb(cr, .02, .38, .44);
        cairo_stroke(cr);
    }
    return TRUE;
}

static const char *tipo_de_cambio(diferencia f) {
    if (f.clase == SOLO_ANTES) return T("Solo en la versión firmada");
    if (f.clase == SOLO_AHORA) return T("Solo en el archivo abierto");
    if (f.clase == OTRO_TAMANO) return T("Cambió el tamaño de la página");
    if (f.clase == SIN_COMPARAR) return T("No se pudo comparar esta página por un error de dibujo");
    kv_rect r = f.zona;
    if (r.x1-r.x0 > .6f || r.y1-r.y0 > .6f) return T("Cambios en una zona amplia");
    static const char *zonas[3][3] = {
        { "Cambio arriba a la izquierda", "Cambio arriba en el centro", "Cambio arriba a la derecha" },
        { "Cambio en el lado izquierdo", "Cambio en el centro", "Cambio en el lado derecho" },
        { "Cambio abajo a la izquierda", "Cambio abajo en el centro", "Cambio abajo a la derecha" }
    };
    int x = (int)((r.x0+r.x1)*1.5f), y = (int)((r.y0+r.y1)*1.5f);
    return T(zonas[CLAMP(y, 0, 2)][CLAMP(x, 0, 2)]);
}

static void mostrar_avance(comparacion *c) {
    bool fin = c->total && c->hasta == c->total;
    bool pausa = g_atomic_int_get(&c->parar);
    int n = (int)c->filas->len;
    char s[176];
    if (!c->total) g_strlcpy(s, T("Preparando la versión firmada…"), sizeof(s));
    else if (fin && !n) g_snprintf(s, sizeof(s), T(c->total == 1 ? "Sin cambios visibles · %d página comparada" :
                                                "Sin cambios visibles · %d páginas comparadas"), c->total);
    else if (fin && c->errores)
        g_snprintf(s, sizeof(s), T(n-c->errores == 1 ? "%d página con cambios · %d sin comparar" :
                                                "%d páginas con cambios · %d sin comparar"), n-c->errores, c->errores);
    else if (fin) g_snprintf(s, sizeof(s), T(n == 1 ? "%d página para revisar" : "%d páginas para revisar"), n);
    else g_snprintf(s, sizeof(s), T("%s · %d de %d"), pausa ? T("En pausa") : T("Comparando páginas"), c->hasta, c->total);
    gtk_label_set_text(GTK_LABEL(c->resumen), s);
    gtk_widget_set_visible(c->avance, !fin);
    if (fin && !n) gtk_window_resize(GTK_WINDOW(c->dialogo), 590, 150);
    gtk_widget_set_sensitive(c->pausa, c->total > 0);
    gtk_button_set_label(GTK_BUTTON(c->pausa), pausa ? T("_Continuar") : T("_Pausar"));
    if (c->total) gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(c->progreso), (double)c->hasta/c->total);
    if (fin || pausa) anunciar(c->dialogo, s);
    if (!n) return;
    c->ajustando = true;
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(c->numero), 1, n);
    g_snprintf(s, sizeof(s), T("de %d"), n);
    gtk_label_set_text(GTK_LABEL(c->cantidad), s);
    gtk_widget_set_sensitive(c->siguiente, c->indice+1 < n);
    gtk_widget_set_visible(gtk_widget_get_parent(c->numero), n > 1);
    c->ajustando = false;
}

static void mostrar_vistas(comparacion *c) {
    diferencia f = elegida(c);
    bool lista = a_la_vista(c);
    for (int i = 0; i < 2; ++i) {
        const char *lado = i ? T("Archivo abierto") : T("Versión firmada");
        bool existe = f.clase != (i ? SOLO_ANTES : SOLO_AHORA);
        const char *estado = !existe ? T(" · Sin página") : !lista ? T(" · Cargando…") :
                             c->vista[i] ? "" : T(" · Vista no disponible");
        char pie[160];
        g_snprintf(pie, sizeof(pie), "%s%s", lado, estado);
        gtk_label_set_text(GTK_LABEL(c->pie[i]), pie);
        g_snprintf(pie, sizeof(pie), T("%s · Página %d · %s%s"), lado, f.pagina+1, tipo_de_cambio(f), estado);
        nombre_accesible(c->papel[i], pie);
        gtk_widget_queue_draw(c->papel[i]);
        gtk_widget_set_sensitive(c->abrir[i], existe);
    }
}

static void seleccionar(comparacion *c, int indice) {
    if (c->ajustando || indice < 0 || indice >= (int)c->filas->len) return;
    c->indice = indice;
    diferencia f = elegida(c);
    c->ajustando = true;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(c->numero), indice+1);
    gtk_widget_set_sensitive(c->anterior, indice > 0);
    gtk_widget_set_sensitive(c->siguiente, indice+1 < (int)c->filas->len);
    gtk_widget_set_visible(c->marco, marcar(c));
    kv_rect r = ampliar_cambio(f.zona);
    gtk_widget_set_visible(c->ampliar, marcar(c) && (r.x1-r.x0 < .999f || r.y1-r.y0 < .999f));
    c->ajustando = false;
    char titulo[200];
    g_snprintf(titulo, sizeof(titulo), T("Página %d · %s"), f.pagina+1, tipo_de_cambio(f));
    gtk_label_set_text(GTK_LABEL(c->titulo), titulo);
    mostrar_vistas(c);
    anunciar(c->dialogo, titulo);
    continuar(c);
}

static void recibir(ventana *v, documento *d, gpointer datos) {
    (void)v; (void)d;
    operacion *o = datos;
    comparacion *c = o->c;
    c->trabajando = false;
    if (!c->dialogo) return;
    if (o->modo == PREPARAR) {
        if (!o->total) {
            const char *mensaje = T("No se pudieron abrir las dos versiones para compararlas.");
            gtk_label_set_text(GTK_LABEL(c->resumen), mensaje);
            gtk_widget_hide(c->avance);
            anunciar(c->dialogo, mensaje);
            return;
        }
        c->antes = g_steal_pointer(&o->antes);
        c->copia = g_steal_pointer(&o->copia);
        c->total = o->total;
        mostrar_avance(c);
    } else if (o->modo == COMPARAR) {
        c->hasta = o->lote.siguiente;
        bool primera = !c->filas->len && o->lote.n;
        for (int i = 0; i < o->lote.n; ++i)
            if (o->lote.filas[i].clase == SIN_COMPARAR) c->errores++;
        if (o->lote.n) g_array_append_vals(c->filas, o->lote.filas, (guint)o->lote.n);
        mostrar_avance(c);
        if (primera) {
            gtk_widget_show(c->resultados);
            gtk_widget_show(c->abrir[0]);
            gtk_widget_show(c->abrir[1]);
            gtk_window_resize(GTK_WINDOW(c->dialogo), 850, 620);
            seleccionar(c, 0);
        }
    } else if (elegida(c).pagina == o->fila.pagina && detalle(c) == o->ampliar) {
        soltar_vistas(c->vista);
        for (int i = 0; i < 2; ++i) c->vista[i] = g_steal_pointer(&o->vista[i]);
        c->pintada = o->fila.pagina;
        c->ampliada = o->ampliar;
        mostrar_vistas(c);
    }
    continuar(c);
}

static void continuar(comparacion *c) {
    if (!c->dialogo || c->trabajando) return;
    bool pintar_ahora = c->filas->len && !a_la_vista(c);
    if (c->antes && !pintar_ahora && (c->hasta == c->total || g_atomic_int_get(&c->parar))) return;
    operacion *o = g_new0(operacion, 1);
    c->trabajando = true;
    c->refs++;
    o->c = c;
    if (!c->antes) o->modo = PREPARAR;
    else if (pintar_ahora) {
        o->modo = PINTAR;
        o->fila = elegida(c);
        o->ampliar = detalle(c);
    } else {
        o->modo = COMPARAR;
        o->desde = c->hasta;
    }
    tarea_previa(c->v, c->v->doc, o, ejecutar, recibir, soltar_operacion);
}

static void al_cerrar(GtkWidget *dlg, comparacion *c) {
    (void)dlg;
    c->dialogo = NULL;
    g_atomic_int_set(&c->cancelar, 1);
    g_atomic_int_set(&c->parar, 1);
}

static void pausar(GtkWidget *w, comparacion *c) {
    (void)w;
    g_atomic_int_set(&c->parar, !g_atomic_int_get(&c->parar));
    mostrar_avance(c);
    continuar(c);
}

static void saltar(GtkSpinButton *campo, comparacion *c) {
    seleccionar(c, gtk_spin_button_get_value_as_int(campo)-1);
}

static void avanzar(GtkWidget *w, comparacion *c) {
    seleccionar(c, c->indice + (w == c->siguiente ? 1 : -1));
}

static void cambiar_vista(GtkWidget *w, comparacion *c) {
    (void)w;
    if (!c->filas->len) return;
    mostrar_vistas(c);
    continuar(c);
}

static gboolean atajo(GtkWidget *dlg, GdkEventKey *ev, comparacion *c) {
    (void)dlg;
    if (!(ev->state & GDK_CONTROL_MASK)) return FALSE;
    if (ev->keyval == GDK_KEY_Page_Down) seleccionar(c, c->indice+1);
    else if (ev->keyval == GDK_KEY_Page_Up) seleccionar(c, c->indice-1);
    else return FALSE;
    return TRUE;
}

enum { IR_ANTES = 1, IR_AHORA };

static void responder(GtkDialog *dlg, int id, comparacion *c) {
    if (c->filas->len && (id == IR_ANTES || id == IR_AHORA)) {
        diferencia f = elegida(c);
        ventana *v = c->v;
        int64_t largo = c->largo;
        if ((id == IR_ANTES && f.clase == SOLO_AHORA) || (id == IR_AHORA && f.clase == SOLO_ANTES)) return;
        gtk_widget_destroy(GTK_WIDGET(dlg));
        if (v->firmas) gtk_widget_destroy(v->firmas);
        if (id == IR_ANTES) ver_version_firmada(v, largo, f.pagina);
        else ir_a(v, f.pagina);
        return;
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

static GtkWidget *rotulo(const char *texto, bool fuerte) {
    GtkWidget *w = gtk_label_new(texto);
    gtk_label_set_line_wrap(GTK_LABEL(w), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(w), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(w), 72);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    if (fuerte) {
        PangoAttrList *l = pango_attr_list_new();
        pango_attr_list_insert(l, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
        gtk_label_set_attributes(GTK_LABEL(w), l);
        pango_attr_list_unref(l);
    }
    return w;
}

static GtkWidget *paneles(comparacion *c) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_set_homogeneous(GTK_BOX(fila), TRUE);
    for (int i = 0; i < 2; ++i) {
        GtkWidget *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
        c->papel[i] = gtk_drawing_area_new();
        gtk_widget_set_size_request(c->papel[i], 180, 160);
        atk_object_set_role(gtk_widget_get_accessible(c->papel[i]), ATK_ROLE_IMAGE);
        g_signal_connect(c->papel[i], "draw", G_CALLBACK(pintar), c);
        gtk_box_pack_start(GTK_BOX(col), c->papel[i], TRUE, TRUE, 0);
        c->pie[i] = gtk_label_new(NULL);
        gtk_container_add(GTK_CONTAINER(col), c->pie[i]);
        gtk_container_add(GTK_CONTAINER(fila), col);
    }
    return fila;
}

static GtkWidget *navegacion(comparacion *c) {
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(fila, GTK_ALIGN_CENTER);
    c->anterior = gtk_button_new_with_mnemonic(T("_Anterior"));
    c->siguiente = gtk_button_new_with_mnemonic(T("_Siguiente"));
    gtk_widget_set_tooltip_text(c->anterior, T("Página anterior para revisar (Ctrl+Re Pág)"));
    gtk_widget_set_tooltip_text(c->siguiente, T("Página siguiente para revisar (Ctrl+Av Pág)"));
    g_signal_connect(c->anterior, "clicked", G_CALLBACK(avanzar), c);
    g_signal_connect(c->siguiente, "clicked", G_CALLBACK(avanzar), c);
    c->numero = gtk_spin_button_new_with_range(1, 1, 1);
    nombre_accesible(c->numero, T("Posición entre las páginas que revisar"));
    g_signal_connect(c->numero, "value-changed", G_CALLBACK(saltar), c);
    c->cantidad = gtk_label_new(NULL);
    gtk_container_add(GTK_CONTAINER(fila), c->anterior);
    gtk_container_add(GTK_CONTAINER(fila), c->numero);
    gtk_container_add(GTK_CONTAINER(fila), c->cantidad);
    gtk_container_add(GTK_CONTAINER(fila), c->siguiente);
    return fila;
}

static GtkWidget *resultados(comparacion *c) {
    GtkWidget *contenido = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_add(GTK_CONTAINER(contenido), navegacion(c));
    c->titulo = rotulo(NULL, true);
    gtk_container_add(GTK_CONTAINER(contenido), c->titulo);
    gtk_box_pack_start(GTK_BOX(contenido), paneles(c), TRUE, TRUE, 0);
    GtkWidget *opciones = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_halign(opciones, GTK_ALIGN_CENTER);
    c->marco = gtk_check_button_new_with_mnemonic(T("Mostrar _marco"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(c->marco), TRUE);
    c->ampliar = gtk_check_button_new_with_mnemonic(T("Ampliar _zona"));
    g_signal_connect(c->marco, "toggled", G_CALLBACK(cambiar_vista), c);
    g_signal_connect(c->ampliar, "toggled", G_CALLBACK(cambiar_vista), c);
    gtk_container_add(GTK_CONTAINER(opciones), c->marco);
    gtk_container_add(GTK_CONTAINER(opciones), c->ampliar);
    gtk_container_add(GTK_CONTAINER(contenido), opciones);
    return contenido;
}

void comparar_firmado(ventana *v, int64_t largo) {
    if (!v->firmas || !v->doc || largo < 1) return;
    comparacion *c = g_new0(comparacion, 1);
    c->refs = 1;
    c->v = v;
    c->largo = largo;
    c->pintada = -1;
    c->filas = g_array_new(FALSE, FALSE, sizeof(diferencia));
    GArray *capas = tomar_visibilidad(v->doc);
    c->restablecer_capas = capas && capas->len;
    if (capas) g_array_unref(capas);
    GtkWidget *dlg = c->dialogo = gtk_dialog_new_with_buttons(T("Comparar páginas"), GTK_WINDOW(v->firmas),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        T("Abrir _versión firmada"), IR_ANTES, T("_Ir al archivo abierto"), IR_AHORA,
        T("_Cerrar"), GTK_RESPONSE_CLOSE, NULL);
    g_object_set_data_full(G_OBJECT(dlg), "comparacion", c, soltar);
    g_signal_connect(dlg, "destroy", G_CALLBACK(al_cerrar), c);
    g_signal_connect(dlg, "response", G_CALLBACK(responder), c);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(atajo), c);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 590, 185);
    c->abrir[0] = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), IR_ANTES);
    c->abrir[1] = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), IR_AHORA);
    GtkBox *caja = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg)));
    gtk_box_set_spacing(caja, 12);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 16);
    c->resumen = rotulo(NULL, true);
    gtk_container_add(GTK_CONTAINER(caja), c->resumen);
    c->avance = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    c->progreso = gtk_progress_bar_new();
    nombre_accesible(c->progreso, T("Páginas comparadas"));
    gtk_widget_set_valign(c->progreso, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(c->avance), c->progreso, TRUE, TRUE, 0);
    c->pausa = gtk_button_new_with_mnemonic(T("_Pausar"));
    g_signal_connect(c->pausa, "clicked", G_CALLBACK(pausar), c);
    gtk_container_add(GTK_CONTAINER(c->avance), c->pausa);
    gtk_container_add(GTK_CONTAINER(caja), c->avance);
    c->resultados = resultados(c);
    gtk_box_pack_start(caja, c->resultados, TRUE, TRUE, 0);
    GtkWidget *nota = rotulo(T("Se compara la apariencia guardada por número de página. "
          "No se incluyen enlaces, adjuntos ni ediciones de esta ventana. "
          "Insertar una página puede desplazar las siguientes."), false);
    /* Dar al texto un ancho de lectura antes del primer cálculo de alto.
     * De otro modo GTK lo mide al ancho mínimo del botón de cierre. */
    gtk_label_set_width_chars(GTK_LABEL(nota), 52);
    gtk_container_add(GTK_CONTAINER(caja), nota);
    preparar_oculto(c->resultados);
    preparar_oculto(c->abrir[0]);
    preparar_oculto(c->abrir[1]);
    mostrar_avance(c);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE));
    continuar(c);
}
