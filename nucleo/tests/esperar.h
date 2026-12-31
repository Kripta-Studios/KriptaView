/* SPDX-License-Identifier: AGPL-3.0-only */
/* La única espera de las pruebas: a que se cumpla algo que hace otro hilo. Si en un minuto no ha pasado, la prueba acaba mal. */
#ifndef ESPERAR_H
#define ESPERAR_H

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#ifdef _WIN32
#define RATO 1000000 /* con menos de 1 ms, nanosleep no espera nada allí */
#else
#define RATO 300000
#endif

static inline double segundos(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static inline void esperar_seguido(double s) {
    const double hasta = segundos() + s;
    while (segundos() < hasta) {}
}

#define ESPERAR(c)                                                                            \
    do {                                                                                      \
        const double plazo_ = segundos() + 60;                                                \
        while (!(c)) {                                                                        \
            if (segundos() > plazo_) {                                                        \
                fprintf(stderr, "%s:%d: FALLO: no llega (%s)\n", __FILE__, __LINE__, #c);     \
                abort();                                                                      \
            }                                                                                 \
            nanosleep(&(struct timespec){0, RATO}, NULL);                                     \
        }                                                                                     \
    } while (0)

#endif
