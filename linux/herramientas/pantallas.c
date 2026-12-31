/* SPDX-License-Identifier: AGPL-3.0-only */
/* Una imagen de cada pantalla, para compararlas con las del teléfono. Solo abre el cuaderno de ejemplo del repositorio.
 * Uso: kv_pantallas carpeta [claro|oscuro] [ancho alto] */
#include "lector.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct recorrido {
    ventana *v;
    const char *salida;
    char *copia;
    modo_interfaz aspecto;
    int paso, pausas, ancho, alto;
    gint64 inicio;
    bool bien, puesto;
} recorrido;

static GtkWidget *dialogo(ventana *v) {
    GList *l = gtk_window_list_toplevels();
    GtkWidget *d = NULL;
    for (GList *p = l; p; p = p->next)
        if (GTK_IS_DIALOG(p->data) && gtk_widget_get_mapped(p->data) &&
            gtk_window_get_transient_for(p->data) == GTK_WINDOW(v->marco)) d = p->data;
    g_list_free(l);
    return d;
}

static bool retratar(const recorrido *r, const char *nombre) {
    GtkWidget *w = dialogo(r->v);
    GdkWindow *s = gtk_widget_get_window(w ? w : r->v->marco);
    GdkPixbuf *imagen = gdk_pixbuf_get_from_window(s, 0, 0, gdk_window_get_width(s), gdk_window_get_height(s));
    char *ruta = g_strdup_printf("%s/%s.png", r->salida, nombre);
    bool bien = imagen && gdk_pixbuf_save(imagen, ruta, "png", NULL, NULL);
    g_clear_object(&imagen);
    printf("%s %s\n", bien ? "bien" : "MAL", nombre);
    g_free(ruta);
    return bien;
}

static void cerrar_dialogo(ventana *v) {
    GtkWidget *d = dialogo(v);
    if (d) gtk_dialog_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
}

static void vacio(recorrido *r) { cambiar_aspecto(r->v, r->aspecto); }
static void lectura_nueva(recorrido *r) { abrir(r->v, KV_CUADERNO, NULL); }
static void apartada(recorrido *r) { ver_flotante(r->v, false); }
static void ajustes(recorrido *r) { ver_flotante(r->v, true); activar(r->v, "ajustes"); }
static void color(recorrido *r) { cambiar_papel(r->v, KV_SEPIA); ajustes_lectura(r->v); }
static void mas(recorrido *r) {
    cerrar_hoja(r->v);
    cambiar_papel(r->v, KV_CLARO);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->v->menu), TRUE);
}
static void escala(recorrido *r) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->v->menu), FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->v->boton_zoom), TRUE);
}
static void miniaturas(recorrido *r) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->v->boton_zoom), FALSE);
    marcar_pagina(r->v);
    activar(r->v, "panel");
    gtk_stack_set_visible_child_name(GTK_STACK(r->v->paneles), "mini");
}
static void indice(recorrido *r) {
    ir_a(r->v, 5);
    marcar_pagina(r->v);
    gtk_stack_set_visible_child_name(GTK_STACK(r->v->paneles), "indice");
}
static void marcadores(recorrido *r) { gtk_stack_set_visible_child_name(GTK_STACK(r->v->paneles), "marcas"); }
static void salto(recorrido *r) { activar(r->v, "panel"); saltar_a_pagina(r->v, 2); }
static void seleccion(recorrido *r) {
    quitar_volver(r->v);
    capa *c = capa_de(r->v->doc, 2);
    if (!c || !c->texto) return;
    r->v->ancla = (cursor){2, 0};
    r->v->extremo = (cursor){2, MIN(40, kv_texto_n(c->texto))};
    r->v->seleccion = true;
    gtk_widget_queue_draw(r->v->hoja);
    mostrar_acciones(r->v);
}
static void resaltado(recorrido *r) { ocultar_acciones(r->v); marcar_seleccion(r->v, KV_NOTA_RESALTADO, 0x7ed87e, NULL); }
static void dibujar(recorrido *r) { activar(r->v, "dibujar"); }
static void comentar(recorrido *r) { cerrar_anotador(r->v); nueva_nota(r->v, 2, 120, 120, KV_NOTA_ICONO); }
static void guardar(recorrido *r) { cerrar_dialogo(r->v); activar(r->v, "inicio"); }
static void buscando(recorrido *r) {
    cerrar_dialogo(r->v);
    iniciar_busqueda(r->v);
    gtk_entry_set_text(GTK_ENTRY(r->v->consulta), "muelle");
}
static void ficha(recorrido *r) { cerrar_busqueda(r->v); activar(r->v, "propiedades"); }
static void formulario(recorrido *r) { cerrar_hoja(r->v); ir_a(r->v, 7); }
static void campo(recorrido *r) {
    capa *c = capa_de(r->v->doc, 7);
    if (c && c->n_campos > 1) editar_campo(r->v, c, c->campos+1);
}
static void atajo(recorrido *r) { cerrar_dialogo(r->v); atajos(r->v); }
static void acerca(recorrido *r) {
    GtkWidget *d = dialogo(r->v);
    if (d) gtk_widget_destroy(d);
    acerca_de(r->v);
}
static void doble(recorrido *r) { cerrar_hoja(r->v); activar(r->v, "doble"); ajustar(r->v, KV_AJUSTE_PAGINA); }
static void por_paginas(recorrido *r) {
    activar(r->v, "doble");
    activar(r->v, "modo");
    ajustar(r->v, KV_AJUSTE_PAGINA);
}

static void enlace(recorrido *r) { activar(r->v, "modo"); abrir_destino(r->v, NULL, "https://www.ejemplo.org/mareas"); }
static void recientes(recorrido *r) { cerrar_dialogo(r->v); terminar_despues(r->v, IR_AL_INICIO); }
static void otro(recorrido *r) { abrir(r->v, r->copia, NULL); }
static void dos(recorrido *r) { ir_a(r->v, 4); terminar_despues(r->v, IR_AL_INICIO); }
static void aspecto(recorrido *r) { gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->v->boton_aspecto), TRUE); }
static void error(recorrido *r) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(r->v->boton_aspecto), FALSE);
    char *mal = g_build_filename(g_get_tmp_dir(), "no-es-un.pdf", NULL);
    g_file_set_contents(mal, "esto no es un PDF", -1, NULL);
    abrir(r->v, mal, NULL);
    g_free(mal);
}

/* Sin nombre: se prepara, pero no se retrata. */
static const struct { const char *nombre; void (*hacer)(recorrido *); } pasos[] = {
    {"01-inicio-vacio", vacio}, {"02-lectura", lectura_nueva}, {"03-barra-apartada", apartada}, {"04-ajustes", ajustes},
    {"05-ajustes-sepia", color}, {"06-mas-opciones", mas}, {"07-escala", escala}, {"08-paginas", miniaturas},
    {"09-indice", indice}, {"10-marcadores", marcadores}, {"11-volver", salto}, {"12-seleccion", seleccion},
    {"13-resaltado", resaltado}, {"14-dibujar", dibujar}, {"15-comentar", comentar}, {"16-guardar", guardar},
    {"17-buscar", buscando}, {"18-propiedades", ficha}, {"19-formulario", formulario}, {"20-campo", campo},
    {"21-atajos", atajo}, {"22-acerca", acerca}, {"23-doble", doble}, {"28-por-paginas", por_paginas},
    {"24-enlace", enlace}, {NULL, recientes},
    {NULL, otro}, {"25-recientes", dos}, {"26-aspecto", aspecto}, {"27-error", error}
};

static bool quieta(ventana *v) {
    documento *d = v->doc;
    if (!d) return !v->espera_id && !gtk_widget_get_visible(v->espera);
    if (v->primera_pintura || v->espera_busqueda || v->buscando || d->en_curso[0] || d->en_curso[1]) return false;
    kv_hoja h[8];
    kv_pieza p[64];
    int visibles = 0, n = kv_vista_fotograma(d->vista, 0, 0, h, G_N_ELEMENTS(h), &visibles), k = 0;
    kv_fotograma f = {.hojas=h, .n=n, .n_visibles=visibles, .ventana_w=v->ancho, .ventana_h=v->alto,
                      .giro=kv_vista_giro_actual(d->vista), .tema=d->tema};
    int m = kv_teselas_fotograma(d->teselas, &f, p, G_N_ELEMENTS(p));
    for (int i = 0; i < m; i++) if (p[i].nitida) p[k++] = p[i];
    return cubre_vista(&f, p, k);
}

static gboolean avanzar(gpointer datos) {
    recorrido *r = datos;
    if (g_get_monotonic_time()-r->inicio > 50*G_TIME_SPAN_SECOND) {
        fprintf(stderr, "Tiempo agotado en «%s».\n", pasos[r->paso].nombre);
        goto fin;
    }
    if (!r->puesto) {
        pasos[r->paso].hacer(r);
        r->puesto = true;
        r->pausas = 0;
        return G_SOURCE_CONTINUE;
    }
    if (!quieta(r->v)) { r->pausas = 0; return G_SOURCE_CONTINUE; }
    if (++r->pausas < 8) return G_SOURCE_CONTINUE;
    if (pasos[r->paso].nombre && !retratar(r, pasos[r->paso].nombre)) goto fin;
    r->puesto = false;
    if (++r->paso < (int)G_N_ELEMENTS(pasos)) return G_SOURCE_CONTINUE;
    r->bien = true;
fin:
    gtk_widget_destroy(r->v->marco);
    return G_SOURCE_REMOVE;
}

static void comenzar(GtkApplication *app, recorrido *r) {
    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, "gtk-cursor-blink", FALSE, NULL);
    r->inicio = g_get_monotonic_time();
    r->v = crear_ventana(app, NULL);
    gtk_window_resize(GTK_WINDOW(r->v->marco), r->ancho, r->alto);
    /* El puntero, a una esquina: si no, una ayuda emergente puede salir en la imagen a medio pintar. */
    GdkDisplay *d = gdk_display_get_default();
    gdk_device_warp(gdk_seat_get_pointer(gdk_display_get_default_seat(d)), gdk_display_get_default_screen(d), 1279, 959);
    g_timeout_add(40, avanzar, r);
}

int main(int argc, char **argv) {
    if (argc < 2 || g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    recorrido r = {.salida=argv[1], .aspecto=argc > 2 && !strcmp(argv[2], "oscuro") ? INTERFAZ_OSCURA : INTERFAZ_CLARA,
                   .ancho=argc > 4 ? atoi(argv[3]) : 1100, .alto=argc > 4 ? atoi(argv[4]) : 780};
    char *datos = NULL;
    gsize n;
    r.copia = g_build_filename(g_get_tmp_dir(), "Cuaderno de campo con un nombre largo para ver cómo se corta.pdf", NULL);
    bool copiado = !g_mkdir_with_parents(r.salida, 0700) && g_file_get_contents(KV_CUADERNO, &datos, &n, NULL) &&
        g_file_set_contents(r.copia, datos, (gssize)n, NULL);
    g_free(datos);
    if (!copiado) {
        g_free(r.copia);
        return 1;
    }
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &r);
    int rc = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    g_free(r.copia);
    return rc || !r.bien;
}
