/* SPDX-License-Identifier: AGPL-3.0-only */
/* Cómo se mueve la página con el dedo: el arrastre, la inercia y el rebote de los bordes, con las mismas curvas que
 * UIScrollView. Aritmética pura, por ejes; el sitio lo lleva kva_encuadre y aquí solo se guarda lo que pasa del borde. */
#ifndef KV_FISICA_H
#define KV_FISICA_H

#include <stdbool.h>

typedef enum kvf_fase { KVF_QUIETO = 0, KVF_INERCIA, KVF_MUELLE } kvf_fase;

typedef struct kvf_eje {
    kvf_fase fase;
    double v;       /* velocidad, píxeles/s */
    double tira;    /* cuánto se ve estirado; > 0, por el final */
    double bruto;   /* lo que ha recorrido el dedo para estirarlo */
    double x0, v0, t;
} kvf_eje;

/* Lo que cede el borde al tirar `bruto`: cada vez menos, y nunca más que `lado`, lo que mide la ventana. */
double kvf_goma(double bruto, double lado);
/* Se pone el dedo: se para donde esté, también a mitad de un rebote. */
void kvf_tomar(kvf_eje *e, double lado);
/* El dedo mueve `d`. Lo primero es aflojar el borde; devuelve lo que queda para mover el documento... */
double kvf_arrastrar(kvf_eje *e, double d, double lado);
/* ...y con lo que el documento no se ha podido mover se estira. */
void kvf_sobra(kvf_eje *e, double resto, double lado);
/* Se levanta el dedo a esa velocidad. false: se queda quieto. */
bool kvf_soltar(kvf_eje *e, double v, double minima);
/* Pasa ese tiempo (s). Devuelve lo que hay que mover el documento. */
double kvf_paso(kvf_eje *e, double dt);
/* La inercia ha llegado al borde: lo pasa con la velocidad que lleve y vuelve. */
void kvf_choque(kvf_eje *e);
void kvf_parar(kvf_eje *e);

/* De 0 a 1: rápido al principio y suave al final. */
double kvf_curva(double t);
/* Punto que hay que dejar quieto para que, al multiplicar el zoom por k, lo que está en x acabe en `destino`. */
double kvf_foco(double x, double destino, double k);

#endif
