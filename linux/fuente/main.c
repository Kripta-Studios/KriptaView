/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <string.h>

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
    g_signal_connect(app, "activate", G_CALLBACK(inicio_sin_archivo), NULL);
    int resultado = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return resultado;
}
