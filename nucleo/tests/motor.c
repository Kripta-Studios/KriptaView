/* SPDX-License-Identifier: AGPL-3.0-only */
/* Motor ajeno de mentira, que pinta cada píxel según su sitio en la página: con recorte, sin recorte, con mucha pila, con
 * páginas mal colocadas y con errores. */
#include "prueba.h"
#include <math.h>

#include "kv_motor.h"

enum { W = 90, H = 60 };
static int dibujos, abiertos, falla;

static int32_t abrir(const kv_motor_fuente *f, void **doc) {
    if (!f->datos || f->n < 5 || memcmp(f->datos, "%PDF-", 5) != 0) return KV_ME_FORMATO;
    abiertos++;
    *doc = &abiertos;
    return KV_ME_OK;
}
static void cerrar(void *doc) { (void)doc; abiertos--; }
static int32_t paginas(void *doc) { (void)doc; return 2; }
static int32_t una(void *doc) { (void)doc; return 1; }
static int32_t pagina(void *doc, int32_t i, kv_motor_pagina *p) {
    (void)doc;
    p->ancho = W;
    p->alto = H;
    double m[6] = {1, 0, 0, -1, i == 1 ? 5 : 0, H}; /* la segunda, corrida 5 puntos */
    memcpy(p->m, m, sizeof(m));
    return KV_ME_OK;
}
static int32_t dibujar(void *doc, const kv_motor_dibujo *d) {
    (void)doc;
    volatile char pila[1024];
    pila[0] = 1;
    (void)pila;
    dibujos++;
    if (falla) return KV_ME_DIBUJO;
    for (int y = 0; y < d->h; y++)
        for (int x = 0; x < d->w; x++) {
            uint8_t *q = d->px + (size_t)y * d->paso + (size_t)x * 4;
            q[0] = (uint8_t)(d->x + x);
            q[1] = (uint8_t)(d->y + y);
            q[2] = 7;
            q[3] = 255;
        }
    return KV_ME_OK;
}
static int32_t dibujar_hondo(void *doc, const kv_motor_dibujo *d) {
    volatile char pila[4 << 20]; /* más de lo que tiene un hilo corriente */
    for (size_t i = 0; i < sizeof(pila); i += 4096) pila[i] = 1;
    return dibujar(doc, d) + pila[0] - 1;
}

static int32_t pagina_nan(void *doc, int32_t i, kv_motor_pagina *p) {
    pagina(doc, i, p);
    p->m[4] = p->ancho = NAN;
    return KV_ME_OK;
}

int main(void) {
    const char *obj[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
                         "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 90 60] >>",
                         "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 90 60] >>"};
    size_t n;
    uint8_t *pdf = pdf_de(obj, 4, &n), px[W * H * 4];
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d != NULL, "abrir: %d", e);
    if (!d) return 1;
    kv_motor m = {.abi = KV_MOTOR_ABI, .tam = sizeof(m), .nombre = "falso", .version = "1", .licencia = "MIT",
                  .capacidades = KV_MC_RECORTE, .abrir = abrir, .cerrar = cerrar, .paginas = paginas, .pagina = pagina,
                  .dibujar = dibujar};
    kv_pintar p = {.ancho = W, .alto = H, .x = 30, .y = 20, .w = 10, .h = 10};

    for (int caso = 0; caso < 3; caso++) {
        kv_motor c = m;
        if (caso == 1) c.capacidades = 0;
        if (caso == 2) { c.pila = 16u << 20; c.dibujar = dibujar_hondo; }
        dibujos = 0;
        COMPROBAR(kv_doc_acoplar_motor(d, &c, NULL) == KV_OK && abiertos == 1, "acoplar, caso %d", caso);
        for (int v = 0; v < 3; v++) {
            COMPROBAR(kv_doc_pintar(d, &p, px, 40) == 0 && px[0] == 30 && px[1] == 20 && px[2] == 7 && px[4 * 99] == 39 && px[4 * 99 + 1] == 29,
                      "caso %d: sale (%d, %d, %d)", caso, px[0], px[1], px[2]);
        }
        COMPROBAR(dibujos == (caso == 1 ? 1 : 3), "caso %d: %d dibujos", caso, dibujos);
        kv_doc_soltar_memoria(d);
    }

    /* página corrida: la dibuja KriptaPDF, en blanco */
    p.pagina = 1;
    COMPROBAR(kv_doc_pintar(d, &p, px, 40) == 0 && px[0] == 255 && px[2] == 255, "la página mal colocada no es de KriptaPDF");
    p.pagina = 0;
    falla = 1;
    COMPROBAR(kv_doc_pintar(d, &p, px, 40) == 0 && px[2] == 255, "tras un error no dibuja KriptaPDF");
    falla = 0;
    dibujos = 0;
    COMPROBAR(kv_doc_pintar(d, &p, px, 40) == 0 && px[2] == 255 && dibujos == 0, "vuelve a probar tras un error (%d dibujos)", dibujos);

    kv_motor sin = m;
    sin.pagina = pagina_nan;
    COMPROBAR(kv_doc_acoplar_motor(d, &sin, NULL) == KV_OK && kv_doc_pintar(d, &p, px, 40) == 0 && px[2] == 255, "acepta una matriz con NaN");

    kv_motor c = m;
    c.paginas = una;
    COMPROBAR(kv_doc_acoplar_motor(d, &c, NULL) == KV_E_FORMATO && abiertos == 1, "otro número de páginas");
    c = m;
    c.abi = 99;
    COMPROBAR(kv_doc_acoplar_motor(d, &c, NULL) == KV_E_ARGUMENTO, "otra interfaz");
    c = m;
    c.tam = (uint32_t)KV_MOTOR_TAM_MIN;
    COMPROBAR(kv_doc_acoplar_motor(d, &c, NULL) == KV_OK, "tabla corta, sin lo opcional");
    COMPROBAR(kv_doc_acoplar_motor(d, NULL, NULL) == KV_OK && abiertos == 0, "desacoplar");
    COMPROBAR(kv_doc_pintar(d, &p, px, 40) == 0 && px[2] == 255, "de vuelta a KriptaPDF");
    COMPROBAR(kv_doc_acoplar_motor(d, &m, NULL) == KV_OK, "acoplar de nuevo");
    kv_doc_cerrar(d);
    COMPROBAR(abiertos == 0, "cerrar el documento cierra el del motor");
    free(pdf);
    return fallos != 0;
}
