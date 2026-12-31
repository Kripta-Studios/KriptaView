/* SPDX-License-Identifier: AGPL-3.0-only */
/* Esperar en una condición hasta una hora del reloj monótono. */
#ifndef KV_ESPERA_H
#define KV_ESPERA_H

#include <pthread.h>
#include <stdbool.h>
#include <time.h>

/* Una corrección de la hora del sistema no debe alargar el frenado ni la
 * espera del segundo hilo. En macOS la espera monótona es relativa. */
static inline bool kv_cond_iniciar(pthread_cond_t *cond) {
#ifdef __APPLE__
    return pthread_cond_init(cond, NULL) == 0;
#else
    pthread_condattr_t a;
    if (pthread_condattr_init(&a)) return false;
    bool bien = !pthread_condattr_setclock(&a, CLOCK_MONOTONIC) && !pthread_cond_init(cond, &a);
    pthread_condattr_destroy(&a);
    return bien;
#endif
}

/* Copiar el límite antes de soltar el cerrojo. Otro hilo puede cambiarlo
 * mientras esperamos. Tras cada despertar hay que volver a mirar.
 * false: ya ha pasado. */
static inline bool kv_cond_esperar(pthread_mutex_t *mu, pthread_cond_t *cond, struct timespec fin) {
    struct timespec ahora;
    if (clock_gettime(CLOCK_MONOTONIC, &ahora)) return false;
    if (ahora.tv_sec > fin.tv_sec || (ahora.tv_sec == fin.tv_sec && ahora.tv_nsec >= fin.tv_nsec)) return false;
#ifdef __APPLE__
    fin.tv_sec -= ahora.tv_sec;
    fin.tv_nsec -= ahora.tv_nsec;
    if (fin.tv_nsec < 0) { fin.tv_sec--; fin.tv_nsec += 1000000000L; }
    pthread_cond_timedwait_relative_np(cond, mu, &fin);
#else
    pthread_cond_timedwait(cond, mu, &fin);
#endif
    return true;
}

#endif
