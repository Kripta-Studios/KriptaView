/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef PRUEBAS_GTK_H
#define PRUEBAS_GTK_H

#include "lector.h"
#include "prueba.h"
#include <glib/gstdio.h>

/* Borra una carpeta temporal que ha creado la propia prueba. */
static inline void vaciar(const char *ruta) {
    GDir *d = g_file_test(ruta, G_FILE_TEST_IS_SYMLINK) ? NULL : g_dir_open(ruta, 0, NULL);
    for (const char *n; d && (n = g_dir_read_name(d));) {
        char *s = g_build_filename(ruta, n, NULL);
        vaciar(s);
        g_free(s);
    }
    if (d) g_dir_close(d);
    g_remove(ruta);
}

/* El plazo de una espera cuenta desde el último paso y no desde el principio: un equipo cargado tarda más, pero avanza. */
void avanza(void);
bool parada(int segundos);
GtkWidget *foco_dialogo(ventana *v);
void pulsar_tecla(GtkWidget *w, guint tecla, guint estado);
void contacto(ventana *v, GdkEventType tipo, int dedo, double x, double y);
GtkWidget *buscar_hijo(GtkWidget *w, GType tipo);

bool prueba_colores(ventana *v, ventana *otra);
int prueba_tactil(ventana *v);
int prueba_posicion(ventana *principal, ventana **otra, const char *carpeta);
int prueba_imagenes(ventana *principal, ventana **otra, const char *carpeta);
int prueba_organizar(ventana *principal, ventana **otra, const char *carpeta);
int prueba_firmas(ventana *principal, ventana **otra);
int prueba_guardado(ventana *principal, ventana **otra, const char *carpeta);
int prueba_calculos(ventana *principal, ventana **otra, const char *carpeta);
int prueba_salida(void);

#endif
