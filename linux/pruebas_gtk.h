/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef PRUEBAS_GTK_H
#define PRUEBAS_GTK_H

#include "lector.h"
#include "prueba.h"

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
