/* SPDX-License-Identifier: AGPL-3.0-only */
/* Falta memoria de verdad mientras se dibuja, se lee el texto o se busca: desde cada una de las reservas grandes, fallan todas, o solo esa.
 * Tiene que verse lo que se haya podido pintar, nunca lo que hubiera antes en el búfer; la búsqueda no puede decir que no hay nada
 * si no ha podido leer, ni guardar algo a medias y decir que está bien, y con memoria otra vez, todo como siempre. */
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

#include "esperar.h"
#include "kv_interno.h"
#include "prueba.h"

enum { LADO = 200, AGUJAS = 60, PAGINAS = 3 };

static atomic_int quedan = INT_MAX; /* reservas grandes que aún salen bien */
static atomic_int al_crear = INT_MAX; /* lo que quedará en cuanto se cree un hilo */
static atomic_int otra_vez = -1;    /* tras la que falla, las que salen bien antes de que falle otra */
static atomic_bool falta, sin_hilos, solo_una;
static size_t grande = 4096;

static bool cabe(size_t n) {
    if (n < grande || atomic_load(&quedan) == INT_MAX) return true;
    const int q = atomic_fetch_sub(&quedan, 1);
    if (q > 0 || (q < 0 && atomic_load(&solo_una))) return true;
    const int v = atomic_exchange(&otra_vez, -1);
    if (v >= 0) atomic_store(&quedan, v);
    atomic_store(&falta, true);
    errno = ENOMEM;
    return false;
}

void *__real_malloc(size_t n);
void *__real_calloc(size_t a, size_t b);
void *__real_realloc(void *p, size_t n);
int __real_posix_memalign(void **p, size_t a, size_t n);
void *__real_aligned_alloc(size_t a, size_t n);
void *__wrap_malloc(size_t n);
void *__wrap_calloc(size_t a, size_t b);
void *__wrap_realloc(void *p, size_t n);
int __wrap_posix_memalign(void **p, size_t a, size_t n);
void *__wrap_aligned_alloc(size_t a, size_t n);
void *__wrap_malloc(size_t n) { return cabe(n) ? __real_malloc(n) : NULL; }
void *__wrap_calloc(size_t a, size_t b) { return cabe(b && a > SIZE_MAX / b ? SIZE_MAX : a * b) ? __real_calloc(a, b) : NULL; }
void *__wrap_realloc(void *p, size_t n) { return cabe(n) ? __real_realloc(p, n) : NULL; }
int __wrap_posix_memalign(void **p, size_t a, size_t n) { return cabe(n) ? __real_posix_memalign(p, a, n) : ENOMEM; }
void *__wrap_aligned_alloc(size_t a, size_t n) { return cabe(n) ? __real_aligned_alloc(a, n) : NULL; }

int __real_pthread_create(pthread_t *h, const pthread_attr_t *a, void *(*f)(void *), void *arg);
int __wrap_pthread_create(pthread_t *h, const pthread_attr_t *a, void *(*f)(void *), void *arg);
int __wrap_pthread_create(pthread_t *h, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
    if (atomic_load(&al_crear) != INT_MAX) atomic_store(&quedan, atomic_load(&al_crear));
    return atomic_load(&sin_hilos) ? EAGAIN : __real_pthread_create(h, a, f, arg);
}

/* Una franja roja arriba, directa, y debajo un grupo con máscara suave, que pide memoria aparte. */
static uint8_t *documento(size_t *n) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Resources << /ExtGState << /G 5 0 R >> /XObject << /X 6 0 R >> >> >>",
        "<< /Length 52 >>\nstream\n1 0 0 rg 0 150 200 50 re f q /G gs /X Do Q          \nendstream",
        "<< /SMask << /Type /Mask /S /Luminosity /G 7 0 R >> /ca .5 >>",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 200 100] /Group << /S /Transparency /I true >> /Length 56 >>\nstream\n"
        "0 0 1 rg 0 0 150 100 re f 0 1 0 rg 50 0 150 100 re f    \nendstream",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 200 100] /Group << /S /Transparency /CS /DeviceGray >> /Length 28 >>\nstream\n"
        "1 g 20 20 160 60 re f       \nendstream",
    };
    return pdf_de(obj, sizeof(obj) / sizeof(*obj), n);
}

/* Tres páginas con la misma palabra muchas veces, cada una pintada dos veces casi en el mismo sitio (negrita falsa). Los códigos van cambiados de dos en dos, y solo ToUnicode dice qué letra es cada
 * uno: si se queda a medias, la palabra no sale. */
static uint8_t *con_texto(size_t *n) {
    static char hojas[4096];
    size_t m = 0, largo;
    for (int k = 0; k < 2; k++) {
        pon(hojas, sizeof(hojas), &m, "BT /F 6 Tf 5.%d 690 Td 7 TL ", k * 2);
        for (int i = 0; i < AGUJAS; i++) pon(hojas, sizeof(hojas), &m, "(`ftk` %d) Tj T* ", i);
        pon(hojas, sizeof(hojas), &m, "ET ");
    }
    largo = m;
    static char flujo[4200];
    m = 0;
    pon(flujo, sizeof(flujo), &m, "<< /Length %zu >>\nstream\n%s\nendstream", largo, hojas);
    static char letras[4096], tabla[4200];
    m = 0;
    pon(letras, sizeof(letras), &m, "1 begincodespacerange <00> <FF> endcodespacerange 94 beginbfchar ");
    for (int c = 0x22; c < 0x80; c++) pon(letras, sizeof(letras), &m, "<%02X> <%04X> ", c, c ^ 1);
    pon(letras, sizeof(letras), &m, "endbfchar");
    largo = m;
    m = 0;
    pon(tabla, sizeof(tabla), &m, "<< /Length %zu >>\nstream\n%s\nendstream", largo, letras);
#define PAGINA "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 700] /Contents 6 0 R /Resources << /Font << /F 7 0 R >> >> >>"
    const char *const obj[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>", PAGINA, PAGINA, PAGINA,
                               flujo, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /ToUnicode 8 0 R >>", tabla};
    return pdf_de(obj, sizeof(obj) / sizeof(*obj), n);
}

static int buscar(kv_doc *d, int *sin_leer) {
    int n;
    bool fin;
    kv_busqueda *b = kv_busqueda_nueva(d, "aguja", 0, 1, NULL, NULL);
    if (!b) return -1;
    ESPERAR((kv_busqueda_estado(b, &n, NULL, &fin), fin));
    *sin_leer = kv_busqueda_sin_leer(b);
    kv_busqueda_cerrar(b);
    return n;
}

static bool iguales(const kv_texto *a, const kv_texto *b) {
    if (!a || !b || kv_texto_n(a) != kv_texto_n(b)) return false;
    for (int i = 0; i < kv_texto_n(a); i++)
        if (kv_texto_cars(a)[i].u != kv_texto_cars(b)[i].u) return false;
    return true;
}

static void probar_texto(const char *cual, const uint8_t *b, size_t n) {
    int perdidas = 0, vueltas = 0, medias = 0, sin;
    kv_doc *limpio = kv_doc_abrir_memoria(b, n, NULL);
    const kv_texto *todo = limpio ? kv_doc_texto(limpio, 0) : NULL;
    COMPROBAR(todo && kv_texto_n(todo) > AGUJAS * 6 && kv_texto_n(todo) < AGUJAS * 12, "sin repetir: %d", todo ? kv_texto_n(todo) : -1);
    grande = 512;
    kv_espera_memoria = 1;
    for (bool sigue = true; sigue && vueltas < 4000; vueltas += SALTO) {
        kv_err e;
        kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
        COMPROBAR(d, "abrir");
        if (!d) break;
        atomic_store(&falta, false);
        atomic_store(&solo_una, vueltas % 4 > 1);
        atomic_store(&quedan, vueltas / 4);
        const bool leer = vueltas % 2;
        const kv_texto *t = leer ? kv_doc_texto(d, 0) : NULL;
        int k = leer ? 0 : buscar(d, &sin);
        atomic_store(&quedan, INT_MAX);
        const bool ha_faltado = atomic_load(&falta);
        sigue = ha_faltado || leer || vueltas % 4; /* buscar hace más reservas que leer una página */
        if (leer) {
            const bool entero = iguales(t, todo);
            COMPROBAR(entero || !atomic_load(&solo_una), "vuelta %d: falla una reserva y el texto se queda a medias", vueltas);
            COMPROBAR(entero || atomic_load(&d->texto_sin_esperar) > 0, "vuelta %d: si la falta dura, no se espera en cada página", vueltas);
            medias += !entero;
        }
        if (t) kv_texto_soltar(t);
        if (!leer && k >= 0) {
            COMPROBAR(k == AGUJAS * PAGINAS || sin > 0, "vuelta %d: %d y no dice que falten páginas", vueltas, k);
            COMPROBAR(sin <= PAGINAS && (ha_faltado || sin == 0), "vuelta %d: %d sin leer", vueltas, sin);
            perdidas += k == 0;
        }
        ESPERAR((k = buscar(d, &sin), sin == 0)); /* si no se pudo ni abrir para leer, tarda un poco en volver a probar */
        COMPROBAR(k == AGUJAS * PAGINAS && sin == 0, "vuelta %d (%s): ya con memoria, %d y %d sin leer", vueltas, leer ? "texto" : "buscar", k, sin);
        t = kv_doc_texto(d, 0);
        COMPROBAR(iguales(t, todo), "vuelta %d: el texto se ha quedado a medias", vueltas);
        if (t) kv_texto_soltar(t);
        kv_doc_cerrar(d);
    }
    printf("sin_memoria, texto%s: %d vueltas, %d búsquedas sin nada, %d textos a medias\n", cual, vueltas, perdidas, medias);
    COMPROBAR(vueltas > 4 && vueltas < 4000 && perdidas > 0 && medias > 0, "la prueba no vale");

    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
    if (d) {
        atomic_store(&sin_hilos, true);
        int k = buscar(d, &sin);
        atomic_store(&sin_hilos, false);
        COMPROBAR(k == 0 && sin == PAGINAS, "sin hilo: %d y %d sin leer", k, sin);
        kv_doc_cerrar(d);
    }
    if (todo) kv_texto_soltar(todo);
    if (limpio) kv_doc_cerrar(limpio);
}

/* Falla una sola reserva y enseguida se busca otra vez, con la espera de verdad: hasta que se pueda abrir otra instancia se lee con la que se
 * quedó a medias, y a esa ya no le falta nada, pero puede no saber descifrar. */
static void probar_seguidas(const char *cual, const uint8_t *b, size_t n) {
    grande = 1;
    kv_espera_memoria = 400;
    int k = 0, dichas = 0;
    for (bool sigue = true; sigue && k < 20000; k += SALTO) {
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        COMPROBAR(d, "abrir");
        if (!d) break;
        atomic_store(&falta, false);
        atomic_store(&solo_una, true);
        atomic_store(&quedan, k);
        for (int vez = 0; vez < 2; vez++) {
            int sin = 0;
            const int hay = buscar(d, &sin);
            atomic_store(&quedan, INT_MAX);
            if (hay < 0) continue;
            COMPROBAR(hay == AGUJAS * PAGINAS || sin > 0, "fallo %d%s, búsqueda %d: %d y no dice que falten páginas", k, cual, vez + 1, hay);
            dichas += sin > 0;
        }
        sigue = atomic_load(&falta);
        kv_doc_cerrar(d);
    }
    printf("sin_memoria, seguidas%s: %d fallos, %d búsquedas incompletas\n", cual, k, dichas);
    COMPROBAR(k > 4 && k < 20000 && dichas > 0, "la prueba no vale");
}

/* Muchas páginas, cada una de su ancho: las que no caben en los 2 ms de abrir las mide un hilo, que no puede rendirse por un fallo. */
static void probar_tamanos(void) {
    enum { N = 6000 };
    static char hojas[N][64], hijos[N * 9 + 64];
    static const char *obj[N + 2] = {"<< /Type /Catalog /Pages 2 0 R >>", hijos};
    size_t m = 0, n;
    pon(hijos, sizeof(hijos), &m, "<< /Type /Pages /Count %d /Kids [", N);
    for (int i = 0; i < N; i++) {
        pon(hijos, sizeof(hijos), &m, "%d 0 R ", i + 3);
        size_t k = 0;
        pon(hojas[i], sizeof(hojas[i]), &k, "<</Type/Page/Parent 2 0 R/MediaBox[0 0 %d 9]>>", 100 + i);
        obj[i + 2] = hojas[i];
    }
    pon(hijos, sizeof(hijos), &m, "] >>");
    uint8_t *b = pdf_de(obj, N + 2, &n);
    grande = 1;
    kv_espera_memoria = 10;
    int con_falta = 0;
    for (int k = 0, sigue = 1; sigue && k < 1000000; k = k < 30 ? k + SALTO : k * 2) {
        sigue = 0;
        for (int modo = 0; modo < 4; modo++) { /* en el hilo, todas o solo una; al abrir, solo una, o una y otra al volver a abrir */
            const bool una = modo > 0;
            kv_doc *d;
            kv_err e;
            int veces = 0;
            do { /* la cuenta de fallos es de todos los hilos: si al de medir le falta antes de que abrir acabe, abrir vuelve a empezar, y si
                  * sigue faltando dice que es eso. Entonces no se ha medido nada: otra vez el mismo caso */
                atomic_store(&quedan, INT_MAX);
                atomic_store(&falta, false);
                atomic_store(&solo_una, una);
                atomic_store(&otra_vez, modo == 3 ? k : -1);
                atomic_store(modo < 2 ? &al_crear : &quedan, modo == 3 ? 0 : k);
                d = kv_doc_abrir_memoria(b, n, &e);
                atomic_store(&al_crear, INT_MAX);
            } while (!d && modo == 0 && e == KV_E_MEMORIA && atomic_load(&falta) && ++veces < 100);
            COMPROBAR(d || (modo >= 2 && atomic_load(&falta)), "abrir");
            sigue |= modo < 3 && atomic_load(&falta);
            const int paginas = kv_doc_paginas(d);
            COMPROBAR(!d || paginas == N, "fallo %d al abrir: %d páginas", k, paginas);
            if (paginas != N) {
                atomic_store(&quedan, INT_MAX);
                if (d) kv_doc_cerrar(d);
                continue;
            }
            ESPERAR(atomic_load(&falta) || atomic_load(&d->n_tam) == N);
            if (!una) atomic_store(&quedan, INT_MAX);
            ESPERAR(atomic_load(&d->n_tam) == N);
            atomic_store(&quedan, INT_MAX);
            int mal = 0;
            for (int i = 0; i < N; i++) {
                float w, h;
                kv_doc_tam(d, i, &w, &h);
                mal += w != (float)(100 + i) || h != 9;
            }
            COMPROBAR(mal == 0, "fallo %d%s: %d páginas con otro tamaño", k, modo == 3 ? " al volver a abrir" : modo == 2 ? " al abrir" : una ? ", solo ese" : "", mal);
            con_falta += atomic_load(&falta);
            sigue |= modo < 3 && atomic_load(&falta);
            kv_doc_cerrar(d);
        }
    }
    COMPROBAR(con_falta > 4, "no ha faltado memoria al medir");

    /* cerrar mientras espera */
    kv_espera_memoria = 600000;
    atomic_store(&falta, false);
    atomic_store(&solo_una, false);
    atomic_store(&al_crear, 0);
    kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
    atomic_store(&al_crear, INT_MAX);
    if (d && d->hay_hilo_tam) ESPERAR(atomic_load(&falta)); /* una máquina muy rápida las mide todas al abrir */
    atomic_store(&quedan, INT_MAX);
    const double t = segundos();
    if (d) kv_doc_cerrar(d);
    COMPROBAR(segundos() - t < 60, "cerrar espera a que haya memoria");
    printf("sin_memoria, tamaños: %d veces\n", con_falta);
    free(b);
}

/* Un árbol de páginas tan hondo que el motor no hace su índice hasta que se le pide una página: lo que se sabía con la instancia de
 * lectura cerrada no vale para la siguiente. */
static void probar_enlaces(void) {
    enum { HONDO = 20 };
    static char nodos[HONDO][64];
    const char *obj[HONDO + 4] = {"<< /Type /Catalog /Pages 2 0 R /PageLabels << /Nums [0 << /P (A-) >>] >> "
                                  "/OCProperties << /OCGs [24 0 R] /D << /Order [24 0 R] >> >> >>"};
    size_t n;
    for (int i = 0; i < HONDO; i++) {
        snprintf(nodos[i], sizeof(nodos[i]), "<< /Type /Pages /Kids [%d 0 R] /Count 1 >>", i + 3);
        obj[i + 1] = nodos[i];
    }
    obj[HONDO + 1] = "<< /Type /Page /Parent 21 0 R /MediaBox [0 0 100 100] /Annots [23 0 R] >>";
    obj[HONDO + 2] = "<< /Type /Annot /Subtype /Link /Rect [1 1 9 9] /Dest [22 0 R /Fit] >>";
    obj[HONDO + 3] = "<< /Type /OCG /Name (Capa) >>";
    uint8_t *b = pdf_de(obj, HONDO + 4, &n);
    grande = 1;
    kv_espera_memoria = 1;
    int vueltas = 0;
    for (bool sigue = true; sigue && vueltas < 4000; vueltas += SALTO) {
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        COMPROBAR(d, "abrir");
        if (!d) break;
        kv_enlace *v = NULL;
        int k;
        if (vueltas % 2) { /* que ya se sepa todo, o que se averigüe mientras falta */
            k = kv_doc_enlaces(d, 0, &v);
            COMPROBAR(k == 1 && v[0].destino.pagina == 0, "vuelta %d: %d enlaces", vueltas, k);
            if (k > 0) kv_enlaces_liberar(v, k);
        }
        atomic_store(&falta, false);
        atomic_store(&solo_una, true);
        for (int modo = 0; modo < 2; modo++) { /* la segunda, además, al abrirla otra vez */
            v = NULL;
            atomic_store(&quedan, vueltas / 2);
            k = kv_doc_enlaces(d, 0, &v);
            char *s = kv_doc_etiqueta(d, 0);
            kv_capa *capas = NULL;
            const int hay = kv_doc_capas(d, &capas);
            atomic_store(&quedan, INT_MAX);
            kv_capas_liberar(capas, hay);
            free(s);
            if (k > 0) kv_enlaces_liberar(v, k);
            const double ya = ahora_ms() + 2;
            ESPERAR(ahora_ms() >= ya); /* para que pueda abrir otra */
        }
        sigue = atomic_load(&falta) || vueltas % 2;
        v = NULL;
        k = kv_doc_enlaces(d, 0, &v);
        COMPROBAR(k == 1 && v[0].destino.pagina == 0, "vuelta %d: ya con memoria, %d enlaces", vueltas, k);
        if (k > 0) kv_enlaces_liberar(v, k);
        char *s = kv_doc_etiqueta(d, 0);
        COMPROBAR(s && strcmp(s, "A-") == 0, "vuelta %d: ya con memoria, etiqueta «%s»", vueltas, s ? s : "");
        free(s);
        kv_capa *capas = NULL;
        const int hay = kv_doc_capas(d, &capas);
        COMPROBAR(hay == 1 && strcmp(capas[0].nombre, "Capa") == 0, "vuelta %d: ya con memoria, %d capas", vueltas, hay);
        kv_capas_liberar(capas, hay);
        kv_doc_cerrar(d);
    }
    printf("sin_memoria, enlaces: %d vueltas\n", vueltas);
    COMPROBAR(vueltas > 4 && vueltas < 4000, "la prueba no vale");
    free(b);
}

static void *leer_una_vez(void *d) {
    if (kv_lectura_tomar(d)) kv_lectura_dejar(d);
    return NULL;
}

/* La cuenta de lo que ha fallado es de cada hilo: que no coincidan no quiere decir que haya que abrir el documento otra vez. */
typedef struct aparte { kv_doc *d; atomic_int cual; } aparte;

static void *pedir_aparte(void *arg) {
    aparte *a = arg;
    atomic_store(&quedan, 0);
    atomic_store(&a->cual, kv_dibujo_tomar(a->d, false, KV_VISTA_APARTE));
    return NULL;
}

static bool ocupado(kv_doc *d, int i) {
    pthread_mutex_lock(&d->mu_bp);
    const bool si = d->ocupado[i];
    pthread_mutex_unlock(&d->mu_bp);
    return si;
}

/* Con los dos sitios ocupados y sin memoria para el tercero, lo que se mira espera a que quede uno, aunque el otro siga con algo de fondo. */
static void probar_vista_aparte(void) {
    size_t n;
    uint8_t *b = documento(&n);
    aparte a = {.d = kv_doc_abrir_memoria(b, n, NULL), .cual = -1};
    if (!a.d) abort();
    COMPROBAR(kv_dibujo_tomar(a.d, false, KV_MINIATURA) == 0 && kv_dibujo_tomar(a.d, false, KV_A_LA_VISTA) == 1, "los dos primeros");
    COMPROBAR(kv_dibujo_tomar(a.d, false, KV_VISTA_APARTE) == 2, "con memoria, el tercero");
    kv_dibujo_dejar(a.d, 2);
    kv_doc_recoger(a.d);
    grande = 1;
    atomic_store(&falta, false);
    atomic_store(&solo_una, false);
    pthread_t h;
    if (pthread_create(&h, NULL, pedir_aparte, &a)) abort();
    ESPERAR(atomic_load(&falta));
    atomic_store(&quedan, INT_MAX);
    ESPERAR(!ocupado(a.d, 2));
    COMPROBAR(atomic_load(&a.cual) == -1, "sin memoria, le dan el %d", atomic_load(&a.cual));
    kv_dibujo_dejar(a.d, 1);
    ESPERAR(atomic_load(&a.cual) == 1);
    pthread_join(h, NULL);
    kv_dibujo_dejar(a.d, 1);
    kv_dibujo_dejar(a.d, 0);
    kv_doc_cerrar(a.d);
    free(b);
}

static void probar_turnos(void) {
    size_t n;
    uint8_t *b = con_texto(&n);
    grande = 1;
    kv_espera_memoria = 1;
    int k = 0;
    for (bool sigue = true; sigue && k < 1000; k += SALTO) {
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        COMPROBAR(d, "abrir");
        if (!d) break;
        atomic_store(&falta, false);
        atomic_store(&solo_una, true);
        atomic_store(&quedan, k);
        kv_texto_soltar(kv_doc_texto(d, 0)); /* le falta a este hilo, y no a los otros */
        atomic_store(&quedan, INT_MAX);
        sigue = atomic_load(&falta);
        int veces = 0;
        for (int i = 0; i < 8; i++) {
            const double antes = d->bt_desde;
            ESPERAR(ahora_ms() >= antes);
            pthread_t h;
            if (i % 2) leer_una_vez(d);
            else if (pthread_create(&h, NULL, leer_una_vez, d) == 0) pthread_join(h, NULL);
            veces += d->bt_desde != antes;
        }
        COMPROBAR(veces <= 1, "fallo %d: después, el documento se ha abierto %d veces", k, veces);
        kv_doc_cerrar(d);
    }
    printf("sin_memoria, turnos: %d fallos\n", k);
    COMPROBAR(k > 4 && k < 1000, "la prueba no vale");
    free(b);
}

/* Falla una sola reserva al guardar una nota, o al copiar las páginas a otro documento: si dice que lo ha hecho, no puede faltar nada. */
static void probar_guardar(const char *cual, const uint8_t *b, size_t n) {
    char ruta[256];
    snprintf(ruta, sizeof(ruta), "%s/kv_sin_memoria_%d.pdf", KV_TMP, (int)getpid());
    const kv_nota_nueva nota = {.clase = KV_NOTA_ICONO, .texto = "nueva", .caja = {20, 20, 44, 44}};
    const kv_edicion cambios = {.nuevas = &nota, .n_nuevas = 1};
    const kv_copiada hojas[PAGINAS] = {{0, 0}, {1, 0}, {2, 0}};
    grande = 1;
    kv_espera_memoria = 1;
    kv_doc *limpio = kv_doc_abrir_memoria(b, n, NULL);
    const kv_texto *todo = limpio ? kv_doc_texto(limpio, PAGINAS - 1) : NULL;
    for (int copia = 0; copia < 2; copia++) {
        int k = 0, bien = 0;
        for (bool sigue = true; sigue && k < 20000; k += SALTO) {
            kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
            COMPROBAR(d, "abrir");
            if (!d) break;
            atomic_store(&falta, false);
            atomic_store(&solo_una, true);
            atomic_store(&quedan, k);
            const kv_err e = copia ? kv_doc_copiar_paginas(d, hojas, PAGINAS, ruta, -1) : kv_doc_guardar(d, &cambios, ruta, -1);
            atomic_store(&quedan, INT_MAX);
            sigue = atomic_load(&falta);
            COMPROBAR(e == KV_OK || sigue, "sin que falte nada, da %d", (int)e);
            kv_doc_cerrar(d);
            if (e != KV_OK) continue;
            bien++;
            d = kv_doc_abrir(ruta, NULL);
            const int paginas = kv_doc_paginas(d);
            kv_nota *v = NULL;
            const int notas = d ? kv_doc_notas(d, 0, &v) : 0;
            const kv_texto *t = d ? kv_doc_texto(d, PAGINAS - 1) : NULL;
            COMPROBAR(paginas == PAGINAS && notas == !copia && iguales(t, todo), "fallo %d%s: dice que ha %s, y hay %d páginas y %d notas", k, cual,
                      copia ? "copiado" : "guardado", paginas, notas);
            kv_texto_soltar(t);
            kv_notas_liberar(v, notas);
            kv_doc_cerrar(d);
        }
        printf("sin_memoria, %s%s: %d fallos\n", copia ? "copiar páginas" : "guardar", cual, k);
        COMPROBAR(k > 4 && k < 20000 && bien > 0, "la prueba no vale");
    }
    unlink(ruta);
    kv_texto_soltar(todo);
    kv_doc_cerrar(limpio);
}

/* Lo mismo al sacar un adjunto. */
static void probar_adjunto(const uint8_t *b, size_t n) {
    char ruta[256];
    snprintf(ruta, sizeof(ruta), "%s/kv_sin_memoria_%d.txt", KV_TMP, (int)getpid());
    grande = 1;
    int k = 0, bien = 0;
    for (bool sigue = true; sigue && k < 20000; k += SALTO) {
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        kv_doc *otro = kv_doc_abrir_memoria(b, n, NULL); /* para saber cuál es sin que `d` haya leído nada */
        kv_adjunto *v = NULL;
        const int hay = kv_doc_adjuntos(otro, -1, &v), id = hay == 1 ? v[0].id : 0;
        kv_adjuntos_liberar(v, hay);
        kv_doc_cerrar(otro);
        FILE *f = fopen(ruta, "wb");
        COMPROBAR(d && id > 0 && f, "preparar: %d adjuntos", hay);
        if (!d || id <= 0 || !f) abort();
        atomic_store(&falta, false);
        atomic_store(&solo_una, true);
        atomic_store(&quedan, k);
        const kv_err e = kv_doc_adjunto_guardar(d, id, fileno(f), 1 << 20, NULL);
        atomic_store(&quedan, INT_MAX);
        sigue = atomic_load(&falta);
        fclose(f);
        kv_doc_cerrar(d);
        COMPROBAR(e == KV_OK || sigue, "sin que falte nada, da %d", (int)e);
        if (e != KV_OK) continue;
        bien++;
        size_t m;
        uint8_t *s = leer_fichero(ruta, &m);
        COMPROBAR(m == 3000 && veces(s, m, "un renglon\n\n") == 250, "fallo %d: dice que lo ha guardado, y son %zu bytes", k, m);
        free(s);
    }
    unlink(ruta);
    printf("sin_memoria, adjunto: %d fallos\n", k);
    COMPROBAR(k > 4 && k < 20000 && bien > 0, "la prueba no vale");
}

static bool segunda_intentada(kv_doc *d) {
    pthread_mutex_lock(&d->mu_bp);
    const bool si = d->ocupado[1] || d->bp1_fallo;
    pthread_mutex_unlock(&d->mu_bp);
    return si;
}

/* Si la soltara antes de que se intente abrir la segunda, le darían esta y no se probaría nada. */
static void *soltar_la_primera(void *d) {
    ESPERAR(segunda_intentada(d));
    esperar_seguido(.002);
    kv_dibujo_dejar(d, 0);
    return NULL;
}

/* Falla una reserva al abrir la segunda instancia de dibujo: si se queda a medias, dibujaría mal hasta que se cerrase el documento. */
static void probar_segunda(const char *cual, const uint8_t *b, size_t n) {
    static uint8_t bueno[LADO * LADO * 4], px[LADO * LADO * 4];
    const kv_pintar p = {.ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1};
    grande = 1;
    int k = 0, abiertas = 0;
    for (bool sigue = true; sigue && k < 20000; k += SALTO) {
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        COMPROBAR(d, "abrir");
        if (!d) break;
        COMPROBAR(kv_doc_pintar(d, &p, bueno, LADO * 4) == 0, "con memoria");
        pthread_t h;
        COMPROBAR(kv_dibujo_tomar(d, false, KV_A_LA_VISTA) == 0, "la primera");
        const bool hay = pthread_create(&h, NULL, soltar_la_primera, d) == 0;
        if (!hay) kv_dibujo_dejar(d, 0);
        atomic_store(&falta, false);
        atomic_store(&solo_una, true);
        atomic_store(&quedan, k);
        const int i = kv_dibujo_tomar(d, false, KV_A_LA_VISTA); /* si no puede abrirla, espera a la primera */
        atomic_store(&quedan, INT_MAX);
        sigue = atomic_load(&falta);
        if (hay) pthread_join(h, NULL);
        kv_dibujo_dejar(d, i);
        if (d->bp[1]) {
            abiertas++;
            COMPROBAR(kv_dibujo_tomar(d, false, KV_A_LA_VISTA) == 0, "la primera");
            COMPROBAR(kv_doc_pintar(d, &p, px, LADO * 4) == 0 && memcmp(px, bueno, sizeof(px)) == 0, "fallo %d%s: la segunda dibuja otra cosa", k, cual);
            kv_dibujo_dejar(d, 0);
        }
        kv_doc_cerrar(d);
    }
    printf("sin_memoria, segunda instancia%s: %d fallos\n", cual, k);
    COMPROBAR(k > 4 && k < 20000 && abiertas > 0, "la prueba no vale");
}

/* La primera página y la última, como se ven. */
static bool ver(kv_doc *d, uint8_t *px) {
    bool bien = d != NULL;
    for (int i = 0; i < 2 && bien; i++) {
        const kv_pintar p = {.pagina = i ? kv_doc_paginas(d) - 1 : 0, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1};
        bien = kv_doc_pintar(d, &p, px + (size_t)i * LADO * LADO * 4, LADO * 4) == 0;
    }
    return bien;
}

/* Falla al abrir, y después hay memoria: si se abre, tiene que verse y copiarse como siempre; si no, por falta de memoria, y no por dañado
 * ni por la contraseña. */
static void probar_abrir(const char *cual, const char *ruta, const char *clave) {
    static uint8_t bueno[LADO * LADO * 8], px[LADO * LADO * 8];
    char sale[256];
    snprintf(sale, sizeof(sale), "%s/kv_sin_memoria_%d.pdf", KV_TMP, (int)getpid());
    grande = 1;
    kv_espera_memoria = 1;
    kv_doc *d = kv_doc_abrir_clave(ruta, -1, clave, NULL);
    const kv_texto *todo = d ? kv_doc_texto(d, 0) : NULL;
    const int paginas = kv_doc_paginas(d);
    COMPROBAR(ver(d, bueno) && todo && kv_texto_n(todo) > 0, "%s: con memoria", cual);
    kv_doc_cerrar(d);
    static const char *const modos[] = {"", ", y sigue faltando", ", y otra al volver a abrir"};
    for (int modo = 0; modo < 3; modo++) {
        int k = 0, no_abre = 0, de_leer = 0;
        for (bool sigue = true; sigue && k < 20000; k += k < 30 ? 1 : SALTO) {
            kv_err e = KV_OK;
            atomic_store(&falta, false);
            atomic_store(&solo_una, modo != 1);
            atomic_store(&otra_vez, modo == 2 ? k : -1);
            atomic_store(&quedan, modo == 2 ? 0 : k);
            d = kv_doc_abrir_clave(ruta, -1, clave, &e);
            sigue = modo == 2 ? atomic_load(&quedan) < 0 : atomic_load(&falta);
            atomic_store(&quedan, INT_MAX);
            no_abre += !d;
            COMPROBAR(d || (e == KV_E_MEMORIA && sigue), "%s, fallo %d: no se abre, y da %d", cual, k, (int)e);
            const bool editable = d && kv_doc_guardable(d) == KV_OK;
            COMPROBAR(!d || editable || modo, "%s, fallo %d: se queda solo para leer", cual, k);
            if (!editable) { /* si vuelve a faltar puede quedar a medias, pero sin poder editarse */
                de_leer += d != NULL;
                kv_doc_cerrar(d);
                continue;
            }
            COMPROBAR(ver(d, px) && memcmp(px, bueno, sizeof(px)) == 0, "%s, fallo %d: se ve distinto", cual, k);
            kv_copiada hojas[PAGINAS];
            for (int i = 0; i < paginas && i < PAGINAS; i++) hojas[i] = (kv_copiada){i, 0};
            e = kv_doc_copiar_paginas(d, hojas, paginas < PAGINAS ? paginas : PAGINAS, sale, -1);
            kv_doc_cerrar(d);
            d = e == KV_OK ? kv_doc_abrir_clave(sale, -1, clave, NULL) : NULL;
            const kv_texto *t = d ? kv_doc_texto(d, 0) : NULL;
            COMPROBAR(iguales(t, todo) && ver(d, px) && memcmp(px, bueno, sizeof(px)) == 0, "%s, fallo %d: la copia es distinta (%d)", cual, k, (int)e);
            kv_texto_soltar(t);
            kv_doc_cerrar(d);
        }
        printf("sin_memoria, abrir %s%s: %d fallos, %d sin abrir, %d solo para leer\n", cual, modos[modo], k, no_abre, de_leer);
        COMPROBAR(k > 4 && k < 20000 && (no_abre + de_leer > 0) == (modo > 0), "la prueba no vale");
    }
    unlink(sale);
    kv_texto_soltar(todo);
}

static void con_letras(const char *cual, uint8_t *b, size_t n) {
    probar_texto(cual, b, n);
    probar_seguidas(cual, b, n);
    probar_guardar(cual, b, n);
    probar_segunda(cual, b, n);
    free(b);
}

/* Las firmas: o no se sabe cuáles hay, o están todas y ninguna cambia de buena a mala ni al revés. */
static void probar_firmas(const char *datos) {
    static const struct { const char *f, *clave; } CASOS[] = {{"rsa", NULL}, {"dos", NULL}, {"sellada", NULL}, {"x509_sha1", NULL}, {"pkcs7_sha1", NULL}, {"trozos", NULL}, {"ber", NULL}, {"sin_angulos", NULL}, {"mal_contenido", NULL}, {"mal_firma", NULL}, {"mal_final", NULL}, {"cifrada", "clavé"}};
    grande = 1;
    kv_espera_memoria = 1;
    int puntos = 0, sin_saber = 0, sin_lista = 0;
    for (size_t c = 0; c < sizeof(CASOS) / sizeof(*CASOS); c++) {
        const char *f = CASOS[c].f;
        char ruta[1024];
        snprintf(ruta, sizeof(ruta), "%s/firmas/%s.pdf", datos, f);
        kv_firma *bien, *v;
        kv_doc *d = kv_doc_abrir_clave(ruta, -1, CASOS[c].clave, NULL);
        const int n = d ? kv_doc_firmas(d, &bien) : 0;
        COMPROBAR(n > 0, "%s: con memoria, %d firmas", f, n);
        if (n <= 0) abort();
        kv_doc_cerrar(d);
        for (int dura = 0; dura < 2; dura++) {
            int k = 0;
            for (bool sigue = true; sigue && k < 20000; k += k < 30 ? 1 : SALTO, puntos++) {
                d = kv_doc_abrir_clave(ruta, -1, CASOS[c].clave, NULL);
                COMPROBAR(d, "%s: no se abre", f);
                if (!d) abort();
                atomic_store(&falta, false);
                atomic_store(&solo_una, !dura);
                atomic_store(&quedan, k);
                int m = kv_doc_firmas(d, &v);
                atomic_store(&quedan, INT_MAX);
                sigue = atomic_load(&falta);
                COMPROBAR(m == n || (m == -1 && sigue), "%s, fallo %d: %d firmas de %d", f, k, m, n);
                sin_lista += m < 0;
                for (int i = 0; m == n && i < n; i++) {
                    COMPROBAR(v[i].estado == bien[i].estado || (sigue && v[i].estado == KV_FIRMA_SIN_COMPROBAR), "%s, fallo %d: la firma %d pasa de %d a %d", f, k, i, (int)bien[i].estado, (int)v[i].estado);
                    sin_saber += v[i].estado != bien[i].estado;
                }
                if (m > 0) kv_firmas_liberar(v, m);
                ESPERAR((m = kv_doc_firmas(d, &v)) >= 0); /* ya con memoria, sin cerrar el documento */
                COMPROBAR(m == n, "%s, tras el fallo %d: %d firmas de %d", f, k, m, n);
                for (int i = 0; m == n && i < n; i++) COMPROBAR(v[i].estado == bien[i].estado, "%s, tras el fallo %d: la firma %d sale %d", f, k, i, (int)v[i].estado);
                if (m > 0) kv_firmas_liberar(v, m);
                kv_doc_cerrar(d);
            }
            COMPROBAR(k > 4 && k < 20000, "%s: la prueba no vale", f);
        }
        kv_firmas_liberar(bien, n);
    }
    printf("sin_memoria, firmas: %d fallos, %d sin lista, %d sin comprobar\n", puntos, sin_lista, sin_saber);
    COMPROBAR(sin_lista > 0 && sin_saber > 0, "la prueba no vale");
}

int main(int argc, char **argv) {
    size_t n;
    uint8_t *b = documento(&n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
    COMPROBAR(d, "abrir: %d", (int)e);
    if (!d) return 1;
    static uint8_t bueno[LADO * LADO * 4], px[LADO * LADO * 4];
    kv_pintar p = {.ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1};
    COMPROBAR(kv_doc_pintar(d, &p, bueno, LADO * 4) == 0 && bueno[0] == 255 && bueno[1] == 0, "con memoria");

    int parciales = 0, vacias = 0, vueltas = 0;
    for (bool sigue = true; sigue && vueltas < 2000; vueltas++) {
        for (size_t i = 0; i < sizeof(px); i += 4) memcpy(px + i, "\x12\x34\x56\xff", 4); /* lo de otra página */
        atomic_store(&falta, false);
        atomic_store(&quedan, vueltas);
        const int r = kv_doc_pintar(d, &p, px, LADO * 4);
        atomic_store(&quedan, INT_MAX);
        sigue = atomic_load(&falta);
        size_t sucios = 0, blancos = 0;
        for (size_t i = 0; i < sizeof(px); i += 4) {
            sucios += memcmp(px + i, "\x12\x34\x56\xff", 4) == 0 || px[i + 3] != 255;
            blancos += memcmp(px + i, "\xff\xff\xff\xff", 4) == 0;
        }
        COMPROBAR(r >= 0, "vuelta %d: da %d", vueltas, r);
        COMPROBAR(sucios == 0, "vuelta %d (%d): %zu píxeles de antes o transparentes", vueltas, r, sucios);
        COMPROBAR(r != 0 || memcmp(px, bueno, sizeof(px)) == 0, "vuelta %d: distinta y no lo dice", vueltas);
        if (r == KV_INCOMPLETA) {
            if (blancos == LADO * LADO) vacias++;
            else parciales++;
        }
        COMPROBAR(kv_doc_pintar(d, &p, px, LADO * 4) == 0 && memcmp(px, bueno, sizeof(px)) == 0, "vuelta %d: ya con memoria no sale como siempre", vueltas);
    }
    printf("sin_memoria: %d vueltas, %d incompletas y %d sin nada\n", vueltas, parciales, vacias);
    COMPROBAR(vueltas > 1 && vueltas < 2000, "no ha faltado memoria nunca, o siempre");
    COMPROBAR(parciales > 0 && vacias > 0, "sin alguno de los dos casos, la prueba no vale");

    /* girada, el búfer de en medio lo pide el visor */
    p.giro = 90;
    p.tema = KV_SEPIA;
    atomic_store(&quedan, 0);
    const int r = kv_doc_pintar(d, &p, px, LADO * 4);
    atomic_store(&quedan, INT_MAX);
    const uint32_t papel = kv_tema_color(KV_SEPIA, 0xFFFFFF);
    COMPROBAR(r == KV_INCOMPLETA && px[0] == (uint8_t)(papel >> 16) && px[1] == (uint8_t)(papel >> 8) && px[2] == (uint8_t)papel, "girada: %d, %d %d %d", r, px[0], px[1], px[2]);
    kv_doc_cerrar(d);
    free(b);
    b = con_texto(&n);
    char claro[256]; /* sin cifrar */
    snprintf(claro, sizeof(claro), "%s/kv_sin_memoria_claro_%d.pdf", KV_TMP, (int)getpid());
    FILE *g = fopen(claro, "wb");
    COMPROBAR(g && fwrite(b, 1, n, g) == n && fclose(g) == 0, "%s", claro);
    probar_abrir("sin cifrar", claro, NULL);
    unlink(claro);
    con_letras("", b, n);
    char ruta[1024]; /* el mismo texto, cifrado y sin contraseña para abrirlo */
    snprintf(ruta, sizeof(ruta), "%s/vacia_aes_256_texto.pdf", argc > 1 ? argv[1] : "datos");
    probar_abrir("cifrado", ruta, NULL);
    char otra[1024];
    snprintf(otra, sizeof(otra), "%s/sin_memoria/aes_256_clave.pdf", argc > 1 ? argv[1] : "datos");
    probar_abrir("con contraseña", otra, "hola");
    b = leer_fichero(ruta, &n);
    probar_adjunto(b, n);
    con_letras(", cifrado", b, n);
    probar_firmas(argc > 1 ? argv[1] : "datos");
    probar_tamanos();
    probar_enlaces();
    probar_vista_aparte();
    probar_turnos();
    return fallos != 0;
}
