/* SPDX-License-Identifier: AGPL-3.0-only */
/* Recorrer dos firmas con el teclado y volver a abrir la primera revisión
 * en una ventana aparte, sin escribir un fichero en la carpeta de origen. */
#include "organizacion.h"
#include "prueba.h"
#include <string.h>

void pulsar_tecla(GtkWidget *w, guint tecla, guint estado);
GtkWidget *buscar_hijo(GtkWidget *w, GType tipo);

static GtkWidget *buscar_texto(GtkWidget *w, const char *cadena) {
    if (!w || !gtk_widget_get_visible(w)) return NULL;
    const char *s = GTK_IS_LABEL(w) ? gtk_label_get_text(GTK_LABEL(w)) :
                    GTK_IS_BUTTON(w) ? gtk_button_get_label(GTK_BUTTON(w)) : NULL;
    if (s && strstr(s, cadena)) return w;
    if (GTK_IS_BUTTON(w)) {
        GtkWidget *rotulo = gtk_bin_get_child(GTK_BIN(w));
        if (GTK_IS_LABEL(rotulo) && strstr(gtk_label_get_text(GTK_LABEL(rotulo)), cadena)) return w;
    }
    if (!GTK_IS_CONTAINER(w)) return NULL;
    GList *hijos = gtk_container_get_children(GTK_CONTAINER(w));
    GtkWidget *r = NULL;
    for (GList *p = hijos; p && !r; p = p->next) r = buscar_texto(p->data, cadena);
    g_list_free(hijos);
    return r;
}

static bool pulsar_boton(GtkWidget *dlg, const char *texto) {
    GtkWidget *b = buscar_texto(dlg, texto);
    COMPROBAR(b && GTK_IS_BUTTON(b) && gtk_widget_is_sensitive(b), "botón disponible para %s", texto);
    if (fallos) return false;
    gtk_button_clicked(GTK_BUTTON(b));
    return true;
}

static GtkWidget *historica(ventana *principal, ventana *actual) {
    GtkApplication *app = gtk_window_get_application(GTK_WINDOW(principal->marco));
    for (GList *p = gtk_application_get_windows(app); p; p = p->next) {
        GtkWidget *w = p->data;
        if (GTK_IS_APPLICATION_WINDOW(w) && w != principal->marco && w != actual->marco) return w;
    }
    return NULL;
}

static GtkWidget *dialogo_de(GtkWidget *w) {
    GList *lista = gtk_window_list_toplevels();
    GtkWidget *r = NULL;
    for (GList *l = lista; l && !r; l = l->next) {
        GtkWidget *d = l->data;
        if (GTK_IS_DIALOG(d) && gtk_widget_get_visible(d) &&
            gtk_window_get_transient_for(GTK_WINDOW(d)) == GTK_WINDOW(w)) r = d;
    }
    g_list_free(lista);
    return r;
}

int prueba_firmas(ventana *principal, ventana **otra) {
    static int paso;
    static gint64 inicio;
    if (!paso) inicio = g_get_monotonic_time();
    if (g_get_monotonic_time()-inicio > 12*G_TIME_SPAN_SECOND) {
        COMPROBAR(false, "espera agotada en las firmas, fase %d", paso);
        goto fin;
    }
    ventana *v = *otra;
    switch (paso) {
    case 0:
        pulsar_tecla(principal->marco, GDK_KEY_F12, 0);
        COMPROBAR(principal->firmas && principal->doc->consultando_firmas, "empezar sin bloquear la interfaz");
        if (fallos) goto fin;
        gtk_widget_destroy(principal->firmas);
        activar(principal, "firmas");
        COMPROBAR(principal->firmas && principal->doc->consultando_firmas, "aprovechar una consulta en curso");
        break;
    case 1:
        if (principal->doc->consultando_firmas) return 0;
        COMPROBAR(buscar_texto(principal->firmas, "no contiene firmas digitales"), "PDF sin firmas");
        if (fallos) goto fin;
        gtk_dialog_response(GTK_DIALOG(principal->firmas), GTK_RESPONSE_CLOSE);
        *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(principal->marco)), KV_PDF_DOS_FIRMAS);
        break;
    case 2:
        if (!v->doc || v->primera_pintura || !gtk_widget_get_visible(v->boton_firmas)) return 0;
        gtk_button_clicked(GTK_BUTTON(v->boton_firmas));
        COMPROBAR(v->firmas, "consultar un PDF con dos firmas");
        break;
    case 3: {
        if (v->doc->consultando_firmas) return 0;
        GtkWidget *elegir = buscar_hijo(v->firmas, GTK_TYPE_COMBO_BOX_TEXT);
        COMPROBAR(elegir && gtk_widget_get_visible(elegir) &&
                  gtk_combo_box_get_active(GTK_COMBO_BOX(elegir)) == 0 &&
                  buscar_texto(v->firmas, "versión anterior"), "la primera firma cubre una revisión anterior");
        if (fallos) goto fin;
        pulsar_tecla(v->firmas, GDK_KEY_Page_Down, GDK_CONTROL_MASK);
        COMPROBAR(gtk_combo_box_get_active(GTK_COMBO_BOX(elegir)) == 1 &&
                  buscar_texto(v->firmas, "archivo completo") && !buscar_texto(v->firmas, "Ver versión firmada"),
                  "la segunda llega al final del archivo");
        pulsar_tecla(v->firmas, GDK_KEY_Page_Up, GDK_CONTROL_MASK);
        if (!pulsar_boton(v->firmas, "Comparar páginas")) goto fin;
        GtkWidget *dlg = dialogo_de(v->firmas);
        COMPROBAR(dlg, "abrir la comparación");
        if (fallos) goto fin;
        /* La primera consulta todavía prepara el PDF al cerrar el diálogo. */
        gtk_widget_destroy(dlg);
        if (!pulsar_boton(v->firmas, "Comparar páginas")) goto fin;
        break;
    }
    case 4:
    case 5: {
        GtkWidget *dlg = dialogo_de(v->firmas);
        COMPROBAR(dlg, "comparación de las dos versiones");
        if (fallos) goto fin;
        if (!buscar_texto(dlg, "Cambio abajo a la izquierda") || buscar_texto(dlg, "Cargando…")) return 0;
        COMPROBAR(!buscar_texto(dlg, "Vista no disponible"), "vista de ambas versiones");
        if (paso == 4) {
            pulsar_tecla(dlg, GDK_KEY_Page_Down, GDK_CONTROL_MASK);
            if (!pulsar_boton(dlg, "Mostrar marco") || !pulsar_boton(dlg, "Ampliar zona")) goto fin;
            COMPROBAR(buscar_texto(dlg, "Cargando…"), "pedir un recorte nuevo");
            break;
        }
        if (!pulsar_boton(dlg, "Ir al archivo abierto")) goto fin;
        COMPROBAR(!v->firmas && kv_vista_pagina(v->doc->vista) == 0, "ir al cambio en el PDF abierto");
        pulsar_tecla(v->marco, GDK_KEY_F12, 0);
        break;
    }
    case 6: {
        if (v->doc->consultando_firmas) return 0;
        if (!pulsar_boton(v->firmas, "Ver versión firmada")) goto fin;
        COMPROBAR(!v->firmas && !v->doc->version_firmada, "el original sigue en la ventana anterior");
        break;
    }
    case 7: {
        GtkWidget *w = historica(principal, v);
        COMPROBAR(w, "nueva ventana de la revisión firmada");
        if (fallos) goto fin;
        if (!strstr(gtk_window_get_title(GTK_WINDOW(w)), "Versión firmada")) return 0;
        pulsar_tecla(w, GDK_KEY_F12, 0);
        break;
    }
    case 8: {
        GtkWidget *w = historica(principal, v);
        GtkWidget *dlg = w ? dialogo_de(w) : NULL;
        COMPROBAR(dlg, "revisar las firmas de la copia histórica");
        if (fallos) goto fin;
        if (buscar_texto(dlg, "Comprobando las firmas")) return 0;
        COMPROBAR(buscar_texto(dlg, "archivo completo") && !buscar_texto(dlg, "Ver versión firmada"),
                  "la revisión acaba exactamente en la primera firma");
        gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE);
        pulsar_tecla(w, GDK_KEY_r, GDK_CONTROL_MASK);
        pulsar_tecla(w, GDK_KEY_o, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
        break;
    }
    case 9:
    case 10: {
        GtkWidget *w = historica(principal, v);
        GtkWidget *dlg = w ? dialogo_de(w) : NULL;
        organizador *a = dlg ? g_object_get_data(G_OBJECT(dlg), "organizador") : NULL;
        COMPROBAR(a, "organizar las páginas de la versión firmada");
        if (fallos) goto fin;
        if (!a->listo || a->cargando) return 0;
        if (paso == 9) {
            COMPROBAR(a->v->doc->version_firmada && strstr(gtk_label_get_text(GTK_LABEL(a->v->mensaje)), "copia fija"),
                      "recargar no cambia la revisión abierta");
            COMPROBAR(strstr(origen_de(a, 0)->rotulo, "Versión firmada"), "rotular la revisión en el organizador");
            agregar_pdf(a, KV_PDF_DOS_FIRMAS);
            break;
        }
        COMPROBAR(numero_pdfs(a) == 2 && origen_de(a, a->modelo->originales-1)->pdf,
                  "distinguir la revisión histórica y el archivo actual al añadir la misma ruta");
        gtk_widget_destroy(w);
        abrir(v, KV_PDF_AMPLIADA, NULL);
        break;
    }
    case 11:
        if (!v->doc || strcmp(v->doc->ruta, KV_PDF_AMPLIADA) || v->primera_pintura) return 0;
        activar(v, "firmas");
        break;
    case 12:
        if (v->doc->consultando_firmas) return 0;
        if (!pulsar_boton(v->firmas, "Comparar páginas")) goto fin;
        break;
    case 13: {
        GtkWidget *dlg = dialogo_de(v->firmas);
        COMPROBAR(dlg, "comparar la revisión con datos añadidos");
        if (fallos) goto fin;
        if (!buscar_texto(dlg, "Sin cambios visibles")) return 0;
        COMPROBAR(!buscar_texto(dlg, "Ampliar zona") && !buscar_texto(dlg, "Ir al archivo abierto"),
                  "los datos añadidos sin cambios de aspecto no generan diferencias");
        gtk_widget_destroy(v->firmas);
        /* Cierre del documento antes de terminar una nueva comprobación. */
        activar(v, "firmas");
        goto fin;
    }
    }
    paso++;
    if (!fallos) return 0;
fin:
    if (principal->firmas) gtk_widget_destroy(principal->firmas);
    if (*otra) {
        GtkWidget *w = historica(principal, *otra);
        if (w) gtk_widget_destroy(w);
        gtk_widget_destroy((*otra)->marco);
        *otra = NULL;
    }
    return fallos ? -1 : 1;
}
