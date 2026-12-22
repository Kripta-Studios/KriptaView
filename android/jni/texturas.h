/* SPDX-License-Identifier: AGPL-3.0-only */
/* Texturas para kv_teselas. En Android cada una es un AHardwareBuffer: el motor pinta en esa memoria y la GPU la lee
 * tal cual, envuelta en un Bitmap HARDWARE. No hay copia ni subida, y el hilo de dibujo del sistema solo la compone.
 * Fuera de Android (pruebas en la JVM) es memoria normal, envuelta en un ByteBuffer. */
#ifndef KVA_TEXTURAS_H
#define KVA_TEXTURAS_H

#include <jni.h>
#include <pthread.h>

#include "kv.h"

typedef struct kva_textura {
    int ranura;             /* sitio en la tabla de Java */
    int w, h;
    void *memoria;          /* AHardwareBuffer, o los píxeles */
    bool cerrada;           /* la CPU sigue escribiendo en ella */
} kva_textura;

typedef struct kva_texturas {
    jobject escucha;        /* Nucleo.Escucha (referencia global) */
    jobjectArray tabla;     /* Object[]: Bitmap por ranura (referencia global) */
    pthread_mutex_t mu;
    int *libres, n_libres;
} kva_texturas;

/* Entorno de Java para el hilo en curso; lo engancha si hace falta y se suelta solo al acabar el hilo. */
JNIEnv *kva_entorno(void);
bool kva_texturas_cargar(JavaVM *vm, JNIEnv *j, jclass escucha);

bool kva_texturas_iniciar(kva_texturas *t, JNIEnv *j, jobject escucha, jobjectArray tabla);
void kva_texturas_acabar(kva_texturas *t, JNIEnv *j);
/* Las de kv_plataforma; `ctx` es un kva_texturas. */
void *kva_tomar(void *ctx, int w, int h, uint8_t **px, size_t *paso);
void kva_lista(void *ctx, void *textura);
void kva_soltar(void *ctx, void *textura);

#endif
