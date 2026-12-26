/* SPDX-License-Identifier: AGPL-3.0-only */
/* Si otro programa acorta un fichero proyectado en memoria, tocar lo que ya no está es un SIGBUS, que cierra el programa.
 * kv_archivo_entero lo mira antes de cada lectura; aquí se resuelve lo que se acorta con la lectura en marcha: donde falta
 * el fichero se ponen ceros y se sigue. Lo leído así no vale, y quien lee lo sabe porque lo vuelve a mirar al acabar.
 * En macOS se lee de un clon, y la aplicación tiene su manejador para los otros discos; Windows no deja acortarlo. */
#include "kv_interno.h"

#if defined(__linux__)

#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

enum { HUECOS = 256 }; /* proyecciones a la vez; las que no quepan quedan como sin esto */

/* Se lee desde el manejador, sin cerrojo: `n` a 0 mientras no vale. */
static struct { _Atomic uintptr_t de; atomic_size_t n; } hueco[HUECOS];
static atomic_int abriendo; /* el motor está proyectando un fichero y aún no se sabe dónde */
static struct sigaction antes;
static uintptr_t hoja;

static bool nuestra(uintptr_t p) {
    if (atomic_load(&abriendo) > 0) return true;
    for (int i = 0; i < HUECOS; i++) {
        size_t n = atomic_load(&hueco[i].n);
        uintptr_t de = atomic_load(&hueco[i].de);
        if (n > 0 && p >= de && p - de < n) return true;
    }
    return false;
}

static void al_faltar(int senal, siginfo_t *que, void *ctx) {
    uintptr_t p = (uintptr_t)que->si_addr;
    int e = errno;
    bool puesta = que->si_code == BUS_ADRERR && nuestra(p) &&
                  mmap((void *)(p & ~(hoja - 1)), hoja, PROT_READ, MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) != MAP_FAILED;
    errno = e;
    if (puesta) return;
    if (antes.sa_flags & SA_SIGINFO) antes.sa_sigaction(senal, que, ctx);
    else if (antes.sa_handler != SIG_DFL && antes.sa_handler != SIG_IGN) antes.sa_handler(senal);
    else sigaction(senal, &(struct sigaction){.sa_handler = SIG_DFL}, NULL); /* al volver se repite, y acaba el programa */
}

static void poner(void) {
    struct sigaction a = {.sa_sigaction = al_faltar, .sa_flags = SA_SIGINFO | SA_ONSTACK};
    hoja = (uintptr_t)sysconf(_SC_PAGESIZE);
    sigemptyset(&a.sa_mask);
    sigaction(SIGBUS, NULL, &antes);
    sigaction(SIGBUS, &a, NULL);
}

void kv_hueco_abriendo(bool si) {
    static pthread_once_t una = PTHREAD_ONCE_INIT;
    pthread_once(&una, poner);
    atomic_fetch_add(&abriendo, si ? 1 : -1);
}

void kv_hueco_vigilar(const void *p, size_t n) {
    if (!p || n == 0) return;
    kv_hueco_abriendo(true);
    size_t entera = (n + hoja - 1) & ~(size_t)(hoja - 1);
    for (int i = 0; i < HUECOS; i++) {
        uintptr_t libre = 0;
        if (!atomic_compare_exchange_strong(&hueco[i].de, &libre, (uintptr_t)p)) continue;
        atomic_store(&hueco[i].n, entera);
        break;
    }
    kv_hueco_abriendo(false);
}

void kv_hueco_dejar(const void *p) {
    for (int i = 0; p && i < HUECOS; i++) {
        if (atomic_load(&hueco[i].de) != (uintptr_t)p) continue;
        atomic_store(&hueco[i].n, 0);
        atomic_store(&hueco[i].de, 0);
        return;
    }
}

#else

void kv_hueco_abriendo(bool si) { (void)si; }
void kv_hueco_vigilar(const void *p, size_t n) { (void)p; (void)n; }
void kv_hueco_dejar(const void *p) { (void)p; }

#endif
