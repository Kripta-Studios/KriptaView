/* SPDX-License-Identifier: AGPL-3.0-only */
/* Dibujo: la página entera y a trozos, con los cuatro giros, el orden de los canales y los temas. */
#include <unistd.h>

#include "prueba.h"

enum { W = 120, H = 80 };

static uint32_t punto(const uint8_t *p, int w, int x, int y) {
    const uint8_t *q = p + ((size_t)y * (size_t)w + (size_t)x) * 4;
    return (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
}

int main(void) {
    /* 120 x 80 puntos: arriba a la izquierda rojo, arriba a la derecha verde, abajo a la izquierda azul */
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 5 0 R] /Count 2 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 120 80] /Contents 4 0 R >>",
        "<< /Length 83 >>\nstream\n1 0 0 rg 0 40 60 40 re f 0 1 0 rg 60 40 60 40 re f 0 0 1 rg 0 0 60 40 re f          \nendstream",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 120 80] /Rotate 90 /UserUnit 2 /Contents 4 0 R >>",
    };
    size_t n;
    uint8_t *pdf = pdf_de(obj, 5, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d && e == KV_OK, "abrir: %d", e);
    if (!d) return 1;
    COMPROBAR(kv_doc_paginas(d) == 2, "páginas %d", kv_doc_paginas(d));
    float a, b;
    kv_doc_tam(d, 0, &a, &b);
    COMPROBAR(a == W && b == H, "tamaño %g x %g", a, b);
    kv_doc_tam(d, 1, &a, &b);
    COMPROBAR(a == 2 * H && b == 2 * W, "tamaño con /Rotate y /UserUnit: %g x %g", a, b);

    static uint8_t px[W * W * 4], q[W * W * 4];
    static const uint32_t esq[4][4] = { /* arriba izq., arriba der., abajo izq., abajo der. */
        {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF},
        {0x0000FF, 0xFF0000, 0xFFFFFF, 0x00FF00},
        {0xFFFFFF, 0x0000FF, 0x00FF00, 0xFF0000},
        {0x00FF00, 0xFFFFFF, 0xFF0000, 0x0000FF},
    };
    for (int g = 0; g < 4; g++) {
        int w = g % 2 ? H : W, h = g % 2 ? W : H;
        kv_pintar p = {.pagina = 0, .ancho = w, .alto = h, .w = w, .h = h, .giro = g * 90, .hilos = 1};
        COMPROBAR(kv_doc_pintar(d, &p, px, (size_t)w * 4) == 0, "pintar, giro %d", g * 90);
        uint32_t c[4] = {punto(px, w, 10, 10), punto(px, w, w - 10, 10), punto(px, w, 10, h - 10), punto(px, w, w - 10, h - 10)};
        for (int i = 0; i < 4; i++)
            COMPROBAR(c[i] == esq[g][i], "giro %d, esquina %d: %06x en vez de %06x", g * 90, i, c[i], esq[g][i]);

        /* a trozos y con paso holgado: igual que entera */
        memset(q, 0, sizeof(q));
        for (int y = 0; y < h; y += 40)
            for (int x = 0; x < w; x += 40) {
                kv_pintar t = p;
                t.x = x;
                t.y = y;
                t.w = t.h = 40;
                COMPROBAR(kv_doc_pintar(d, &t, q + ((size_t)y * (size_t)w + (size_t)x) * 4, (size_t)w * 4) == 0, "trozo %d,%d", x, y);
            }
        COMPROBAR(memcmp(px, q, (size_t)w * (size_t)h * 4) == 0, "giro %d: a trozos sale distinto", g * 90);
    }

    kv_pintar p = {.pagina = 0, .ancho = W, .alto = H, .w = W, .h = H, .pixel = KV_BGRA};
    kv_doc_pintar(d, &p, px, W * 4);
    COMPROBAR(punto(px, W, 10, 10) == 0x0000FF && px[3] == 255, "BGRA: %06x", punto(px, W, 10, 10));
    p.pixel = KV_RGBA;
    p.tema = KV_OSCURO;
    kv_doc_pintar(d, &p, px, W * 4);
    uint32_t papel = punto(px, W, W - 10, H - 10), rojo = punto(px, W, 10, 10);
    COMPROBAR((papel >> 16) < 40, "papel oscuro: %06x", papel);
    COMPROBAR((rojo >> 16) > (rojo & 255), "el rojo sigue siendo rojo: %06x", rojo);
    p.x = 100;
    p.w = 40;
    COMPROBAR(kv_doc_pintar(d, &p, px, W * 4) != 0, "un recorte que se sale debe fallar");
    kv_doc_cerrar(d);

    /* un fichero truncado y borrado nada más abrirlo, por ruta y por descriptor: el documento sigue entero */
    for (int via = 0; via < 2; via++) {
        char ruta[] = "/tmp/kv_dibujo_XXXXXX";
        int fd = mkstemp(ruta);
        COMPROBAR(fd >= 0 && write(fd, pdf, n) == (ssize_t)n, "fichero temporal");
        d = via ? kv_doc_abrir_fd(fd, &e) : kv_doc_abrir(ruta, &e);
        COMPROBAR(ftruncate(fd, 0) == 0, "truncar");
        close(fd);
        unlink(ruta);
        COMPROBAR(d && e == KV_OK, "abrir por vía %d: %d", via, e);
        if (!d) continue;
        kv_pintar f = {.pagina = 0, .ancho = W, .alto = H, .w = W, .h = H};
        COMPROBAR(kv_doc_pintar(d, &f, px, W * 4) == 0 && punto(px, W, 10, 10) == 0xFF0000, "pintar por vía %d", via);
        kv_doc_cerrar(d);
    }
    COMPROBAR(!kv_doc_abrir_memoria((const uint8_t *)"esto no es un pdf", 17, &e) && e == KV_E_FORMATO, "basura: %d", e);
    COMPROBAR(!kv_doc_abrir("/no/existe.pdf", &e) && e == KV_E_FICHERO, "no existe: %d", e);
    free(pdf);
    return fallos != 0;
}
