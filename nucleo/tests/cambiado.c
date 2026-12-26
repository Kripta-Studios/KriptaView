/* SPDX-License-Identifier: AGPL-3.0-only */
/* Otro programa cambia el fichero mientras está abierto. Lo que se copia al abrir (los pequeños, y todos en APFS) sigue
 * igual; de lo demás, ninguna lectura cierra el programa, y kv_doc_cambiado lo dice. */
#include <time.h>
#include <unistd.h>

#include "prueba.h"
#ifdef __linux__
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <sys/wait.h>

/* kv_interno.h */
void kv_hueco_vigilar(const void *p, size_t n);
void kv_hueco_dejar(const void *p);
int kv_hueco_abriendo(int fd);
void kv_hueco_abierto(int cual);
#endif

enum { PAGINAS = 3, LADO = 16 };
typedef enum cambio { VACIAR, CORTAR, CRECER, NADA } cambio;

/* Tres páginas rojas con un renglón, detrás de `relleno` bytes que nadie usa. */
static uint8_t *hacer(size_t relleno, size_t *n) {
    static const char CAB[] = "<< /Length %zu >>\nstream\n", FIN[] = "\nendstream";
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /PageLabels << /Nums [0 << /S /r >>] >> >>",
        "<< /Type /Pages /Kids [5 0 R 6 0 R 7 0 R] /Count 3 /MediaBox [0 0 100 100] /Resources << /Font << /F << /Type /Font "
        "/Subtype /Type1 /BaseFont /Helvetica >> >> >> >>",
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
    for (int i = 0; i < PAGINAS; i++) {
        float w, h;
        kv_doc_tam(d, i, &w, &h);
        const kv_texto *t = kv_doc_texto(d, i);
        kv_enlace *e;
        kv_enlaces_liberar(e, kv_doc_enlaces(d, i, &e));
        kv_nota *no;
        kv_notas_liberar(no, kv_doc_notas(d, i, &no));
        kv_campo *c;
        kv_campos_liberar(c, kv_doc_campos(d, i, &c));
        kv_texto_soltar(t);
        free(kv_doc_etiqueta(d, i));
    }
    free(kv_doc_meta(d, "Title"));
    kv_adjunto *a;
    kv_adjuntos_liberar(a, kv_doc_adjuntos(d, -1, &a));
    kv_capa *k;
    kv_capas_liberar(k, kv_doc_capas(d, &k));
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
#ifdef __linux__
        COMPROBAR(dicho == (relleno > 16u << 20 && que != NADA), "%zu MB, cambio %d: dicho %d", relleno >> 20, (int)que, dicho);
#endif
        kv_doc_soltar_memoria(d);
        kv_doc_cerrar(d);
    }
    remove(ruta);
    free(b);
}

#ifdef __linux__
/* Una proyección a la que le falta el fichero: ceros mientras se vigila, y si no es nuestra, lo de siempre. */
static void hueco(void) {
    enum { N = 1 << 20 };
    char ruta[] = "/tmp/kv_hueco_XXXXXX";
    int fd = mkstemp(ruta);
    unlink(ruta);
    COMPROBAR(fd >= 0 && ftruncate(fd, N) == 0 && pwrite(fd, "a", 1, 0) == 1, "sin fichero");
    uint8_t *m = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m == MAP_FAILED) abort();
    kv_hueco_vigilar(m, N);
    COMPROBAR(ftruncate(fd, 1) == 0, "no se acorta");
    int suma = 0;
    for (int i = 0; i < N; i += 512) suma += ((volatile uint8_t *)m)[i];
    COMPROBAR(suma == 'a', "suma %d", suma);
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
    int fd[2];
    uint8_t *m[2];
    for (int i = 0; i < 2; i++) {
        char ruta[] = "/tmp/kv_hueco_XXXXXX";
        fd[i] = mkstemp(ruta);
        unlink(ruta);
        uint8_t *b = malloc(N);
        if (fd[i] < 0 || !b) abort();
        memset(b, 1, N);
        COMPROBAR(write(fd[i], b, N) == N, "sin fichero");
        free(b);
        m[i] = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd[i], 0);
        if (m[i] == MAP_FAILED) abort();
        kv_hueco_vigilar(m[i], N);
    }
    COMPROBAR(ftruncate(fd[0], 65536) == 0, "no se acorta");
    pthread_t h[8];
    lectura l[8];
    atomic_int listos = 0;
    for (int i = 0; i < 8; i++) {
        l[i] = (lectura){m[0], &listos, 0};
        if (pthread_create(&h[i], NULL, leer_hojas, &l[i]) != 0) abort();
    }
    for (int i = 0; i < 8; i++) {
        pthread_join(h[i], NULL);
        COMPROBAR(l[i].suma == 65536 / 512, "hilo %d: %d", i, l[i].suma);
    }
    int suma = 0;
    for (int i = 0; i < N; i += 512) suma += m[1][i];
    COMPROBAR(suma == N / 512, "el otro fichero: %d", suma);
    for (int i = 0; i < 2; i++) {
        kv_hueco_dejar(m[i]);
        munmap(m[i], N);
        COMPROBAR(ftruncate(fd[i], N) == 0, "no crece");
        m[i] = mmap(NULL, N, PROT_READ, MAP_PRIVATE, fd[i], 0);
        if (m[i] == MAP_FAILED) abort();
        COMPROBAR(ftruncate(fd[i], 1) == 0, "no se acorta");
    }
    int cual = kv_hueco_abriendo(fd[0]);
    COMPROBAR(m[0][N - 1] == 0, "abriendo");
    fflush(stdout);
    pid_t p = fork();
    if (p == 0) _exit(((volatile uint8_t *)m[1])[N - 1] == 0 ? 0 : 1);
    int que = 0;
    COMPROBAR(p > 0 && waitpid(p, &que, 0) == p && que != 0, "abriendo uno, el otro también da ceros");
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
    struct timespec s = {0, t->us * 1000L};
    nanosleep(&s, NULL);
    if (truncate(t->ruta, 4096) != 0) abort();
    return NULL;
}

/* Lo acortan con la página a medio dibujar: 300 formularios repartidos por 24 MB. O sale entera, o en blanco y se dice. */
static void a_medias(void) {
    enum { FORMAS = 300, CADA = 80000, VUELTAS = 24 };
    static const char OPS[] = "1 0 0 rg 0 0 100 100 re f\n";
    char ruta[300], *nombres = malloc(FORMAS * 40 + 200), *usos = malloc(FORMAS * 10 + 100), *forma = malloc(CADA + 300);
    static char pagina[200];
    trozo t[4 + FORMAS];
    if (!nombres || !usos || !forma) abort();
    size_t k = (size_t)sprintf(forma, "<< /Type /XObject /Subtype /Form /BBox [0 0 100 100] /Length %d >>\nstream\n", CADA), c = k;
    while (c < k + CADA) c += (size_t)sprintf(forma + c, "%s", c < k + CADA / 10 ? OPS : "\n");
    c += (size_t)sprintf(forma + c, "\nendstream");
    size_t a = (size_t)sprintf(nombres, "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] /Resources << /XObject <<");
    char *u = usos + sprintf(usos, "<< /Length %d >>\nstream\n", FORMAS * 9);
    for (int i = 0; i < FORMAS; i++) {
        a += (size_t)sprintf(nombres + a, " /X%03d %d 0 R", i, i + 5);
        u += sprintf(u, "/X%03d Do\n", i);
        t[4 + i] = (trozo){(uint8_t *)forma, c};
    }
    strcpy(nombres + a, " >> >> >>");
    strcpy(u, "\nendstream");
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
        COMPROBAR(!hay || (!roja(d, 0, 255) && kv_doc_cambiado(d)), "cortado y no se dice");
        kv_doc_cerrar(d);
    }
    printf("a medias: %.0f ms por página, %d enteras de %d\n", tarda * 1e3, enteras, VUELTAS + 1);
    remove(ruta);
    free(b);
    free(nombres);
    free(usos);
    free(forma);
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
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d, "abrir: %d", (int)e);
    if (!d) return;
    if (asegurar) {
        for (int i = 0; i < 3; i++) kv_doc_asegurar(d, KV_TMP);
        struct timespec t = {1, 0};
        nanosleep(&t, NULL); /* copia 17 MB en segundo plano */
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

/* Juntar páginas de dos PDF cuando a uno, `cual`, lo han vaciado: o salen enteras, o no se escribe nada y se dice por qué. */
static void juntar(size_t relleno, int cual) {
    static const char *const ruta[] = {KV_TMP "/kv_juntar_a.pdf", KV_TMP "/kv_juntar_b.pdf"}, junto[] = KV_TMP "/kv_junto.pdf";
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
    remove(junto);
    if (truncate(ruta[cual], 4096)) abort();
    const kv_unida v[] = {{0, 0, 0}, {1, 1, 0}};
    e = kv_doc_unir(d, 2, v, 2, junto, -1);
    kv_doc *j = kv_doc_abrir(junto, NULL);
    if (e == KV_OK) {
        for (int i = 0; i < 2; i++) COMPROBAR(j && roja(j, i, 0), "página %d de lo juntado", i + 1);
    } else COMPROBAR(e == KV_E_CAMBIADO && !j, "juntar da %d, y %s fichero", (int)e, j ? "deja" : "no deja");
#ifdef __linux__
    COMPROBAR(e == KV_E_CAMBIADO, "juntar da %d", (int)e);
#endif
    kv_doc_cerrar(j);
    for (int i = 0; i < 2; i++) {
        kv_doc_cerrar(d[i]);
        remove(ruta[i]);
    }
    remove(junto);
    free(b);
}

int main(void) {
    for (int i = 0; i < 4; i++) juntar(i < 2 ? 1000 : 17u << 20, i & 1);
    for (int que = VACIAR; que <= CRECER; que++)
        for (int k = 0; k < 3; k++) con_foto(k ? 17u << 20 : 1000, (cambio)que, k < 2);
#ifdef __linux__
    hueco();
    huecos_a_la_vez();
    a_medias();
#endif
    static const size_t rellenos[] = {1000, 17u << 20};
    for (int r = 0; r < 2; r++)
        for (int que = VACIAR; que <= NADA; que++)
            for (int leido = 0; leido < 2; leido++) probar(rellenos[r], (cambio)que, leido);
    COMPROBAR(!kv_doc_cambiado(NULL), "sin documento");
    return fallos != 0;
}
