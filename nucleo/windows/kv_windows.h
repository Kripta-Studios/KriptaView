/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que el núcleo y sus pruebas piden a POSIX, en Windows. CMake lo incluye delante de cada fichero (-include), y así el
 * código común no lleva casos aparte. Solo está lo que se usa.
 *
 *  - Rutas en UTF-8, con cualquier carácter y de cualquier largo.
 *  - Los ficheros se abren sin impedir que otros programas los lean, los muevan o los borren. Lo que Windows no deja es
 *    sustituir uno abierto con el MoveFileEx corriente ni vaciar uno proyectado, los de más de 16 MB.
 *  - Descriptores siempre binarios y que no heredan los procesos hijos.
 *  - rename() sustituye de una vez, también si el destino está abierto así.
 *  - mmap() solo proyecta ficheros para leer. Si la lectura falla después (un disco que se desconecta), esas páginas se leen
 *    como ceros en lugar de acabar con el proceso. */
#ifndef KV_WINDOWS_H
#define KV_WINDOWS_H

#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

struct kv_w_stat {
    uint32_t st_dev;          /* número de serie del volumen */
    uint64_t st_ino;          /* número del fichero en él */
    unsigned st_mode;
    int64_t st_size;
    struct timespec st_mtim, st_ctim;
};

int kv_w_open(const char *ruta, int modo, ...);
int kv_w_mkstemp(char *plantilla);
int kv_w_mkstemp_fugaz(char *plantilla); /* desaparece si el programa se corta antes de su fsync() */
int kv_w_dup(int fd);
bool kv_w_temporal(char *ruta, size_t n); /* la carpeta de lo temporal */
int kv_w_unlink(const char *ruta);
int kv_w_rename(const char *de, const char *a);
void kv_w_como(const char *este, const char *a); /* le pone a `a` los permisos y las marcas de `este`: lo que rename() ya hace al sustituir */
int kv_w_fsync(int fd);
int kv_w_stat(const char *ruta, struct kv_w_stat *s);
int kv_w_fstat(int fd, struct kv_w_stat *s);
bool kv_w_toque_de_fiar(int fd); /* st_ctim cambia siempre que alguien toca el fichero */
ssize_t kv_w_pread(int fd, void *b, size_t n, int64_t pos);
ssize_t kv_w_pwrite(int fd, const void *b, size_t n, int64_t pos);
ssize_t kv_w_write(int fd, const void *b, size_t n);
ssize_t kv_w_read(int fd, void *b, size_t n);
FILE *kv_w_fopen(const char *ruta, const char *modo);
void *kv_w_mmap(void *donde, size_t n, int prot, int marcas, int fd, int64_t pos);
int kv_w_munmap(void *p, size_t n);
void *kv_w_memmem(const void *en, size_t n, const void *que, size_t k);
ssize_t kv_w_getrandom(void *b, size_t n, unsigned marcas);
long kv_w_procesadores(void);
int kv_w_pipe(int fd[2]);
/* La ruta en UTF-16, entera y con el prefijo de las largas si le hace falta. free(). NULL si no vale. */
wchar_t *kv_w_ruta(const char *ruta);

#define open kv_w_open
#ifdef KV_W_FUGAZ /* el núcleo; las pruebas, no */
#define mkstemp kv_w_mkstemp_fugaz
#else
#define mkstemp kv_w_mkstemp
#endif
#define unlink kv_w_unlink
#define rename kv_w_rename
#define fsync kv_w_fsync
#define stat kv_w_stat
#define fstat kv_w_fstat
#define pread kv_w_pread
#define pwrite kv_w_pwrite
#define write kv_w_write
#define read kv_w_read
#define fopen kv_w_fopen
#define fchmod(fd, modo) ((void)(fd), (void)(modo), 0) /* los permisos los pone la carpeta */
#define ino_t uint64_t
#define pipe kv_w_pipe
#undef S_ISREG
#define S_ISREG(m) (((m) & 0xF000) == 0x8000)

/* mingw entiende por «printf» el de Microsoft, que no sabe de %zu; aquí se usa el de C99 */
#define KV_PRINTF gnu_printf

#define O_CLOEXEC 0 /* siempre */
#define F_DUPFD_CLOEXEC 1030
#define fcntl(fd, que, desde) kv_w_dup(fd)

#define PROT_READ 1
#define MAP_PRIVATE 2
#define MAP_FAILED ((void *)-1)
#define mmap kv_w_mmap
#define munmap kv_w_munmap

#define memmem kv_w_memmem
#define getentropy(b, n) (kv_w_getrandom((b), (n), 0) == (ssize_t)(n) ? 0 : -1)
#define timegm _mkgmtime
#define _SC_NPROCESSORS_ONLN 84
#define sysconf(que) kv_w_procesadores()

#endif
