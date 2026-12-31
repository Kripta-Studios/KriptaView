/* SPDX-License-Identifier: AGPL-3.0-only */
/* Si otro programa acorta un fichero proyectado en memoria, tocar lo que ya no está es un SIGBUS, que cierra el programa.
 * kv_archivo_entero lo mira antes de cada lectura; aquí se resuelve lo que se acorta con la lectura en marcha: donde falta
 * el fichero se ponen ceros y se sigue. Lo leído así no vale, y quien lee lo sabe porque lo vuelve a mirar al acabar.
 * En macOS se lee de un clon, salvo en discos externos o de red; Windows no deja acortarlo. */
#include "kv_interno.h"

#if defined(__linux__) || defined(__APPLE__)

#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_OSX
#include <libproc.h>
#else
#include <mach/mach.h>
#endif
#endif

enum { HUECOS = 256, ABRIENDO = 16 }; /* a la vez; las que no quepan quedan como sin esto */

/* Se lee desde el manejador, sin cerrojo: `n` a 0 mientras no vale. */
static struct { _Atomic uintptr_t de; atomic_size_t n; atomic_bool *_Atomic aviso; } hueco[HUECOS];
/* Inodos de los que el motor está proyectando, y aún no se sabe dónde. */
static struct { atomic_ullong ino; atomic_bool *_Atomic aviso; } abriendo[ABRIENDO];
static struct sigaction antes;
static uintptr_t hoja;

/* El inodo del fichero proyectado en `p`, y hasta dónde llega; o 0. Desde el manejador: solo llamadas al sistema. */
#define INODO_CUALQUIERA ULLONG_MAX /* es un fichero, y no se sabe cuál */
#if defined(__APPLE__) && !TARGET_OS_OSX
/* iOS no dice qué fichero es. Los que se estén abriendo a la vez quedan todos avisados: el que no era se leerá sin poder
 * editarlo, y al volver a abrirlo estará bien. */
static unsigned long long inodo_en(uintptr_t p, uintptr_t *hasta) {
    vm_address_t de = p;
    vm_size_t n = 0;
    vm_region_extended_info_data_t r;
    mach_msg_type_number_t cuantos = VM_REGION_EXTENDED_INFO_COUNT;
    mach_port_t objeto = MACH_PORT_NULL;
    if (vm_region_64(mach_task_self(), &de, &n, VM_REGION_EXTENDED_INFO, (vm_region_info_t)&r, &cuantos, &objeto) != KERN_SUCCESS ||
        p < de || !r.external_pager || (r.protection & VM_PROT_EXECUTE)) return 0;
    *hasta = de + n;
    return INODO_CUALQUIERA;
}
#elif defined(__APPLE__)
static unsigned long long inodo_en(uintptr_t p, uintptr_t *hasta) {
    struct proc_regionwithpathinfo r;
    if (proc_pidinfo(getpid(), PROC_PIDREGIONPATHINFO, p, &r, sizeof(r)) != (int)sizeof(r) || p < r.prp_prinfo.pri_address) return 0;
    *hasta = (uintptr_t)(r.prp_prinfo.pri_address + r.prp_prinfo.pri_size);
    return r.prp_vip.vip_vi.vi_stat.vst_ino;
}
#else
/* Las líneas son «desde-hasta permisos desplazamiento dispositivo inodo ruta». */
static unsigned long long inodo_en(uintptr_t p, uintptr_t *hasta) {
    int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC), campo = 0;
    unsigned long long v[3] = {0}, ino = 0; /* desde, hasta, inodo */
    char b[512];
    ssize_t n;
    while (fd >= 0 && ino == 0 && (n = read(fd, b, sizeof(b))) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            char c = b[i];
            if (c == '\n') {
                if (p >= v[0] && p < v[1]) {
                    ino = v[2];
                    *hasta = (uintptr_t)v[1];
                    break;
                }
                campo = 0;
                v[0] = v[1] = v[2] = 0;
            } else if (c == ' ' || (c == '-' && campo == 0)) {
                campo += campo < 6;
            } else if (campo < 2) {
                v[campo] = v[campo] * 16 + (unsigned)(c <= '9' ? c - '0' : c - 'a' + 10);
            } else if (campo == 5) {
                v[2] = v[2] * 10 + (unsigned)(c - '0');
            }
        }
    }
    if (fd >= 0) close(fd);
    return ino;
}
#endif

/* Dónde acaba la proyección nuestra en la que está `p`, y lo deja avisado; o 0 si no lo es. */
static uintptr_t final_de(uintptr_t p) {
    for (int i = 0; i < HUECOS; i++) {
        size_t n = atomic_load(&hueco[i].n);
        uintptr_t de = atomic_load(&hueco[i].de);
        if (n == 0 || p < de || p - de >= n) continue;
        atomic_bool *aviso = atomic_load(&hueco[i].aviso);
        if (atomic_load(&hueco[i].n) != n || atomic_load(&hueco[i].de) != de) continue; /* no es la de `p`, que está en uso */
        atomic_store(aviso, true);
        return de + n;
    }
    unsigned long long ino = 0;
    uintptr_t hasta = 0;
    bool si = false;
    for (int i = 0; i < ABRIENDO; i++) {
        unsigned long long uno = atomic_load(&abriendo[i].ino);
        if (uno && !ino && !(ino = inodo_en(p, &hasta))) return 0;
        if (!uno || (uno != ino && ino != INODO_CUALQUIERA)) continue;
        atomic_bool *aviso = atomic_load(&abriendo[i].aviso); /* si se abre dos veces a la vez, a los dos */
        if (aviso) atomic_store(aviso, true);
        si = true;
    }
    return si ? hasta : 0;
}

/* Lo que falta es siempre del primer fallo al final: se pone de una vez, que por páginas sueltas podrían ser más zonas de
 * memoria de las que deja tener el sistema. */
static void al_faltar(int senal, siginfo_t *que, void *ctx) {
    uintptr_t p = (uintptr_t)que->si_addr & ~(hoja - 1);
    int e = errno;
    bool falta = que->si_code == BUS_ADRERR;
#if defined(__APPLE__)
    enum { PERMISO = PROT_READ | PROT_WRITE }; /* escribir donde no se puede también es SIGBUS: que no se repita sin fin */
    falta |= que->si_code == BUS_ADRALN; /* así lo llama macOS */
#else
    enum { PERMISO = PROT_READ };
#endif
    uintptr_t hasta = falta ? final_de(p) : 0;
    bool puesta = hasta > p &&
                  mmap((void *)p, hasta - p, PERMISO, MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) != MAP_FAILED;
    errno = e;
    if (puesta) return;
    if (antes.sa_flags & SA_SIGINFO) antes.sa_sigaction(senal, que, ctx);
    else if (antes.sa_handler != SIG_DFL && antes.sa_handler != SIG_IGN) antes.sa_handler(senal);
    else { /* acaba el programa al volver, también si lo ha mandado otro y no hay qué repetir */
        sigaction(senal, &(struct sigaction){.sa_handler = SIG_DFL}, NULL);
        raise(senal);
    }
}

static void poner(void) {
    struct sigaction a = {.sa_sigaction = al_faltar, .sa_flags = SA_SIGINFO | SA_ONSTACK};
    hoja = (uintptr_t)sysconf(_SC_PAGESIZE);
    sigemptyset(&a.sa_mask);
    sigaction(SIGBUS, NULL, &antes);
    sigaction(SIGBUS, &a, NULL);
}

static pthread_once_t una = PTHREAD_ONCE_INIT;

int kv_hueco_abriendo(int fd, atomic_bool *aviso) {
    struct stat st;
    pthread_once(&una, poner);
    if (fstat(fd, &st) != 0 || st.st_ino == 0) return -1;
    for (int i = 0; i < ABRIENDO; i++) {
        unsigned long long libre = 0;
        if (!atomic_compare_exchange_strong(&abriendo[i].ino, &libre, (unsigned long long)st.st_ino)) continue;
        atomic_store(&abriendo[i].aviso, aviso);
        return i;
    }
    return -1;
}

void kv_hueco_abierto(int cual) {
    if (cual < 0) return;
    atomic_store(&abriendo[cual].aviso, NULL);
    atomic_store(&abriendo[cual].ino, 0);
}

void kv_hueco_vigilar(const void *p, size_t n, atomic_bool *aviso) {
    if (!p || n == 0) return;
    pthread_once(&una, poner);
    size_t entera = (n + hoja - 1) & ~(size_t)(hoja - 1);
    for (int i = 0; i < HUECOS; i++) {
        uintptr_t libre = 0;
        if (!atomic_compare_exchange_strong(&hueco[i].de, &libre, (uintptr_t)p)) continue;
        atomic_store(&hueco[i].aviso, aviso);
        atomic_store(&hueco[i].n, entera);
        return;
    }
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

int kv_hueco_abriendo(int fd, atomic_bool *aviso) { (void)fd; (void)aviso; return -1; }
void kv_hueco_abierto(int cual) { (void)cual; }
void kv_hueco_vigilar(const void *p, size_t n, atomic_bool *aviso) { (void)p; (void)n; (void)aviso; }
void kv_hueco_dejar(const void *p) { (void)p; }

#endif
