/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_ORGANIZACION_H
#define KV_ORGANIZACION_H

#include "lector.h"
#include "orden.h"

/* Los widgets y las referencias se administran en GTK. Un trabajo conserva
 * tanto este estado como el documento del visor hasta entregar el resultado. */
enum { TRAMO = 512 };

/* Los PDF adicionales pertenecen a la lista y, mientras dibujan, a la
 * tarea de vista previa. El primero utiliza la instantánea del visor. */
typedef struct origen_orden {
    int refs, indice, base, paginas, rasgos, destino;
    char *ruta, *rotulo;
    kv_doc *pdf;
} origen_orden;

typedef struct organizador {
    int refs;
    ventana *v;
    GtkWidget *dialogo, *contenido, *guardar, *lista, *resumen, *avisos, *error;
    GtkWidget *deshacer, *rehacer, *acciones[OR_ANTIHORARIO+1], *destino;
    GtkWidget *tramos, *anterior, *siguiente, *ir, *intervalos, *numeros;
    GtkWidget *papel, *pie, *agregar, *elegir_pdf, *rango;
    GtkTreeViewColumn *columna_pdf;
    GPtrArray *pdfs;
    origen_orden *primero; /* primer PDF con páginas en la lista, por orden de incorporación */
    int usados;
    orden_historia historia;
    orden *modelo;
    kv_copiada filas[TRAMO];
    int base, indice, cantidad;
    bool ajustando, listo, escribiendo, cargando;
    kv_doc *compuesto;
    cairo_surface_t *vista;
    int pintada;
    guint espera;
    bool pintando;
} organizador;

void iniciar_origenes(organizador *a);
origen_orden *origen_de(const organizador *a, int pagina);
int numero_pdfs(const organizador *a);
void actualizar_origenes(organizador *a);
void soltar_origen(gpointer datos);
void agregar_pdf(organizador *a, const char *ruta);
void elegir_pdf_orden(organizador *a);

void registrar_orden(organizador *a, orden *o, const char *error);
void estado_organizador(organizador *a);
void mensaje_organizador(organizador *a, const char *texto);
void preparar_organizador(organizador *a);
void soltar_organizador(gpointer datos);
void pedir_muestra(organizador *a);
gboolean mostrar_muestra(GtkWidget *w, cairo_t *cr, organizador *a);
void copiar_orden_en(organizador *a, const char *ruta);

#endif
