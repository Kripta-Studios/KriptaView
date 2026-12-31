/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar en el propio fichero sin poder perderlo. La versión nueva se escribe en un fichero sin nombre de la misma
 * carpeta: si el programa o el equipo se paran a mitad, el sistema lo descarta solo. Cuando está entero en el disco se le
 * da nombre y se pone en el sitio del original en un solo paso. */
#include "sitio.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

#define PARCIAL ".kriptaview."

static void tomar(const struct stat *st, huella *h) {
    *h = (huella){st->st_dev, st->st_ino, st->st_size, st->st_mtim.tv_sec, st->st_mtim.tv_nsec};
}

bool leer_huella(const char *ruta, huella *h) {
    struct stat st;
    if (stat(ruta, &st) || !S_ISREG(st.st_mode)) return false;
    tomar(&st, h);
    return true;
}

static bool igual(const huella *a, const huella *b) {
    return a->disco == b->disco && a->nodo == b->nodo && a->tam == b->tam && a->segundos == b->segundos && a->nanos == b->nanos;
}

bool es_lo_abierto(const huella *h, const kv_doc *d) {
    int64_t tam, segundos, nanos;
    return kv_doc_fichero(d, &tam, &segundos, &nanos) && h->tam == tam && h->segundos == segundos && h->nanos == nanos;
}

static char *carpeta_de(const char *ruta) {
    char *s = strdup(ruta), *barra = s ? strrchr(s, '/') : NULL;
    if (barra) barra[barra == s] = 0;
    return s;
}

bool puede_escribirse(const char *ruta) {
    char *real = realpath(ruta, NULL), *carpeta = real ? carpeta_de(real) : NULL;
    bool si = carpeta && access(real, W_OK) == 0 && access(carpeta, W_OK | X_OK) == 0;
    free(carpeta);
    free(real);
    return si;
}

static sitio_err motivo(int e) {
    if (e == ENOSPC || e == EDQUOT || e == EFBIG) return SITIO_SIN_ESPACIO;
    if (e == EACCES || e == EPERM || e == EROFS) return SITIO_SIN_PERMISO;
    return SITIO_FALLO;
}

/* Las etiquetas y las listas de acceso, si el sistema de ficheros las admite. Lo que no se pueda copiar no impide guardar. */
static void copiar_atributos(int de, int a) {
    char nombres[4096], valor[4096];
    ssize_t n = flistxattr(de, nombres, sizeof(nombres));
    for (ssize_t i = 0; i < n; i += (ssize_t)strlen(nombres+i)+1) {
        ssize_t k = fgetxattr(de, nombres+i, valor, sizeof(valor));
        if (k >= 0 && fsetxattr(a, nombres+i, valor, (size_t)k, 0)) continue;
    }
}

/* Un corte de luz puede dejar un parcial donde no los hay sin nombre. Se quitan los nuestros de hace más de una hora: uno
 * más nuevo puede ser de otra ventana que está guardando ahora. */
static void limpiar(const char *carpeta) {
    DIR *d = opendir(carpeta);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        struct stat st;
        if (strncmp(e->d_name, PARCIAL, strlen(PARCIAL)) || strlen(e->d_name) != strlen(PARCIAL)+6) continue;
        if (!fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
            st.st_mtime < time(NULL)-3600) unlinkat(dirfd(d), e->d_name, 0);
    }
    closedir(d);
}

/* Un nombre libre junto al original, oculto. */
static bool nombrar(int fd, const char *real, char *parcial, size_t tope) {
    const char *barra = strrchr(real, '/');
    char origen[64];
    snprintf(origen, sizeof(origen), "/proc/self/fd/%d", fd);
    for (unsigned i = 0; i < 100; i++) {
        int n = snprintf(parcial, tope, "%.*s/" PARCIAL "%06x", (int)(barra-real), real, ((unsigned)getpid()*100+i) & 0xffffff);
        if (n < 0 || (size_t)n >= tope) { errno = ENAMETOOLONG; return false; }
        if (!linkat(AT_FDCWD, origen, AT_FDCWD, parcial, AT_SYMLINK_FOLLOW)) return true;
        if (errno != EEXIST) return false;
    }
    return false;
}

sitio_err sustituir_fichero(const char *ruta, huella *h, bool (*escribir)(void *ctx, int fd), void *ctx) {
    char *real = realpath(ruta, NULL); /* un enlace simbólico sigue siéndolo */
    if (!real) return errno == ENOENT ? SITIO_CAMBIADO : motivo(errno);
    char *carpeta = carpeta_de(real), parcial[PATH_MAX+256] = "";
    sitio_err r = SITIO_FALLO;
    bool con_nombre = false, anonimo = true;
    int fd = -1, dir = -1, original = open(real, O_RDONLY | O_CLOEXEC);
    struct stat st;
    huella actual;
    if (original < 0 || !carpeta || fstat(original, &st)) { r = original < 0 ? motivo(errno) : SITIO_FALLO; goto fin; }
    tomar(&st, &actual);
    if (!igual(&actual, h)) { r = SITIO_CAMBIADO; goto fin; }
    if (access(real, W_OK)) { r = motivo(errno); goto fin; }
    dir = open(carpeta, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    limpiar(carpeta);
otra:
    if (anonimo) fd = open(carpeta, O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0 && (!anonimo || errno == EOPNOTSUPP || errno == EISDIR || errno == EINVAL || errno == ENOENT)) {
        /* Hay sistemas de ficheros que no los tienen sin nombre: discos en red, memorias USB. */
        int n = snprintf(parcial, sizeof(parcial), "%s/" PARCIAL "XXXXXX", carpeta);
        if (n > 0 && (size_t)n < sizeof(parcial)) fd = mkostemp(parcial, O_CLOEXEC);
        con_nombre = fd >= 0;
    }
    if (fd < 0) { r = motivo(errno); goto fin; }
    errno = 0;
    if (!escribir(ctx, fd)) {
        r = errno == ENOSPC || errno == EDQUOT || errno == EFBIG ? SITIO_SIN_ESPACIO : SITIO_DATOS;
        goto fin;
    }
    copiar_atributos(original, fd);
    /* Lo que diga el fichero, no el proceso: una carpeta con setgid le pone su propio grupo. */
    struct stat suyo;
    if (fstat(fd, &suyo)) { r = motivo(errno); goto fin; }
    if ((suyo.st_uid != st.st_uid || suyo.st_gid != st.st_gid) && fchown(fd, st.st_uid, st.st_gid) &&
        fchown(fd, (uid_t)-1, st.st_gid)) { /* el dueño pasa a ser quien guarda */ }
    /* Si el grupo no ha podido ser el mismo, lo que se le permitía no pasa a otro. */
    mode_t modo = st.st_mode & 07777;
    if (fstat(fd, &suyo) || suyo.st_gid != st.st_gid) modo &= (mode_t)~(S_IRWXG | S_ISGID);
    if (suyo.st_uid != st.st_uid) modo &= (mode_t)~S_ISUID;
    if (fchmod(fd, modo) && errno != EPERM && errno != EOPNOTSUPP) { r = motivo(errno); goto fin; }
    if (fsync(fd)) { r = motivo(errno); goto fin; }
    if (!con_nombre) {
        if (!nombrar(fd, real, parcial, sizeof(parcial))) {
            r = motivo(errno);
            if (r == SITIO_SIN_ESPACIO) goto fin;
            /* Se puede escribir sin nombre, pero no dárselo después: sin /proc, o según el sistema de ficheros. */
            close(fd);
            fd = -1;
            anonimo = false;
            goto otra;
        }
        con_nombre = true;
    }
    huella ahora;
    if (!leer_huella(real, &ahora) || !igual(&ahora, h)) { r = SITIO_CAMBIADO; goto fin; }
    if (rename(parcial, real)) { r = motivo(errno); goto fin; }
    con_nombre = false;
    if (dir >= 0) fsync(dir);
    /* Cerrado ya: en red, la fecha puede cambiar al cerrarlo. Y si no es el nuestro, alguien lo ha cambiado justo ahora. */
    bool medido = !fstat(fd, &suyo);
    close(fd);
    fd = -1;
    if (!leer_huella(real, h) || !medido || h->disco != suyo.st_dev || h->nodo != suyo.st_ino || h->tam != suyo.st_size)
        *h = (huella){0};
    r = SITIO_BIEN;
fin:
    if (con_nombre) unlink(parcial);
    if (fd >= 0) close(fd);
    if (dir >= 0) close(dir);
    if (original >= 0) close(original);
    free(carpeta);
    free(real);
    return r;
}
