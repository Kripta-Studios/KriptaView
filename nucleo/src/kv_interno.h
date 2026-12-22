/* SPDX-License-Identifier: AGPL-3.0-only */
/* Interior del núcleo y única puerta a las funciones internas del motor (bp_internal.h). El motor va fijado a una
 * etiqueta: si al subirla cambia algo de lo que se usa aquí, se arregla en kv_doc.c, kv_nav.c y kv_texto.c. */
#ifndef KV_INTERNO_H
#define KV_INTERNO_H

#include <pthread.h>
#include <stdatomic.h>

#include "bp_internal.h"
#include "kv.h"

/* Desde The Fellowship of the Ring, el motor abre documentos cifrados con la contraseña vacía. */
#if defined(__has_include)
#if __has_include("kripta_cifrado.inc")
#define KV_MOTOR_CIFRA 1
#endif
#endif

/* Un kv_doc abre el fichero en el motor hasta dos veces: `bp` solo dibuja y `bt` lee texto, enlaces e índice. Los
 * topes por página del motor son del documento, no de la llamada, así que mezclarlos en uno haría que sacar texto
 * gastase el presupuesto del dibujo. El fichero se proyecta en memoria: la segunda apertura casi no ocupa. */
struct kv_doc {
    int fd;                    /* propio, para reabrir el mismo fichero aunque lo hayan sustituido; -1 en memoria */
    const uint8_t *datos;      /* si no es NULL, el motor lee de aquí y no de `fd` */
    size_t n_datos;
    bool proyectado;           /* `datos` es una proyección propia */
    bool copiado;             /* `datos` es una copia propia, de malloc (fichero pequeño o descifrado) */

    bp_doc *bp;
    pthread_mutex_t mu_bp;     /* un dibujo a la vez */
    struct kv_ajeno *ajeno;    /* otro motor que dibuja en lugar de `bp`; casi siempre NULL. Bajo mu_bp */
    bp_doc *bt;                /* se abre la primera vez que hace falta */
    bool bt_fallo;
    pthread_mutex_t mu_bt;
    atomic_int esperan;        /* hilos esperando mu_bt */

    int n;                     /* páginas */
    float *tam;                /* 2 * n: ancho y alto en puntos; valen las n_tam primeras */
    atomic_int n_tam;
    float tam0[2];             /* lo que se supone de las que faltan */
    pthread_t hilo_tam;
    bool hay_hilo_tam;
    atomic_bool cerrando;

    pthread_mutex_t mu_textos;
    struct kv_textos *textos;  /* kv_texto.c */
    struct kv_nav *nav;        /* kv_nav.c, bajo mu_bt */
};

/* Documento de lectura con su cerrojo tomado (NULL, y sin cerrojo, si no se puede abrir). */
bp_doc *kv_lectura_tomar(kv_doc *d);
void kv_lectura_dejar(kv_doc *d);

/* Documento cifrado que el motor no ha podido abrir: lo escribe en claro en *datos (free). false si la contraseña no
 * vale. kv_cifrado.c */
bool kv_descifrar(bp_doc *b, const char *contrasena, uint8_t **datos, size_t *n);

/* Caja que se ve de la página, igual que la calcula el dibujo del motor. */
void kv_caja_visible(const bp_page_resolved *p, double caja[4]);
/* Del espacio de usuario de la página a los puntos de kv.h. */
bp_mat kv_matriz_pagina(const bp_page_resolved *p);

/* Cuántas páginas, desde la primera, tienen ya su tamaño real. kv_vista la mira para rehacer la disposición. */
int kv_doc_tam_sabidos(const kv_doc *d);

void kv_textos_liberar(kv_doc *d);
void kv_textos_recortar(kv_doc *d);
void kv_nav_liberar(kv_doc *d);

#endif /* KV_INTERNO_H */
