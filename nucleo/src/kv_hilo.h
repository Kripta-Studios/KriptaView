/* SPDX-License-Identifier: AGPL-3.0-only */
/* Hilos con pila para dibujar: el motor entra en cada formulario anidado y lo que dan por omisión macOS (512 KB) y
 * Android (1 MB) se queda corto. Solo ocupa memoria lo que se usa. */
#ifndef KV_HILO_H
#define KV_HILO_H

#include <pthread.h>
#include <stdbool.h>

static inline bool kv_hilo(pthread_t *h, void *(*f)(void *), void *arg) {
    pthread_attr_t at;
    if (pthread_attr_init(&at) != 0) return false;
    pthread_attr_setstacksize(&at, 8u << 20);
    bool bien = pthread_create(h, &at, f, arg) == 0;
    pthread_attr_destroy(&at);
    return bien;
}

#endif /* KV_HILO_H */
