/* SPDX-License-Identifier: AGPL-3.0-only */
/* Otro programa cambia el fichero mientras está abierto. Lo que se copia al abrir (los pequeños, y todos en APFS) sigue
 * igual; de lo demás, ninguna lectura cierra el programa, y kv_doc_cambiado lo dice. */
#include <time.h>
#include <unistd.h>

#include "esperar.h"
#include "prueba.h"
/* En APFS se lee de un clon, y al acortar no hay SIGBUS. En exFAT, sí: -DKV_SIN_CLON -DKV_TMP='"/Volumes/..."'.
 * En HFS+, además, -DKV_HFS: las fechas van de segundo en segundo, y por eso guardar también tarda; y lo que falta de un
 * fichero acortado se sigue leyendo, sin SIGBUS. En exFAT y FAT32, -DKV_FAT: van de dos en dos. */
#if defined(__linux__) || defined(KV_SIN_CLON)
#define SIN_CLON 1
#else
#define SIN_CLON 0
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
enum { EN_MEMORIA = 1 }; /* lo que ya se había leído se sigue leyendo aunque lo acorten */
#else
enum { EN_MEMORIA = 0 };
#endif
#ifndef _WIN32
#include "golpe.h"
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>

#ifdef KV_HFS
#define KV_VUELTAS 5
#else
#define KV_VUELTAS 20
#endif

/* kv_interno.h */
void kv_hueco_vigilar(const void *p, size_t n, atomic_bool *aviso);
void kv_hueco_dejar(const void *p);
int kv_hueco_abriendo(int fd, atomic_bool *aviso);
void kv_hueco_abierto(int cual);
#endif

enum { PAGINAS = 3, LADO = 16 };
typedef enum cambio { VACIAR, CORTAR, CRECER, NADA } cambio;

/* Tres páginas rojas con un renglón, detrás de `relleno` bytes que nadie usa. */
static uint8_t *hacer(size_t relleno, size_t *n) {
    static const char CAB[] = "<< /Length %zu >>\nstream\n", FIN[] = "\nendstream";
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /PageLabels << /Nums [0 << /S /r >>] >> >>",
        ("<< /Type /Pages /Kids [5 0 R 6 0 R 7 0 R] /Count 3 /MediaBox [0 0 100 100] /Resources << /Font << /F << /Type /Font "
         "/Subtype /Type1 /BaseFont /Helvetica >> >> >> >>"),
        "", "<< /Length 57 >>\nstream\n1 0 0 rg 0 0 100 100 re f BT /F 10 Tf 9 50 Td (Hola) Tj ET \nendstream",
        "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>", "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>",
        "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>"};
    trozo t[7];
    char *b = malloc(relleno + 100);
    if (!b) abort();
    size_t k = (size_t)snprintf(b, 100, CAB, relleno);
    memset(b + k, ' ', relleno);
    memcpy(b + k + relleno, FIN, sizeof(FIN) - 1);
    for (int i = 0; i < 7; i++) t[i] = (trozo){(const uint8_t *)obj[i], strlen(obj[i])};
    t[2] = (trozo){(uint8_t *)b, k + relleno + sizeof(FIN) - 1};
    uint8_t *p = pdf_trozos(t, 7, "", n);
    free(b);
    return p;
}

static bool roja(kv_doc *d, int pagina, uint8_t blanco) {
    uint8_t px[LADO * LADO * 4];
    kv_pintar q = {.pagina = pagina, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO};
    int r = kv_doc_pintar(d, &q, px, LADO * 4);
    COMPROBAR(px[0] == 255 && px[1] == (r == 0 ? 0 : blanco), "página %d: %d, y sale %d,%d,%d", pagina + 1, r, px[0], px[1], px[2]);
    return r == 0;
}

/* Todo lo que lee del documento, sin mirar qué da: basta con que vuelva. */
static void leer_todo(kv_doc *d) {
    int n;
    for (int i = 0; i < PAGINAS; i++) {
        float w, h;
        kv_doc_tam(d, i, &w, &h);
        const kv_texto *t = kv_doc_texto(d, i);
        kv_enlace *e;
        n = kv_doc_enlaces(d, i, &e);
        kv_enlaces_liberar(e, n);
        kv_nota *no;
        n = kv_doc_notas(d, i, &no);
        kv_notas_liberar(no, n);
        kv_campo *c;
        n = kv_doc_campos(d, i, &c);
        kv_campos_liberar(c, n);
        kv_texto_soltar(t);
        free(kv_doc_etiqueta(d, i));
    }
    free(kv_doc_meta(d, "Title"));
    kv_adjunto *a;
    n = kv_doc_adjuntos(d, -1, &a);
    kv_adjuntos_liberar(a, n);
    kv_capa *k;
    n = kv_doc_capas(d, &k);
    kv_capas_liberar(k, n);
    (void)kv_doc_rasgos(d);
    (void)kv_doc_guardable(d);
    FILE *f = tmpfile();
    if (f) (void)kv_doc_copiar(d, NULL, fileno(f));
    if (f) fclose(f);
}

static void probar(size_t relleno, cambio que, bool leido) {
    char ruta[300];
    size_t n;
    uint8_t *b = hacer(relleno, &n);
    snprintf(ruta, sizeof(ruta), "%s/kv_cambiado_%d.pdf", KV_TMP, (int)getpid());
    FILE *f = fopen(ruta, "wb");
    COMPROBAR(f && fwrite(b, 1, n, f) == n, "no se puede escribir %s", ruta);
    if (f) fclose(f);
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d && kv_doc_paginas(d) == PAGINAS, "abrir: %d", (int)e);
    if (d) {
        COMPROBAR(roja(d, 0, 0) && !kv_doc_cambiado(d), "recién abierto");
        if (leido) leer_todo(d); /* con las otras dos aperturas del motor ya hechas, o por hacer */
        bool hecho = true;
        if (que == CRECER) {
            f = fopen(ruta, "ab");
            hecho = f && fwrite("\n", 1, 1, f) == 1;
            if (f) fclose(f);
        } else if (que != NADA) {
            hecho = truncate(ruta, que == VACIAR ? 0 : 4096) == 0; /* Windows no deja */
        }
        leer_todo(d);
        int bien = 0;
        for (int i = 0; i < PAGINAS; i++) bien += roja(d, i, 255);
        bool corto = hecho && (que == VACIAR || que == CORTAR), dicho = kv_doc_cambiado(d);
        /* o se copió al abrirlo y no se nota nada, o se dice; y si falta un trozo, no sale ninguna */
        COMPROBAR(dicho ? hecho && que != NADA && bien == (corto ? 0 : PAGINAS) : bien == PAGINAS,
                  "%zu MB, cambio %d: dicho %d, %d páginas", relleno >> 20, (int)que, dicho, bien);
        COMPROBAR(!dicho || relleno > 16u << 20, "los pequeños se copian al abrirlos");
#if SIN_CLON
        COMPROBAR(dicho == (relleno > 16u << 20 && que != NADA), "%zu MB, cambio %d: dicho %d", relleno >> 20, (int)que, dicho);
#endif
        kv_doc_soltar_memoria(d);
        kv_doc_cerrar(d);
    }
    remove(ruta);
    free(b);
}

#ifndef _WIN32
/* Una proyección a la que le falta el fichero: ceros mientras se vigila, y si no es nuestra, lo de siempre. */
static void hueco(void) {
    enum { N = 1 << 20 };
    char ruta[] = KV_TMP "/kv_hueco_XXXXXX";
    int fd = mkstemp(ruta);
    unlink(ruta);
    COMPROBAR(fd >= 0 && ftruncate(fd, N) == 0 && pwrite(fd, "a", 1, 0) == 1, "sin fichero");
    uint8_t *m = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m == MAP_FAILED) abort();
    atomic_bool aviso = false;
    kv_hueco_vigilar(m, N, &aviso);
    COMPROBAR(m[0] == 'a' && m[N - 1] == 0 && !atomic_load(&aviso), "avisa sin faltar nada");
    COMPROBAR(ftruncate(fd, 1) == 0, "no se acorta");
    int suma = 0;
    for (int i = 0; i < N; i += 512) suma += ((volatile uint8_t *)m)[i];
    COMPROBAR(suma == 'a' && atomic_load(&aviso), "suma %d, aviso %d", suma, atomic_load(&aviso));
    kv_hueco_dejar(m);
    munmap(m, N);
    fflush(stdout);
    pid_t h = fork();
    if (h == 0) {
        COMPROBAR(ftruncate(fd, N) == 0, "no crece");
        m = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd, 0);
        _exit(ftruncate(fd, 1) == 0 && ((volatile uint8_t *)m)[N - 1] == 0 ? 0 : 1);
    }
    int que = 0;
    COMPROBAR(h > 0 && waitpid(h, &que, 0) == h && que != 0, "una que no es nuestra también da ceros");
    h = fork();
    if (h == 0) {
        raise(SIGBUS);
        _exit(0);
    }
    COMPROBAR(h > 0 && waitpid(h, &que, 0) == h && que != 0, "si lo manda otro programa, no acaba");
    close(fd);
}

/* Dos ficheros abiertos, y ocho hilos en las mismas páginas del que se acorta. Mientras se abre uno, solo vale ese. */
typedef struct lectura { const uint8_t *m; atomic_int *listos; int suma; } lectura;

static void *leer_hojas(void *p) {
    lectura *l = p;
    atomic_fetch_add(l->listos, 1);
    while (atomic_load(l->listos) < 8) {}
    for (int i = 0; i < 1 << 20; i += 512) l->suma += ((const volatile uint8_t *)l->m)[i];
    return NULL;
}

static void huecos_a_la_vez(void) {
    enum { N = 1 << 20 };
    atomic_bool aviso[2] = {false, false}, al_abrir = false;
    int fd[2];
    uint8_t *m[2];
    for (int i = 0; i < 2; i++) {
        char ruta[] = KV_TMP "/kv_hueco_XXXXXX";
        fd[i] = mkstemp(ruta);
        unlink(ruta);
        uint8_t *b = malloc(N);
        if (fd[i] < 0 || !b) abort();
        memset(b, 1, N);
        COMPROBAR(write(fd[i], b, N) == N, "sin fichero");
        free(b);
        m[i] = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd[i], 0);
        if (m[i] == MAP_FAILED) abort();
        kv_hueco_vigilar(m[i], N, &aviso[i]);
    }
    COMPROBAR(ftruncate(fd[0], 65536) == 0, "no se acorta");
    pthread_t h[8];
    lectura l[8];
    atomic_int listos = 0;
    bool faltan = true;
    for (int i = 0; i < 8; i++) {
        l[i] = (lectura){m[0], &listos, 0};
        if (pthread_create(&h[i], NULL, leer_hojas, &l[i]) != 0) abort();
    }
    for (int i = 0; i < 8; i++) {
        pthread_join(h[i], NULL);
        faltan &= l[i].suma == 65536 / 512;
        COMPROBAR(l[i].suma == 65536 / 512 || (l[i].suma == N / 512 && EN_MEMORIA), "hilo %d: %d", i, l[i].suma);
    }
    int suma = 0;
    for (int i = 0; i < N; i += 512) suma += m[1][i];
    COMPROBAR(suma == N / 512 && (atomic_load(&aviso[0]) || !faltan) && !atomic_load(&aviso[1]), "el otro fichero: %d", suma);
    for (int i = 0; i < 2; i++) {
        kv_hueco_dejar(m[i]);
        munmap(m[i], N);
        COMPROBAR(ftruncate(fd[i], N) == 0, "no crece");
        m[i] = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd[i], 0);
        if (m[i] == MAP_FAILED) abort();
        COMPROBAR(ftruncate(fd[i], 1) == 0, "no se acorta");
    }
    int cual = kv_hueco_abriendo(fd[0], &al_abrir);
    COMPROBAR(m[0][N - 1] == 0 && atomic_load(&al_abrir), "abriendo");
    fflush(stdout);
    pid_t p = fork();
    if (p == 0) _exit(((volatile uint8_t *)m[1])[N - 1] == 0 ? 0 : 1);
    int que = 0;
#if defined(__APPLE__) && !TARGET_OS_OSX
    COMPROBAR(p > 0 && waitpid(p, &que, 0) == p, "abriendo uno"); /* iOS no dice cuál es: puede dar ceros */
#else
    COMPROBAR(p > 0 && waitpid(p, &que, 0) == p && que != 0, "abriendo uno, el otro también da ceros");
#endif
    kv_hueco_abierto(cual);
    for (int i = 0; i < 2; i++) {
        munmap(m[i], N);
        close(fd[i]);
    }
}

typedef struct tijera { const char *ruta; int us; atomic_bool ya; } tijera;

static void *cortar(void *p) {
    tijera *t = p;
    while (!atomic_load(&t->ya)) {}
    const double hasta = segundos() + t->us * 1e-6; /* sin dormir: el momento cuenta */
    while (segundos() < hasta) {}
    if (truncate(t->ruta, 4096) != 0) abort();
    return NULL;
}

typedef struct reposicion { tijera *t; const uint8_t *b; size_t n; struct timespec fecha; } reposicion;
static int enteras_repuestas;

static void *cortar_y_reponer(void *p) {
    reposicion *r = p;
    (void)cortar(r->t);
    const double hasta = segundos() + 0.02;
    while (segundos() < hasta) {}
    int fd = open(r->t->ruta, O_WRONLY);
    if (fd < 0 || pwrite(fd, r->b, r->n, 0) != (ssize_t)r->n) abort();
    const struct timespec t[2] = {r->fecha, r->fecha};
    if (futimens(fd, t) || close(fd)) abort();
    return NULL;
}

/* Lo acortan a medio leer el texto y lo reponen igual y con su fecha, sin que nadie mire entre medias. Copiar la página, que se
 * lee por el mismo camino, sale entero o no sale. */
static void repuesto(const char *ruta, const uint8_t *b, size_t n, double cuando) {
    static double tarda;
    char junto[320];
    snprintf(junto, sizeof(junto), "%s.junto", ruta);
    FILE *f = fopen(ruta, "wb");
    if (!f || fwrite(b, 1, n, f) != n || fclose(f)) abort();
    struct stat st;
    kv_doc *d = kv_doc_abrir(ruta, NULL);
    if (!d || stat(ruta, &st)) abort();
    free(kv_doc_etiqueta(d, 0)); /* que el motor de leer ya esté abierto */
    tijera s = {ruta, (int)(tarda * 1e6 * cuando), false};
    #ifdef __APPLE__
    struct timespec fecha = st.st_mtimespec;
#else
    struct timespec fecha = st.st_mtim;
#endif
    reposicion r = {&s, b, n, fecha};
    pthread_t h;
    bool hay = tarda > 0;
    if (hay && pthread_create(&h, NULL, cortar_y_reponer, &r) != 0) abort();
    double t = segundos();
    atomic_store(&s.ya, true);
    kv_texto_soltar(kv_doc_texto(d, 0));
    if (hay) pthread_join(h, NULL);
    else tarda = segundos() - t;
    const kv_copiada uno = {.pagina = 0};
    kv_err e = kv_doc_copiar_paginas(d, &uno, 1, junto, -1);
    kv_doc *j = kv_doc_abrir(junto, NULL);
    if (e == KV_OK) {
        static const uint8_t ceros[256];
        uint8_t *c = malloc(2 * n);
        f = fopen(junto, "rb");
        if (!c || !f) abort();
        size_t k = fread(c, 1, 2 * n, f);
        fclose(f);
        COMPROBAR(j && roja(j, 0, 0) && !memmem(c, k, ceros, sizeof(ceros)), "una copia con ceros se da por buena");
        free(c);
        enteras_repuestas++;
    } else COMPROBAR(e == KV_E_CAMBIADO && !j, "repuesto: copiar da %d, y %s fichero", (int)e, j ? "deja" : "no deja");
    kv_doc_cerrar(j);
    kv_doc_cerrar(d);
    remove(junto);
}

/* Mientras se guarda, lo vacían, lo agrandan de golpe, lo rellenan igual y le devuelven su fecha: a mitad se leen ceros y al acabar
 * parece que nadie lo ha tocado. O sale bien, o se dice; y con la foto hecha antes, `asegurar`, sale siempre bien. */
static void en_plena_copia(const char *ruta, const uint8_t *b, size_t n, bool asegurar) {
    enum { VUELTAS = KV_VUELTAS < SALTO ? KV_VUELTAS : KV_VUELTAS / SALTO };
    static const uint8_t ceros[256];
    static const char *const que[] = {"organizar", "anotar", "copiar"};
    char junto[320];
    snprintf(junto, sizeof(junto), "%s.junto", ruta);
    uint8_t *c = malloc(2 * n);
    if (!c) abort();
    for (int m = 0; m < 3; m++) {
        int bien = 0;
        for (int v = 0; v < VUELTAS; v++) {
            FILE *f = fopen(ruta, "wb");
            if (!f || fwrite(b, 1, n, f) != n || fclose(f)) abort();
            struct stat st;
            kv_doc *d = kv_doc_abrir(ruta, NULL);
            if (!d || stat(ruta, &st)) abort();
            if (asegurar) {
                (void)kv_doc_asegurar(d, KV_TMP);
                ESPERAR(kv_doc_asegurar(d, KV_TMP));
            }
#ifdef __APPLE__
            struct timespec fecha = st.st_mtimespec;
#else
            struct timespec fecha = st.st_mtim;
#endif
            golpes g = {ruta, b, n, fecha, false, false};
            pthread_t h;
            if (pthread_create(&h, NULL, de_golpe, &g) != 0) abort();
            const kv_copiada uno = {.pagina = 0};
            kv_nota_nueva nueva = {.pagina = 0, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
            kv_edicion x = {.nuevas = &nueva, .n_nuevas = 1};
            atomic_store(&g.ya, true);
            kv_err e = m == 0 ? kv_doc_copiar_paginas(d, &uno, 1, junto, -1) : m == 1 ? kv_doc_guardar(d, &x, junto, -1) : kv_doc_copiar(d, junto, -1);
            atomic_store(&g.basta, true);
            pthread_join(h, NULL);
            if (e == KV_OK) {
                bien++;
                f = fopen(junto, "rb");
                if (!f) abort();
                size_t k = fread(c, 1, 2 * n, f);
                fclose(f);
                COMPROBAR(!memmem(c, k, ceros, sizeof(ceros)), "%s, vuelta %d: se da por buena una copia con ceros", que[m], v);
            } else COMPROBAR(e == KV_E_CAMBIADO && !asegurar, "%s, vuelta %d%s: da %d", que[m], v, asegurar ? ", con foto" : "", (int)e);
            kv_doc_cerrar(d);
            remove(junto);
        }
        printf("en plena copia, %s%s: %d bien de %d\n", que[m], asegurar ? " con foto" : "", bien, VUELTAS);
    }
    free(c);
}

typedef struct movida { int fd; atomic_bool basta; } movida;

static void *mover_fecha(void *p) {
    movida *m = p;
    while (!atomic_load(&m->basta)) {
        struct stat st;
        if (fstat(m->fd, &st)) abort();
        const struct timespec t[2] = {{st.st_mtime, 0}, {st.st_mtime + 2, 0}};
        if (futimens(m->fd, t)) abort();
        esperar_seguido(0.02);
    }
    return NULL;
}

static bool mide(int fd, size_t n) {
    struct stat st;
    return fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && (size_t)st.st_size == n;
}

/* A la foto se le mueve la fecha sin que nadie la toque, como hace macOS en FAT32: es nuestra, y se guarda igual. */
static void foto_movida(const char *ruta, const uint8_t *b, size_t n) {
    enum { FD = 64 };
    char junto[320];
    snprintf(junto, sizeof(junto), "%s.junto", ruta);
    escribir_todo(ruta, b, n);
    kv_doc *d = kv_doc_abrir(ruta, NULL);
    if (!d) abort();
    bool antes[FD];
    for (int i = 0; i < FD; i++) antes[i] = mide(i, n);
    (void)kv_doc_asegurar(d, KV_TMP);
    ESPERAR(kv_doc_asegurar(d, KV_TMP));
    movida m = {-1, false};
    for (int i = 0; i < FD; i++)
        if (!antes[i] && mide(i, n)) m.fd = i;
    if (m.fd >= 0) { /* si no, se lee de un clon y no hace falta */
        if (truncate(ruta, 0)) abort(); /* solo queda la foto */
        pthread_t h;
        if (pthread_create(&h, NULL, mover_fecha, &m) != 0) abort();
        const kv_copiada uno = {.pagina = 0};
        kv_nota_nueva nueva = {.pagina = 0, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
        kv_edicion x = {.nuevas = &nueva, .n_nuevas = 1};
        for (int k = 0; k < 3; k++) {
            kv_err e = k == 0 ? kv_doc_copiar(d, junto, -1) : k == 1 ? kv_doc_guardar(d, &x, junto, -1) : kv_doc_copiar_paginas(d, &uno, 1, junto, -1);
            COMPROBAR(e == KV_OK && !con_hueco(junto), "foto con la fecha movida, %d: da %d", k, (int)e);
            if (e == KV_OK && k == 0) {
                size_t c;
                uint8_t *q = leer_fichero(junto, &c);
                COMPROBAR(c == n && memcmp(q, b, n) == 0, "foto con la fecha movida: la copia no es igual");
                free(q);
            }
            remove(junto);
        }
        atomic_store(&m.basta, true);
        pthread_join(h, NULL);
    }
    printf("foto con la fecha movida: %s\n", m.fd >= 0 ? "probada" : "no hace falta");
    kv_doc_cerrar(d);
}

/* Lo mismo mientras se abre uno de los que se copian a memoria: con huecos se puede leer, pero no guardar. */
static void a_medio_abrir(void) {
    enum { VUELTAS = 40 };
    char ruta[300], copia[320];
    size_t n;
    uint8_t *b = hacer(8u << 20, &n);
    snprintf(ruta, sizeof(ruta), "%s/kv_abrir_%d.pdf", KV_TMP, (int)getpid());
    snprintf(copia, sizeof(copia), "%s.copia", ruta);
    int bien = 0;
    for (int v = 0; v < VUELTAS; v++) {
        escribir_todo(ruta, b, n);
        golpes g = {ruta, b, n, fecha_de(ruta), false, false};
        pthread_t h;
        if (pthread_create(&h, NULL, de_golpe, &g) != 0) abort();
        atomic_store(&g.ya, true);
        esperar_seguido(v * 2e-4);
        kv_doc *d = kv_doc_abrir(ruta, NULL);
        atomic_store(&g.basta, true);
        pthread_join(h, NULL);
        kv_nota_nueva nueva = {.pagina = 0, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
        kv_edicion x = {.nuevas = &nueva, .n_nuevas = 1};
        bool sale = d && kv_doc_guardar(d, &x, copia, -1) == KV_OK;
        COMPROBAR(!sale || !con_hueco(copia), "al abrir, vuelta %d: se guarda una copia con ceros", v);
        bien += sale;
        kv_doc_cerrar(d);
        remove(copia);
    }
    printf("a medio abrir: %d se guardan de %d\n", bien, VUELTAS);
    remove(ruta);
    free(b);
}

static void *cambiar_permisos(void *p) {
    golpes *g = p;
    for (int i = 0; !atomic_load(&g->basta); i++) {
        if (chmod(g->ruta, i & 1 ? 0600 : 0644)) abort();
        atomic_store(&g->ya, true);
        esperar_seguido(0.001);
    }
    return NULL;
}

/* Cambiar los permisos también toca ctime. Mientras pasa se puede decir que ha cambiado; después, todo sigue como antes. */
static void con_permisos(const char *ruta, const uint8_t *b, size_t n) {
    char junto[320];
    snprintf(junto, sizeof(junto), "%s.junto", ruta);
    FILE *f = fopen(ruta, "wb");
    if (!f || fwrite(b, 1, n, f) != n || fclose(f)) abort();
    /* también al abrir uno pequeño: se queda como siempre */
    size_t k;
    uint8_t *p = hacer(8u << 20, &k);
    escribir_todo(junto, p, k);
    golpes q = {junto, p, k, {0, 0}, false, false};
    pthread_t hq;
    if (pthread_create(&hq, NULL, cambiar_permisos, &q) != 0) abort();
    ESPERAR(atomic_load(&q.ya));
    for (int i = 0; i < 10; i++) {
        kv_doc *c = kv_doc_abrir(junto, NULL);
        COMPROBAR(c && !kv_doc_cambiado(c) && kv_doc_guardable(c) == KV_OK, "abierto con los permisos cambiando");
        kv_doc_cerrar(c);
    }
    atomic_store(&q.basta, true);
    pthread_join(hq, NULL);
    free(p);
    kv_doc *d = kv_doc_abrir(ruta, NULL);
    if (!d) abort();
    const kv_copiada uno = {.pagina = 0};
    kv_nota_nueva nueva = {.pagina = 0, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
    kv_edicion x = {.nuevas = &nueva, .n_nuevas = 1};
    golpes g = {ruta, b, n, {0, 0}, false, false};
    pthread_t h;
    if (pthread_create(&h, NULL, cambiar_permisos, &g) != 0) abort();
    ESPERAR(atomic_load(&g.ya));
    kv_err e = kv_doc_copiar_paginas(d, &uno, 1, junto, -1), s = kv_doc_guardar(d, &x, junto, -1), c = kv_doc_copiar(d, junto, -1);
    COMPROBAR((e == KV_OK || e == KV_E_CAMBIADO) && (s == KV_OK || s == KV_E_CAMBIADO) && (c == KV_OK || c == KV_E_CAMBIADO),
              "con los permisos cambiando: %d, %d y %d", (int)e, (int)s, (int)c);
    atomic_store(&g.basta, true);
    pthread_join(h, NULL);
    e = kv_doc_copiar_paginas(d, &uno, 1, junto, -1);
    s = kv_doc_guardar(d, &x, junto, -1);
    c = kv_doc_copiar(d, junto, -1);
    COMPROBAR(e == KV_OK && s == KV_OK && c == KV_OK && !kv_doc_cambiado(d), "tras cambiar los permisos: %d, %d y %d", (int)e, (int)s, (int)c);
    kv_doc_cerrar(d);
    remove(junto);
}

/* Lo acortan con la página a medio dibujar: 300 formularios repartidos por 24 MB. O sale entera, o en blanco y se dice. */
static void a_medias(void) {
    enum { FORMAS = 300, CADA = 80000, VUELTAS = 24 };
    static const char OPS[] = "1 0 0 rg 0 0 100 100 re f\n";
    char ruta[300], *nombres = malloc(FORMAS * 40 + 200), *usos = malloc(FORMAS * 10 + 100), *forma = malloc(CADA + 300);
    static char pagina[200];
    trozo t[4 + FORMAS];
    if (!nombres || !usos || !forma) abort();
    size_t k = (size_t)snprintf(forma, CADA + 300, "<< /Type /XObject /Subtype /Form /BBox [0 0 100 100] /Length %d >>\nstream\n", CADA), c = k;
    while (c < k + CADA) c += (size_t)snprintf(forma + c, CADA + 300 - c, "%s", c < k + CADA / 10 ? OPS : "\n");
    c += (size_t)snprintf(forma + c, CADA + 300 - c, "\nendstream");
    size_t a = (size_t)snprintf(nombres, FORMAS * 40 + 200, "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] /Resources << /XObject <<");
    size_t u = (size_t)snprintf(usos, FORMAS * 10 + 100, "<< /Length %d >>\nstream\n", FORMAS * 9);
    for (int i = 0; i < FORMAS; i++) {
        a += (size_t)snprintf(nombres + a, FORMAS * 40 + 200 - a, " /X%03d %d 0 R", i, i + 5);
        u += (size_t)snprintf(usos + u, FORMAS * 10 + 100 - u, "/X%03d Do\n", i);
        t[4 + i] = (trozo){(uint8_t *)forma, c};
    }
    strcpy(nombres + a, " >> >> >>");
    strcpy(usos + u, "\nendstream");
    strcpy(pagina, "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>");
    const char *cat = "<< /Type /Catalog /Pages 2 0 R >>";
    t[0] = (trozo){(const uint8_t *)cat, strlen(cat)};
    t[1] = (trozo){(uint8_t *)nombres, strlen(nombres)};
    t[2] = (trozo){(uint8_t *)pagina, strlen(pagina)};
    t[3] = (trozo){(uint8_t *)usos, strlen(usos)};
    size_t n;
    uint8_t *b = pdf_trozos(t, 4 + FORMAS, "", &n);
    snprintf(ruta, sizeof(ruta), "%s/kv_medias_%d.pdf", KV_TMP, (int)getpid());
    double tarda = 0;
    int enteras = 0;
    for (int v = 0; v <= VUELTAS; v++) {
        FILE *f = fopen(ruta, "wb");
        COMPROBAR(f && fwrite(b, 1, n, f) == n, "no se puede escribir %s", ruta);
        if (f) fclose(f);
        kv_err e;
        kv_doc *d = kv_doc_abrir(ruta, &e);
        COMPROBAR(d, "abrir: %d", (int)e);
        if (!d) break;
        tijera s = {ruta, (int)(tarda * 1e6 * v / VUELTAS), false};
        pthread_t h;
        bool hay = v > 0 && pthread_create(&h, NULL, cortar, &s) == 0;
        struct timespec x, y;
        clock_gettime(CLOCK_MONOTONIC, &x);
        atomic_store(&s.ya, true);
        enteras += roja(d, 0, 255);
        clock_gettime(CLOCK_MONOTONIC, &y);
        if (v == 0) tarda = fmin((double)(y.tv_sec - x.tv_sec) + (double)(y.tv_nsec - x.tv_nsec) * 1e-9, 0.9);
        if (hay) pthread_join(h, NULL);
        bool sale = roja(d, 0, 255), dicho = kv_doc_cambiado(d);
        COMPROBAR(!hay || (SIN_CLON ? !sale && dicho : sale && !dicho), "cortado: sale %d, y se dice %d", sale, dicho);
        kv_doc_cerrar(d);
        repuesto(ruta, b, n, (double)v / VUELTAS);
    }
    printf("a medias: %.0f ms por página, %d enteras de %d; repuesto, %d\n", tarda * 1e3, enteras, VUELTAS + 1, enteras_repuestas);
    en_plena_copia(ruta, b, n, false);
    en_plena_copia(ruta, b, n, true);
    foto_movida(ruta, b, n);
    con_permisos(ruta, b, n);
    remove(ruta);
    free(b);
    free(nombres);
    free(usos);
    free(forma);
}
#endif

#ifndef _WIN32
/* Otro programa se queda parado a mitad de escribirlo, con el fichero cortado o ya agrandado pero a cero, y mientras se abre.
 * Después lo acaba y le devuelve su fecha. Al abrir no se nota nada, porque nada cambia: hay que verlo después. */
static void abierto_cortado(size_t relleno, int por_ciento, bool ceros) {
    static const char *const obj[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >>",
        "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>", "<< /Length 31 >>\nstream\n1 0 0 rg 0 0 100 100 re f       \nendstream"};
    char ruta[300], copia[320], *r = malloc(relleno + 100);
    if (!r) abort();
    size_t n, k = (size_t)snprintf(r, 100, "<< /Length %zu >>\nstream\n", relleno);
    memset(r + k, 32, relleno);
    k += relleno + (size_t)snprintf(r + k + relleno, 20, "\nendstream");
    trozo t[5] = {[4] = {(uint8_t *)r, k}}; /* lo que falte, por detrás de la página */
    for (int i = 0; i < 4; i++) t[i] = (trozo){(const uint8_t *)obj[i], strlen(obj[i])};
    uint8_t *b = pdf_trozos(t, 5, "", &n);
    free(r);
    const size_t corte = n * (size_t)por_ciento / 100;
    const struct timespec vieja[2] = {{1000000000, 0}, {1000000000, 0}};
    snprintf(ruta, sizeof(ruta), "%s/kv_cortado_%d.pdf", KV_TMP, (int)getpid());
    snprintf(copia, sizeof(copia), "%s.copia", ruta);
    escribir_todo(ruta, b, n);
    if (truncate(ruta, (off_t)corte) || (ceros && truncate(ruta, (off_t)n))) abort();
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    int64_t tam = 0, s = 0, ns = 0;
    COMPROBAR(d && kv_doc_fichero(d, &tam, &s, &ns) && tam == (int64_t)(ceros ? n : corte) && s != vieja[0].tv_sec,
              "cortado al %d %%: abre %d, %lld bytes", por_ciento, (int)e, (long long)tam);
    if (d) {
        const kv_copiada uno = {.pagina = 0};
        kv_nota_nueva nueva = {.pagina = 0, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
        kv_edicion x = {.nuevas = &nueva, .n_nuevas = 1};
        COMPROBAR(kv_doc_guardar(d, &x, copia, -1) == KV_OK && !kv_doc_cambiado(d), "un PDF roto que nadie toca se puede anotar");
        remove(copia);
        int fd = open(ruta, O_WRONLY);
        if (fd < 0 || pwrite(fd, b + corte, n - corte, (off_t)corte) != (ssize_t)(n - corte) || futimens(fd, vieja) || close(fd)) abort();
#if SIN_CLON
        uint8_t px[LADO * LADO * 4];
        kv_pintar q = {.ancho = LADO, .alto = LADO, .w = LADO, .h = LADO};
        if (ceros) (void)kv_doc_pintar(d, &q, px, LADO * 4);
        COMPROBAR(kv_doc_cambiado(d) == ceros, "al dibujar se dice");
        kv_err g = kv_doc_guardar(d, &x, copia, -1), c = kv_doc_copiar(d, copia, -1), o = kv_doc_copiar_paginas(d, &uno, 1, copia, -1);
        COMPROBAR(g == KV_E_CAMBIADO && c == KV_E_CAMBIADO && o == KV_E_CAMBIADO && access(copia, F_OK) && kv_doc_cambiado(d),
                  "%zu MB, cortado al %d %%%s: guardar da %d; copiar, %d, y organizar, %d", relleno >> 20, por_ciento,
                  ceros ? " y con ceros" : "", (int)g, (int)c, (int)o);
#else
        (void)uno;
#endif
    }
    kv_doc_cerrar(d);
    remove(ruta);
    free(b);
}
#endif

/* Otro programa pisa el fichero con cambios sin guardar: se escriben sobre lo que se abrió, y se vuelve a leer entero. */
static void con_foto(size_t relleno, cambio que, bool asegurar) {
    char ruta[300], copia[300];
    size_t n;
    uint8_t *b = hacer(relleno, &n);
    snprintf(ruta, sizeof(ruta), "%s/kv_foto_%d.pdf", KV_TMP, (int)getpid());
    snprintf(copia, sizeof(copia), "%s/kv_foto_%d_copia.pdf", KV_TMP, (int)getpid());
    FILE *f = fopen(ruta, "wb");
    COMPROBAR(f && fwrite(b, 1, n, f) == n, "no se puede escribir %s", ruta);
    if (f) fclose(f);
#if defined(KV_HFS) || defined(KV_FAT)
    esperar_seguido(2.1); /* que el cambio lleve otra fecha */
#endif
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d, "abrir: %d", (int)e);
    if (!d) return;
    if (asegurar) {
        (void)kv_doc_asegurar(d, KV_TMP);
        ESPERAR(kv_doc_asegurar(d, KV_TMP)); /* copia 17 MB en segundo plano */
    }
    bool hecho = true;
    if (que == VACIAR || que == CORTAR) {
        hecho = truncate(ruta, que == VACIAR ? 0 : 4096) == 0;
    } else { /* del mismo tamaño, y todo distinto */
        f = fopen(ruta, "r+b");
        memset(b, 'z', n);
        hecho = f && fwrite(b, 1, n, f) == n;
        if (f) hecho &= fclose(f) == 0;
    }
    kv_nota_nueva nueva = {.pagina = 1, .clase = KV_NOTA_ICONO, .caja = {10, 10, 30, 30}, .texto = "mía"};
    kv_edicion c = {.nuevas = &nueva, .n_nuevas = 1};
    e = kv_doc_guardar(d, &c, copia, -1);
    bool en_disco = kv_doc_guardar(d, &c, copia, -1) != KV_OK;
    kv_err limpia = kv_doc_copiar(d, copia, -1);
    bool dicho = e != KV_OK || kv_doc_cambiado(d);
    COMPROBAR((e == KV_OK) == !en_disco && (e == KV_OK) == (limpia == KV_OK), "guardar da %d, y copiar, %d", (int)e, (int)limpia);
    if (asegurar || !hecho || relleno < 16u << 20) {
        COMPROBAR(e == KV_OK && kv_doc_guardar(d, &c, copia, -1) == KV_OK, "%zu MB, cambio %d: guardar da %d", relleno >> 20, (int)que, (int)e);
        kv_doc *g = kv_doc_abrir(copia, &e);
        COMPROBAR(g, "abrir lo guardado: %d", (int)e);
        kv_nota *v = NULL;
        int k = g ? kv_doc_notas(g, 1, &v) : 0;
        COMPROBAR(k == 1 && strcmp(v[0].texto, "mía") == 0, "%d notas en lo guardado", k);
        if (k > 0) kv_notas_liberar(v, k);
        for (int i = 0; g && i < PAGINAS; i++) COMPROBAR(roja(g, i, 0), "página %d de lo guardado", i + 1);
        kv_doc_cerrar(g);
    } else if (dicho) {
        COMPROBAR(e == KV_E_CAMBIADO, "sin copia de lo abierto, guardar da %d", (int)e);
    }
    kv_doc_cerrar(d);
    remove(ruta);
    remove(copia);
    free(b);
}

/* Juntar páginas de dos PDF cuando a uno, `cual`, lo han vaciado: o salen enteras, o no se escribe nada y se dice por qué. Los
 * pequeños están en memoria, y de los que tienen foto se usa la foto: salen siempre. */
static void juntar(size_t relleno, int cual, bool asegurar) {
    char ruta[2][300], junto[300];
    for (int i = 0; i < 2; i++) snprintf(ruta[i], sizeof(ruta[i]), "%s/kv_juntar_%d_%d.pdf", KV_TMP, (int)getpid(), i);
    snprintf(junto, sizeof(junto), "%s/kv_junto_%d.pdf", KV_TMP, (int)getpid());
    size_t n;
    uint8_t *b = hacer(relleno, &n);
    kv_doc *d[2];
    kv_err e;
    for (int i = 0; i < 2; i++) {
        FILE *f = fopen(ruta[i], "wb");
        if (!f || fwrite(b, 1, n, f) != n || fclose(f)) abort();
        d[i] = kv_doc_abrir(ruta[i], &e);
        if (!d[i]) abort();
    }
    if (asegurar) {
        (void)kv_doc_asegurar(d[cual], KV_TMP);
        ESPERAR(kv_doc_asegurar(d[cual], KV_TMP));
    }
    remove(junto);
    bool corto = truncate(ruta[cual], 4096) == 0; /* Windows no deja */
    const kv_unida v[] = {{0, 0, 0}, {1, 1, 0}};
    e = kv_doc_unir(d, 2, v, 2, junto, -1);
    kv_doc *j = kv_doc_abrir(junto, NULL);
    if (e == KV_OK) {
        for (int i = 0; i < 2; i++) COMPROBAR(j && roja(j, i, 0), "página %d de lo juntado", i + 1);
    } else COMPROBAR(e == KV_E_CAMBIADO && !j, "juntar da %d, y %s fichero", (int)e, j ? "deja" : "no deja");
    if (asegurar || relleno < 16u << 20) COMPROBAR(e == KV_OK, "juntar da %d, y no hacía falta el fichero", (int)e);
#if SIN_CLON
    else COMPROBAR(e == KV_E_CAMBIADO, "juntar da %d", (int)e);
#endif
    COMPROBAR(corto || e == KV_OK, "juntar da %d sin haber cambiado nada", (int)e);
    kv_doc_cerrar(j);
    for (int i = 0; i < 2; i++) {
        kv_doc_cerrar(d[i]);
        remove(ruta[i]);
    }
    remove(junto);
    free(b);
}

#ifndef _WIN32
typedef enum toque { NADIE, RENOMBRAR, CEROS, REPONER, IGUALAR } toque;
typedef struct vaciado {
    int de;
    const char *ruta;
    const uint8_t *b;
    size_t n, ns, cabe;
    toque que;
    bool hecho, sin_rastro;
    uint8_t *sale;
} vaciado;

static void *vaciar_a_medias(void *p) {
    vaciado *v = p;
    ssize_t k;
    while (v->ns < v->cabe && (k = read(v->de, v->sale + v->ns, v->cabe - v->ns)) > 0) {
        v->ns += (size_t)k;
        if (v->hecho || v->que == NADIE || v->ns < 1u << 20) continue;
        v->hecho = true;
        if (v->que == RENOMBRAR) {
            char otro[320];
            snprintf(otro, sizeof(otro), "%s.otro", v->ruta);
            if (rename(v->ruta, otro) || rename(otro, v->ruta)) abort();
            continue;
        }
        struct stat st;
        if (stat(v->ruta, &st)) abort();
        int fd = open(v->ruta, O_WRONLY | O_TRUNC);
        if (fd < 0 || ftruncate(fd, (off_t)v->n)) abort();
        if (v->que == IGUALAR && pwrite(fd, v->b, v->n, 0) != (ssize_t)v->n) abort();
#ifdef __APPLE__
        struct timespec t[2] = {st.st_mtimespec, st.st_mtimespec};
#else
        struct timespec t[2] = {st.st_mtim, st.st_mtim};
#endif
        if (v->que != CEROS && futimens(fd, t)) abort();
        if (close(fd) || stat(v->ruta, &st)) abort();
#ifdef __APPLE__
        v->sin_rastro = v->que != CEROS && st.st_ctimespec.tv_sec == t[0].tv_sec && st.st_ctimespec.tv_nsec == t[0].tv_nsec;
#else
        v->sin_rastro = v->que != CEROS && st.st_ctim.tv_sec == t[0].tv_sec && st.st_ctim.tv_nsec == t[0].tv_nsec;
#endif
    }
    return NULL;
}

/* Mientras sale un adjunto comprimido, vacían el PDF y lo agrandan de golpe: lo que falta son ceros, y parece dañado al final.
 * O sale entero, o se dice. REPONER: y le devuelven su fecha,
 * que en exFAT no deja rastro. IGUALAR: y el contenido. Si solo lo renombran, sale. */
static void sacar(toque que) {
    enum { LARGO = 17 << 20, BLOQUE = 65535 };
    uint8_t *dentro = malloc(LARGO), *z = malloc(LARGO + LARGO / 1000 + 200);
    if (!dentro || !z) abort();
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < LARGO; i++) {
        dentro[i] = (uint8_t)(1 + i * 31 % 251);
        a = (a + dentro[i]) % 65521;
        b = (b + a) % 65521;
    }
    size_t k = (size_t)snprintf((char *)z, 200, "<< /Filter /FlateDecode /Length %zu >>\nstream\n",
                                (size_t)LARGO + (LARGO + BLOQUE - 1) / BLOQUE * 5 + 6);
    z[k++] = 0x78;
    z[k++] = 1;
    for (size_t i = 0; i < LARGO; i += BLOQUE) { /* sin comprimir */
        const size_t m = LARGO - i < BLOQUE ? LARGO - i : BLOQUE;
        const uint8_t cab[] = {i + m == LARGO, (uint8_t)m, (uint8_t)(m >> 8), (uint8_t)~m, (uint8_t)(~m >> 8)};
        memcpy(z + k, cab, 5);
        memcpy(z + k + 5, dentro + i, m);
        k += 5 + m;
    }
    for (int i = 0; i < 4; i++) z[k++] = (uint8_t)((i < 2 ? b : a) >> (i & 1 ? 0 : 8));
    k += (size_t)snprintf((char *)z + k, 20, "\nendstream");
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles << /Names [(a) << /Type /Filespec /F (a) /EF << /F 4 0 R >> >>] >> >> >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>", "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 9 9] >>"};
    trozo t[4];
    for (int i = 0; i < 3; i++) t[i] = (trozo){(const uint8_t *)obj[i], strlen(obj[i])};
    t[3] = (trozo){z, k};
    size_t n;
    uint8_t *pdf = pdf_trozos(t, 4, "", &n);
    char ruta[300];
    snprintf(ruta, sizeof(ruta), "%s/kv_sacar_%d.pdf", KV_TMP, (int)getpid());
    FILE *f = fopen(ruta, "wb");
    if (!f || fwrite(pdf, 1, n, f) != n || fclose(f)) abort();
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    kv_adjunto *v = NULL;
    const int hay = d ? kv_doc_adjuntos(d, -1, &v) : 0;
    COMPROBAR(hay == 1, "hay %d adjuntos", hay);
    int tubo[2];
    pthread_t h;
    vaciado x = {.ruta = ruta, .b = pdf, .n = n, .que = que, .sale = malloc(LARGO + 1), .cabe = LARGO + 1};
    if (hay == 1) {
        if (!x.sale || pipe(tubo)) abort();
        x.de = tubo[0];
        if (pthread_create(&h, NULL, vaciar_a_medias, &x)) abort();
        e = kv_doc_adjunto_guardar(d, v[0].id, tubo[1], INT64_MAX, NULL);
        close(tubo[1]);
        pthread_join(h, NULL);
        close(tubo[0]);
        const bool igual = x.ns == LARGO && !memcmp(x.sale, dentro, LARGO);
        if (!x.sin_rastro) COMPROBAR(e == KV_OK ? igual : que >= CEROS && e == KV_E_CAMBIADO, "sacar, caso %d: da %d, con %zu bytes", (int)que, (int)e, x.ns);
#ifdef __linux__
        if (que == CEROS || (que == REPONER && !x.sin_rastro)) COMPROBAR(e == KV_E_CAMBIADO, "sacar, caso %d: da %d", (int)que, (int)e);
#endif
    }
    kv_adjuntos_liberar(v, hay);
    kv_doc_cerrar(d);
    remove(ruta);
    free(x.sale);
    free(pdf);
    free(z);
    free(dentro);
}
#endif

int main(void) {
    for (int i = 0; i < 6; i++) juntar(i < 2 ? 1000 : 17u << 20, i & 1, i > 3);
    for (int que = VACIAR; que <= CRECER; que++)
        for (int k = 0; k < 3; k++) con_foto(k ? 17u << 20 : 1000, (cambio)que, k < 2);
#if !defined(KV_HFS) && !defined(KV_FAT)
    for (int i = 0; i < 10; i++) con_foto(17u << 20, CRECER, false); /* sin esperar, a veces caería en la misma fecha */
#endif
#ifndef _WIN32
#ifndef KV_HFS
    if (SIN_CLON) {
        hueco();
        huecos_a_la_vez();
    }
#endif
    a_medias();
    a_medio_abrir();
    for (int que = NADIE; que <= IGUALAR; que++) sacar((toque)que);
    static const int por_ciento[] = {40, 70, 99};
    for (int i = 0; i < 12; i++) abierto_cortado(i < 6 ? 20000 : 17u << 20, por_ciento[i % 3], i / 3 & 1);
#endif
    static const size_t rellenos[] = {1000, 17u << 20};
    for (int r = 0; r < 2; r++)
        for (int que = VACIAR; que <= NADA; que++)
            for (int leido = 0; leido < 2; leido++) probar(rellenos[r], (cambio)que, leido);
    COMPROBAR(!kv_doc_cambiado(NULL), "sin documento");
    return fallos != 0;
}
