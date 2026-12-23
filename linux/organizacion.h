/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_ORGANIZACION_H
#define KV_ORGANIZACION_H

#include "lector.h"
#include "orden.h"

/* Los widgets y las referencias se administran en GTK. Un trabajo conserva
 * tanto este estado como el documento del visor hasta entregar el resultado. */
enum { TRAMO = 512 };

typedef struct organizador {
    int refs;
    ventana *v;
    GtkWidget *dialogo, *contenido, *guardar, *lista, *resumen, *avisos, *error;
    GtkWidget *deshacer, *rehacer, *acciones[OR_ANTIHORARIO+1], *destino;
    GtkWidget *tramos, *anterior, *siguiente, *ir, *intervalos, *numeros;
    GtkWidget *papel, *pie;
    orden_historia historia;
    orden *modelo;
    kv_copiada filas[TRAMO];
    int base, indice, cantidad, rasgos;
    bool ajustando, listo, escribiendo;
    kv_doc *compuesto;
    cairo_surface_t *vista;
    int pintada;
    guint espera;
    bool pintando;
} organizador;

void estado_organizador(organizador *a);
void mensaje_organizador(organizador *a, const char *texto);
void preparar_organizador(organizador *a);
void soltar_organizador(gpointer datos);
void pedir_muestra(organizador *a);
gboolean mostrar_muestra(GtkWidget *w, cairo_t *cr, organizador *a);
void copiar_orden_en(organizador *a, const char *ruta);

#endif
