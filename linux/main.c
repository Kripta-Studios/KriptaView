/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <string.h>

static void abrir_archivos(GApplication *app, GFile **archivos, int n, const char *pista, gpointer ctx) {
    (void)pista; (void)ctx;
    for (int i = 0; i < n; i++) {
        char *ruta = g_file_get_path(archivos[i]);
        ventana *v = crear_ventana(GTK_APPLICATION(app), ruta);
        if (!ruta) aviso(v, T("Selecciona un documento local."));
        g_free(ruta);
    }
}

static void inicio_sin_archivo(GtkApplication *app, gpointer ctx) {
    (void)ctx;
    crear_ventana(app, NULL);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        g_print("KriptaView %s\n", KV_VERSION);
        return 0;
    }
    GtkApplication *app = nueva_aplicacion();
    g_signal_connect(app, "open", G_CALLBACK(abrir_archivos), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(inicio_sin_archivo), NULL);
    int resultado = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return resultado;
}
