/* SPDX-License-Identifier: AGPL-3.0-only */
/* La única espera de las pruebas: a que se cumpla algo que hace otro hilo. El plazo es de sobra para la máquina más lenta,
 * así que solo se agota si no va a pasar nunca, y entonces la prueba acaba mal. */
#ifndef ESPERAR_H
#define ESPERAR_H

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define ESPERAR(c)                                                                            \
    do {                                                                                      \
        const time_t plazo_ = time(NULL) + 60;                                                \
        while (!(c)) {                                                                        \
            if (time(NULL) > plazo_) {                                                        \
                fprintf(stderr, "%s:%d: FALLO: no llega (%s)\n", __FILE__, __LINE__, #c);     \
                abort();                                                                      \
            }                                                                                 \
            nanosleep(&(struct timespec){0, 300000}, NULL);                                   \
        }                                                                                     \
    } while (0)

#endif
