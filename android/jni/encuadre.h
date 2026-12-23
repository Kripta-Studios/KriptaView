/* SPDX-License-Identifier: AGPL-3.0-only */
/* Encuadre: kv_vista más lo propio de un teléfono. Aritmética pura, del hilo de interfaz.
 *  - Rellenos: el documento va de borde a borde, pero al principio y al final se puede desplazar un poco más para que
 *    nada quede tapado por la barra de estado, la cámara o la barra de gestos.
 *  - Modo página: las filas vecinas se colocan a los lados, para pasar página arrastrando en horizontal.
 * Aquí el 100 % es un píxel por punto: así la separación entre hojas es de 12 píxeles y no de 12 puntos. */
#ifndef KVA_ENCUADRE_H
#define KVA_ENCUADRE_H

#include "kv.h"

typedef struct kva_encuadre {
    kv_doc *d;
    kv_vista *v;
    int n;
    kv_modo modo;
    int columnas;
    bool portada;
    int vw, vh;
    double rs, ri;      /* rellenos: hasta dónde se puede apartar el principio y el final */
    double rv;          /* altura a la que se deja una página al ir a ella (la primera, bajo todo el relleno) */
    double desfase;     /* lo que está metido en ellos: de -ri a rs */
    double lado;        /* modo página: lo que lleva arrastrado el paso de página; > 0, hacia la derecha */
} kva_encuadre;

kva_encuadre *kva_nuevo(kv_doc *d);
void kva_liberar(kva_encuadre *e);
void kva_ventana(kva_encuadre *e, int ancho, int alto, double relleno_sup, double relleno_inf, double borde);
void kva_modo(kva_encuadre *e, kv_modo modo, int columnas, bool portada);
void kva_giro(kva_encuadre *e, int giro);
void kva_ajustar(kva_encuadre *e, kv_ajuste a);
/* El zoom que daría un ajuste, sin mover nada. */
double kva_zoom_ajuste(kva_encuadre *e, kv_ajuste a);
void kva_zoom(kva_encuadre *e, double zoom, double cx, double cy);
void kva_desplazar(kva_encuadre *e, double dx, double dy, double *resto_x, double *resto_y);
/* Barra de desplazamiento: posición y recorrido (0 si cabe entero). */
void kva_recorrido(const kva_encuadre *e, double *pos, double *total);
void kva_poner_recorrido(kva_encuadre *e, double pos);

int kva_fila(const kva_encuadre *e, int pagina);
int kva_primera(const kva_encuadre *e, int fila);
int kva_filas(const kva_encuadre *e);
/* Primera página de la fila que está a `pasos` de la actual; -1 si no hay. */
int kva_vecina(const kva_encuadre *e, int pasos);
void kva_ir_pagina(kva_encuadre *e, int pagina);
/* Vuelve a una posición guardada: la altura `py` (puntos) de la página, en el borde de arriba útil. */
void kva_restaurar(kva_encuadre *e, int pagina, double py);
void kva_ir(kva_encuadre *e, const kv_destino *dst);
/* El mismo sitio, zoom e historial en otra versión del documento. false: sin memoria, y se queda como estaba. */
bool kva_cambiar_doc(kva_encuadre *e, kv_doc *nuevo);
bool kva_atras(kva_encuadre *e);
bool kva_adelante(kva_encuadre *e);
void kva_mostrar(kva_encuadre *e, int pagina, kv_rect caja);

bool kva_a_pagina(kva_encuadre *e, double x, double y, int *pagina, float *px, float *py);
void kva_a_pantalla(kva_encuadre *e, int pagina, double px, double py, double *x, double *y);
/* Hojas para un fotograma: las visibles primero y detrás las que conviene adelantar, primero hacia donde se va. */
int kva_hojas(kva_encuadre *e, double margen, double velocidad, kv_hoja *h, int tope, int *n_visibles);

/* Finales (exclusivos) de los párrafos, de no más de `largo` caracteres. Devuelve cuántos. */
int kva_parrafos(const kv_texto *t, int largo, int *fin, int tope);

#endif
