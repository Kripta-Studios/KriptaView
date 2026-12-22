/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un documento usado a la vez por varios hilos, como hace el lector: dibujo, texto y enlaces, tamaños, avisos de poca
 * memoria y cierre con el recuento de tamaños a medias. Da su fruto con -fsanitize=thread. */
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#include "prueba.h"

enum { N = 600, LADO = 48, VUELTAS = 300 };

static kv_doc *doc;
static atomic_bool parar;
static atomic_int malas;

static void *dibujar(void *arg) {
    int salto = *(const int *)arg;
    static const uint32_t color[3] = {0xFF0000, 0x00FF00, 0x0000FF};
    uint8_t px[LADO * LADO * 4];
    for (int i = 0; i < VUELTAS; i++) {
        int p = i * salto % N;
        kv_pintar q = {.pagina = p, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1 + i % 2};
        if (kv_doc_pintar(doc, &q, px, LADO * 4) != 0) atomic_fetch_add(&malas, 1);
        const uint8_t *c = px + (LADO / 4 * LADO + LADO / 4) * 4;
        if (((uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]) != color[p % 3]) atomic_fetch_add(&malas, 1);
    }
    return NULL;
}

static void *leer(void *arg) {
    (void)arg;
    for (int i = 0; i < VUELTAS; i++) {
        int p = i * 7 % N;
        kv_enlace *e;
        int n = kv_doc_enlaces(doc, p, &e);
        kv_enlaces_liberar(e, n);
        const kv_texto *t = kv_doc_texto(doc, p), *u = kv_doc_texto_si_esta(doc, p);
        if (u && kv_texto_n(u) != kv_texto_n(t)) atomic_fetch_add(&malas, 1);
        kv_texto_soltar(t);
        kv_texto_soltar(u);
        free(kv_doc_etiqueta(doc, p));
    }
    return NULL;
}

static void *recortar(void *arg) {
    (void)arg;
    while (!atomic_load(&parar)) {
        kv_doc_soltar_memoria(doc);
        struct timespec t = {0, 500000};
        nanosleep(&t, NULL);
    }
    return NULL;
}

int main(void) {
    char **obj = calloc(N + 6, sizeof(*obj)), *kids = malloc(N * 12 + 64);
    size_t k = (size_t)snprintf(kids, 64, "<< /Type /Pages /Count %d /Kids [", N);
    for (int i = 0; i < N; i++) k += (size_t)snprintf(kids + k, 12, "%d 0 R ", i + 7);
    snprintf(kids + k, 8, "] >>");
    static const char *const rgb[3] = {"1 0 0", "0 1 0", "0 0 1"};
    obj[0] = strdup("<< /Type /Catalog /Pages 2 0 R >>");
    obj[1] = kids;
    obj[2] = strdup("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
    for (int i = 0; i < 3; i++) {
        char c[200], o[300];
        int l = snprintf(c, sizeof(c), "%s rg 0 50 100 50 re f 0 g BT /F1 12 Tf 10 20 Td (Hola %d) Tj ET", rgb[i], i);
        snprintf(o, sizeof(o), "<< /Length %d >>\nstream\n%s\nendstream", l, c);
        obj[3 + i] = strdup(o);
    }
    for (int i = 0; i < N; i++) {
        char o[300];
        snprintf(o, sizeof(o),
                 "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents %d 0 R /Resources << /Font << /F1 3 0 R >> >> "
                 "/Annots [<< /Type /Annot /Subtype /Link /Rect [0 0 50 50] /Dest [%d 0 R /Fit] >>] >>",
                 4 + i % 3, 7 + (i + 1) % N);
        obj[i + 6] = strdup(o);
    }
    size_t n;
    uint8_t *pdf = pdf_de((const char *const *)obj, N + 6, &n);
    for (int ronda = 0; ronda < 3; ronda++) {
        kv_err e;
        doc = kv_doc_abrir_memoria(pdf, n, &e);
        COMPROBAR(doc != NULL, "abrir: %d", e);
        if (!doc) return 1;
        atomic_store(&parar, false);
        static const int saltos[2] = {1, 13};
        pthread_t h[5];
        pthread_create(&h[0], NULL, dibujar, (void *)(uintptr_t)&saltos[0]);
        pthread_create(&h[1], NULL, dibujar, (void *)(uintptr_t)&saltos[1]);
        pthread_create(&h[2], NULL, leer, NULL);
        pthread_create(&h[3], NULL, leer, NULL);
        pthread_create(&h[4], NULL, recortar, NULL);
        for (int i = 0; i < 4; i++) pthread_join(h[i], NULL);
        atomic_store(&parar, true);
        pthread_join(h[4], NULL);
        kv_doc_cerrar(doc);
        doc = kv_doc_abrir_memoria(pdf, n, &e); /* y cerrar sin esperar a nada */
        kv_doc_cerrar(doc);
    }
    COMPROBAR(atomic_load(&malas) == 0, "%d resultados malos", atomic_load(&malas));
    free(pdf);
    for (int i = 0; i < N + 6; i++) free(obj[i]);
    free(obj);
    return fallos != 0;
}
