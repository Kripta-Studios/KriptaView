/* SPDX-License-Identifier: AGPL-3.0-only */
/* Ilustraciones para la guía. Se enlaza con la misma interfaz que la
 * aplicación y solo abre el cuaderno ficticio incluido en el repositorio. */
#include "organizacion.h"
#include <stdio.h>

typedef struct recorrido {
    ventana *v;
    const char *salida;
    int paso, pausas;
    gint64 inicio;
    bool bien;
} recorrido;

/* En la pantalla aislada de Xvfb leer solo la ventana propia. El árbol
 * de páginas usa ventanas hijas para los títulos de columna, que faltan
 * si se pide a GTK que redibuje el widget en una superficie aparte. */
static bool capturar(const recorrido *r, GtkWidget *w, const char *nombre) {
    if (!gtk_widget_get_mapped(w) || !GTK_IS_WINDOW(w)) return false;
    GdkWindow *superficie = gtk_widget_get_window(w);
    int ancho = gdk_window_get_width(superficie), alto = gdk_window_get_height(superficie);
    if (ancho < 200 || alto < 150) return false;
    GdkPixbuf *imagen = gdk_pixbuf_get_from_window(superficie, 0, 0, ancho, alto);
    char *ruta = g_build_filename(r->salida, nombre, NULL);
    bool bien = imagen && !g_file_test(ruta, G_FILE_TEST_EXISTS) &&
                gdk_pixbuf_save(imagen, ruta, "png", NULL, NULL);
    g_clear_object(&imagen);
    if (bien) g_print("%s (%d × %d)\n", nombre, ancho, alto);
    else g_printerr("No se pudo crear %s\n", ruta);
    g_free(ruta);
    return bien;
}

static bool nitida(ventana *v) {
    documento *d = v->doc;
    kv_hoja hojas[8];
    kv_pieza piezas[64];
    int visibles = 0;
    int n = kv_vista_fotograma(d->vista, 0, 0, hojas, G_N_ELEMENTS(hojas), &visibles);
    if (!n || !visibles) return false;
    kv_fotograma f = {.hojas=hojas, .n=n, .n_visibles=visibles, .ventana_w=v->ancho, .ventana_h=v->alto,
                      .giro=kv_vista_giro_actual(d->vista), .tema=d->tema};
    int m = kv_teselas_fotograma(d->teselas, &f, piezas, G_N_ELEMENTS(piezas)), k = 0;
    for (int i = 0; i < m; i++) if (piezas[i].nitida) piezas[k++] = piezas[i];
    return cubre_vista(&f, piezas, k);
}

/* Hay que dejar que GTK distribuya los controles después del cambio de
 * página y que las miniaturas, de prioridad inferior, reciban su turno. */
static bool asentada(recorrido *r, bool lista) {
    if (!lista) { r->pausas = 0; return false; }
    return ++r->pausas >= 6;
}

static void elegir_posicion(organizador *a, int i) {
    GtkTreePath *p = gtk_tree_path_new_from_indices(i, -1);
    gtk_tree_view_set_cursor(GTK_TREE_VIEW(a->lista), p, NULL, FALSE);
    gtk_tree_path_free(p);
}

static gboolean avanzar(gpointer datos) {
    recorrido *r = datos;
    ventana *v = r->v;
    documento *d = v->doc;
    organizador *a = v->organizador ? g_object_get_data(G_OBJECT(v->organizador), "organizador") : NULL;
    if (g_get_monotonic_time() - r->inicio > 30 * G_TIME_SPAN_SECOND) {
        g_printerr("Tiempo agotado al preparar la captura %d.\n", r->paso);
        goto fin;
    }
    if (!d || v->primera_pintura) return G_SOURCE_CONTINUE;
    switch (r->paso) {
    case 0:
        if (d->paginas != 8) goto fin;
        ajustar(v, KV_AJUSTE_PAGINA);
        activar(v, "panel");
        break;
    case 1:
        if (!asentada(r, nitida(v) && d->n_indice == 8)) return G_SOURCE_CONTINUE;
        if (!capturar(r, v->marco, "lectura.png")) goto fin;
        activar(v, "organizar");
        break;
    case 2:
        if (!a || !a->listo) return G_SOURCE_CONTINUE;
        gtk_entry_set_text(GTK_ENTRY(a->numeros), "1, 5, 3-4, 6-8, 8");
        g_signal_emit_by_name(a->numeros, "activate");
        elegir_posicion(a, 1);
        gtk_button_clicked(GTK_BUTTON(a->acciones[OR_HORARIO]));
        elegir_posicion(a, 0);
        gtk_window_resize(GTK_WINDOW(a->dialogo), 844, 564);
        break;
    case 3:
        if (!asentada(r, a && a->pintada == 0 && a->vista && !a->pintando)) return G_SOURCE_CONTINUE;
        if (!capturar(r, a->dialogo, "organizar.png")) goto fin;
        gtk_dialog_response(GTK_DIALOG(a->dialogo), GTK_RESPONSE_CANCEL);
        activar(v, "panel");
        activar(v, "doble");
        ir_a(v, 3);
        ajustar(v, KV_AJUSTE_PAGINA);
        break;
    case 4:
        if (!asentada(r, nitida(v))) return G_SOURCE_CONTINUE;
        if (!capturar(r, v->marco, "doble.png")) goto fin;
        activar(v, "doble");
        ir_a(v, 6);
        cambiar_papel(v, KV_SEPIA);
        iniciar_busqueda(v);
        gtk_entry_set_text(GTK_ENTRY(v->consulta), "muelle");
        break;
    case 5:
        if (!asentada(r, !v->espera_busqueda && !v->buscando && v->total_resultados > 0 && nitida(v)))
            return G_SOURCE_CONTINUE;
        if (!capturar(r, v->marco, "buscar.png")) goto fin;
        cerrar_busqueda(v);
        activar(v, "panel");
        cambiar_aspecto(v, INTERFAZ_OSCURA);
        cambiar_papel(v, KV_OSCURO);
        ir_a(v, 2);
        break;
    case 6:
        if (!asentada(r, nitida(v))) return G_SOURCE_CONTINUE;
        if (!capturar(r, v->marco, "oscuro.png")) goto fin;
        activar(v, "panel");
        cambiar_papel(v, KV_CLARO);
        gtk_window_resize(GTK_WINDOW(v->marco), 1248, 732);
        break;
    case 7:
        if (!asentada(r, nitida(v))) return G_SOURCE_CONTINUE;
        ajustes_lectura(v);
        break;
    case 8:
        if (!asentada(r, nitida(v))) return G_SOURCE_CONTINUE;
        if (!capturar(r, v->marco, "color.png")) goto fin;
        cerrar_hoja(v);
        gtk_window_resize(GTK_WINDOW(v->marco), 1080, 786);
        cambiar_aspecto(v, INTERFAZ_SISTEMA);
        ir_a(v, 7);
        break;
    case 9: {
        capa *c = capa_de(d, 7);
        if (!c) return G_SOURCE_CONTINUE;
        if (c->n_campos != 5) goto fin;
        for (int i = 0; i < c->n_campos; i++) {
            kv_campo *k = c->campos+i;
            if (g_str_equal(k->nombre, "Fecha")) cambiar_campo(v, k, "21/12/2026");
            if (g_str_equal(k->nombre, "Altura del agua en metros")) cambiar_campo(v, k, "2,4");
            if (g_str_equal(k->nombre, "Observaciones"))
                cambiar_campo(v, k, "La marea baja. Dos cormoranes descansan en el islote.");
        }
        break;
    }
    case 10:
        if (!asentada(r, nitida(v) && !d->calculando)) return G_SOURCE_CONTINUE;
        if (!capturar(r, v->marco, "formulario.png")) goto fin;
        r->bien = true;
        goto fin;
    }
    r->paso++;
    r->pausas = 0;
    return G_SOURCE_CONTINUE;
fin:
    if (!r->bien) g_printerr("La captura se detuvo en el paso %d.\n", r->paso);
    gtk_widget_destroy(v->marco);
    return G_SOURCE_REMOVE;
}

static void comenzar(GtkApplication *app, recorrido *r) {
    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, "gtk-cursor-blink", FALSE, NULL);
    r->inicio = g_get_monotonic_time();
    r->v = crear_ventana(app, KV_CUADERNO);
    gtk_window_resize(GTK_WINDOW(r->v->marco), 1080, 786);
    /* El puntero, a una esquina: si no, una ayuda emergente puede salir en la imagen a medio pintar. */
    GdkDisplay *d = gdk_display_get_default();
    gdk_device_warp(gdk_seat_get_pointer(gdk_display_get_default_seat(d)), gdk_display_get_default_screen(d), 1279, 959);
    g_timeout_add(65, avanzar, r);
}

int main(int argc, char **argv) {
    if (argc != 2 || g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    recorrido r = {.salida=argv[1]};
    if (g_mkdir_with_parents(r.salida, 0700)) return 1;
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &r);
    int rc = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    return rc || !r.bien;
}
