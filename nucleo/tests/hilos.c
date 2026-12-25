/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un documento usado a la vez por varios hilos, como hace el lector: dibujo, texto y enlaces, tamaños, avisos de poca
 * memoria y cierre con el recuento de tamaños a medias. Da su fruto con -fsanitize=thread. */
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>

#include "esperar.h"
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
        const kv_texto *t = kv_doc_texto(doc, p), *u = kv_doc_texto(doc, p);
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
        sched_yield();
    }
    return NULL;
}

/* ---------- cerrar con el planificador en plena faena ---------- */

static void *tomar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    (void)ctx;
    *paso = (size_t)w * 4;
    return *px = malloc(*paso * (size_t)h);
}
static void soltar(void *ctx, void *t) { (void)ctx; free(t); }
static void avisar(void *ctx) { atomic_fetch_add((atomic_int *)ctx, 1); }

/* Páginas con una foto grande, para que haya vistas rápidas, vecinas y trozos en marcha al liberar. El motor no admite
 * que se cierre un documento mientras lo dibuja. */
static void cerrar_a_medias(void) {
    enum { PAG = 12, F = 1200, TIRA = 128 };
    size_t crudo = (size_t)F * F * 3, n = crudo / TIRA * (TIRA + 1) + 200;
    char *foto = malloc(n);
    size_t k = 0;
    pon(foto, n, &k, "<< /Type /XObject /Subtype /Image /Width %d /Height %d /BitsPerComponent 8 /ColorSpace /DeviceRGB "
                     "/Filter /RunLengthDecode /Length %zu >>\nstream\n", F, F, crudo / TIRA * (TIRA + 1) + 1);
    for (size_t i = 0; i < crudo; i += TIRA) {
        foto[k++] = TIRA - 1;
        for (size_t j = 0; j < TIRA; j++) foto[k++] = (char)((i + j) * 31 >> 3);
    }
    foto[k++] = (char)128;
    pon(foto, n, &k, "\nendstream");
    char kids[PAG * 8 + 80], hoja[PAG][160];
    size_t m = 0;
    pon(kids, sizeof(kids), &m, "<< /Type /Pages /Count %d /Kids [", PAG);
    static const char cat[] = "<< /Type /Catalog /Pages 2 0 R >>";
    static const char con[] = "<< /Length 55 >>\nstream\nq 600 0 0 800 0 0 cm /I Do Q q 300 0 0 300 9 9 cm /I Do Q  \nendstream";
    trozo o[PAG + 4] = {{(const uint8_t *)cat, sizeof(cat) - 1}, {NULL, 0}, {(const uint8_t *)con, sizeof(con) - 1}, {(uint8_t *)foto, k}};
    for (int i = 0; i < PAG; i++) {
        pon(kids, sizeof(kids), &m, "%d 0 R ", i + 5);
        int l = snprintf(hoja[i], sizeof(hoja[i]), "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Contents 3 0 R "
                                                   "/Resources << /XObject << /I 4 0 R >> >> >>");
        o[i + 4] = (trozo){(uint8_t *)hoja[i], (size_t)l};
    }
    pon(kids, sizeof(kids), &m, "] >>");
    o[1] = (trozo){(uint8_t *)kids, m};
    uint8_t *pdf = pdf_trozos(o, PAG + 4, "", &n);
    for (int v = 0; v < 24; v += SALTO > 1 ? 2 : 1) {
        atomic_int avisos = 0;
        kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
        kv_plataforma q = {.ctx = &avisos, .tomar = tomar, .soltar = soltar, .repintar = avisar, .pixel = KV_BGRA};
        kv_teselas *t = d ? kv_teselas_nuevas(d, &q, (size_t)32 << 20) : NULL;
        COMPROBAR(t != NULL, "sin planificador");
        if (!t) break;
        kv_pieza z[64];
        for (int i = 0; i <= v % 6; i++) {
            int ancho = v % 4 == 3 ? 1800 : 600, alto = ancho * 4 / 3;
            kv_hoja h[2] = {{(v + i * 5) % PAG, 0, 0, ancho, alto}, {(v + i * 5 + 1) % PAG, 0, alto + 10, ancho, alto}};
            kv_fotograma f = {.hojas = h, .n = 2, .n_visibles = 1, .ventana_w = 600, .ventana_h = 800, .tema = i & 1 ? KV_OSCURO : KV_CLARO,
                              .velocidad = i % 3 == 2 ? 8000 : 0, .en_gesto = i % 5 == 4};
            kv_teselas_fotograma(t, &f, z, 64);
            kv_teselas_miniatura(t, i % PAG, 90, NULL, NULL);
            const double fin = segundos() + v * 7 % 13 * 3e-3; /* para cerrar cada vez en un momento distinto */
            ESPERAR(segundos() >= fin);
        }
        kv_teselas_liberar(t);
        kv_doc_cerrar(d);
    }
    free(pdf);
    free(foto);
}

/* ---------- avisos de poca memoria mientras se dibuja ---------- */

/* El motor guarda el dibujo de un grupo que se repite, y soltarlo mientras otro hilo lo usa es leer memoria ajena. */
static void *repetir(void *arg) {
    (void)arg;
    enum { L = 400 };
    uint8_t *px = malloc(L * L * 4);
    for (int i = 0; i < 60; i += SALTO > 1 ? 2 : 1) {
        kv_pintar q = {.pagina = 0, .ancho = L, .alto = L, .w = L, .h = L, .hilos = 1};
        if (!px || kv_doc_pintar(doc, &q, px, L * 4) != 0) atomic_fetch_add(&malas, 1);
    }
    free(px);
    return NULL;
}

static void recortar_a_medias(void) {
    char pagina[2000], grupo[500];
    size_t k = 0;
    for (int i = 0; i < 24; i++) pon(pagina, sizeof(pagina), &k, "q 1 0 0 1 %d %d cm /T gs /F Do Q\n", i % 6 * 5, i / 6 * 5);
    static const char *const dibujo = "0.5 g 0 0 50 50 re f 1 0 0 rg 25 25 50 50 re f 0 0 1 rg 10 40 40 20 re f";
    snprintf(grupo, sizeof(grupo), "<< /Type /XObject /Subtype /Form /BBox [0 0 75 75] /Group << /S /Transparency /I true >> /Length %zu >>\nstream\n%s\nendstream",
             strlen(dibujo), dibujo);
    char contenido[2100];
    snprintf(contenido, sizeof(contenido), "<< /Length %zu >>\nstream\n%s\nendstream", k, pagina);
    const char *obj[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
                         "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents 4 0 R /Resources << /XObject << /F 5 0 R >> "
                         "/ExtGState << /T << /ca 0.5 >> >> >> >>",
                         contenido, grupo};
    size_t n;
    uint8_t *pdf = pdf_de(obj, 5, &n);
    doc = kv_doc_abrir_memoria(pdf, n, NULL);
    COMPROBAR(doc != NULL, "abrir el de los grupos");
    if (doc) {
        pthread_t h[3];
        atomic_store(&parar, false);
        for (int i = 0; i < 3; i++) pthread_create(&h[i], NULL, i < 2 ? repetir : recortar, NULL);
        for (int i = 0; i < 2; i++) pthread_join(h[i], NULL);
        atomic_store(&parar, true);
        pthread_join(h[2], NULL);
        kv_doc_cerrar(doc);
    }
    free(pdf);
}

int main(void) {
    cerrar_a_medias();
    recortar_a_medias();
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
