/* SPDX-License-Identifier: AGPL-3.0-only */
/* Cerrar o cambiar de documento a mitad de carga, con el dibujo, la búsqueda, las miniaturas y la portada en marcha.
 * El motor no admite que se cierre un PDF mientras alguien lo usa: aquí se ve con los saneadores, o con un fallo. */
#include "pruebas_gtk.h"

static const int plazos[] = {0, 5, 20, 60, 150, 300};
enum { AL_INICIO, CAMBIAR, CERRAR, MODOS, PLAZOS = G_N_ELEMENTS(plazos), RONDAS = 2*MODOS*PLAZOS };

typedef struct guion {
    GtkApplication *app;
    ventana *v;
    char *carpeta, *ruta[2];
    int ronda, cual, abiertos;
    gint64 limite;
} guion;

/* Cuatro páginas con miles de curvas translúcidas y texto: cientos de milisegundos cada una. */
static char *pesado(const char *carpeta, const char *nombre, int semilla) {
    GString *s = g_string_new("/G gs\n");
    unsigned x = (unsigned)semilla;
    for (int i = 0; i < 4000; i++) {
        int c[8];
        for (int k = 0; k < 8; k++) { x = x*1103515245u+12345u; c[k] = (int)((x>>16)%560u); }
        g_string_append_printf(s, "0.%d 0.%d 0.%d rg %d %d m %d %d %d %d %d %d c h f\n", c[0]%10, c[1]%10, c[2]%10,
                               c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
        if (i%60 == 0) g_string_append_printf(s, "0 g BT /F 9 Tf %d %d Td (muelle y marea %d) Tj ET\n", c[2], c[3], i);
    }
    char *flujo = g_strdup_printf("<< /Length %zu >>\nstream\n%s\nendstream", s->len, s->str);
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 4 /Kids [3 0 R 4 0 R 5 0 R 6 0 R] /MediaBox [0 0 560 560]"
        " /Resources << /ExtGState << /G << /ca .4 >> >> /Font << /F << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >> >> >>",
        "<< /Type /Page /Parent 2 0 R /Contents 7 0 R >>", "<< /Type /Page /Parent 2 0 R /Contents 7 0 R >>",
        "<< /Type /Page /Parent 2 0 R /Contents 7 0 R >>", "<< /Type /Page /Parent 2 0 R /Contents 7 0 R >>", flujo
    };
    size_t n;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &n);
    char *ruta = g_build_filename(carpeta, nombre, NULL);
    COMPROBAR(g_file_set_contents(ruta, (char *)pdf, (gssize)n, NULL), "preparar el documento pesado");
    free(pdf);
    g_free(flujo);
    g_string_free(s, TRUE);
    return ruta;
}

static gboolean empezar(gpointer datos);

static gboolean interrumpir(gpointer datos) {
    guion *g = datos;
    ventana *v = g->v;
    if (v->doc) g->abiertos++;
    int modo = g->ronda/PLAZOS%MODOS;
    if (modo == AL_INICIO) {
        documento *d = v->doc;
        if (d) d->refs++;
        volver_al_inicio(v);
        /* La portada puede retenerlo un rato, pero sin seguir dibujando sus páginas. */
        if (d) COMPROBAR(!d->teselas, "un documento cerrado no sigue dibujando sus páginas");
        dejar_documento(d);
    } else if (modo == CAMBIAR) abrir(v, g->ruta[g->cual ^= 1], NULL);
    else {
        g->v = crear_ventana(g->app, NULL);
        gtk_widget_destroy(v->marco);
    }
    g->ronda++;
    g_timeout_add(15, empezar, g);
    return G_SOURCE_REMOVE;
}

/* La primera mitad cuenta desde que se pide abrir. La segunda, desde que se ve el documento y todo está en marcha. */
static gboolean esperar(gpointer datos) {
    guion *g = datos;
    ventana *v = g->v;
    if (!v->doc || gtk_widget_get_visible(v->espera)) {
        if (g_get_monotonic_time() < g->limite) return G_SOURCE_CONTINUE;
        COMPROBAR(false, "no se abre en la ronda %d", g->ronda);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    if (g->ronda >= RONDAS) {
        /* Con tiempo para que acabe lo que se dejó a medias. */
        COMPROBAR(v->doc->paginas == 4 && g->abiertos >= RONDAS/2, "sigue leyendo después de %d cierres", g->abiertos);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    if (!gtk_widget_get_visible(v->lateral)) activar(v, "panel");
    iniciar_busqueda(v);
    gtk_entry_set_text(GTK_ENTRY(v->consulta), g->ronda%2 ? "muelle" : "marea");
    g_timeout_add((guint)plazos[g->ronda%PLAZOS], interrumpir, g);
    return G_SOURCE_REMOVE;
}

static gboolean empezar(gpointer datos) {
    guion *g = datos;
    g->limite = g_get_monotonic_time()+60*G_USEC_PER_SEC;
    abrir(g->v, g->ruta[g->cual ^= 1], NULL);
    if (g->ronda < RONDAS/2) g_timeout_add((guint)plazos[g->ronda%PLAZOS], interrumpir, g);
    else g_timeout_add(2, esperar, g);
    return G_SOURCE_REMOVE;
}

static void comenzar(GtkApplication *app, guion *g) {
    g->app = app;
    g->v = crear_ventana(app, NULL);
    g_timeout_add(50, empezar, g);
}

static gboolean terminar(gpointer bucle) {
    g_main_loop_quit(bucle);
    return G_SOURCE_REMOVE;
}

int main(int argc, char **argv) {
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    guion g = {.carpeta=g_dir_make_tmp("kriptaview-XXXXXX", NULL)};
    if (!g.carpeta) return 1;
    g_setenv("XDG_DATA_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CONFIG_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CACHE_HOME", g.carpeta, TRUE);
    /* Con dos rutas se usan esos documentos en lugar de los generados. */
    for (int i = 0; i < 2; i++) g.ruta[i] = argc > 2 ? g_strdup(argv[i+1]) : pesado(g.carpeta, i ? "dos.pdf" : "uno.pdf", i+1);
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), 1, argv);
    COMPROBAR(fallos || g.ronda == RONDAS, "terminó en la ronda %d", g.ronda);
    /* Los dibujos no retienen la aplicación al salir: esperar aquí a que devuelvan sus documentos. */
    GMainLoop *bucle = g_main_loop_new(NULL, FALSE);
    g_timeout_add_seconds(3, terminar, bucle);
    g_main_loop_run(bucle);
    g_main_loop_unref(bucle);
    g_object_unref(app);
    olvidar_recientes();
    vaciar(g.carpeta);
    g_free(g.carpeta); g_free(g.ruta[0]); g_free(g.ruta[1]);
    if (!fallos) printf("Cierre: %d cierres a mitad de carga, %d con el documento ya abierto.\n", RONDAS, g.abiertos);
    return r || fallos ? 1 : 0;
}
