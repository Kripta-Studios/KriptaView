/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar en el propio fichero, sin interfaz: en cada fallo el original queda byte a byte como estaba y sin restos al lado. */
#include "sitio.h"
#include "prueba.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <limits.h>
#include <time.h>
#include <unistd.h>

static char base[4096], ruta[8192];
static const char viejo[] = "el original, tal y como estaba";
static const char nuevo[] = "la version nueva, algo mas larga que la de antes";

static bool poner(const char *r, const char *s) {
    int fd = open(r, O_WRONLY | O_CREAT | O_TRUNC, 0640);
    if (fd < 0) return false;
    bool bien = write(fd, s, strlen(s)) == (ssize_t)strlen(s);
    return !close(fd) && bien;
}

static bool dice(const char *r, const char *s) {
    char b[256];
    int fd = open(r, O_RDONLY);
    ssize_t n = fd < 0 ? -1 : read(fd, b, sizeof(b));
    if (fd >= 0) close(fd);
    return n == (ssize_t)strlen(s) && !memcmp(b, s, (size_t)n);
}

static int ficheros(void) {
    DIR *d = opendir(base);
    int n = 0;
    if (!d) return -1;
    while (readdir(d)) n++;
    closedir(d);
    return n-2;
}

static huella empezar(void) {
    huella h = {0};
    chmod(ruta, 0640);
    COMPROBAR(poner(ruta, viejo) && leer_huella(ruta, &h), "preparar el fichero");
    return h;
}

/* Lo que se escribe, y lo que pasa a mitad. */
typedef struct guion { bool rechazar, morir, llenar; } guion;

static bool escribir(void *ctx, int fd) {
    const guion *g = ctx;
    size_t medio = sizeof(nuevo)/2;
    if (write(fd, nuevo, medio) != (ssize_t)medio) return false;
    if (g && g->rechazar) return false;
    if (g && g->morir) raise(SIGKILL);
    if (g && g->llenar) {
        static const char bloque[65536];
        for (int i = 0; i < 64; i++) if (write(fd, bloque, sizeof(bloque)) < 0) return false;
        return true;
    }
    return write(fd, nuevo+medio, strlen(nuevo)-medio) == (ssize_t)(strlen(nuevo)-medio);
}

static bool otro_cambia(void *ctx, int fd) {
    return escribir(NULL, fd) && poner(ctx, "lo ha escrito otro programa");
}

static void intacto(const char *caso) {
    COMPROBAR(dice(ruta, viejo), "%s: el original no cambia", caso);
    COMPROBAR(ficheros() == 1, "%s: no quedan restos (%d ficheros)", caso, ficheros());
}

static void bien(void) {
    huella h = empezar();
    chmod(ruta, 0604);
    leer_huella(ruta, &h);
    bool etiquetas = !setxattr(ruta, "user.kv", "si", 2, 0);
    leer_huella(ruta, &h);
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN && dice(ruta, nuevo), "sustituir el fichero");
    struct stat st;
    char s[8];
    COMPROBAR(!stat(ruta, &st) && (st.st_mode & 0777) == 0604, "conservar los permisos");
    COMPROBAR(!etiquetas || getxattr(ruta, "user.kv", s, sizeof(s)) == 2, "conservar los atributos");
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN && ficheros() == 1, "guardar otra vez seguida");
}

static void enlace(void) {
    char otro[8300];
    snprintf(otro, sizeof(otro), "%s/enlace.pdf", base);
    huella h = empezar();
    struct stat st;
    COMPROBAR(!symlink(ruta, otro) && sustituir_fichero(otro, &h, escribir, NULL) == SITIO_BIEN, "guardar por un enlace");
    COMPROBAR(!lstat(otro, &st) && S_ISLNK(st.st_mode) && dice(ruta, nuevo), "el enlace sigue siendo un enlace");
    unlink(otro);
}

static void sin_permiso(void) {
    if (!geteuid()) { puts("con root no se puede comprobar la falta de permisos"); return; }
    huella h = empezar();
    chmod(ruta, 0440);
    leer_huella(ruta, &h);
    COMPROBAR(!puede_escribirse(ruta) && sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_SIN_PERMISO, "solo lectura");
    intacto("solo lectura");
    h = empezar();
    chmod(base, 0550);
    COMPROBAR(!puede_escribirse(ruta) && sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_SIN_PERMISO, "carpeta sin permiso");
    chmod(base, 0750);
    intacto("carpeta sin permiso");
}

static void abierto(void) {
    huella h = empezar();
    int fd = open(ruta, O_RDONLY);
    char b[256];
    flock(fd, LOCK_EX | LOCK_NB);
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN && dice(ruta, nuevo), "abierto por otro programa");
    COMPROBAR(read(fd, b, sizeof(b)) == (ssize_t)strlen(viejo) && !memcmp(b, viejo, strlen(viejo)),
              "quien lo tenia abierto sigue leyendo el suyo, entero");
    close(fd);
    h = empezar();
    COMPROBAR(sustituir_fichero(ruta, &h, otro_cambia, ruta) == SITIO_CAMBIADO && dice(ruta, "lo ha escrito otro programa") &&
              ficheros() == 1, "no pisar lo que otro escribe mientras tanto");
    h = empezar();
    poner(ruta, "cambiado antes de guardar");
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_CAMBIADO && dice(ruta, "cambiado antes de guardar"),
              "no pisar lo que otro ya ha escrito");
    h = empezar();
    unlink(ruta);
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_CAMBIADO && !ficheros(), "no resucitar uno borrado");
}

static void rechazado(void) {
    huella h = empezar();
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, &(guion){.rechazar=true}) == SITIO_DATOS, "contenido rechazado");
    intacto("contenido rechazado");
}

/* Un límite de tamaño da el mismo corte a mitad de escritura que un disco lleno, sin tener que llenar ninguno. */
static void lleno(void) {
    huella h = empezar();
    pid_t hijo = fork();
    if (!hijo) {
        signal(SIGXFSZ, SIG_IGN);
        struct rlimit l = {100000, 100000};
        setrlimit(RLIMIT_FSIZE, &l);
        _exit(sustituir_fichero(ruta, &h, escribir, &(guion){.llenar=true}) == SITIO_SIN_ESPACIO ? 0 : 1);
    }
    int r = -1;
    COMPROBAR(hijo > 0 && waitpid(hijo, &r, 0) == hijo && WIFEXITED(r) && !WEXITSTATUS(r), "sin espacio");
    intacto("sin espacio");
}

static void corte(void) {
    huella h = empezar();
    pid_t hijo = fork();
    if (!hijo) _exit(sustituir_fichero(ruta, &h, escribir, &(guion){.morir=true}));
    int r = 0;
    COMPROBAR(hijo > 0 && waitpid(hijo, &r, 0) == hijo && WIFSIGNALED(r), "morir a mitad de escribir");
    int fd = open(base, O_TMPFILE | O_RDWR, 0600);
    if (fd < 0) puts("esta carpeta no admite ficheros sin nombre: puede quedar un resto oculto");
    else close(fd);
    COMPROBAR(dice(ruta, viejo), "corte a mitad: el original no cambia");
    COMPROBAR(fd < 0 || ficheros() == 1, "corte a mitad: no quedan restos");
}

static bool sin_enlace, sin_dueno;

/* Sustituyen a las del sistema en todo el programa. */
int linkat(int de, const char *a, int en, const char *b, int marcas) {
    if (sin_enlace) { errno = ENOENT; return -1; }
    return (int)syscall(SYS_linkat, de, a, en, b, marcas);
}

int fchown(int fd, uid_t u, gid_t g) {
    if (sin_dueno) { errno = EPERM; return -1; }
    return (int)syscall(SYS_fchown, fd, u, g);
}

static void sin_poder_nombrar(void) {
    huella h = empezar();
    sin_enlace = true;
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN && dice(ruta, nuevo) && ficheros() == 1,
              "guardar donde no se puede dar nombre después");
    h = empezar();
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, &(guion){.rechazar=true}) == SITIO_DATOS, "y rechazarlo");
    intacto("sin nombre posterior y rechazado");
    sin_enlace = false;
}

/* Otro grupo no gana los permisos que tenía el del original. */
static void otro_grupo(void) {
    gid_t g[64];
    int n = getgroups(64, g);
    huella h = empezar();
    int i = 0;
    while (i < n && (g[i] == getegid() || chown(ruta, (uid_t)-1, g[i]))) i++;
    if (i >= n) { puts("sin otro grupo con el que probar los permisos"); return; }
    chmod(ruta, 0664);
    struct stat st;
    sin_dueno = true;
    COMPROBAR(leer_huella(ruta, &h) && sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN, "guardar sin poder poner el grupo");
    sin_dueno = false;
    COMPROBAR(!stat(ruta, &st) && (st.st_mode & 0777) == 0604, "permisos con otro grupo: %o", st.st_mode & 0777);
    h = empezar();
    COMPROBAR(!chown(ruta, (uid_t)-1, g[i]) && !chmod(ruta, 0664) && leer_huella(ruta, &h) &&
              sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN && !stat(ruta, &st) &&
              (st.st_mode & 0777) == 0664 && st.st_gid == g[i], "conservar el grupo y sus permisos");
    unlink(ruta);
    /* En una carpeta compartida lo nuevo nace con el grupo de la carpeta, no con el del original. */
    struct stat antes;
    COMPROBAR(!stat(base, &antes) && !chown(base, (uid_t)-1, g[i]) && !chmod(base, 02770), "carpeta con setgid");
    h = empezar();
    COMPROBAR(!chown(ruta, (uid_t)-1, getegid()) && !chmod(ruta, 0664) && leer_huella(ruta, &h) &&
              sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN && !stat(ruta, &st) &&
              (st.st_mode & 0777) == 0664 && st.st_gid == getegid(), "el grupo del original, no el de la carpeta");
    COMPROBAR(!chmod(base, 0700) && !chown(base, (uid_t)-1, antes.st_gid), "dejar la carpeta como estaba");
    unlink(ruta);
}

/* Lo que dejó un corte se quita al volver a guardar ahí. Lo reciente y lo ajeno, no. */
static void restos(void) {
    char viejos[3][sizeof(base)+32];
    const char *nombres[] = {".kriptaview.abc123", ".kriptaview.def456", ".kriptaview.notas"};
    huella h = empezar();
    struct timeval ayer[2] = {{.tv_sec=time(NULL)-86400}, {.tv_sec=time(NULL)-86400}};
    for (int i = 0; i < 3; i++) {
        snprintf(viejos[i], sizeof(viejos[i]), "%s/%s", base, nombres[i]);
        poner(viejos[i], viejo);
        if (i != 1) utimes(viejos[i], ayer);
    }
    COMPROBAR(sustituir_fichero(ruta, &h, escribir, NULL) == SITIO_BIEN, "guardar con restos al lado");
    COMPROBAR(access(viejos[0], F_OK) && !access(viejos[1], F_OK) && !access(viejos[2], F_OK),
              "solo se quita el resto antiguo");
    for (int i = 0; i < 3; i++) unlink(viejos[i]);
}

static void nombre_largo(void) {
    char otro[8500], n[252];
    memset(n, 'a', sizeof(n)-1);
    n[sizeof(n)-1] = 0;
    snprintf(otro, sizeof(otro), "%s/%s.pdf", base, n);
    huella h;
    for (int i = 0; i < 2; i++) {
        sin_enlace = i;
        COMPROBAR(poner(otro, viejo) && leer_huella(otro, &h) && sustituir_fichero(otro, &h, escribir, NULL) == SITIO_BIEN &&
                  dice(otro, nuevo), "nombre de 255 letras%s", i ? ", sin poder dar nombre después" : "");
    }
    sin_enlace = false;
    unlink(otro);
}

/* Se apunta la huella, otro programa lo acorta, se abre así y luego lo repone con su fecha: la huella es la del bueno, pero lo que
 * se abrió no. Con ceros en medio y el final entero no hay nada roto que lo delate. */
static void cortado(bool en_medio) {
    enum { MEDIO = 60000 };
    static const char CABEZA[] = "%PDF-1.4\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
        "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] >>\nendobj\n"
        "4 0 obj\n<< /Length 60000 >>\nstream\n";
    const size_t c = strlen(CABEZA);
    char *b = malloc(c + MEDIO + 1000);
    if (!b) abort();
    memcpy(b, CABEZA, c);
    memset(b + c, 32, MEDIO);
    size_t n = c + MEDIO, x = n + (size_t)sprintf(b + n, "\nendstream\nendobj\n");
    n = x + (size_t)sprintf(b + x, "xref\n0 5\n0000000000 65535 f \n");
    for (int i = 1; i < 5; i++) {
        char o[16];
        snprintf(o, sizeof(o), "\n%d 0 obj", i);
        n += (size_t)sprintf(b + n, "%010d 00000 n \n", (int)(strstr(b, o) + 1 - b));
    }
    n += (size_t)sprintf(b + n, "trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n%zu\n%%%%EOF\n", x);
    static const char ceros[4096];
    const struct timespec vieja[2] = {{1000000000, 0}, {1000000000, 0}};
    huella h, otra;
    int fd = open(ruta, O_RDWR | O_CREAT | O_TRUNC, 0640);
    COMPROBAR(fd >= 0 && write(fd, b, n) == (ssize_t)n && !futimens(fd, vieja) && leer_huella(ruta, &h), "preparar el PDF");
    kv_doc *d = kv_doc_abrir(ruta, NULL);
    COMPROBAR(d && es_lo_abierto(&h, d), "sin tocarlo es el que se abrió");
    kv_doc_cerrar(d);
    COMPROBAR(en_medio ? pwrite(fd, ceros, sizeof(ceros), (off_t)c + 100) == (ssize_t)sizeof(ceros) : !ftruncate(fd, (off_t)(c + 100)), "estropearlo");
    d = kv_doc_abrir(ruta, NULL);
    COMPROBAR(pwrite(fd, b, n, 0) == (ssize_t)n && !futimens(fd, vieja) && !close(fd), "reponerlo");
    COMPROBAR(d && leer_huella(ruta, &otra) && !memcmp(&h, &otra, sizeof(h)), "la huella vuelve a ser la misma");
    COMPROBAR(!es_lo_abierto(&h, d), "%s: se ve que no es lo que se abrió", en_medio ? "con ceros en medio" : "cortado");
    kv_doc_cerrar(d);
    free(b);
}

int main(void) {
    const char *t = getenv("TMPDIR");
    snprintf(base, sizeof(base), "%s/kv-sitio.XXXXXX", t && *t ? t : "/tmp");
    if (!mkdtemp(base)) return 1;
    snprintf(ruta, sizeof(ruta), "%s/muestra.pdf", base);
    bien();
    enlace();
    sin_permiso();
    abierto();
    rechazado();
    lleno();
    corte();
    nombre_largo();
    sin_poder_nombrar();
    otro_grupo();
    restos();
    cortado(false);
    cortado(true);
    unlink(ruta);
    rmdir(base);
    return fallos ? 1 : 0;
}
