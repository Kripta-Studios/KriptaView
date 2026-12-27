/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF en FAT32: no hay fecha del último toque y la de modificación va de dos en dos segundos. Otro programa le pone un trozo a
 * cero, lo rellena igual y le devuelve su fecha, justo cuando más daño hace. Solo en Linux: fstat, fstatfs y pread pasan por aquí
 * (--wrap). */
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#include "esperar.h"
#include "prueba.h"

enum { MB = 1 << 20 };
static struct {
    char ruta[300];
    uint8_t *b;
    size_t n;
    struct timespec fecha;
    struct stat st;
    off_t hueco; /* el trozo a cero, de 1 MB */
    int leidas;  /* veces que hay que leerlo así antes de reponerlo; 0, nada que hacer */
    off_t corte; /* en vez de eso, se acorta hasta aquí justo antes de leer lo que sigue, y se repone nada más leerlo */
    bool tarde;  /* no se repone hasta que han pasado los dos segundos de su fecha */
    int golpes;  /* las veces que se ha repuesto */
    bool a_cero;
} f;

int __real_fstat(int fd, struct stat *s);
int __wrap_fstat(int fd, struct stat *s);
int __real_fstatfs(int fd, struct statfs *s);
int __wrap_fstatfs(int fd, struct statfs *s);
ssize_t __real_pread(int fd, void *b, size_t n, off_t pos);
ssize_t __wrap_pread(int fd, void *b, size_t n, off_t pos);
ssize_t __wrap___pread_chk(int fd, void *b, size_t n, off_t pos, size_t cabe);

static bool es(int fd) {
    struct stat s;
    return __real_fstat(fd, &s) == 0 && s.st_ino == f.st.st_ino && s.st_dev == f.st.st_dev;
}

int __wrap_fstat(int fd, struct stat *s) {
    int r = __real_fstat(fd, s);
    if (r == 0 && s->st_ino == f.st.st_ino && s->st_dev == f.st.st_dev) {
        s->st_mtim = (struct timespec){s->st_mtim.tv_sec & ~(time_t)1, 0};
        s->st_ctim = s->st_mtim;
    }
    return r;
}

int __wrap_fstatfs(int fd, struct statfs *s) {
    int r = __real_fstatfs(fd, s);
    if (r == 0 && es(fd)) s->f_type = 0x4d44;
    return r;
}

static void poner(bool ceros) {
    static const uint8_t cero[MB];
    int fd = open(f.ruta, O_WRONLY);
    if (fd < 0 || pwrite(fd, ceros ? cero : f.b + f.hueco, MB, f.hueco) != MB) abort();
    const struct timespec t[2] = {f.fecha, f.fecha};
    if ((!ceros && futimens(fd, t)) || close(fd)) abort();
}

static void entero(void) {
    int fd = open(f.ruta, O_WRONLY);
    const struct timespec t[2] = {f.fecha, f.fecha};
    if (fd < 0 || pwrite(fd, f.b, f.n, 0) != (ssize_t)f.n || futimens(fd, t) || close(fd)) abort();
}

static double hora(void) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static void hasta(double t) { ESPERAR(hora() >= t); }

static void reponer(void) {
    if (f.tarde) hasta((double)f.fecha.tv_sec + 2.1);
    poner(false);
    f.golpes++;
}

ssize_t __wrap_pread(int fd, void *b, size_t n, off_t pos) {
    if (f.corte && pos == f.corte && es(fd)) {
        if (truncate(f.ruta, f.corte)) abort();
        ssize_t r = __real_pread(fd, b, n, pos);
        f.corte = 0;
        entero();
        f.golpes++;
        return r;
    }
    if ((f.leidas == 0 && !f.a_cero) || !es(fd)) return __real_pread(fd, b, n, pos);
    if (!f.a_cero) poner(f.a_cero = true);
    else if (f.leidas == 0 && pos != f.hueco) { /* ya se ha leído, y ahora se lee otra cosa */
        reponer();
        f.a_cero = false;
    }
    ssize_t r = __real_pread(fd, b, n, pos);
    if (f.a_cero && pos <= f.hueco && pos + r >= f.hueco + MB) {
        f.leidas--;
        if (f.leidas == 0 && pos + r > f.hueco + MB) { /* de una vez con lo de detrás */
            reponer();
            f.a_cero = false;
        }
    }
    return r;
}

ssize_t __wrap___pread_chk(int fd, void *b, size_t n, off_t pos, size_t cabe) {
    return n > cabe ? -1 : __wrap_pread(fd, b, n, pos);
}

/* Una página y detrás `relleno` MB que nadie usa. Con `fecha` 0, la que le toque. */
static void escribir(size_t relleno, time_t fecha) {
    char *s = malloc(relleno * MB + 100);
    if (!s) abort();
    size_t k = (size_t)snprintf(s, 100, "<< /Length %zu >>\nstream\n", relleno * MB);
    memset(s + k, ' ', relleno * MB);
    memcpy(s + k + relleno * MB, "\nendstream", 10);
    static const char *const o[] = {"<< /Type /Catalog /Pages 2 0 R >>",
                                    "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >>",
                                    "<< /Type /Page /Parent 2 0 R >>"};
    const trozo t[] = {{(const uint8_t *)o[0], strlen(o[0])}, {(const uint8_t *)o[1], strlen(o[1])},
                       {(const uint8_t *)o[2], strlen(o[2])}, {(uint8_t *)s, k + relleno * MB + 10}};
    free(f.b);
    f.b = pdf_trozos(t, 4, "", &f.n);
    free(s);
    f.st = (struct stat){0};
    f.a_cero = false;
    f.leidas = f.golpes = 0;
    int fd = open(f.ruta, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0 || pwrite(fd, f.b, f.n, 0) != (ssize_t)f.n) abort();
    f.fecha = (struct timespec){fecha, 0};
    const struct timespec ts[2] = {f.fecha, f.fecha};
    if ((fecha && futimens(fd, ts)) || __real_fstat(fd, &f.st) || close(fd)) abort();
    f.fecha = (struct timespec){f.st.st_mtim.tv_sec & ~(time_t)1, 0};
}

/* La copia, si la hay, lleva delante el fichero de verdad. */
static void mirar(const char *que, kv_err e, const char *copia, bool siempre) {
    COMPROBAR(e == KV_OK || (e == KV_E_CAMBIADO && !siempre), "%s: da %d", que, (int)e);
    if (e == KV_OK) COMPROBAR(empieza_por(copia, f.b, f.n), "%s: se da por buena una copia con ceros", que);
    printf("%s: %s\n", que, e == KV_OK ? "sale bien" : "avisa");
    remove(copia);
}

/* Todo dentro de los dos segundos en los que la fecha no cambia. */
static void *a_la_vez(void *p) {
    const double t = (double)f.fecha.tv_sec;
    (void)p;
    hasta(t + 0.9);
    poner(true);
    hasta(t + 1.85);
    poner(false);
    return NULL;
}

int main(void) {
    char copia[320];
    snprintf(f.ruta, sizeof(f.ruta), "%s/kv_fat_%d.pdf", KV_TMP, (int)getpid());
    snprintf(copia, sizeof(copia), "%s.copia", f.ruta);
    kv_nota_nueva nueva = {.pagina = 0, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
    const kv_edicion x = {.nuevas = &nueva, .n_nuevas = 1};
    f.hueco = 8 * MB;

    /* recién escrito, al empezar un tramo de dos segundos */
    hasta((double)(((time_t)hora() | 1) + 1));
    escribir(17, 0);
    kv_doc *d = kv_doc_abrir(f.ruta, NULL);
    if (!d) abort();
    pthread_t h;
    if (pthread_create(&h, NULL, a_la_vez, NULL) != 0) abort();
    kv_err e = kv_doc_guardar(d, &x, copia, -1);
    pthread_join(h, NULL);
    mirar("recién escrito", e, copia, false);
    kv_doc_cerrar(d);

    /* de hace años: a cero las dos veces que se lee para apartarlo, y repuesto antes de acabar */
    escribir(17, 1000000000);
    d = kv_doc_abrir(f.ruta, NULL);
    if (!d) abort();
    f.leidas = 2;
    e = kv_doc_guardar(d, &x, copia, -1);
    COMPROBAR(f.a_cero || f.golpes, "nadie lo ha cambiado");
    mirar("entre lectura y lectura", e, copia, false); /* y si el otro no ha acabado, avisa */
    kv_doc_cerrar(d);

    /* pequeño, que se copia a memoria al abrirlo */
    f.hueco = MB;
    escribir(4, 1000000000);
    f.leidas = 1;
    d = kv_doc_abrir(f.ruta, NULL);
    COMPROBAR(d && f.golpes == 1, "nadie lo ha cambiado: %d", f.golpes);
    if (d) {
        COMPROBAR(!kv_doc_cambiado(d), "se da por cambiado");
        mirar("al abrir uno pequeño", kv_doc_copiar(d, copia, -1), copia, true);
    }
    kv_doc_cerrar(d);

    /* recién escrito, a cero dentro de los dos segundos de su fecha y repuesto cuando ya han pasado, aún leyéndolo */
    hasta(2 * floor(hora() / 2) + 2.05);
    escribir(4, 0);
    f.leidas = 1;
    f.tarde = true;
    d = kv_doc_abrir(f.ruta, NULL);
    f.tarde = false;
    COMPROBAR(d && f.golpes == 1, "nadie lo ha cambiado: %d", f.golpes);
    if (d) mirar("repuesto tarde", kv_doc_guardar(d, &x, copia, -1), copia, false);
    kv_doc_cerrar(d);

    /* abierto cuando aún tenía ceros, y repuesto después sin que se mueva la fecha */
    escribir(4, 1000000000);
    poner(true);
    const struct timespec suya[2] = {f.fecha, f.fecha};
    if (utimensat(AT_FDCWD, f.ruta, suya, 0)) abort();
    d = kv_doc_abrir(f.ruta, NULL);
    poner(false);
    if (d) mirar("repuesto después de abrir", kv_doc_guardar(d, &x, copia, -1), copia, false);
    COMPROBAR(d && kv_doc_guardar(d, &x, copia, -1) == KV_E_CAMBIADO, "y a la segunda se guarda");
    remove(copia);
    COMPROBAR(d && kv_doc_cambiado(d), "no se dice que ha cambiado");
    kv_doc_cerrar(d);

    /* sin cabecera, que se le pone al repararlo: si nadie lo toca, se puede guardar */
    escribir(4, 1000000000);
    int fd = open(f.ruta, O_WRONLY);
    if (fd < 0 || pwrite(fd, "%xxx-", 5, 0) != 5 || close(fd) || utimensat(AT_FDCWD, f.ruta, suya, 0)) abort();
    d = kv_doc_abrir(f.ruta, NULL);
    COMPROBAR(d && !kv_doc_cambiado(d) && kv_doc_guardable(d) == KV_OK && kv_doc_guardar(d, &x, copia, -1) == KV_OK && !kv_doc_cambiado(d),
              "sin cabecera: se da por cambiado");
    kv_doc_cerrar(d);
    remove(copia);

    /* y el mismo, acortado mientras se copia: lo que se ha abierto no está entero */
    escribir(4, 1000000000);
    f.corte = 3 * MB;
    d = kv_doc_abrir(f.ruta, NULL);
    COMPROBAR(d && f.golpes == 1, "nadie lo ha acortado: %d", f.golpes);
    if (d) mirar("acortado al abrir", kv_doc_guardar(d, &x, copia, -1), copia, false);
    kv_doc_cerrar(d);

    remove(f.ruta);
    free(f.b);
    return fallos != 0;
}
