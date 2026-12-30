/* SPDX-License-Identifier: AGPL-3.0-only */
/* Simula a alguien leyendo, a 120 fotogramas por segundo y sin ventana: kv_lectura [-w ANCHO] [-h ALTO] [-m MB] pdf...
 * Mide lo que depende del núcleo: cuánto ocupa cada fotograma al hilo de interfaz, cuánta página llega a verse vacía o
 * borrosa, y cuánto tarda en estar nítida tras un salto. Las cifras dependen de la máquina y de su carga. */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "kv.h"
#ifdef __APPLE__
#include <mach/mach.h>
#endif

enum { HOJAS = 64, PIEZAS = 512, MUESTRAS_X = 16, MUESTRAS_Y = 32, MAX_FOT = 4000 };
#define PASO (1.0 / 120.0)

static double ahora(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
/* La memoria propia del proceso, en MB: en macOS, la que enseña el Monitor de Actividad. */
static double memoria(void) {
#ifdef __APPLE__
    task_vm_info_data_t t;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&t, &n) == KERN_SUCCESS ? (double)t.phys_footprint / 1048576.0 : 0.0;
#else
    long total = 0, dentro = 0, comun = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return 0.0;
    if (fscanf(f, "%ld %ld %ld", &total, &dentro, &comun) != 3) dentro = comun = 0;
    fclose(f);
    return (double)(dentro - comun) * (double)sysconf(_SC_PAGESIZE) / 1048576.0;
#endif
}
static void dormir_hasta(double t) {
    double q = t - ahora();
    if (q > 0.0) {
        struct timespec s = {(time_t)q, (long)((q - floor(q)) * 1e9)};
        nanosleep(&s, NULL);
    }
}

/* ---------- texturas: memoria y nada más ---------- */

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static size_t g_bytes, g_pico;
typedef struct textura { size_t n; uint8_t *px; } textura;

static void contar(size_t mas, size_t menos) {
    pthread_mutex_lock(&g_mu);
    g_bytes = g_bytes + mas - menos;
    if (g_bytes > g_pico) g_pico = g_bytes;
    pthread_mutex_unlock(&g_mu);
}
static void *tomar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    (void)ctx;
    textura *t = malloc(sizeof(*t));
    if (!t) return NULL;
    t->n = (size_t)w * (size_t)h * 4;
    t->px = malloc(t->n);
    if (!t->px) { free(t); return NULL; }
    *px = t->px;
    *paso = (size_t)w * 4;
    contar(t->n, 0);
    return t;
}
static void soltar(void *ctx, void *x) {
    (void)ctx;
    textura *t = x;
    if (!t) return;
    contar(0, t->n);
    free(t->px);
    free(t);
}
static void repintar(void *ctx) { (void)ctx; }

/* ---------- un fotograma ---------- */

typedef struct lector { kv_vista *v; kv_teselas *t; int w, h; bool gesto; } lector;
typedef struct marca { double ui, vacio, borroso; } marca;

static marca fotograma(lector *l, double velocidad) {
    static kv_hoja h[HOJAS];
    static kv_pieza p[PIEZAS];
    marca r = {0};
    int vis = 0;
    double t0 = ahora();
    int n = kv_vista_fotograma(l->v, 1.5 * l->h, velocidad, h, HOJAS, &vis);
    kv_fotograma f = {.hojas = h, .n = n, .n_visibles = vis, .ventana_w = l->w, .ventana_h = l->h, .giro = 0,
                      .tema = KV_CLARO, .velocidad = velocidad, .en_gesto = l->gesto};
    int m = kv_teselas_fotograma(l->t, &f, p, PIEZAS);
    r.ui = ahora() - t0;
    int en_hoja = 0, vacias = 0, borrosas = 0;
    for (int j = 0; j < MUESTRAS_Y; j++)
        for (int i = 0; i < MUESTRAS_X; i++) {
            double x = (i + 0.5) * l->w / MUESTRAS_X, y = (j + 0.5) * l->h / MUESTRAS_Y;
            bool hoja = false;
            for (int k = 0; k < vis && !hoja; k++)
                hoja = x >= h[k].x && x < h[k].x + h[k].ancho && y >= h[k].y && y < h[k].y + h[k].alto;
            if (!hoja) continue;
            en_hoja++;
            int que = 0; /* la última pieza que cae en el punto es la que se ve */
            for (int k = 0; k < m; k++)
                if (x >= p[k].x && x < p[k].x + p[k].w && y >= p[k].y && y < p[k].y + p[k].h) que = p[k].nitida ? 2 : 1;
            vacias += que == 0;
            borrosas += que == 1;
        }
    if (en_hoja) {
        r.vacio = (double)vacias / en_hoja;
        r.borroso = (double)borrosas / en_hoja;
    }
    return r;
}

/* ---------- guion ---------- */

static int cmp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

typedef struct cuenta { double ui[MAX_FOT], vacio, borroso; int n, con_vacio; double peor; } cuenta;

static void sumar(cuenta *c, marca m) {
    if (c->n == MAX_FOT) return;
    c->ui[c->n++] = m.ui;
    c->vacio += m.vacio;
    c->borroso += m.borroso;
    c->con_vacio += m.vacio > 0.0;
    c->peor = fmax(c->peor, m.vacio);
}
static void decir(const char *que, cuenta *c) {
    if (!c->n) return;
    qsort(c->ui, (size_t)c->n, sizeof(double), cmp);
    printf("  %-18s %5d fot.  interfaz p50 %6.3f  p99 %6.3f  máx %6.3f ms   vacío %5.2f %% (peor %3.0f %%, en %d)  borroso %5.2f %%\n",
           que, c->n, c->ui[c->n / 2] * 1e3, c->ui[c->n * 99 / 100] * 1e3, c->ui[c->n - 1] * 1e3, 100.0 * c->vacio / c->n,
           100.0 * c->peor, c->con_vacio, 100.0 * c->borroso / c->n);
}

/* Desplaza con velocidad v0 (píxeles/s) que cae con `freno` por segundo (0 = constante). */
static void mover(lector *l, cuenta *c, double v0, double freno, double segundos) {
    double t = ahora(), fin = t + segundos, v = v0;
    while (t < fin) {
        double rx, ry;
        kv_vista_desplazar(l->v, 0, v * PASO, &rx, &ry);
        if (fabs(ry) > 0.5) { v = -v; } /* al llegar al final, media vuelta */
        sumar(c, fotograma(l, v));
        v *= exp(-freno * PASO);
        t += PASO;
        dormir_hasta(t);
    }
}

/* Fotogramas quietos hasta que todo esté nítido; da los segundos hasta el primer contenido y hasta el nítido. */
static void asentar(lector *l, double *primero, double *nitido) {
    double t0 = ahora(), t = t0;
    *primero = *nitido = -1.0;
    while (t - t0 < 10.0) {
        marca m = fotograma(l, 0.0);
        if (*primero < 0.0 && m.vacio < 1.0) *primero = ahora() - t0;
        if (m.vacio == 0.0 && m.borroso == 0.0) { *nitido = ahora() - t0; return; }
        t += 0.001;
        dormir_hasta(t);
    }
}

static void leer(const char *ruta, int w, int h, size_t tope) {
    double t0 = ahora(), a, b;
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    if (!d) { printf("%s: no abre (%d)\n", ruta, e); return; }
    kv_plataforma pl = {NULL, tomar, NULL, soltar, repintar, KV_RGBA, false};
    lector l = {kv_vista_nueva(d), kv_teselas_nuevas(d, &pl, tope), w, h, false};
    kv_vista_ventana(l.v, w, h, 1.0f);
    kv_vista_ajustar(l.v, KV_AJUSTE_ANCHO);
    g_pico = g_bytes;
    double abierto = ahora() - t0;
    asentar(&l, &a, &b);
    const char *nombre = strrchr(ruta, '/');
    printf("%s, %d páginas\n  abrir %.1f ms, primer contenido %.1f, nítido %.1f\n", nombre ? nombre + 1 : ruta,
           kv_doc_paginas(d), abierto * 1e3, (abierto + a) * 1e3, (abierto + b) * 1e3);

    static cuenta c;
    memset(&c, 0, sizeof(c));
    mover(&l, &c, h * 3.0, 0.0, 1.2); /* sin haber dado tiempo a adelantar nada */
    decir("nada más abrir", &c);
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < 3; i++) {
        kv_vista_ir_pagina(l.v, (int)((unsigned)(i + 1) * 7919u % (unsigned)kv_doc_paginas(d)) / 2);
        asentar(&l, &a, &b);
        mover(&l, &c, i & 1 ? -h * 3.0 : h * 3.0, 0.0, 0.8);
    }
    decir("nada más saltar", &c);
    memset(&c, 0, sizeof(c));
    mover(&l, &c, 700.0, 0.0, 2.5);
    decir("leer despacio", &c);
    memset(&c, 0, sizeof(c));
    for (int i = 0; i < 3; i++) mover(&l, &c, h * 6.0, 2.0, 1.2);
    decir("impulsos", &c);
    memset(&c, 0, sizeof(c));
    mover(&l, &c, h * 25.0, 0.0, 1.5);
    decir("a toda velocidad", &c);

    double sp = 0.0, sn = 0.0, peor = 0.0;
    enum { SALTOS = 12 };
    for (int i = 0; i < SALTOS; i++) {
        kv_vista_ir_pagina(l.v, (int)((unsigned)(i + 1) * 7919u % (unsigned)kv_doc_paginas(d)));
        asentar(&l, &a, &b);
        sp += a; sn += b;
        peor = fmax(peor, b);
    }
    printf("  saltos             primer contenido %.1f ms, nítido %.1f ms de media, %.1f el peor\n", sp / SALTOS * 1e3,
           sn / SALTOS * 1e3, peor * 1e3);

    memset(&c, 0, sizeof(c));
    double t = ahora();
    l.gesto = true;
    for (int i = 0; i < 180; i++) { /* pinza: acercar 3x y alejar hasta un tercio */
        double f = i < 60 ? pow(3.0, 1.0 / 60.0) : pow(1.0 / 9.0, 1.0 / 120.0);
        kv_vista_zoom(l.v, (float)(kv_vista_zoom_actual(l.v) * f), w / 2.0f, h / 2.0f);
        sumar(&c, fotograma(&l, 0.0));
        t += PASO;
        dormir_hasta(t);
    }
    l.gesto = false;
    decir("pinza", &c);
    asentar(&l, &a, &b);
    printf("  tras la pinza      nítido %.1f ms;  texturas, pico %.1f MB (tope %.0f)\n", b * 1e3, (double)g_pico / 1048576.0,
           (double)tope / 1048576.0);
    a = memoria();
    dormir_hasta(ahora() + 1.5);
    b = memoria();
    kv_teselas_liberar(l.t);
    kv_vista_liberar(l.v);
    kv_doc_cerrar(d);
    printf("  memoria            al acabar %.0f MB, en reposo %.0f, cerrado %.0f\n", a, b, memoria());
}

int main(int argc, char **argv) {
    int w = 1080, h = 2424; /* un Pixel 10 */
    size_t tope = 128u << 20;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] && i + 1 < argc) {
            int x = atoi(argv[i + 1]);
            if (x > 0 && argv[i][1] == 'w') w = x;
            if (x > 0 && argv[i][1] == 'h') h = x;
            if (x > 0 && argv[i][1] == 'm') tope = (size_t)x << 20;
            i++;
        } else {
            leer(argv[i], w, h, tope);
        }
    }
    return 0;
}
