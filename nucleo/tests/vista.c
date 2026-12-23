/* SPDX-License-Identifier: AGPL-3.0-only */
/* Vista: disposición, zoom anclado, giro, historial y conversión de coordenadas con páginas de tamaños distintos. */
#include <unistd.h>

#include "prueba.h"

enum { N = 2000 };

static bool cerca(double a, double b, double tol) { return fabs(a - b) <= tol; }

/* Una lámina ancha entre cuarenta páginas no cambia el zoom de las demás, y solo con ella a la vista hay adónde ir en
 * horizontal. */
static void lamina(void) {
    enum { M = 40, L = 20 };
    const char *obj[M + 2];
    char kids[1024];
    size_t k = (size_t)snprintf(kids, sizeof(kids), "<< /Type /Pages /Count %d /Kids [", M), n;
    for (int i = 0; i < M; i++) k += (size_t)snprintf(kids + k, sizeof(kids) - k, "%d 0 R ", i + 3);
    snprintf(kids + k, sizeof(kids) - k, "] >>");
    obj[0] = "<< /Type /Catalog /Pages 2 0 R >>";
    obj[1] = kids;
    for (int i = 0; i < M; i++)
        obj[i + 2] = i == L ? "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 900 500] >>"
                            : "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] >>";
    uint8_t *pdf = pdf_de(obj, M + 2, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_vista *v = kv_vista_nueva(d);
    kv_hoja h[8];
    double rx, x0, x1;
    kv_vista_ventana(v, 1000, 1400, 1.0f);
    kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
    for (int vuelta = 0; vuelta < 200; vuelta++) { /* mientras llegan los tamaños, y después */
        kv_vista_hojas(v, 0.0, h, 8);
        COMPROBAR(h[0].ancho > 950 && h[0].ancho <= 1000, "la lámina encoge la primera página: %d", h[0].ancho);
        usleep(500);
    }
    kv_vista_desplazar(v, 80, 0, &rx, NULL);
    COMPROBAR(cerca(rx, 80, 0.01), "la página cabe y aun así se mueve %g", 80 - rx);
    kv_vista_ir_pagina(v, L);
    kv_vista_posicion(v, &x0, NULL, NULL, NULL);
    kv_vista_desplazar(v, 80, 0, &rx, NULL);
    COMPROBAR(cerca(rx, 0, 0.01), "la lámina no se puede recorrer: sobran %g", rx);
    kv_vista_desplazar(v, 0, 5000, NULL, NULL);
    kv_vista_posicion(v, &x1, NULL, NULL, NULL);
    COMPROBAR(cerca(x1, x0 + 80, 0.01), "salto lateral al dejar la lámina");
    kv_vista_desplazar(v, 10, 0, &rx, NULL);
    COMPROBAR(cerca(rx, 10, 0.01), "se aleja más del centro");
    kv_vista_desplazar(v, -500, 0, NULL, NULL);
    kv_vista_posicion(v, &x1, NULL, NULL, NULL);
    COMPROBAR(cerca(x1, x0, 0.01), "vuelve al centro, no más allá: %g", x1 - x0);
    kv_vista_liberar(v);
    kv_doc_cerrar(d);
    free(pdf);
}

int main(void) {
    lamina();
    /* páginas de 600 x 800, y cada quinta apaisada de 900 x 500 */
    enum { CAP = N * 12 + 64 };
    char **obj = calloc(N + 2, sizeof(*obj)), *kids = malloc(CAP);
    size_t k = (size_t)snprintf(kids, CAP, "<< /Type /Pages /Count %d /Kids [", N);
    for (int i = 0; i < N; i++) k += (size_t)snprintf(kids + k, CAP - k, "%d 0 R ", i + 3);
    snprintf(kids + k, CAP - k, "] >>");
    obj[0] = strdup("<< /Type /Catalog /Pages 2 0 R >>");
    obj[1] = kids;
    for (int i = 0; i < N; i++)
        obj[i + 2] = strdup(i % 5 == 4 ? "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 900 500] >>"
                                       : "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] >>");
    size_t n;
    uint8_t *pdf = pdf_de((const char *const *)obj, N + 2, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d != NULL, "abrir: %d", e);
    if (!d) return 1;

    kv_vista *v = kv_vista_nueva(d);
    kv_vista_ventana(v, 1000, 700, 2.0f);
    COMPROBAR(kv_vista_pagina(v) == 0, "empieza en la primera");

    kv_hoja h[64];
    for (int modo = 0; modo < 2; modo++)
        for (int col = 1; col <= 2; col++)
            for (int giro = 0; giro < 360; giro += 90) {
                kv_vista_giro(v, giro);
                kv_vista_modo(v, (kv_modo)modo, col, true);
                static const int paginas[] = {0, 1, 7, 999, N - 1};
                for (int i = 0; i < 5; i++) {
                    int p = paginas[i];
                    kv_vista_ir_pagina(v, p);
                    int c = kv_vista_hojas(v, 0.0, h, 64), esta = 0;
                    for (int j = 0; j < c; j++) esta |= h[j].pagina == p;
                    COMPROBAR(esta, "modo %d, %d col., giro %d: la página %d no se ve", modo, col, giro, p);
                    /* ida y vuelta de coordenadas */
                    double x, y;
                    int q;
                    float a, b;
                    kv_vista_a_pantalla(v, p, 100.0f, 50.0f, &x, &y);
                    if (y >= 0 && y < 700) {
                        bool dentro = kv_vista_a_pagina(v, x, y, &q, &a, &b);
                        COMPROBAR(dentro && q == p && cerca(a, 100, 0.6) && cerca(b, 50, 0.6),
                                  "modo %d, %d col., giro %d, pág. %d: vuelve (%d, %g, %g)", modo, col, giro, p, q, a, b);
                    }
                }
            }
    kv_vista_giro(v, 0);
    kv_vista_modo(v, KV_CONTINUO, 1, false);

    /* el zoom no mueve lo que hay bajo el puntero */
    kv_vista_ir_pagina(v, 1234);
    kv_vista_desplazar(v, 0, 333, NULL, NULL);
    int p0, p1;
    float ax, ay, bx, by;
    kv_vista_a_pagina(v, 500, 200, &p0, &ax, &ay);
    for (int i = 0; i < 40; i++) kv_vista_zoom(v, kv_vista_zoom_actual(v) * (i < 20 ? 1.07f : 1.0f / 1.07f), 500, 200);
    kv_vista_a_pagina(v, 500, 200, &p1, &bx, &by);
    COMPROBAR(p0 == p1 && cerca(ax, bx, 1.5) && cerca(ay, by, 1.5), "zoom anclado: %d (%g, %g) -> %d (%g, %g)", p0, ax, ay, p1, bx, by);
    COMPROBAR(kv_vista_ajuste_actual(v) == KV_LIBRE, "el zoom a mano quita el ajuste");

    /* todas las filas, en orden y sin solaparse */
    kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
    kv_vista_poner(v, 0, 0);
    int ult = -1, vueltas = 0;
    double rx, ry = 0;
    while (fabs(ry) < 0.5 && vueltas++ < 100000) {
        int c = kv_vista_hojas(v, 0.0, h, 64);
        COMPROBAR(c > 0, "ventana vacía");
        for (int j = 1; j < c; j++) COMPROBAR(h[j].pagina == h[j - 1].pagina + 1 && h[j].y >= h[j - 1].y + h[j - 1].alto, "hojas solapadas");
        COMPROBAR(h[0].pagina <= ult + 1, "salto de página %d a %d", ult, h[0].pagina);
        ult = h[c - 1].pagina;
        kv_vista_desplazar(v, 0, 650, &rx, &ry);
    }
    COMPROBAR(ult == N - 1 && kv_vista_pagina(v) == N - 1, "el recorrido acaba en %d", ult);

    /* historial */
    kv_vista_ir_pagina(v, 10);
    kv_destino t = {.pagina = 500, .x = NAN, .y = 400.0f, .zoom = 0};
    kv_vista_ir(v, &t);
    double x, y;
    kv_vista_a_pantalla(v, 500, 0, 400, &x, &y);
    COMPROBAR(y >= 0 && y < 100, "el destino queda arriba: %g", y);
    COMPROBAR(kv_vista_atras(v) && kv_vista_pagina(v) == 10, "atrás: %d", kv_vista_pagina(v));
    COMPROBAR(kv_vista_adelante(v), "adelante");
    kv_vista_a_pantalla(v, 500, 0, 400, &x, &y);
    COMPROBAR(y >= 0 && y < 100, "adelante vuelve al destino: %g", y);
    COMPROBAR(!kv_vista_adelante(v), "no hay más adelante");

    /* un destino que solo da la página lleva a su cabecera, también girada */
    for (int g = 0; g < 360; g += 90) {
        kv_vista_giro(v, g);
        kv_vista_ir_pagina(v, 300);
        double px, fila, ahora, at, al;
        kv_vista_posicion(v, &px, &fila, &at, &al);
        kv_vista_ir_pagina(v, 10);
        kv_vista_ir(v, &(kv_destino){.pagina = 300, .x = NAN, .y = NAN});
        kv_vista_posicion(v, &px, &ahora, &at, &al);
        COMPROBAR(fabs(ahora - fila) < 1.0, "destino sin coordenadas con giro %d: %g y no %g", g, ahora, fila);
    }
    kv_vista_giro(v, 0);

    kv_vista_mostrar(v, 700, (kv_rect){10, 600, 60, 620});
    kv_vista_a_pantalla(v, 700, 10, 600, &x, &y);
    COMPROBAR(y > 0 && y < 700, "mostrar: %g", y);

    /* zoom inteligente: la columna llena el ancho y lo tocado no se va de la vista */
    kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
    kv_vista_ir_pagina(v, 700);
    kv_vista_a_pantalla(v, 700, 400, 300, &x, &y);
    kv_vista_encuadrar(v, 700, (kv_rect){320, 100, 540, 700}, (float)x, (float)y);
    double izq, der, z0 = y;
    kv_vista_a_pantalla(v, 700, 320, 300, &izq, &y);
    kv_vista_a_pantalla(v, 700, 540, 300, &der, &y);
    COMPROBAR(izq >= 0 && izq < 60 && der > 940 && der <= 1000 && cerca(y, z0, 2), "encuadre: %g a %g, y %g (era %g)", izq, der, y, z0);

    /* orden para el dibujo: lo visible delante; detrás, por cercanía y antes hacia donde se va */
    kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
    for (int m = 0; m < 2; m++) {
        kv_vista_modo(v, m ? KV_PAGINA : KV_CONTINUO, 1, false);
        kv_vista_ir_pagina(v, 700);
        for (int s = -1; s <= 1; s += 2) {
            int vis = -1, c = kv_vista_fotograma(v, 4000.0, s * 900.0, h, 64, &vis), nv = kv_vista_hojas(v, 0.0, h + 32, 32);
            COMPROBAR(vis == nv && c > vis + 2 && h[0].pagina == 700, "visibles %d (de %d), total %d, la primera %d", vis, nv, c, h[0].pagina);
            COMPROBAR(h[vis].pagina == (s > 0 ? h[vis - 1].pagina + 1 : 699), "tras lo visible, la %d (sentido %d)", h[vis].pagina, s);
            for (int j = 0; j < c; j++)
                for (int i = 0; i < j; i++) COMPROBAR(h[i].pagina != h[j].pagina, "la %d, repetida", h[j].pagina);
        }
    }

    /* página a página: una sola en pantalla */
    kv_vista_modo(v, KV_PAGINA, 1, false);
    kv_vista_ajustar(v, KV_AJUSTE_PAGINA);
    kv_vista_ir_pagina(v, 42);
    COMPROBAR(kv_vista_hojas(v, 0.0, h, 64) == 1 && h[0].pagina == 42, "modo página");
    kv_vista_desplazar(v, 0, 100, NULL, &ry);
    COMPROBAR(cerca(ry, 100, 0.01), "ajustada, no se desplaza: %g", ry);

    /* modo página: un enlace a media página no cae en la siguiente, y atrás vuelve a la centrada, no a la anterior */
    kv_vista *w = kv_vista_nueva(d);
    kv_vista_ventana(w, 1000, 1400, 1.0f);
    kv_vista_modo(w, KV_PAGINA, 1, false);
    for (int p = 1002; p < 1010; p++) {
        kv_vista_ir_pagina(w, p);
        kv_vista_ir(w, &(kv_destino){.pagina = p + 7, .x = NAN, .y = 450});
        COMPROBAR(kv_vista_pagina(w) == p + 7, "el enlace a la %d lleva a la %d", p + 7, kv_vista_pagina(w));
        COMPROBAR(kv_vista_atras(w) && kv_vista_pagina(w) == p, "atrás a la %d lleva a la %d", p, kv_vista_pagina(w));
        COMPROBAR(kv_vista_adelante(w) && kv_vista_pagina(w) == p + 7, "adelante a la %d lleva a la %d", p + 7, kv_vista_pagina(w));
    }
    kv_vista_liberar(w);

    /* recarga: el mismo documento, y otro más corto */
    kv_vista_modo(v, KV_CONTINUO, 1, false);
    kv_vista_zoom(v, 1.7f, 500, 0);
    kv_vista_ir_pagina(v, 1500);
    kv_vista_desplazar(v, 37, 421, NULL, NULL);
    kv_vista_a_pagina(v, 500, 10, &p0, &ax, &ay); /* en puntos: los tamaños del nuevo pueden estar aún llegando */
    kv_doc *d2 = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d2 && kv_vista_cambiar_doc(v, d2), "recargar");
    kv_doc_cerrar(d);
    kv_vista_a_pagina(v, 500, 10, &p1, &bx, &by);
    COMPROBAR(p0 == p1 && cerca(ax, bx, 1) && cerca(ay, by, 1), "recargar mueve de %d (%g, %g) a %d (%g, %g)", p0, ax, ay, p1, bx, by);
    const char *corto[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                           "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] >>"};
    size_t n3;
    uint8_t *pdf3 = pdf_de(corto, 3, &n3);
    kv_doc *d3 = kv_doc_abrir_memoria(pdf3, n3, &e);
    COMPROBAR(d3 && kv_vista_cambiar_doc(v, d3) && kv_vista_pagina(v) == 0, "recargar uno más corto");
    kv_doc_cerrar(d2);
    kv_vista_atras(v);
    COMPROBAR(kv_vista_hojas(v, 0.0, h, 64) == 1, "el historial no sale del documento");

    kv_vista_liberar(v);
    kv_doc_cerrar(d3);
    free(pdf3);
    free(pdf);
    for (int i = 0; i < N + 2; i++) free(obj[i]);
    free(obj);
    return fallos != 0;
}
