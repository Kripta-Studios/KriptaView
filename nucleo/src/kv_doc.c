/* SPDX-License-Identifier: AGPL-3.0-only */
/* Documento: abrir, tamaños de página, metadatos y dibujo (con el giro y el tema del usuario). */
#include "kv_ajeno.h"
#include "kv_color.h"
#include "kv_espera.h"
#include "kv_hilo.h"
#include "kv_memoria.h"

#include <time.h>
#if defined(__APPLE__)
#include <sys/clonefile.h>
#include <sys/mount.h>
#elif defined(__linux__) || defined(__EMSCRIPTEN__)
#include <sys/vfs.h>
#endif

void kv_caja_visible(const bp_page_resolved *p, double c[4]) {
    const double *m = p->media_box, *b = p->has_crop_box ? p->crop_box : m;
    c[0] = fmin(b[0], b[2]);
    c[1] = fmin(b[1], b[3]);
    c[2] = fmax(b[0], b[2]);
    c[3] = fmax(b[1], b[3]);
    /* de una /CropBox que se sale de la /MediaBox, como bp_resolve_page, lo que tengan en común, si es algo */
    const double x0 = fmax(c[0], fmin(m[0], m[2])), y0 = fmax(c[1], fmin(m[1], m[3]));
    const double x1 = fmin(c[2], fmax(m[0], m[2])), y1 = fmin(c[3], fmax(m[1], m[3]));
    if (x1 - x0 > 1.0 && y1 - y0 > 1.0) {
        c[0] = x0;
        c[1] = y0;
        c[2] = x1;
        c[3] = y1;
    }
    /* los mismos valores de reserva que usa el dibujo del motor */
    if (!(c[2] - c[0] > 1e-9)) c[2] = c[0] + 612.0;
    if (!(c[3] - c[1] > 1e-9)) c[3] = c[1] + 792.0;
}

static double unidad(double u) { return u > 0.0 && u < 1e6 ? u : 1.0; }

bp_mat kv_matriz_pagina(const bp_page_resolved *p) {
    double c[4], u = unidad(p->user_unit);
    kv_caja_visible(p, c);
    switch (((p->rotate % 360) + 360) % 360) {
    case 90:  return (bp_mat){0.0, u, u, 0.0, -c[1] * u, -c[0] * u};
    case 180: return (bp_mat){-u, 0.0, 0.0, u, c[2] * u, -c[1] * u};
    case 270: return (bp_mat){0.0, -u, -u, 0.0, c[3] * u, c[2] * u};
    default:  return (bp_mat){u, 0.0, 0.0, -u, -c[0] * u, c[3] * u};
    }
}

/* false si la página no existe o no se puede leer: queda en carta. */
static bool medir(bp_doc *b, int pagina, float t[2]) {
    bp_page_box c;
    t[0] = 612.0f;
    t[1] = 792.0f;
    if (bp_page_info(b, pagina, &c) != 0) return false;
    double w = fabs(c.x1 - c.x0), h = fabs(c.y1 - c.y0), u = unidad(c.user_unit);
    if (!(w > 1e-9)) w = 612.0;
    if (!(h > 1e-9)) h = 792.0;
    if (c.rotate % 180 != 0) { double s = w; w = h; h = s; }
    /* topes para que una página absurda no desborde la disposición */
    t[0] = (float)fmin(fmax(w * u, 1.0), 1e6);
    t[1] = (float)fmin(fmax(h * u, 1.0), 1e6);
    return true;
}

void kv_ceder(kv_doc *d) {
    pthread_mutex_lock(&d->mu_turno);
    if (atomic_load(&d->esperan) > 0) pthread_cond_wait(&d->cv_turno, &d->mu_turno);
    pthread_mutex_unlock(&d->mu_turno);
}

enum { PERDIDAS = 64 }; /* seguidas */

int kv_espera_memoria = 400;

bool kv_esperar_memoria(kv_doc *d, int veces) {
    const double hasta = ahora_ms() + (double)kv_espera_memoria * veces;
    struct timespec fin = {.tv_sec = (time_t)(hasta / 1e3)};
    fin.tv_nsec = (long)((hasta - (double)fin.tv_sec * 1e3) * 1e6);
    pthread_mutex_lock(&d->mu_turno);
    while (!atomic_load(&d->cerrando) && kv_cond_esperar(&d->mu_turno, &d->cv_turno, fin)) {}
    pthread_mutex_unlock(&d->mu_turno);
    return !atomic_load(&d->cerrando);
}

static void *hilo_tamanos(void *arg) {
    kv_doc *d = arg;
    enum { INTENTOS = 12 }; /* unos 30 s en total */
    int i = atomic_load(&d->n_tam), malas = 0, sin_memoria = 0;
    while (i < d->n && !atomic_load(&d->cerrando)) {
        bp_doc *b = kv_lectura_tomar(d);
        if (!b) {
            if (++sin_memoria > INTENTOS || !kv_archivo_entero(d) || !kv_esperar_memoria(d, sin_memoria)) break;
            continue;
        }
        int hasta = i + 64 < d->n ? i + 64 : d->n;
        bool falta;
        do {
            const bool bien = medir(b, i, d->tam + 2 * (size_t)i);
            falta = sin_memoria < INTENTOS && kv_lectura_falta(d);
            if (falta) break; /* puede estar a medias: se vuelve a mirar */
            malas = bien ? 0 : malas + 1;
        } while (++i < hasta && atomic_load_explicit(&d->esperan, memory_order_relaxed) == 0); /* una sola puede tardar */
        kv_lectura_dejar(d);
        atomic_store_explicit(&d->n_tam, i, memory_order_release);
        if (malas >= PERDIDAS) { /* un /Count falso puede anunciar millones: las que faltan, como la primera */
            for (; i < d->n; i++) memcpy(d->tam + 2 * (size_t)i, d->tam0, sizeof(d->tam0));
            atomic_store_explicit(&d->n_tam, i, memory_order_release);
        }
        kv_ceder(d);
        if (falta && !kv_esperar_memoria(d, ++sin_memoria)) break;
    }
    return NULL;
}

#ifdef BP_TROZOS
void kv_trozos(const uint8_t *datos, size_t n, void (*traer)(size_t desde, size_t n)) { bp_trozos_poner(datos, n, traer); }

size_t kv_doc_peso(kv_doc *d, int pagina) {
    size_t n = 0;
    bp_doc *b = d ? kv_lectura_tomar(d) : NULL;
    if (!b) return 0;
    bp_arena a;
    bp_arena_init(&a, 4096);
    bp_page_resolved p;
    if (bp_resolve_page(b, &a, pagina, &p) == 0) {
        const bp_val *v = bp_dict_get_resolved(b, &a, p.page_dict, "Contents");
        const bool lista = v && v->type == BP_VAL_ARRAY;
        for (int i = 0; v && i < (lista ? v->u.arr.len : 1); i++) {
            const bp_val *f = lista ? bp_resolve(b, &a, v->u.arr.items[i]) : v;
            if (f && f->type == BP_VAL_STREAM) n += f->u.stream.data_len;
        }
    }
    bp_arena_free(&a);
    kv_lectura_dejar(d);
    return n;
}
#endif

int kv_doc_medir(kv_doc *d, int ms) {
    if (!d) return 0;
    const double limite = ahora_ms() + ms;
    while (!d->hay_hilo_tam && !bp_trozos_quedan(d->datos) && ahora_ms() < limite) { /* cada página está en un sitio del fichero */
        int i = atomic_load(&d->n_tam);
        bp_doc *b = i < d->n ? kv_lectura_tomar(d) : NULL;
        if (!b) break;
        int hasta = i + 64 < d->n ? i + 64 : d->n;
        for (; i < hasta; i++) d->tam_malas = medir(b, i, d->tam + 2 * (size_t)i) ? 0 : d->tam_malas + 1;
        kv_lectura_dejar(d);
        for (; d->tam_malas >= PERDIDAS && i < d->n; i++) memcpy(d->tam + 2 * (size_t)i, d->tam0, sizeof(d->tam0));
        atomic_store_explicit(&d->n_tam, i, memory_order_release);
    }
    return kv_doc_tam_sabidos(d);
}

/* El motor no distingue «falta la contraseña» de otros errores. */
static bool pide_contrasena(const bp_doc *b) {
    return b->cifra_tr != 0 && b->cifra == NULL;
}

static void cerrar_motor(bp_doc *b) {
    if (b && b->owns_mmap) kv_hueco_dejar(b->data);
    bp_close(b);
}

static void soltar_datos(kv_doc *d) {
    if (d->proyectado) {
        kv_hueco_dejar(d->datos);
        munmap((void *)(uintptr_t)d->datos, d->n_datos);
    }
    if (d->copiado) free((void *)(uintptr_t)d->datos);
    d->proyectado = d->copiado = false;
}

static void soltar_archivo(kv_doc *d) {
    soltar_datos(d);
    if (d->fd >= 0) {
        free((void *)(uintptr_t)d->sellado);
        close(d->fd);
    }
}

static kv_doc *fallo(kv_doc *d, kv_err *err, kv_err e) {
    if (err) *err = e;
    if (d) {
        if (d->bp[0]) cerrar_motor(d->bp[0]);
        soltar_archivo(d);
        free(d->tam);
        free(d);
    }
    return NULL;
}

static char *_Atomic la_carpeta;

void kv_fuentes(const char *carpeta) {
    char *nueva = strdup(carpeta), *ninguna = NULL;
    if (!atomic_compare_exchange_strong(&la_carpeta, &ninguna, nueva)) free(nueva);
}

static int dar_letra(void *f, int escritura, int estilo, uint32_t u, bp_font_source *s) {
    _Static_assert(BP_SCRIPT_KOREAN == (int)KV_LETRA_COREANA && BP_FONT_SERIF == (int)KV_LETRA_CON_SERIFA, "los mismos números");
    _Static_assert(sizeof(kv_letra) == sizeof(bp_font_source), "lo mismo");
    kv_letra l;
    memset(&l, 0, sizeof(l));
    const int r = (*(const kv_dar_letra *)f)(escritura, estilo, u, &l);
    memcpy(s->path, l.ruta, sizeof(s->path));
    s->data = l.datos;
    s->len = l.n;
    s->face = l.cara;
    return r > 0;
}

void kv_fuentes_pedir(kv_dar_letra f) {
    static kv_dar_letra la_funcion; /* ISO C no deja pasar una función como void * */
    la_funcion = f;
    bp_set_font_source(f ? dar_letra : NULL, &la_funcion);
}

unsigned kv_doc_sin_letra(const kv_doc *d) { return d ? atomic_load(&d->sin_letra) : 0; }

/* Las letras sirven para dibujar y para medir el texto, que tienen que coincidir. En macOS no se ponen: el motor buscaría
 * ahí las del sistema, con otros nombres, y al no hallarlas no dibujaría nada. */
static void a_punto(bp_doc *b) {
#if KV_IMAGENES_MB > 0
    /* Las fotos ya descomprimidas las vuelven a pedir la vista rápida, la nítida y cada trozo de la página. */
    bp_set_image_cache(b, (size_t)KV_IMAGENES_MB << 20);
#endif
#ifdef __APPLE__
    (void)b;
#else
    const char *c = atomic_load(&la_carpeta);
    if (b && c) b->font_dir = strdup(c);
#endif
}

/* Todas las aperturas del motor salen del mismo descriptor: si alguien sustituye el fichero, siguen viendo el de antes. */
static bp_doc *abrir_motor(kv_doc *d) {
    bool primera = !d->bp[0];
    if (!primera && !kv_archivo_entero(d)) return NULL;
    char ruta[40], error[128] = "";
    bp_doc *b;
    if (d->datos) {
        b = bp_open_memory(d->datos, d->n_datos, error, sizeof(error));
    } else {
        snprintf(ruta, sizeof(ruta), "/dev/fd/%d", d->fd);
        int hueco = kv_hueco_abriendo(d->fd, &d->con_ceros);
        b = bp_open_file(ruta, error, sizeof(error));
        if (b && b->owns_mmap) kv_hueco_vigilar(b->data, b->data_len, &d->con_ceros);
        kv_hueco_abierto(hueco);
    }
    a_punto(b);
    if (primera) d->a_su_manera = b && error[0]; /* abre, pero la primera lectura falló */
    else if (b && b->page_count > d->n) b->page_count = d->n; /* lo que dijo contar_paginas */
    return b;
}

/* ¿Abre, encuentra la primera página y se puede confiar en su tabla? */
static bool sirve(bp_doc *b) {
    bp_page_box c;
    return b && (pide_contrasena(b) || (bp_page_count(b) > 0 && bp_page_info(b, 0, &c) == 0 && !kv_tabla_corrida(b)));
}

/* A veces el motor solo descubre que el fichero pide contraseña al rehacer la tabla. Para la copia cifrada se
 * conservan los bytes anteriores a la primera reparación. Si no había foto en memoria queda el descriptor. */
static void conservar_sellado(kv_doc *d) {
    if (d->conservar_cifrado) return;
    d->conservar_cifrado = true;
    if (!d->copiado && d->fd >= 0) return;
    d->sellado = d->datos;
    d->n_archivo = d->n_datos;
    d->copiado = false;
}

/* Con la tabla de referencias dañada el motor no abre el fichero, no encuentra sus páginas o se hace otra para él solo,
 * que no sirve para guardar: se rehace y se vuelve a intentar. Si tampoco así, el documento queda como estaba. */
static void reparar_si_falta(kv_doc *d) {
    if (sirve(d->bp[0]) && !d->a_su_manera) return;
    const uint8_t *datos = d->datos;
    size_t n = d->n_datos;
    struct stat st;
    if (!datos) {
        if (fstat(d->fd, &st) != 0 || st.st_size <= 0) return;
        n = (size_t)st.st_size;
        void *m = mmap(NULL, n, PROT_READ, MAP_PRIVATE, d->fd, 0);
        if (m == MAP_FAILED) return;
        kv_hueco_vigilar(m, n, &d->con_ceros);
        datos = m;
    }
    uint8_t *r = NULL;
    size_t n_r;
    bp_doc *b = kv_abrir_tapado(datos, n, &r, &n_r);
    bool sano = b != NULL;
    if (sano || kv_reparar(datos, n, &r, &n_r)) {
        char error[128] = "";
        if (!sano) b = bp_open_memory(r, n_r, error, sizeof(error));
        if (sirve(b)) {
            if (d->bp[0]) cerrar_motor(d->bp[0]);
            d->bp[0] = b;
            a_punto(b);
            if (b->cifra_tr) conservar_sellado(d);
            soltar_datos(d);
            if (!d->datos) {
                kv_hueco_dejar(datos);
                munmap((void *)(uintptr_t)datos, n);
            }
            d->datos = r;
            d->n_datos = n_r;
            d->copiado = true;
            d->reparado = !sano;
            d->a_su_manera = error[0] != 0; /* la tabla nueva tampoco le ha bastado */
            return;
        }
        if (b) cerrar_motor(b);
        free(r);
    }
    if (d->datos) return;
    kv_hueco_dejar(datos);
    munmap((void *)(uintptr_t)datos, n);
}

/* En 1 KB se pueden anunciar millones de páginas, con un /Count falso o repitiendo las mismas ramas, y la disposición las
 * recorre todas. Si no caben en el fichero, se miran como mucho TOPE; y si la última no existe, se buscan las que hay. */
static int contar_paginas(bp_doc *b) {
    enum { MINIMO = 16, TOPE = 1 << 20 }; /* MINIMO: bytes por página; menos no ocupa ni comprimida */
    int n = bp_page_count(b);
    float t[2];
    if (n <= 4096 || (size_t)n <= b->data_len / MINIMO) return n;
    if (n > TOPE) b->page_count = n = TOPE;
    if (medir(b, n - 1, t)) return n;
    int hay = 0, no = n - 1; /* `hay` se da por buena; `no`, seguro que no está */
    while (no - hay > 1) {
        int m = hay + (no - hay) / 2;
        if (medir(b, m, t)) hay = m;
        else no = m;
        if (no - hay > 1) continue;
        for (int i = no + 1; i < n - 1 && i <= no + PERDIDAS; i++) { /* quizá solo falten unas pocas */
            if (medir(b, i, t)) { hay = i; no = n - 1; break; }
        }
    }
    return b->page_count = hay + 1;
}

/* `d->bp[0]` ya está abierto. */
static kv_doc *preparar(kv_doc *d, const char *contrasena, const kv_llave *de, kv_err *err) {
    if (pide_contrasena(d->bp[0])) {
        uint8_t *claro;
        size_t n;
        kv_err e = kv_descifrar(d->bp[0], contrasena, de, &claro, &n, &d->llave);
        if (e != KV_OK) return fallo(d, err, e);
        d->adjuntos_cifrados = d->llave.n == 0;
        cerrar_motor(d->bp[0]);
        d->bp[0] = NULL;
        conservar_sellado(d);
        soltar_datos(d);
        d->datos = claro;
        d->n_datos = n;
        d->copiado = d->en_claro = true;
        d->bp[0] = abrir_motor(d);
        reparar_si_falta(d);
        if (!d->bp[0]) return fallo(d, err, KV_E_FORMATO);
    }
    d->n = contar_paginas(d->bp[0]);
    if (d->n <= 0 || (d->a_su_manera && !sirve(d->bp[0]))) return fallo(d, err, KV_E_FORMATO);
    d->tam = malloc((size_t)d->n * 2 * sizeof(float));
    if (!d->tam) return fallo(d, err, KV_E_MEMORIA);

    pthread_mutex_init(&d->mu_bp, NULL);
    pthread_cond_init(&d->cv_bp, NULL);
    pthread_mutex_init(&d->mu_bt, NULL);
    pthread_mutex_init(&d->mu_turno, NULL);
    kv_cond_iniciar(&d->cv_turno);
    pthread_mutex_init(&d->mu_textos, NULL);
    pthread_mutex_init(&d->mu_capas, NULL);
    pthread_mutex_init(&d->mu_foto, NULL);

    /* Los tamaños que quepan en 2 ms, ya; así casi ningún documento cambia de disposición tras abrirse. */
    double limite = ahora_ms() + 2.0;
    const unsigned faltas = kv_faltas();
    int i = 0;
    do {
        medir(d->bp[0], i, d->tam + 2 * (size_t)i);
        i++;
    } while (i < d->n && !bp_trozos_quedan(d->datos) && ((i & 7) != 0 || ahora_ms() < limite));
    d->tam0[0] = d->tam[0];
    d->tam0[1] = d->tam[1];
    if (kv_faltas() != faltas) i = 0; /* pueden estar a medias: el hilo las vuelve a mirar */
    if (kv_faltas() != d->faltas_bt) d->a_su_manera = true; /* que nada a medias acabe encima del bueno */
    atomic_store(&d->n_tam, i);
    if (i < d->n && !bp_trozos_quedan(d->datos)) d->hay_hilo_tam = kv_hilo(&d->hilo_tam, hilo_tamanos, d);
    if (err) *err = KV_OK;
    return d;
}

static struct timespec modificado(const struct stat *st) {
#if defined(__APPLE__)
    return st->st_mtimespec;
#else
    return st->st_mtim;
#endif
}

static bool misma(struct timespec a, struct timespec b) { return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec; }

/* Si otro programa trunca un fichero proyectado en memoria (LaTeX al recompilar), leerlo mata el proceso con SIGBUS. Así
 * que se lee de una foto fija: en APFS, un clon anónimo, que no copia nada; en lo demás, los ficheros de hasta
 * KV_COPIA_MAX se leen a memoria. Los mayores se proyectan tal cual, con kv_hueco.c detrás. */
#define KV_COPIA_MAX (16 * 1024 * 1024)

/* FNV-1a: aquí no hay que defenderse de nadie, solo ver si algo ha cambiado. */
static uint64_t resumir(uint64_t h, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211u;
    return h;
}
#define RESUMEN 14695981039346656037u

static void fijar(kv_doc *d, size_t n) {
#if defined(__APPLE__)
    const char *tmp = getenv("TMPDIR");
    char ruta[1024];
    static atomic_uint serie;
    int l = snprintf(ruta, sizeof(ruta), "%s/kriptaview-%d-%u.pdf", tmp && *tmp ? tmp : "/tmp", (int)getpid(),
                     atomic_fetch_add(&serie, 1));
    if (l > 0 && (size_t)l < sizeof(ruta) && fclonefileat(d->fd, AT_FDCWD, ruta, CLONE_NOOWNERCOPY) == 0) {
        int fd = open(ruta, O_RDONLY | O_CLOEXEC);
        unlink(ruta);
        if (fd >= 0) {
            close(d->fd);
            d->fd = fd;
            d->clonado = true;
            return;
        }
    }
#endif
    if (n > KV_COPIA_MAX) return;
    const size_t trozo = d->de_fiar ? n : 1 << 20;
    struct stat antes, st;
    const bool mirar = !d->de_fiar && !d->clonado && fstat(d->fd, &antes) == 0;
    uint8_t *m = malloc(n);
    size_t k = 0;
    while (m && k < n) {
        ssize_t r = pread(d->fd, m + k, n - k < trozo ? n - k : trozo, (off_t)k);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) { /* lo han acortado */
            atomic_store(&d->cambiado, true);
            break;
        }
        k += (size_t)r;
        /* al acabar, la fecha puede ser otra vez la de antes */
        if (mirar && (fstat(d->fd, &st) != 0 || !misma(modificado(&st), modificado(&antes))))
            atomic_store(&d->cambiado, true);
    }
    if (k == 0) {
        free(m);
        return;
    }
    d->datos = m;
    d->n_datos = k;
    d->copiado = true;
    d->resumido = !d->de_fiar;
    if (d->resumido) d->resumen = resumir(RESUMEN, m, k);
}

/* ¿Queda siempre en el fichero que alguien lo ha tocado? FAT32, exFAT y muchos discos de red no llevan ctime, y se da en su lugar
 * la de modificación, que cualquiera puede poner. */
static bool toque_de_fiar(int fd) {
#if defined(__APPLE__)
    struct statfs s;
    return fstatfs(fd, &s) == 0 && (strcmp(s.f_fstypename, "apfs") == 0 || strcmp(s.f_fstypename, "hfs") == 0);
#elif defined(_WIN32)
    return kv_w_toque_de_fiar(fd);
#else
    static const unsigned long si[] = {0xEF53, 0x9123683E, 0x58465342, 0xF2F52010, 0x01021994, 0x794C7630, 0x2FC12FC1};
    struct statfs s; /* ext2 a ext4, Btrfs, XFS, F2FS, tmpfs, overlayfs y ZFS */
    if (fstatfs(fd, &s) != 0) return false;
    for (size_t i = 0; i < sizeof(si) / sizeof(*si); i++)
        if ((unsigned long)s.f_type == si[i]) return true;
    return false;
#endif
}

static struct timespec tocado(const kv_doc *d, const struct stat *st) {
    if (!d->de_fiar) return modificado(st);
#if defined(__APPLE__)
    return st->st_ctimespec;
#else
    return st->st_ctim;
#endif
}

bool kv_archivo_intacto(const kv_doc *d) {
    struct stat st;
    if (atomic_load(&d->cambiado) || atomic_load(&d->con_ceros)) return false;
    if (fstat(d->fd, &st) != 0 || (uint64_t)st.st_size != d->n_archivo) return false;
    return d->clonado || misma(modificado(&st), d->fecha);
}

struct timespec kv_archivo_toque(const kv_doc *d) {
    struct stat st;
    return kv_solo_en_fichero(d) && fstat(d->fd, &st) == 0 ? tocado(d, &st) : (struct timespec){0, 0};
}

/* Lo que avanza de golpe el reloj de los ficheros: hasta 10 ms en Linux y 16 en Windows; en HFS+, un segundo; en FAT32, dos. */
static int64_t tic(const kv_doc *d, struct timespec t) { return t.tv_nsec ? 20000000 : d->de_fiar ? 1020000000 : 2020000000; }

/* Los nanosegundos que faltan para que otro cambio ya no pueda llevar esa fecha. Si es de más adelante, el reloj es de otro
 * equipo: un tic entero. */
static int64_t falta(const kv_doc *d, struct timespec t) {
    struct timespec z;
    clock_gettime(CLOCK_REALTIME, &z);
    const double hace = (double)(z.tv_sec - t.tv_sec) * 1e9 + (double)(z.tv_nsec - t.tv_nsec), n = (double)tic(d, t);
    return hace < 0 ? tic(d, t) : hace > n ? 0 : (int64_t)(n - hace) + 1;
}

static void esperar(int64_t n) {
    struct timespec z = {(time_t)(n / 1000000000), (long)(n % 1000000000)};
    while (nanosleep(&z, &z) != 0 && errno == EINTR) {}
}

struct timespec kv_archivo_asentado(const kv_doc *d) {
    struct timespec t = kv_archivo_toque(d), antes;
    int64_t n;
    for (int i = 0; (n = falta(d, t)) > 0; i++) {
        if (i == (t.tv_nsec ? 5 : 2)) return (struct timespec){-1, 0}; /* no para: con ninguna fecha estará quieto */
        esperar(n);
        antes = t;
        t = kv_archivo_toque(d);
        if (misma(t, antes)) break; /* desde ahora, cualquier cambio lleva otra */
    }
    return t;
}

bool kv_archivo_quieto(const kv_doc *d, struct timespec desde) {
    if (!kv_solo_en_fichero(d)) return !atomic_load(&d->cambiado) && !atomic_load(&d->con_ceros); /* se copió bien al abrirlo */
    return misma(kv_archivo_toque(d), desde) && kv_archivo_intacto(d);
}

bool kv_archivo_a_medias(kv_doc *d) {
    if (d->fd < 0 || !(d->reparado || d->a_su_manera) || kv_archivo_intacto(d)) return false;
    atomic_store(&d->cambiado, true);
    return true;
}

bool kv_archivo_entero(kv_doc *d) {
    if (d->fd >= 0 && d->datos && !d->proyectado) (void)kv_archivo_a_medias(d); /* se lee igual, pero se dice */
    if (d->fd < 0 || (d->datos && !d->proyectado) || kv_archivo_intacto(d)) return true;
    atomic_store(&d->cambiado, true);
    struct stat st;
    return !atomic_load(&d->con_ceros) && fstat(d->fd, &st) == 0 && (uint64_t)st.st_size >= d->n_archivo;
}

bool kv_doc_cambiado(const kv_doc *d) { return d && atomic_load(&d->cambiado); }

bool kv_doc_fichero(const kv_doc *d, int64_t *tam, int64_t *segundos, int64_t *nanos) {
    if (!d || d->fd < 0) return false;
    *tam = (int64_t)d->n_archivo;
    *segundos = (int64_t)d->fecha.tv_sec;
    *nanos = (int64_t)d->fecha.tv_nsec;
    return true;
}

/* ¿Lo que se copió a memoria es lo que hay en el fichero? Sin resumen se mira lo de memoria, que si se reparó lleva la tabla
 * nueva detrás, y a veces la cabecera delante: entonces dice que no. */
static bool como_en_fichero(const kv_doc *d) {
    const uint8_t *m = d->conservar_cifrado ? d->sellado : d->datos;
    size_t i = 0, n = d->n_archivo;
    uint8_t b[16384];
    uint64_t h = RESUMEN;
    if (!d->resumido && (!m || n > KV_COPIA_MAX || (m == d->datos && d->n_datos < n))) return false;
    while (i < n) {
        ssize_t r = pread(d->fd, b, n - i < sizeof(b) ? n - i : sizeof(b), (off_t)i);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0 || (!d->resumido && memcmp(m + i, b, (size_t)r) != 0)) return false;
        if (d->resumido) h = resumir(h, b, (size_t)r);
        i += (size_t)r;
    }
    return !d->resumido || h == d->resumen;
}

bool kv_archivo_otro(kv_doc *d) {
    struct stat st; /* sin mirar `cambiado`: quien va a escribir encima puede fiarse de la fecha */
    if (atomic_load(&d->otro)) return true;
    if (!d->resumido || fstat(d->fd, &st) != 0 || (uint64_t)st.st_size != d->n_archivo || !misma(modificado(&st), d->fecha) ||
        como_en_fichero(d)) return false;
    atomic_store(&d->otro, true);
    atomic_store(&d->cambiado, true);
    return true;
}

/* Si ha faltado memoria al abrir, `d` puede no llevarlo todo, o parecer dañado sin estarlo. true: otra vez, y ya está cerrado. A la segunda se
 * queda como esté, que con los tamaños falsos de uno dañado puede pasar siempre. */
static bool falto(kv_doc *d, kv_err *err, unsigned faltas, int *veces) {
    if (kv_faltas() == faltas) return false;
    if ((*veces)++ == 0) {
        kv_doc_cerrar(d);
        return true;
    }
    if (!d && err) *err = KV_E_MEMORIA;
    return false;
}

/* `fd` pasa a ser del documento. `*a_medias`: alguien lo tocaba mientras se copiaba, reparaba o descifraba, o no se puede saber.
 * `espera`: si lo acaban de tocar, a que otro cambio no pueda llevar la misma fecha. `propio`: nadie más lo puede cambiar. */
static kv_doc *abrir_descriptor(int fd, const char *contrasena, const kv_llave *de, kv_err *err, bool *a_medias, bool espera, bool propio) {
    kv_doc *d = calloc(1, sizeof(*d));
    if (!d) {
        close(fd);
        return fallo(NULL, err, KV_E_MEMORIA);
    }
    d->faltas_bt = kv_faltas();
    d->fd = fd;
    d->clonado = propio;
    d->de_fiar = toque_de_fiar(fd);
    struct stat st;
    struct timespec antes = {-1, 0};
    /* De uno grande solo se miran la fecha y el tamaño: recién tocado se espera siempre, hasta que lo dejen quieto. Son centésimas;
     * en HFS+ y FAT32, que no guardan fracciones de segundo, serían uno o dos segundos, y solo se hace si lo piden. */
    for (int i = 0; i < 5 && fstat(fd, &st) == 0; i++) {
        const struct timespec t = tocado(d, &st);
        const int64_t n = falta(d, t);
        const bool corta = !d->clonado && (uint64_t)st.st_size > KV_COPIA_MAX && t.tv_nsec;
        if (n <= 0 || misma(t, antes) || !(corta || (espera && i == 0))) break;
        antes = t;
        esperar(n);
    }
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) return fallo(d, err, KV_E_FICHERO);
    if (st.st_size <= 0) return fallo(d, err, KV_E_FORMATO);
    if ((uint64_t)st.st_size > SIZE_MAX) return fallo(d, err, KV_E_FICHERO);
    d->dispositivo = st.st_dev;
    d->inodo = st.st_ino;
    const int64_t queda = falta(d, tocado(d, &st)); /* antes de leer: al acabar puede haber pasado ya, y el cambio no */
    fijar(d, (size_t)st.st_size);
    /* En APFS fijar puede haber sustituido el descriptor por un clon. */
    if (fd != d->fd && fstat(d->fd, &st) != 0) return fallo(d, err, KV_E_FICHERO);
    /* Con un clon da igual. De los demás, uno pequeño se compara al acabar; los grandes solo importan si se copian a memoria. */
    const struct timespec toque = tocado(d, &st);
    const bool recien = !d->clonado && queda > 0 && !misma(toque, antes);
    const bool grande = (uint64_t)st.st_size > KV_COPIA_MAX;
    d->n_archivo = (size_t)st.st_size;
    d->fecha = modificado(&st);
    d->bp[0] = abrir_motor(d);
    if (!d->bp[0] && !d->datos) {
        /* o no es un PDF, o el sistema no deja reabrir el descriptor (proveedores de contenido de Android) */
        void *m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, d->fd, 0);
        if (m == MAP_FAILED) return fallo(d, err, KV_E_FICHERO);
        kv_hueco_vigilar(m, (size_t)st.st_size, &d->con_ceros);
        d->datos = m;
        d->n_datos = (size_t)st.st_size;
        d->proyectado = true;
        d->bp[0] = abrir_motor(d);
    }
    /* al repararlo cambia, y ya no se puede comparar */
    const bool dudoso = recien || atomic_load(&d->cambiado);
    if (dudoso && !espera && (!sirve(d->bp[0]) || d->a_su_manera || (grande && pide_contrasena(d->bp[0])))) {
        *a_medias = true; /* otra vez, y esperando */
        return fallo(d, err, KV_E_FORMATO);
    }
    reparar_si_falta(d);
    if (!d->bp[0]) return fallo(d, err, KV_E_FORMATO);
    d = preparar(d, contrasena, de, err);
    /* Puede llevar huecos: se lee, pero no se edita, para que nunca acabe encima del bueno. */
    if (d && d->datos && !d->proyectado) {
        *a_medias = !kv_archivo_intacto(d) || fstat(d->fd, &st) != 0;
        /* cambiarle los permisos o el nombre también es tocarlo, y no hace daño; y si la fecha no es de fiar, siempre */
        if (!*a_medias && (recien || !misma(tocado(d, &st), toque) || d->resumido)) *a_medias = !como_en_fichero(d) || !kv_archivo_intacto(d);
    }
    if (*a_medias) {
        d->a_su_manera = true;
        atomic_store(&d->cambiado, true);
    }
    return d;
}

static kv_doc *abrir(const char *ruta, int fd, const char *contrasena, const kv_llave *de, bool propio, kv_err *err) {
    if (!ruta && fd < 0) return fallo(NULL, err, KV_E_ARGUMENTO);
    for (int vez = 0, sin_memoria = 0;; vez++) {
        int mio = ruta ? open(ruta, O_RDONLY | O_CLOEXEC) : fcntl(fd, F_DUPFD_CLOEXEC, 0);
        if (mio < 0) return fallo(NULL, err, KV_E_FICHERO);
        bool a_medias = false;
        const unsigned faltas = kv_faltas();
        kv_doc *d = abrir_descriptor(mio, contrasena, de, err, &a_medias, vez > 0, propio);
        if (falto(d, err, faltas, &sin_memoria)) {
            vez--;
            continue;
        }
        if (!a_medias || vez > 1) return d;
        kv_doc_cerrar(d);
    }
}

kv_doc *kv_doc_abrir_clave(const char *ruta, int fd, const char *contrasena, kv_err *err) {
    return abrir(ruta, fd, contrasena, NULL, false, err);
}

kv_doc *kv_doc_abrir_como(const kv_doc *de, const char *ruta, int fd, kv_err *err) {
    return abrir(ruta, fd, NULL, de && de->en_claro && de->llave.n ? &de->llave : NULL, false, err);
}

kv_doc *kv_abrir_foto(const kv_doc *de, int foto) {
#ifdef _WIN32
    const bool propia = false; /* allí no está probado que nadie más pueda abrirla: se sigue mirando la fecha */
#else
    const bool propia = true;
#endif
    return abrir(NULL, foto, NULL, de->en_claro && de->llave.n ? &de->llave : NULL, propia, NULL);
}

kv_doc *kv_doc_abrir(const char *ruta, kv_err *err) { return kv_doc_abrir_clave(ruta, -1, NULL, err); }
kv_doc *kv_doc_abrir_fd(int fd, kv_err *err) { return kv_doc_abrir_clave(NULL, fd, NULL, err); }

static kv_doc *abrir_datos(const uint8_t *datos, size_t n, const char *contrasena, kv_err *err) {
    kv_doc *d = calloc(1, sizeof(*d));
    if (!d) return fallo(NULL, err, KV_E_MEMORIA);
    d->faltas_bt = kv_faltas();
    d->fd = -1;
    d->datos = datos;
    d->n_datos = d->n_archivo = n;
    d->bp[0] = abrir_motor(d);
    reparar_si_falta(d);
    if (!d->bp[0]) return fallo(d, err, KV_E_FORMATO);
    return preparar(d, contrasena, NULL, err);
}

kv_doc *kv_doc_abrir_memoria_clave(const uint8_t *datos, size_t n, const char *contrasena, kv_err *err) {
    if (!datos || n == 0) return fallo(NULL, err, KV_E_ARGUMENTO);
    for (int veces = 0;;) {
        const unsigned faltas = kv_faltas();
        kv_doc *d = abrir_datos(datos, n, contrasena, err);
        if (!falto(d, err, faltas, &veces)) return d;
    }
}

kv_doc *kv_doc_abrir_memoria(const uint8_t *datos, size_t n, kv_err *err) {
    return kv_doc_abrir_memoria_clave(datos, n, NULL, err);
}

void kv_doc_cerrar(kv_doc *d) {
    if (!d) return;
    atomic_store(&d->cerrando, true);
    pthread_mutex_lock(&d->mu_turno);
    pthread_cond_broadcast(&d->cv_turno); /* kv_esperar_memoria */
    pthread_mutex_unlock(&d->mu_turno);
    if (d->hay_hilo_tam) pthread_join(d->hilo_tam, NULL);
    if (d->hay_hilo_foto) pthread_join(d->hilo_foto, NULL);
    if (atomic_load(&d->foto) > 0) close(atomic_load(&d->foto) - 1);
    free(d->carpeta_foto);
    kv_textos_liberar(d);
    kv_nav_liberar(d);
    kv_capas_soltar(d);
    kv_ajeno_cerrar(d->ajeno);
    if (d->bt) cerrar_motor(d->bt);
    if (d->bp[2]) cerrar_motor(d->bp[2]);
    if (d->bp[1]) cerrar_motor(d->bp[1]);
    cerrar_motor(d->bp[0]);
    soltar_archivo(d);
    pthread_cond_destroy(&d->cv_bp);
    pthread_cond_destroy(&d->cv_turno);
    pthread_mutex_destroy(&d->mu_turno);
    pthread_mutex_destroy(&d->mu_bp);
    pthread_mutex_destroy(&d->mu_bt);
    pthread_mutex_destroy(&d->mu_textos);
    pthread_mutex_destroy(&d->mu_capas);
    pthread_mutex_destroy(&d->mu_foto);
    free(d->tam);
    free(d);
    kv_devolver_memoria();
}

bp_doc *kv_lectura_tomar(kv_doc *d) {
    atomic_fetch_add(&d->esperan, 1);
    pthread_mutex_lock(&d->mu_bt);
    if (atomic_fetch_sub(&d->esperan, 1) == 1) {
        pthread_mutex_lock(&d->mu_turno);
        pthread_cond_broadcast(&d->cv_turno);
        pthread_mutex_unlock(&d->mu_turno);
    }
    /* sin memoria no abre, o se queda con cosas a medias (sin la lista de páginas va cien veces más despacio): más tarde se abre otra */
    d->faltas_bt = kv_faltas();
    if ((!d->bt || d->bt_a_medias) && ahora_ms() >= d->bt_desde) {
        if (d->bt) cerrar_motor(d->bt);
        kv_nav_olvidar(d);
        d->bt_a_medias = false;
        d->v_bt = 0;
        d->bt = abrir_motor(d);
        d->bt_desde = ahora_ms() + kv_espera_memoria;
    }
    if (d->bt && kv_archivo_entero(d)) {
        kv_capas_aplicar(d, d->bt, &d->v_bt);
        return d->bt;
    }
    pthread_mutex_unlock(&d->mu_bt);
    return NULL;
}

bool kv_lectura_falta(const kv_doc *d) { return d->bt_a_medias || kv_faltas() != d->faltas_bt; }

void kv_lectura_dejar(kv_doc *d) {
    if (kv_lectura_falta(d)) d->bt_a_medias = true;
    pthread_mutex_unlock(&d->mu_bt);
}

int kv_dibujo_tomar(kv_doc *d, bool primera, kv_prisa prisa) {
    const bool se_mira = prisa == KV_A_LA_VISTA || prisa == KV_VISTA_APARTE;
    pthread_mutex_lock(&d->mu_bp);
    int i;
    for (;;) {
        /* un motor ajeno va con bp[0]: si parte de las teselas las hiciera KriptaPDF, no casarían */
        bool solo0 = primera || d->ajeno || d->bp1_fallo;
        bool fondo = d->de_fondo[0] || d->de_fondo[1];
        bool aparte = prisa == KV_MINIATURA_APARTE || (prisa == KV_VISTA_APARTE && d->ocupado[0] && d->ocupado[1]);
        if (aparte && fondo && !solo0 && !d->ocupado[2]) {
            i = 2;
            break;
        }
        i = !d->ocupado[0] ? 0 : !solo0 && !d->ocupado[1] ? 1 : -1;
        bool espera = (!se_mira && fondo) ||
                      (prisa == KV_PORTADA && (d->ocupado[0] || d->ocupado[1] || d->ocupado[2]));
        if (i >= 0 && !espera) break;
        pthread_cond_wait(&d->cv_bp, &d->mu_bp);
    }
    d->ocupado[i] = true;
    d->de_fondo[i] = !se_mira;
    pthread_mutex_unlock(&d->mu_bp);
    const unsigned faltas = kv_faltas();
    if (!d->bp[i] && (d->bp[i] = abrir_motor(d)) && kv_faltas() != faltas) { /* a medias, dibujaría mal hasta cerrar el documento */
        cerrar_motor(d->bp[i]);
        d->bp[i] = NULL;
    }
    if (d->bp[i]) {
        kv_capas_aplicar(d, d->bp[i], &d->v_bp[i]);
        return i;
    }
    if (i == 2) { /* no hay memoria para otra: a esperar, como las demás */
        kv_dibujo_dejar(d, 2);
        return kv_dibujo_tomar(d, false, se_mira ? KV_A_LA_VISTA : KV_MINIATURA);
    }
    pthread_mutex_lock(&d->mu_bp);
    d->bp1_fallo = true;
    pthread_mutex_unlock(&d->mu_bp);
    kv_dibujo_dejar(d, 1);
    return kv_dibujo_tomar(d, true, prisa);
}

void kv_dibujo_dejar(kv_doc *d, int i) {
    pthread_mutex_lock(&d->mu_bp);
    d->ocupado[i] = d->de_fondo[i] = false;
    pthread_cond_broadcast(&d->cv_bp);
    pthread_mutex_unlock(&d->mu_bp);
}

int kv_doc_paginas(const kv_doc *d) { return d ? d->n : 0; }

int kv_doc_tam_sabidos(kv_doc *d) { return atomic_load_explicit(&d->n_tam, memory_order_acquire); }

void kv_doc_tam(kv_doc *d, int pagina, float *ancho, float *alto) {
    const float *t = d->tam0;
    if (pagina >= 0 && pagina < kv_doc_tam_sabidos(d)) t = d->tam + 2 * (size_t)pagina;
    if (ancho) *ancho = t[0];
    if (alto) *alto = t[1];
}

/* Al acabar cada dibujo saldría caro: cerrar una instancia puede devolver al sistema toda la memoria libre del programa, y con
 * gigas eso lo para un segundo. */
void kv_doc_recoger(kv_doc *d) {
    pthread_mutex_lock(&d->mu_bp);
    bp_doc *sobra = d->ocupado[2] ? NULL : d->bp[2];
    if (sobra) {
        d->bp[2] = NULL;
        d->v_bp[2] = 0;
    }
    pthread_mutex_unlock(&d->mu_bp);
    if (sobra) cerrar_motor(sobra);
}

void kv_doc_soltar_memoria(kv_doc *d) {
    if (!d) return;
    kv_doc_recoger(d);
    kv_textos_recortar(d);
    /* si hay un dibujo en marcha, ya soltará él lo suyo: aquí no se espera */
    pthread_mutex_lock(&d->mu_bp);
    if (!d->ocupado[0]) {
        bp_trim_caches(d->bp[0]);
        if (d->ajeno) kv_ajeno_recortar(d->ajeno);
    }
    if (!d->ocupado[1] && d->bp[1]) {
        cerrar_motor(d->bp[1]);
        d->bp[1] = NULL;
        d->v_bp[1] = 0;
    }
    pthread_mutex_unlock(&d->mu_bp);
    if (pthread_mutex_trylock(&d->mu_bt) == 0) {
        if (d->bt) bp_trim_caches(d->bt);
        pthread_mutex_unlock(&d->mu_bt);
    }
    kv_devolver_memoria();
}

static void a_bgra(uint8_t *px, size_t n) {
    for (size_t i = 0; i < n; i++, px += 4) {
        uint8_t r = px[0];
        px[0] = px[2];
        px[2] = r;
    }
}

/* Copia `o` (ow x oh, empaquetado) girado en sentido horario a `px`. Por bloques, para no saltar de línea de caché. */
static void girar(const uint32_t *o, int ow, int oh, int giro, uint8_t *px, size_t paso) {
    enum { B = 16 };
    int w = giro == 180 ? ow : oh, h = giro == 180 ? oh : ow;
    for (int by = 0; by < h; by += B) {
        int y1 = by + B < h ? by + B : h;
        for (int bx = 0; bx < w; bx += B) {
            int x1 = bx + B < w ? bx + B : w;
            for (int y = by; y < y1; y++) {
                uint32_t *f = (uint32_t *)(void *)(px + (size_t)y * paso);
                for (int x = bx; x < x1; x++) {
                    int ox, oy;
                    if (giro == 90) { ox = y; oy = oh - 1 - x; }
                    else if (giro == 180) { ox = ow - 1 - x; oy = oh - 1 - y; }
                    else { ox = ow - 1 - y; oy = x; }
                    f[x] = o[(size_t)oy * (size_t)ow + (size_t)ox];
                }
            }
        }
    }
}

/* Tamaño con decimales que da el motor a una página entera de W x H píxeles. Al redondear, uno de los lados no guarda la
 * proporción exacta; el motor la recupera, y un recorte tiene que usar la misma escala o no casaría con la página. */
static void medidas_motor(bp_doc *b, int pagina, int W, int H, double *w, double *h) {
    *w = W;
    *h = H;
    bp_page_box c;
    if (bp_page_info(b, pagina, &c) != 0) return;
    double a = fabs(c.x1 - c.x0), l = fabs(c.y1 - c.y0);
    double pw = c.rotate % 180 != 0 ? l : a, ph = c.rotate % 180 != 0 ? a : l;
    if (!(pw > 1e-9 && ph > 1e-9)) return;
    double *menor = pw >= ph ? h : w;
    double justo = pw >= ph ? W * ph / pw : H * pw / ph;
    if (fabs(justo - *menor) < 1.0) *menor = justo;
}

/* Si no le cabe ni el lienzo, el motor deja el búfer como estaba, y ahí puede haber un trozo de otra página. Se marcan unas filas
 * antes de dibujar: sobre un fondo opaco nunca deja un píxel transparente. */
enum { CADA = 16 };
static void marcar(uint8_t *px, size_t paso, int h) {
    for (int y = 0; y < h; y += CADA) px[(size_t)y * paso + 3] = 0;
}

static bool pintado(const uint8_t *px, size_t paso, int h) {
    for (int y = 0; y < h; y += CADA) if (px[(size_t)y * paso + 3] == 0) return false;
    return true;
}

int kv_doc_pintar(kv_doc *d, const kv_pintar *p, uint8_t *px, size_t paso) {
    if (!d || !p || !px || p->pagina < 0 || p->pagina >= d->n || p->w <= 0 || p->h <= 0 || p->ancho <= 0 ||
        p->alto <= 0 || !kv_tema_vale(p->tema) || p->x < 0 || p->y < 0 || p->w > p->ancho - p->x || p->h > p->alto - p->y ||
        paso < (size_t)p->w * 4 || (size_t)p->w > SIZE_MAX / 4 / (size_t)p->h)
        return -1;
    int giro = ((p->giro % 360) + 360) % 360;
    if (giro % 90 != 0) return -1;

    /* Recorte (ox, oy, ow, oh) en la página sin girar, de W x H píxeles. */
    int W = p->ancho, H = p->alto, ox = p->x, oy = p->y, ow = p->w, oh = p->h;
    if (giro == 90 || giro == 270) { W = p->alto; H = p->ancho; ow = p->h; oh = p->w; }
    if (giro == 90) { ox = p->y; oy = H - p->x - p->w; }
    else if (giro == 180) { ox = W - p->x - p->w; oy = H - p->y - p->h; }
    else if (giro == 270) { ox = W - p->y - p->h; oy = p->x; }

    size_t justo = (size_t)ow * 4;
    uint8_t *lienzo = px;
    if (giro != 0 || paso != justo) {
        lienzo = malloc(justo * (size_t)oh);
        if (!lienzo) {
            for (int y = 0; y < p->h; y++) {
                uint8_t *fila = px + (size_t)y * paso;
                memset(fila, 255, (size_t)p->w * 4);
                kv_colorear(p->tema, fila, (size_t)p->w);
                if (p->pixel == KV_BGRA) a_bgra(fila, (size_t)p->w);
            }
            return KV_INCOMPLETA;
        }
    }

    bp_render_opts o;
    memset(&o, 0, sizeof(o));
    o.num_threads = p->hilos;
    o.bg_rgba = 0xFFFFFFFFu;
    int cual = kv_dibujo_tomar(d, false, p->prisa);
    bp_doc *b = d->bp[cual];
    bool entero = kv_archivo_entero(d);
    if (entero && (ox != 0 || oy != 0 || ow != W || oh != H)) {
        double w, h;
        medidas_motor(b, p->pagina, W, H, &w, &h);
        o.use_viewport = 1;
        o.vx0 = ox / w;
        o.vy0 = oy / h;
        o.vx1 = (ox + ow) / w;
        o.vy1 = (oy + oh) / h;
    }
    int r = entero ? 0 : -1;
    bool sin_pintar = false;
    /* un motor ajeno no sabe de capas: si no están como las trae el documento, dibuja KriptaPDF */
    if (entero && (cual != 0 || !d->ajeno || atomic_load(&d->capas_cambiadas) ||
        !kv_ajeno_dibujar(d, p->pagina, W, H, ox, oy, ow, oh, p->hilos, lienzo))) {
        bp_hide_field_values(b, p->sin_valores);
        marcar(lienzo, justo, oh);
        r = bp_render_page(b, p->pagina, ow, oh, &o, lienzo) == 0 ? 0 : -1;
        if (bp_render_incomplete()) { /* dice lo del último dibujo de este hilo: solo vale aquí */
            sin_pintar = r != 0 && !pintado(lienzo, justo, oh);
            r = r == 0 ? KV_SIMPLE : KV_INCOMPLETA;
        }
    }
    if (!kv_archivo_entero(d)) r = -1; /* lo han acortado mientras: puede haber salido cualquier cosa */
    const unsigned sin_letra = bp_missing_scripts(b);
    if (sin_letra) atomic_fetch_or(&d->sin_letra, sin_letra);
    kv_dibujo_dejar(d, cual);

    size_t n = (size_t)ow * (size_t)oh;
    if (r < 0 || sin_pintar) memset(lienzo, 255, n * 4); /* en blanco, y quien llama lo sabe por el valor devuelto */
    kv_colorear(p->tema, lienzo, n);
    if (p->pixel == KV_BGRA) a_bgra(lienzo, n);

    if (lienzo != px) {
        if (giro != 0) {
            girar((const uint32_t *)(const void *)lienzo, ow, oh, giro, px, paso);
        } else {
            for (int y = 0; y < oh; y++) memcpy(px + (size_t)y * paso, lienzo + (size_t)y * justo, justo);
        }
        free(lienzo);
    }
    return r;
}
