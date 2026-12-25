/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir desde fuera con ventanas en el inicio: se usa la que esté libre, y la lista de recientes es la misma en todas. */
#include "pruebas_gtk.h"

typedef struct guion {
    GtkApplication *app;
    ventana *a, *b, *c;
    char *carpeta, *uno, *dos, *tres, *clave;
    int paso;
    gint64 plazo;
} guion;

static bool copiar(const char *de, const char *a) {
    char *b = NULL;
    gsize n;
    bool bien = g_file_get_contents(de, &b, &n, NULL) && g_file_set_contents(a, b, (gssize)n, NULL);
    g_free(b);
    return bien;
}

static int cuantas(const guion *g) {
    int n = 0;
    for (GList *l = gtk_application_get_windows(g->app); l; l = l->next) n += GTK_IS_APPLICATION_WINDOW(l->data);
    return n;
}

/* Como al pulsar dos veces en un PDF, o en varios a la vez, en el gestor de archivos. */
static void desde_fuera(const guion *g, const char *uno, const char *otro) {
    GFile *f[] = {g_file_new_for_path(uno), otro ? g_file_new_for_path(otro) : NULL};
    g_application_open(G_APPLICATION(g->app), f, otro ? 2 : 1, "");
    g_object_unref(f[0]);
    if (f[1]) g_object_unref(f[1]);
}

static bool lee(const ventana *v, const char *ruta) {
    return v->doc && !v->primera_pintura && !gtk_widget_get_visible(v->espera) && !strcmp(v->doc->ruta, ruta);
}

/* El documento de la tarjeta `i`, y lo que se cuenta de él. */
static bool dice(const ventana *v, int i, const char *que) {
    GtkFlowBoxChild *t = gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(v->recientes), i);
    const char *s = t ? atk_object_get_name(gtk_widget_get_accessible(GTK_WIDGET(t))) : NULL;
    return s && strstr(s, que);
}

static GtkWidget *pregunta(const ventana *v) {
    GList *l = gtk_window_list_toplevels();
    GtkWidget *d = NULL;
    for (GList *p = l; p; p = p->next)
        if (GTK_IS_DIALOG(p->data) && gtk_widget_get_mapped(p->data) &&
            gtk_window_get_transient_for(p->data) == GTK_WINDOW(v->marco)) d = p->data;
    g_list_free(l);
    return d;
}

/* La que queda con ese documento, o abriéndolo, sin ser ninguna de las conocidas. */
static ventana *nueva(const guion *g) {
    for (GList *l = gtk_application_get_windows(g->app); l; l = l->next) {
        ventana *v = g_object_get_data(G_OBJECT(l->data), "kv-ventana");
        if (v && v != g->a && v != g->b && v != g->c) return v;
    }
    return NULL;
}

static bool vacias(guion *g) { return gtk_widget_get_visible(g->a->vacio) && gtk_widget_get_visible(g->b->vacio); }

static void abrir_uno(guion *g) {
    desde_fuera(g, g->uno, NULL);
    COMPROBAR(cuantas(g) == 2, "se usa una ventana que estaba en el inicio, sin abrir otra (%d)", cuantas(g));
    if (gtk_widget_get_visible(g->b->espera)) { ventana *v = g->a; g->a = g->b; g->b = v; }
}

static bool uno_en_las_dos(guion *g) { return lee(g->a, g->uno) && dice(g->b, 0, "uno.pdf"); }

static void pasar_pagina(guion *g) { kv_vista_ir_pagina(g->a->doc->vista, 3); terminar_despues(g->a, IR_AL_INICIO); }

static bool avanzada(guion *g) { return !g->a->doc && dice(g->a, 0, "Página 4 de") && dice(g->b, 0, "Página 4 de"); }

static void preguntar_clave(guion *g) { abrir(g->a, g->clave, NULL); }

static bool con_pregunta(guion *g) { return pregunta(g->a) != NULL; }

/* La primera ocupa la ventana libre. Para la segunda no hay otra: una pregunta la contraseña y la otra ya abre. */
static void abrir_dos_a_la_vez(guion *g) {
    desde_fuera(g, g->dos, g->tres);
    g->c = nueva(g);
    COMPROBAR(cuantas(g) == 3 && g->c, "dos documentos con una ventana libre: una más (%d)", cuantas(g));
}

static bool los_dos(guion *g) { return lee(g->b, g->dos) && lee(g->c, g->tres); }

static void dejar_la_clave(guion *g) {
    COMPROBAR(pregunta(g->a) && !g->a->doc, "la pregunta de la contraseña sigue en su ventana");
    gtk_dialog_response(GTK_DIALOG(pregunta(g->a)), GTK_RESPONSE_CANCEL);
    gtk_widget_destroy(g->c->marco);
    g->c = NULL;
    terminar_despues(g->b, IR_AL_INICIO);
}

static bool tres_tarjetas(guion *g) {
    return !g->b->doc && dice(g->a, 2, "uno.pdf") && dice(g->b, 2, "uno.pdf");
}

static void volver_a_la_primera(guion *g) {
    COMPROBAR(cuantas(g) == 2, "quedan las dos del principio (%d)", cuantas(g));
    gtk_window_present(GTK_WINDOW(g->a->marco)); /* Supr es para la ventana que tiene el teclado */
}

static bool con_teclado(guion *g) { return gtk_window_is_active(GTK_WINDOW(g->a->marco)) && tres_tarjetas(g); }

static void quitar_una(guion *g) {
    GtkWidget *t = GTK_WIDGET(gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(g->a->recientes), 2));
    gtk_widget_grab_focus(t);
    GdkEvent *e = gdk_event_new(GDK_KEY_PRESS);
    e->key.window = g_object_ref(gtk_widget_get_window(t));
    e->key.keyval = GDK_KEY_Delete;
    gdk_event_set_device(e, gdk_seat_get_keyboard(gdk_display_get_default_seat(gtk_widget_get_display(t))));
    gboolean usado = FALSE;
    g_signal_emit_by_name(t, "key-press-event", e, &usado);
    gdk_event_free(e);
    COMPROBAR(usado, "Supr quita de recientes");
}

static bool quitada(guion *g) {
    return dice(g->a, 1, ".pdf") && dice(g->b, 1, ".pdf") && !dice(g->a, 2, "") && !dice(g->b, 2, "");
}

static void nada(guion *g) { (void)g; }

static const struct { const char *nombre; bool (*cuando)(guion *); void (*hacer)(guion *); } pasos[] = {
    {"dos ventanas en el inicio", vacias, abrir_uno}, {"la lista de la otra", uno_en_las_dos, pasar_pagina},
    {"por dónde se iba", avanzada, preguntar_clave}, {"la contraseña", con_pregunta, abrir_dos_a_la_vez},
    {"dos a la vez", los_dos, dejar_la_clave}, {"de vuelta", tres_tarjetas, volver_a_la_primera}, {"el teclado", con_teclado, quitar_una},
    {"quitar", quitada, nada}
};

static gboolean avanzar(gpointer datos) {
    guion *g = datos;
    if (!pasos[g->paso].cuando(g)) {
        if (g_get_monotonic_time() < g->plazo) return G_SOURCE_CONTINUE;
        COMPROBAR(false, "se ha agotado el tiempo");
    } else pasos[g->paso].hacer(g);
    if (fallos) fprintf(stderr, "Paso «%s».\n", pasos[g->paso].nombre);
    g->plazo = g_get_monotonic_time()+20*SALTO*G_USEC_PER_SEC;
    if (!fallos && ++g->paso < (int)G_N_ELEMENTS(pasos)) return G_SOURCE_CONTINUE;
    GList *l = g_list_copy(gtk_application_get_windows(g->app));
    for (GList *p = l; p; p = p->next) if (GTK_IS_APPLICATION_WINDOW(p->data)) gtk_widget_destroy(p->data);
    g_list_free(l);
    return G_SOURCE_REMOVE;
}

static void comenzar(GtkApplication *app, guion *g) {
    g->app = app;
    g->a = crear_ventana(app, NULL);
    g->b = crear_ventana(app, NULL);
    g->plazo = g_get_monotonic_time()+20*SALTO*G_USEC_PER_SEC;
    g_timeout_add(15, avanzar, g);
}

int main(int argc, char **argv) {
    (void)argc;
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    guion g = {.carpeta=g_dir_make_tmp("kriptaview-XXXXXX", NULL)};
    if (!g.carpeta) return 1;
    g_setenv("XDG_DATA_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CONFIG_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CACHE_HOME", g.carpeta, TRUE);
    g.uno = g_build_filename(g.carpeta, "uno.pdf", NULL);
    g.dos = g_build_filename(g.carpeta, "dos.pdf", NULL);
    g.tres = g_build_filename(g.carpeta, "tres.pdf", NULL);
    g.clave = g_build_filename(g.carpeta, "con clave.pdf", NULL);
    COMPROBAR(copiar(KV_CUADERNO, g.uno) && copiar(KV_CUADERNO, g.dos) && copiar(KV_CUADERNO, g.tres) &&
              copiar(KV_PDF_PROTEGIDO, g.clave), "preparar los documentos");
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE | G_APPLICATION_HANDLES_OPEN);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    olvidar_recientes();
    vaciar(g.carpeta);
    g_free(g.carpeta); g_free(g.uno); g_free(g.dos); g_free(g.tres); g_free(g.clave);
    if (!fallos) puts("Ventanas: la que está en el inicio se aprovecha y la lista es la misma en todas.");
    return r || fallos ? 1 : 0;
}
