/* SPDX-License-Identifier: AGPL-3.0-only */
/* Otro programa que, una y otra vez, vacía un fichero, lo agranda de golpe, lo rellena igual y le devuelve su fecha: entre medias se
 * leen ceros, y al acabar parece que nadie lo ha tocado. */
#ifndef KV_GOLPE_H
#define KV_GOLPE_H

#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "esperar.h"
#include "prueba.h"

typedef struct golpes { const char *ruta; const uint8_t *b; size_t n; struct timespec fecha; atomic_bool ya, basta; } golpes;

static void esperar_seguido(double s) {
    const double hasta = segundos() + s;
    while (segundos() < hasta) {}
}

static void *de_golpe(void *p) {
    golpes *g = p;
    const size_t medio = g->n / 2;
    while (!atomic_load(&g->ya)) {}
    while (!atomic_load(&g->basta)) {
        int fd = open(g->ruta, O_WRONLY);
        if (fd < 0 || ftruncate(fd, (off_t)medio) || ftruncate(fd, (off_t)g->n)) abort();
        esperar_seguido(0.004);
        if (pwrite(fd, g->b + medio, g->n - medio, (off_t)medio) != (ssize_t)(g->n - medio)) abort();
        const struct timespec t[2] = {g->fecha, g->fecha};
        if (futimens(fd, t) || close(fd)) abort();
        esperar_seguido(0.05);
    }
    return NULL;
}

static inline void escribir_todo(const char *ruta, const uint8_t *b, size_t n) {
    FILE *f = fopen(ruta, "wb");
    if (!f || fwrite(b, 1, n, f) != n || fclose(f)) abort();
}

static inline struct timespec fecha_de(const char *ruta) {
    struct stat st;
    if (stat(ruta, &st)) abort();
#ifdef __APPLE__
    return st.st_mtimespec;
#else
    return st.st_mtim;
#endif
}

/* ¿Hay en el fichero un trozo a cero? */
static inline bool con_hueco(const char *ruta) {
    static const uint8_t ceros[256];
    size_t n;
    uint8_t *b = leer_fichero(ruta, &n);
    bool si = memmem(b, n, ceros, sizeof(ceros)) != NULL;
    free(b);
    return si;
}

#endif
