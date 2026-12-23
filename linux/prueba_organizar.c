/* SPDX-License-Identifier: AGPL-3.0-only */
/* Desde el original con cambios sin guardar hasta la segunda ventana.
 * Las pruebas del núcleo cubren por separado la reconstrucción del PDF. */
#include "organizacion.h"
#include "prueba.h"
#include <glib/gstdio.h>

void pulsar_tecla(GtkWidget *w, guint tecla, guint estado);

static bool preparar(const char *archivo) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [7 0 R 9 0 R] /SigFlags 3 >>"
        " /MarkInfo << /Marked true >> /StructTreeRoot << /Type /StructTreeRoot >> >>",
        "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R 6 0 R] /Count 4 /MediaBox [0 0 300 480] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [7 0 R 8 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 500 320] /Contents 10 0 R >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 280 360] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [9 0 R] >>",
        "<< /Type /Annot /Subtype /Widget /FT /Tx /T (Nota) /V (Antes) /Rect [25 120 175 145] /P 3 0 R >>",
        "<< /Type /Annot /Subtype /Link /Rect [12 9 110 26] /Dest [4 0 R /Fit] >>",
        "<< /Type /Annot /Subtype /Widget /FT /Sig /T (Firma) /V << /Type /Sig /Contents <00> >>"
        " /Rect [65 35 165 60] /P 6 0 R >>",
        "<< /Length 25 >>\nstream\n0 0 1 rg 0 0 500 320 re f\nendstream"
    };
    size_t largo;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &largo);
    bool bien = g_file_set_contents(archivo, (const char *)pdf, (gssize)largo, NULL);
    free(pdf);
    return bien;
}

static void comprobar_salida(const char *ruta) {
    kv_err error;
    kv_doc *d = kv_doc_abrir(ruta, &error);
    if (!d) { COMPROBAR(false, "abrir la copia de páginas (%d)", error); return; }
    COMPROBAR(kv_doc_paginas(d) == 3 && !kv_doc_rasgos(d), "tres páginas sin firma ni estructura");
    float x, y;
    kv_doc_tam(d, 0, &x, &y);
    COMPROBAR(x == 320 && y == 500, "la página horizontal girada ocupa la primera posición");
    for (int p = 1; p < 3; p++) {
        kv_campo *c = NULL;
        int n = kv_doc_campos(d, p, &c);
        COMPROBAR(p == 1 ? n == 1 && !g_strcmp0(c[0].valor, "Editado") : !n,
                  "campo modificado solo en la primera copia, posición %d", p+1);
        kv_campos_liberar(c, n);
        kv_nota *notas = NULL;
        n = kv_doc_notas(d, p, &notas);
        COMPROBAR(n == 1 && !g_strcmp0(notas[0].texto, "Corregir"), "nota en posición %d", p+1);
        kv_notas_liberar(notas, n);
        kv_enlace *enlaces = NULL;
        n = kv_doc_enlaces(d, p, &enlaces);
        COMPROBAR(n == 1 && enlaces[0].destino.pagina == 0, "enlace con el destino actualizado");
        kv_enlaces_liberar(enlaces, n);
    }
    kv_doc_cerrar(d);
}

static void intervalos(organizador *a, const char *s) {
    gtk_entry_set_text(GTK_ENTRY(a->numeros), s);
    g_signal_emit_by_name(a->numeros, "activate");
}

static void operaciones(organizador *a) {
    GtkWidget *dlg = a->dialogo;
    COMPROBAR(strstr(gtk_label_get_text(GTK_LABEL(a->avisos)), "firmas digitales"), "aviso antes de copiar");
    gtk_widget_grab_focus(a->lista);
    pulsar_tecla(dlg, GDK_KEY_d, GDK_CONTROL_MASK);
    COMPROBAR(a->modelo->n == 5 && a->indice == 1 && a->modelo->repetidas == 1, "duplicar la primera");
    pulsar_tecla(dlg, GDK_KEY_Down, GDK_CONTROL_MASK);
    COMPROBAR(a->indice == 2 && a->modelo->hojas[2].pagina == 0, "bajar una posición");
    pulsar_tecla(dlg, GDK_KEY_z, GDK_CONTROL_MASK);
    COMPROBAR(a->indice == 1, "deshacer dentro del organizador");
    pulsar_tecla(dlg, GDK_KEY_Z, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    COMPROBAR(a->indice == 2, "rehacer dentro del organizador");
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->destino), 5);
    gtk_button_clicked(GTK_BUTTON(a->acciones[OR_MOVER]));
    COMPROBAR(a->indice == 4 && a->modelo->hojas[4].pagina == 0, "mover al final");
    gtk_button_clicked(GTK_BUTTON(a->acciones[OR_EXTRAER]));
    COMPROBAR(a->modelo->n == 1 && !gtk_widget_get_sensitive(a->acciones[OR_QUITAR]), "no quitar la última");
    pulsar_tecla(dlg, GDK_KEY_l, GDK_CONTROL_MASK);
    intervalos(a, "1, 5");
    COMPROBAR(a->modelo->n == 1, "un intervalo erróneo conserva los cambios");
    GString *s = g_string_new("1-4");
    for (int i = 1; i < 130; i++) g_string_append(s, ",1-4");
    intervalos(a, s->str);
    g_string_free(s, TRUE);
    GtkTreeModel *t = gtk_tree_view_get_model(GTK_TREE_VIEW(a->lista));
    COMPROBAR(a->modelo->n == 520 && gtk_tree_model_iter_n_children(t, NULL) == 512, "tabla por tramos");
    gtk_button_clicked(GTK_BUTTON(a->siguiente));
    t = gtk_tree_view_get_model(GTK_TREE_VIEW(a->lista));
    COMPROBAR(a->indice == 512 && gtk_tree_model_iter_n_children(t, NULL) == 8, "último tramo");
    gtk_widget_grab_focus(a->lista);
    pulsar_tecla(dlg, GDK_KEY_a, GDK_CONTROL_MASK);
    COMPROBAR(a->cantidad == 520 && !gtk_widget_get_sensitive(a->acciones[OR_QUITAR]), "selección global");
    intervalos(a, "2, 1, 1");
    gtk_button_clicked(GTK_BUTTON(a->acciones[OR_HORARIO]));
    COMPROBAR(a->modelo->n == 3 && a->modelo->hojas[0].pagina == 1 && a->modelo->hojas[0].giro == 90,
              "orden definitivo con la segunda página girada al principio");
    const char *aviso = gtk_label_get_text(GTK_LABEL(a->avisos));
    COMPROBAR(strstr(aviso, "accesibilidad") && strstr(aviso, "primera copia"), "advertir las pérdidas");
}

static GtkWidget *tercera(GtkApplication *app, ventana *principal, ventana *v) {
    for (GList *l = gtk_application_get_windows(app); l; l = l->next) {
        GtkWidget *w = l->data;
        if (GTK_IS_APPLICATION_WINDOW(w) && w != principal->marco && w != v->marco) return w;
    }
    return NULL;
}

static void comprobar_muestra(organizador *a) {
    cairo_surface_t *s = a->vista;
    if (!s) { COMPROBAR(false, "falta la vista previa"); return; }
    cairo_surface_flush(s);
    int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s);
    guint8 *p = cairo_image_surface_get_data(s) + h/2*cairo_image_surface_get_stride(s) + 4*(w/2);
    COMPROBAR(w == 768 && h < w && p[0] > 245 && p[1] < 10 && p[2] < 10,
              "página azul horizontal en la caché, girada solo al dibujar");
    gtk_button_clicked(GTK_BUTTON(a->acciones[OR_ANTIHORARIO]));
    gtk_button_clicked(GTK_BUTTON(a->acciones[OR_HORARIO]));
    COMPROBAR(a->vista == s && !a->espera && !a->pintando, "el giro reutiliza la superficie de origen");
}

int prueba_organizar(ventana *principal, ventana **otra, const char *carpeta) {
    static char *ruta, *salida;
    static guint64 revision;
    static int paso;
    static gint64 desde;
    GtkApplication *app = gtk_window_get_application(GTK_WINDOW(principal->marco));
    if (!*otra) {
        ruta = g_build_filename(carpeta, "orden inicial.pdf", NULL);
        salida = g_build_filename(carpeta, "ordenadas.pdf", NULL);
        COMPROBAR(preparar(ruta), "preparar el documento para organizar");
        if (fallos) goto fin;
        *otra = crear_ventana(app, ruta);
        desde = g_get_monotonic_time();
        return 0;
    }
    ventana *v = *otra;
    documento *d = v->doc;
    organizador *a = v->organizador ? g_object_get_data(G_OBJECT(v->organizador), "organizador") : NULL;
    if (g_get_monotonic_time() - desde > 10 * G_TIME_SPAN_SECOND) {
        COMPROBAR(false, "espera agotada en el organizador, fase %d", paso);
        goto fin;
    }
    if (!d || v->primera_pintura || d->guardando) return 0;
    if (paso >= 1 && paso <= 3 && !a) {
        COMPROBAR(false, "falta el diálogo del organizador en la fase %d", paso);
        goto fin;
    }
    switch (paso) {
    case 0: {
        capa *c = capa_de(d, 0);
        if (!c) return 0;
        COMPROBAR(c->n_campos == 1, "campo en la página inicial");
        if (fallos) goto fin;
        cambiar_campo(v, c->campos, "Editado");
        kv_nota_nueva nota = {.clase=KV_NOTA_ICONO, .caja={9, 12, 33, 36}, .color=0xffd85c, .texto="Corregir"};
        agregar_nota(v, &nota);
        revision = d->revision;
        pulsar_tecla(v->marco, GDK_KEY_O, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
        break;
    }
    case 1:
        if (!a->listo || a->pintada != 0) return 0;
        COMPROBAR(a->compuesto && a->vista && a->modelo->n == 4, "preparar el estado con cambios");
        operaciones(a);
        break;
    case 2:
        if (a->pintada != 1) return 0;
        comprobar_muestra(a);
        copiar_orden_en(a, ruta);
        break;
    case 3:
        COMPROBAR(gtk_widget_get_visible(a->error) && strstr(gtk_label_get_text(GTK_LABEL(a->error)), "original"),
                  "descartar la escritura encima del documento y conservar la lista");
        copiar_orden_en(a, salida);
        break;
    case 4:
        COMPROBAR(!a && hay_cambios(d) && d->revision == revision && d->paginas == 4 && d->copia_aparte,
                  "la copia parcial conserva el estado de edición del original");
        COMPROBAR(gtk_widget_get_mapped(v->abrir_copia), "ofrecer la copia organizada en una ventana aparte");
        if (fallos) goto fin;
        comprobar_salida(salida);
        gtk_button_clicked(GTK_BUTTON(v->abrir_copia));
        break;
    default: {
        GtkWidget *w = tercera(app, principal, v);
        COMPROBAR(w, "otra ventana para la copia");
        if (fallos) goto fin;
        if (!strstr(gtk_window_get_title(GTK_WINDOW(w)), "ordenadas.pdf")) return 0;
        COMPROBAR(hay_cambios(d) && !g_strcmp0(d->ruta, ruta) && d->vista, "el original sigue abierto");
        gtk_widget_destroy(w);
        activar(v, "organizar");
        COMPROBAR(v->organizador, "poder repetir el proceso");
        /* Cierre con la preparación de la instantánea todavía en curso. */
        goto fin;
    }
    }
    paso++;
    if (!fallos) return 0;
fin:
    if (*otra) {
        GtkWidget *w = tercera(app, principal, *otra);
        if (w) gtk_widget_destroy(w);
        gtk_widget_destroy((*otra)->marco);
        *otra = NULL;
    }
    g_remove(ruta); g_remove(salida);
    g_free(ruta); g_free(salida);
    return fallos ? -1 : 1;
}
