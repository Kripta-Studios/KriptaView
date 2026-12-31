/* SPDX-License-Identifier: AGPL-3.0-only */
/* Devolver al sistema la memoria ya liberada. Dibujar una página con transparencias pide y suelta decenas de lienzos
 * enteros, y malloc se los guarda por si acaso: en macOS puede quedarse con más de un gigabyte para siempre. */
#ifndef KV_MEMORIA_H
#define KV_MEMORIA_H

#include <stddef.h>
#include <stdlib.h>
#if defined(__GLIBC__) || defined(__ANDROID__)
#include <malloc.h>
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define KV_CON_SANEADORES 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define KV_CON_SANEADORES 1
#endif

static inline void kv_devolver_memoria(void) {
#if defined(KV_CON_SANEADORES)
    /* llevan su propio malloc */
#elif defined(__APPLE__)
    /* malloc guarda los 64 últimos bloques grandes que se soltaron y malloc_zone_pressure_relief no los toca (macOS 27).
     * Otros 64 sin usar, que no ocupan nada, ponen a aquellos en la calle. */
    enum {
#if TARGET_OS_OSX
        BLOQUES = 64, MEGAS = 256
#else
        BLOQUES = 64, MEGAS = 4 /* en iOS las direcciones de cada aplicación son pocas: 16 GB de golpe no caben. Con 4 MB sale lo mismo */
#endif
    };
    void *volatile v[BLOQUES];
    for (int i = 0; i < BLOQUES; i++) v[i] = malloc((size_t)MEGAS << 20);
    for (int i = 0; i < BLOQUES; i++) free(v[i]);
#elif defined(__ANDROID__) && defined(M_PURGE)
    (void)mallopt(M_PURGE, 0);
#elif defined(__GLIBC__)
    (void)malloc_trim(0);
#endif
}

#endif
