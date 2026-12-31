/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un dibujo de fondo que no acaba no deja sin dibujar la página que se mira. En Linux y en Windows: con el motor ya ocupado, y antes de
 * dibujar, se pasa por aquí (--wrap), y a quien se le ha dicho se queda parado hasta que se le abre.
 * Una miniatura que no acaba tampoco deja sin las demás; ni ella y una página, sin las otras páginas.
 * Y mientras tanto se puede escribir encima del fichero, como hace Android al guardar: ni se cae, ni daña lo escrito. En Windows no se deja. */
#include <pthread.h>
#include <stdatomic.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#include "esperar.h"
#include "prueba.h"

enum { LADO = 32 };
static kv_doc *doc;
static atomic_bool abierto;
static pthread_mutex_t puerta = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t se_abre = PTHREAD_COND_INITIALIZER;
static atomic_int paradas;
static _Thread_local bool se_para;

static void abrir(void) {
    pthread_mutex_lock(&puerta);
    atomic_store(&abierto, true);
    pthread_cond_broadcast(&se_abre);
    pthread_mutex_unlock(&puerta);
}

void __real_kv_capas_aplicar(kv_doc *d, void *motor, unsigned *version);
void __wrap_kv_capas_aplicar(kv_doc *d, void *motor, unsigned *version);
void __wrap_kv_capas_aplicar(kv_doc *d, void *motor, unsigned *version) {
    if (se_para) {
        atomic_fetch_add(&paradas, 1);
        /* sin plazo: el suyo contaría todo lo que se hace mientras. Si algo se atasca, lo dice la espera de quien mira */
        pthread_mutex_lock(&puerta);
        while (!atomic_load(&abierto)) pthread_cond_wait(&se_abre, &puerta);
        pthread_mutex_unlock(&puerta);
    }
    __real_kv_capas_aplicar(d, motor, version);
}

/* Las teselas dibujan en sus hilos: aquí se les dice qué miniaturas y qué páginas no acaban (un bit por página) y se apunta qué miniaturas empiezan. */
static atomic_uint no_acaban, paginas_no, empezadas;
static atomic_int ultima; /* la última que ha empezado */

int __real_kv_doc_pintar(kv_doc *d, const kv_pintar *p, uint8_t *px, size_t paso);
int __wrap_kv_doc_pintar(kv_doc *d, const kv_pintar *p, uint8_t *px, size_t paso);
int __wrap_kv_doc_pintar(kv_doc *d, const kv_pintar *p, uint8_t *px, size_t paso) {
    const bool antes = se_para;
    if (p->prisa == KV_A_LA_VISTA || p->prisa == KV_VISTA_APARTE) {
        se_para = antes || (atomic_load(&paginas_no) >> p->pagina & 1);
    } else {
        atomic_fetch_or(&empezadas, 1u << p->pagina);
        atomic_store(&ultima, p->pagina);
        se_para = antes || (atomic_load(&no_acaban) >> p->pagina & 1);
    }
    const int r = __real_kv_doc_pintar(d, p, px, paso);
    se_para = antes;
    return r;
}

typedef struct uno {
    pthread_t h;
    bool se_para;
    kv_prisa prisa;
    atomic_bool hecho;
} uno;

static void *dibujar(void *arg) {
    uno *u = arg;
    uint8_t px[LADO * LADO * 4];
    se_para = u->se_para;
    kv_pintar q = {.ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1, .prisa = u->prisa};
    if (kv_doc_pintar(doc, &q, px, LADO * 4) == 0) atomic_store(&u->hecho, true);
    return NULL;
}

static void lanzar(uno *u, bool para, kv_prisa prisa) {
    u->se_para = para;
    u->prisa = prisa;
    atomic_store(&u->hecho, false);
    if (pthread_create(&u->h, NULL, dibujar, u)) abort();
}

/* `primero`, parado en el motor; llegan otros de fondo y luego lo que se mira, muchas veces, que tiene que salir siempre. */
static void probar(const char *que, kv_prisa primero) {
    uno a, b, c, v;
    const bool dos = primero != KV_A_LA_VISTA; /* con la página parada, la miniatura sí puede empezar */
    atomic_store(&abierto, false);
    atomic_store(&paradas, 0);
    lanzar(&a, true, primero);
    ESPERAR(atomic_load(&paradas) == 1);
    lanzar(&b, true, KV_PORTADA);
    if (dos) lanzar(&c, true, KV_MINIATURA);
    for (int i = 0; i < 200; i++) {
        lanzar(&v, false, KV_A_LA_VISTA);
        ESPERAR(atomic_load(&v.hecho)); /* si no llega, los de fondo se han quedado con todo */
        pthread_join(v.h, NULL);
    }
    COMPROBAR(atomic_load(&paradas) == 1, "%s: otro de fondo se ha puesto a dibujar", que);
    abrir();
    pthread_join(a.h, NULL);
    pthread_join(b.h, NULL);
    if (dos) pthread_join(c.h, NULL);
    COMPROBAR(atomic_load(&a.hecho) && atomic_load(&b.hecho) && (!dos || atomic_load(&c.hecho)), "%s: los de fondo no acaban", que);
}

static void *dar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    (void)ctx;
    *paso = (size_t)w * 4;
    return *px = malloc((size_t)w * (size_t)h * 4);
}
static void quitar(void *ctx, void *textura) { (void)ctx, free(textura); }

static bool hay(kv_teselas *t, int pagina) { return kv_teselas_miniatura(t, pagina, 32, NULL, NULL) != NULL; }

static void cerrar_paso(unsigned cuales) {
    atomic_store(&abierto, false);
    atomic_store(&paradas, 0);
    atomic_store(&empezadas, 0);
    atomic_store(&no_acaban, cuales);
}

static void mirar_pagina(void) {
    for (int i = 0; i < 50; i++) {
        uno v;
        lanzar(&v, false, KV_A_LA_VISTA);
        ESPERAR(atomic_load(&v.hecho));
        pthread_join(v.h, NULL);
    }
}

/* Con un documento de cuatro páginas ya en `doc`. */
static void miniaturas(void) {
    const kv_plataforma p = {.tomar = dar, .soltar = quitar, .pixel = KV_RGBA};
    kv_teselas *t = kv_teselas_nuevas(doc, &p, 64u << 20);
    if (!t) abort();
    /* una parada: las otras tres salen, y la página también */
    cerrar_paso(1u << 0);
    COMPROBAR(!hay(t, 0), "sale una miniatura sin dibujar");
    ESPERAR(atomic_load(&paradas) == 1);
    ESPERAR(hay(t, 1) & hay(t, 2) & hay(t, 3)); /* & y no &&: que se pidan todas */
    COMPROBAR(!hay(t, 0) && atomic_load(&paradas) == 1, "la parada no tenía que acabar");
    mirar_pagina();
    abrir();
    ESPERAR(hay(t, 0));
    kv_teselas_tope(t, 0);
    kv_teselas_liberar(t);
    /* otras teselas, que solo han visto tardar a la 0: primero algo más de un segundo, y luego más de cinco */
    t = kv_teselas_nuevas(doc, &p, 64u << 20);
    if (!t) abort();
    for (int larga = 0; larga < 2; larga++) {
        double antes;
        int veces = 0;
        do { /* si la máquina se para, la corta sale larga: otra vez */
            antes = segundos();
            cerrar_paso(1u << 0);
            (void)hay(t, 0);
            ESPERAR(atomic_load(&paradas) == 1);
            const double desde = segundos();
            ESPERAR(segundos() - desde > (larga ? 5.1 : 1.1));
            abrir();
            ESPERAR(hay(t, 0));
            kv_teselas_tope(t, 0);
            kv_teselas_tope(t, 64u << 20);
        } while (!larga && segundos() - antes > 4.9 && ++veces < 5);
        cerrar_paso(1u << 1);
        COMPROBAR(!hay(t, 1), "las miniaturas no se han soltado");
        ESPERAR(atomic_load(&paradas) == 1);
        /* la 0 es la última pedida, y sería la primera: si acaba pronto va detrás de las otras, y si no, espera a la parada */
        if (larga) ESPERAR(hay(t, 2) & hay(t, 3) & !hay(t, 0));
        else ESPERAR(hay(t, 2) & hay(t, 3) & hay(t, 0));
        if (larga) COMPROBAR(!(atomic_load(&empezadas) & 1u << 0), "la que tarda mucho no ha esperado");
        else COMPROBAR(atomic_load(&ultima) == 0, "la que tarda no se ha dejado para el final");
        abrir();
        ESPERAR(hay(t, 0) & hay(t, 1));
        kv_teselas_tope(t, 0);
        kv_teselas_tope(t, 64u << 20);
    }
    /* dos paradas: la tercera espera, y la página no */
    kv_teselas_tope(t, 0);
    kv_teselas_liberar(t);
    t = kv_teselas_nuevas(doc, &p, 64u << 20);
    if (!t) abort();
    cerrar_paso(1u << 0 | 1u << 1);
    (void)hay(t, 0);
    ESPERAR(atomic_load(&paradas) == 1);
    (void)hay(t, 1);
    ESPERAR(atomic_load(&paradas) == 2);
    COMPROBAR(!hay(t, 2), "tres miniaturas a la vez");
    mirar_pagina();
    COMPROBAR(!hay(t, 2) && !(atomic_load(&empezadas) & 1u << 2), "tres miniaturas a la vez, después");
    abrir();
    ESPERAR(hay(t, 0) & hay(t, 1) & hay(t, 2) & hay(t, 3));
    kv_teselas_liberar(t);
    uno v; /* solo empieza si no ha quedado nada ocupado */
    lanzar(&v, false, KV_PORTADA);
    ESPERAR(atomic_load(&v.hecho));
    pthread_join(v.h, NULL);
}

/* La página, a la vista ella sola. Mayor que su vista rápida, para que no sean lo mismo. `de_paso`: sin dejar de desplazarla, y basta la rápida. */
static bool sale(kv_teselas *t, int pagina, bool de_paso) {
    enum { GRANDE = 600 };
    static int y;
    if (de_paso) y = !y;
    const kv_hoja h = {.pagina = pagina, .y = y, .ancho = GRANDE, .alto = GRANDE};
    const kv_fotograma f = {.ventana_w = GRANDE, .ventana_h = GRANDE, .hojas = &h, .n = 1, .n_visibles = 1, .velocidad = de_paso ? 10 * GRANDE : 0};
    kv_pieza v[8];
    const int n = kv_teselas_fotograma(t, &f, v, 8);
    for (int i = 0; i < n; i++) if (v[i].nitida || de_paso) return true;
    return false;
}
static bool se_ve(kv_teselas *t, int pagina) { return sale(t, pagina, false); }

/* Con dos a la vista, la de abajo. */
static bool se_ve_debajo(kv_teselas *t, int arriba, int pagina) {
    enum { GRANDE = 600 };
    const kv_hoja h[2] = {{.pagina = arriba, .ancho = GRANDE, .alto = GRANDE}, {.pagina = pagina, .y = GRANDE, .ancho = GRANDE, .alto = GRANDE}};
    const kv_fotograma f = {.ventana_w = GRANDE, .ventana_h = 2 * GRANDE, .hojas = h, .n = 2, .n_visibles = 2};
    kv_pieza v[16];
    const int n = kv_teselas_fotograma(t, &f, v, 16);
    for (int i = 0; i < n; i++) if (v[i].nitida && v[i].y >= GRANDE) return true;
    return false;
}

/* Una miniatura y una página que no acaban: se ven las demás páginas, y después salen las demás miniaturas. */
static void las_dos(void) {
    const kv_plataforma p = {.tomar = dar, .soltar = quitar, .pixel = KV_RGBA};
    for (int otras = 0; otras < 2; otras++) { /* con más miniaturas pedidas desde el principio, o sin ellas */
        kv_teselas *t = kv_teselas_nuevas(doc, &p, 64u << 20);
        if (!t) abort();
        cerrar_paso(1u << 0);
        atomic_store(&paginas_no, 1u << 1);
        (void)hay(t, 0);
        ESPERAR(atomic_load(&paradas) == 1);
        COMPROBAR(!se_ve(t, 1), "sale una página sin dibujar");
        ESPERAR(atomic_load(&paradas) == 2);
        if (otras) (void)hay(t, 3);
        const double desde = segundos();
        ESPERAR(segundos() - desde > 1.2 || se_ve(t, 1)); /* la vista rápida de la parada tampoco acabaría: que no quite el sitio */
        ESPERAR(sale(t, 2, true));
        ESPERAR(se_ve(t, 2));
        ESPERAR(se_ve(t, 3));
        ESPERAR(se_ve(t, 2));
        ESPERAR(hay(t, 2) & hay(t, 3));
        COMPROBAR(!se_ve(t, 1) && atomic_load(&paradas) == 2, "las paradas son %d", atomic_load(&paradas));
        /* la página de la miniatura parada tampoco acaba: se deja para el final */
        kv_teselas_tope(t, 0);
        kv_teselas_tope(t, 64u << 20);
        atomic_store(&paginas_no, 1u << 0 | 1u << 1);
        ESPERAR(se_ve_debajo(t, 0, 2));
        ESPERAR(atomic_load(&paradas) == 3);
        abrir();
        ESPERAR(se_ve(t, 1));
        ESPERAR(hay(t, 0) & hay(t, 1));
        atomic_store(&paginas_no, 0);
        kv_teselas_liberar(t);
    }
}

static void escribir(const char *ruta, const uint8_t *b, size_t n) {
    FILE *f = fopen(ruta, "wb");
    if (!f || fwrite(b, 1, n, f) != n || fclose(f)) abort();
}

#ifndef _WIN32
/* Cuatro páginas con mucho que dibujar detrás de 17 MB, para que se lea proyectado, sin copiarlo a memoria. */
static uint8_t *grande(char letra, size_t *n) {
    enum { RELLENO = 17 << 20, RAYAS = 20000 };
    char *r = malloc(RELLENO + 100), *c = malloc(RAYAS * 40 + 100);
    if (!r || !c) abort();
    size_t kr = (size_t)snprintf(r, 100, "<< /Length %d >>\nstream\n", (int)RELLENO), kc = 0;
    memset(r + kr, letra, RELLENO);
    memcpy(r + kr + RELLENO, "\nendstream", 10);
    char *rayas = malloc(RAYAS * 40);
    if (!rayas) abort();
    for (int i = 0; i < RAYAS; i++) kc += (size_t)snprintf(rayas + kc, 40, "%d %d %d 1 re f\n", i % 90, i % 97, 1 + i % 7);
    size_t cab = (size_t)snprintf(c, 100, "<< /Length %zu >>\nstream\n", kc);
    memcpy(c + cab, rayas, kc);
    memcpy(c + cab + kc, "\nendstream", 10);
    free(rayas);
    const char *const o[] = {"<</Type/Catalog/Pages 2 0 R>>", "<</Type/Pages/Count 4/Kids[5 0 R 6 0 R 7 0 R 8 0 R]>>",
                             "<</Type/Page/Parent 2 0 R/MediaBox[0 0 100 100]/Contents 4 0 R>>"};
#define T(s) {(const uint8_t *)(s), strlen(s)}
    const trozo t[] = {T(o[0]), T(o[1]), {(uint8_t *)r, kr + RELLENO + 10}, {(uint8_t *)c, cab + kc + 10}, T(o[2]), T(o[2]), T(o[2]), T(o[2])};
#undef T
    uint8_t *b = pdf_trozos(t, 8, "", n);
    free(r);
    free(c);
    return b;
}

static atomic_bool basta;

static void *sin_parar(void *arg) {
    uint8_t px[LADO * LADO * 4];
    for (int i = *(const int *)arg; !atomic_load(&basta); i++) {
        kv_pintar q = {.pagina = i % 4, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 2};
        (void)kv_doc_pintar(doc, &q, px, LADO * 4); /* bien o en blanco: ya no lo va a ver nadie */
        kv_texto_soltar(kv_doc_texto(doc, i % 4));
    }
    return NULL;
}

/* `momento`: 0, el parado sigue con el fichero vacío; 1, con la mitad; 2, ya entero; 3, no hay nadie parado, y dos dibujan sin parar. */
static void encima(const char *ruta, const uint8_t *viejo, size_t nv, const uint8_t *nuevo, size_t nn, int momento) {
    escribir(ruta, viejo, nv);
    doc = kv_doc_abrir(ruta, NULL);
    if (!doc) abort();
    uno a;
    pthread_t h[2];
    static const int desde[2] = {0, 1};
    atomic_store(&abierto, false);
    atomic_store(&paradas, 0);
    atomic_store(&basta, false);
    if (momento < 3) {
        lanzar(&a, true, KV_PORTADA);
        ESPERAR(atomic_load(&paradas) == 1);
    } else {
        for (int i = 0; i < 2; i++) if (pthread_create(&h[i], NULL, sin_parar, (void *)(uintptr_t)&desde[i])) abort();
    }
    int fd = open(ruta, O_WRONLY | O_TRUNC);
    if (fd < 0) abort();
    for (size_t i = 0; i < nn; ) {
        if (momento < 3 && (int)(2 * i / nn) == momento && !atomic_load(&abierto)) {
            abrir();
            pthread_join(a.h, NULL);
        }
        ssize_t k = write(fd, nuevo + i, nn - i < 1 << 20 ? nn - i : 1 << 20);
        if (k <= 0) abort();
        i += (size_t)k;
    }
    if (close(fd)) abort();
    if (momento == 2) {
        abrir();
        pthread_join(a.h, NULL);
    }
    atomic_store(&basta, true);
    for (int i = 0; momento == 3 && i < 2; i++) pthread_join(h[i], NULL);
    kv_doc_cerrar(doc);
    COMPROBAR(empieza_por(ruta, nuevo, nn), "momento %d: lo escrito no está entero", momento);
    doc = kv_doc_abrir(ruta, NULL);
    COMPROBAR(doc && kv_doc_paginas(doc) == 4 && kv_doc_guardable(doc) == KV_OK, "momento %d: lo escrito no se abre bien", momento);
    kv_doc_cerrar(doc);
}

#endif

int main(void) {
    const char *const obj[] = {"<</Type/Catalog/Pages 2 0 R>>", "<</Type/Pages/Count 1/Kids[3 0 R]>>",
                               "<</Type/Page/Parent 2 0 R/MediaBox[0 0 100 100]>>"};
    size_t n;
    uint8_t *b = pdf_de(obj, 3, &n);
    const char *ruta = KV_TMP "/kv_atasco.pdf";
    escribir(ruta, b, n);
    free(b);
    doc = kv_doc_abrir(ruta, NULL);
    if (!doc) abort();
    probar("portada", KV_PORTADA);
    probar("miniatura", KV_MINIATURA);
    probar("la página que se mira", KV_A_LA_VISTA);
    kv_doc_cerrar(doc);
    const char *const cuatro[] = {obj[0], "<</Type/Pages/Count 4/Kids[3 0 R 4 0 R 5 0 R 6 0 R]>>", obj[2], obj[2], obj[2], obj[2]};
    b = pdf_de(cuatro, 6, &n); /* en blanco: una miniatura de más de un segundo cuenta como lenta, y las lentas esperan a la parada */
    escribir(ruta, b, n);
    free(b);
    doc = kv_doc_abrir(ruta, NULL);
    if (!doc) abort();
    miniaturas();
    las_dos();
    kv_doc_cerrar(doc);
#ifndef _WIN32
    size_t nv, nn;
    uint8_t *viejo = grande(' ', &nv), *nuevo = grande('x', &nn);
    for (int i = 0; i < 12; i++) encima(ruta, viejo, nv, nuevo, nn, i % 4);
    free(viejo);
    free(nuevo);
#endif
    remove(ruta);
    return fallos != 0;
}
