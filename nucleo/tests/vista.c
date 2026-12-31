/* SPDX-License-Identifier: AGPL-3.0-only */
/* Vista: disposición, zoom anclado, giro, historial y conversión de coordenadas con páginas de tamaños distintos. */
#include "esperar.h"
#include "prueba.h"

enum { N = 2000 };

static bool cerca(double a, double b, double tol) { return fabs(a - b) <= tol; }

/* `n` páginas de 600x800, y de 900x500 las que toquen: la `una`, o de cada `una` la última si `muchas`. */
static kv_doc *con_laminas(int n, int una, bool muchas, uint8_t **pdf) {
    enum { MAX = 42 };
    const char *obj[MAX];
    char kids[1024];
    size_t k = (size_t)snprintf(kids, sizeof(kids), "<< /Type /Pages /Count %d /Kids [", n), largo;
    for (int i = 0; i < n; i++) k += (size_t)snprintf(kids + k, sizeof(kids) - k, "%d 0 R ", i + 3);
    snprintf(kids + k, sizeof(kids) - k, "] >>");
    obj[0] = "<< /Type /Catalog /Pages 2 0 R >>";
    obj[1] = kids;
    for (int i = 0; i < n; i++)
        obj[i + 2] = (muchas ? i % una == una - 1 : i == una) ? "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 900 500] >>"
                                                              : "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] >>";
    *pdf = pdf_de(obj, n + 2, &largo);
    return kv_doc_abrir_memoria(*pdf, largo, NULL);
}

/* Una lámina ancha entre cuarenta páginas no cambia el zoom de las demás, y solo con ella a la vista hay adónde ir en
 * horizontal. */
static void lamina(void) {
    enum { M = 40, L = 20 };
    uint8_t *pdf;
    kv_doc *d = con_laminas(M, L, false, &pdf);
    kv_vista *v = kv_vista_nueva(d);
    kv_hoja h[8];
    double rx, x0, x1;
    kv_vista_ventana(v, 1000, 1400, 1.0f);
    kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
    bool ancha = true;
    double alto, z;
    ESPERAR((kv_vista_hojas(v, 0.0, h, 8), ancha = ancha && h[0].ancho > 950 && h[0].ancho <= 1000,
             kv_vista_posicion(v, NULL, NULL, NULL, &alto), z = h[0].ancho / 600.0,
             cerca(alto, ((M - 1) * 800 + 500) * z + (M + 1) * 12, M))); /* a que lleguen los tamaños */
    COMPROBAR(ancha, "la lámina encoge la primera página: %d", h[0].ancho);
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

/* Altura en pantalla del borde de arriba de la página. */
static double cima(kv_vista *v, int pagina) {
    double x, y;
    kv_vista_a_pantalla(v, pagina, 0, 0, &x, &y);
    return y;
}

/* Todo lo que se puede ir a buscar, con los márgenes puestos: 60 arriba, 40 abajo y 25 de cabecera. */
static void margenes_en(kv_doc *d, kv_modo modo, int columnas, int giro, kv_ajuste ajuste, float dens) {
    enum { VW = 700, VH = 500 };
    char que[96];
    snprintf(que, sizeof(que), "modo %d, %d columnas, giro %d, ajuste %d, densidad %g", modo, columnas, giro, ajuste, dens);
    double k = dens > 1.0f ? dens : 1.0, sup = 60 * k, inf = 40 * k, cab = 25 * k, hueco = 12 * k, y, y2, alto, r;
    kv_vista *v = kv_vista_nueva(d), *sin = kv_vista_nueva(d);
    kv_vista *dos[] = {v, sin};
    kv_vista_margenes(v, 12, 60, 40, 25);
    for (int i = 0; i < 2; i++) {
        kv_vista_ventana(dos[i], VW, VH, dens);
        kv_vista_modo(dos[i], modo, columnas, true);
        kv_vista_giro(dos[i], giro);
        kv_vista_ajustar(dos[i], ajuste);
        kv_vista_ir_pagina(dos[i], 0);
    }
    COMPROBAR(kv_vista_zoom_actual(v) == kv_vista_zoom_actual(sin), "%s: los márgenes cambian el zoom", que);

    /* ir a cada página: la altura es la de sin márgenes más la cabecera, salvo lo que cabe entero, que no se mueve */
    int n = kv_doc_paginas(d);
    for (int p = 0; p < n; p++) {
        for (int i = 0; i < 2; i++) kv_vista_ir_pagina(dos[i], p);
        kv_hoja h[4];
        int c = kv_vista_hojas(sin, 0.0, h, 4), fila = columnas == 2 ? (p + 1) / 2 : p;
        double alta = 0.0;
        for (int i = 0; i < c; i++)
            if ((columnas == 2 ? (h[i].pagina + 1) / 2 : h[i].pagina) == fila) alta = fmax(alta, h[i].alto);
        bool cabe = modo == KV_PAGINA && alta + 2 * hueco <= VH;
        double fin, sitio;
        kv_vista_posicion(sin, NULL, &y, NULL, &alto);
        fin = alto - VH;
        double mas = cabe ? 0.0 : fila == 0 ? sup : cab;
        /* sin márgenes, el final del documento ya frena la página más abajo de lo que se pide */
        if (modo == KV_CONTINUO && y >= fin - 0.5) continue;
        sitio = cima(sin, p) + mas;
        COMPROBAR(cerca(cima(v, p), sitio, 1), "%s: la página %d queda a %g y no a %g", que, p, cima(v, p), sitio);
        COMPROBAR(kv_vista_pagina(v) == kv_vista_pagina(sin), "%s: en la %d dice %d", que, p, kv_vista_pagina(v));
    }

    /* un enlace a media página, y volver al sitio exacto; en doble página, sin ajuste: ir a una fila no lo rehace */
    if (columnas == 2) kv_vista_zoom(v, kv_vista_zoom_actual(v), 0, 0);
    for (int p = 4; p < n - 8; p++) {
        double destino, vuelta;
        kv_vista_ir_pagina(v, p);
        if (columnas == 1) kv_vista_ajustar(v, ajuste);
        if (p % 2) kv_vista_desplazar(v, 0, 33, NULL, NULL);
        kv_vista_posicion(v, NULL, &y, NULL, NULL);
        kv_destino dst = {.pagina = p + 5, .x = NAN, .y = p % 3 ? 300 : NAN, .zoom = 0};
        kv_vista_ir(v, &dst);
        if (columnas == 1) kv_vista_ajustar(v, ajuste);
        kv_vista_posicion(v, NULL, &destino, NULL, NULL);
        COMPROBAR(kv_vista_atras(v), "%s: atrás", que);
        kv_vista_posicion(v, NULL, &vuelta, NULL, NULL);
        COMPROBAR(cerca(vuelta, y, 0.01), "%s: atrás deja en %g y no en %g (de la %d)", que, vuelta, y, p);
        COMPROBAR(kv_vista_adelante(v), "%s: adelante", que);
        kv_vista_posicion(v, NULL, &vuelta, NULL, NULL);
        COMPROBAR(cerca(vuelta, destino, 0.01), "%s: adelante deja en %g y no en %g (de la %d)", que, vuelta, destino, p);
    }

    /* al principio y al final se abren los dos márgenes, ni más ni menos, y lo que sobra se devuelve */
    if (modo == KV_CONTINUO) {
        kv_vista_ir_pagina(v, 0);
        kv_vista_posicion(v, NULL, &y, NULL, &alto);
        COMPROBAR(cerca(y, -sup, 0.01), "%s: el principio está en %g", que, y);
        kv_vista_desplazar(v, 0, -10, NULL, &r);
        COMPROBAR(cerca(r, -10, 0.01), "%s: por encima del principio sobran %g", que, r);
        kv_vista_desplazar(v, 0, sup + 5, NULL, &r);
        kv_vista_posicion(v, NULL, &y, NULL, NULL);
        COMPROBAR(cerca(r, 0, 0.01) && cerca(y, 5, 0.01), "%s: salir del margen deja en %g y sobran %g", que, y, r);
        kv_vista_desplazar(v, 0, 1e7, NULL, &r);
        kv_vista_posicion(v, NULL, &y, NULL, NULL);
        COMPROBAR(cerca(y, alto - VH + inf, 0.01), "%s: el final está en %g y no en %g", que, y, alto - VH + inf);
        COMPROBAR(kv_vista_pagina(v) >= n - 2, "%s: al final, página %d", que,
                  kv_vista_pagina(v));
        kv_vista_poner(v, 0, -1e7);
        kv_vista_posicion(v, NULL, &y2, NULL, NULL);
        COMPROBAR(cerca(y2, -sup, 0.01), "%s: poner no pasa de %g", que, y2);
    }

    /* a_pagina y a_pantalla se corresponden también metidos en el margen */
    kv_vista_ir_pagina(v, 0);
    int p;
    float px, py;
    double sx, sy;
    kv_vista_a_pagina(v, VW / 2.0, VH / 2.0, &p, &px, &py);
    kv_vista_a_pantalla(v, p, px, py, &sx, &sy);
    COMPROBAR(cerca(sx, VW / 2.0, 1) && cerca(sy, VH / 2.0, 1), "%s: el punto vuelve a (%g, %g)", que, sx, sy);

    /* lo buscado queda a la vista entre los dos márgenes */
    for (int q = 0; q < n; q += 5) {
        kv_rect caja = {50, 300, 90, 312};
        kv_vista_ir_pagina(v, q);
        kv_vista_mostrar(v, q, caja);
        double x0, y0, x1, y1;
        kv_vista_a_pantalla(v, q, caja.x0, caja.y0, &x0, &y0);
        kv_vista_a_pantalla(v, q, caja.x1, caja.y1, &x1, &y1);
        if (modo == KV_CONTINUO)
            COMPROBAR(fmin(y0, y1) >= sup && fmax(y0, y1) <= VH - inf, "%s: en la %d queda tapado: %g a %g", que, q, y0, y1);
    }
    kv_vista_liberar(v);
    kv_vista_liberar(sin);
}

static void margenes(void) {
    enum { M = 30 };
    uint8_t *pdf;
    kv_doc *d = con_laminas(M, 5, true, &pdf);
    kv_vista *v = kv_vista_nueva(d);
    kv_vista_ventana(v, 700, 500, 1.0f);
    double alto, y, y2, z;
    ESPERAR((kv_vista_zoom(v, 1.0f, 0, 0), kv_vista_posicion(v, NULL, NULL, NULL, &alto),
             cerca(alto, 24.0 * 800 + 6 * 500 + 31 * 12, 0.5))); /* a que lleguen los tamaños */
    static const float densidades[] = {0.8f, 1.0f, 1.5f};
    for (int m = 0; m < 2; m++)
        for (int c = 1; c <= 2; c++)
            for (int g = 0; g < 360; g += 90)
                for (int a = 0; a < 2; a++)
                    for (int s = 0; s < 3; s++)
                        margenes_en(d, m ? KV_PAGINA : KV_CONTINUO, c, g, a ? KV_AJUSTE_ANCHO : KV_AJUSTE_PAGINA, densidades[s]);

    /* cambiar los márgenes en marcha: al principio se sigue al principio, y a media lectura no se mueve nada */
    kv_vista_ir_pagina(v, 0);
    kv_vista_margenes(v, 12, 50, 30, 20);
    kv_vista_posicion(v, NULL, &y, NULL, NULL);
    COMPROBAR(cerca(y, -50, 0.01), "aparece la barra y el principio queda en %g", y);
    kv_vista_margenes(v, 12, 90, 30, 20);
    kv_vista_zoom(v, 1.3f, 350, 0);
    kv_vista_margenes(v, 12, 10, 30, 20);
    kv_vista_posicion(v, NULL, &y, NULL, NULL);
    COMPROBAR(cerca(y, -10, 0.01), "la barra se encoge y el principio queda en %g", y);
    kv_vista_ir_pagina(v, 9);
    kv_vista_posicion(v, NULL, &y, NULL, NULL);
    kv_vista_margenes(v, 12, 90, 300, 0);
    kv_vista_posicion(v, NULL, &y2, NULL, NULL);
    COMPROBAR(y == y2, "sale el teclado y se mueve de %g a %g", y, y2);
    kv_vista_desplazar(v, 0, 1e7, NULL, NULL);
    kv_vista_margenes(v, 12, 90, 0, 0);
    kv_vista_posicion(v, NULL, &y, NULL, &alto);
    COMPROBAR(cerca(y, alto - 500, 0.01), "sin teclado, el final queda en %g y no en %g", y, alto - 500);

    /* girar la ventana al principio conserva el margen */
    kv_vista_margenes(v, 12, 60, 40, 25);
    kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
    kv_vista_ir_pagina(v, 0);
    kv_vista_ventana(v, 500, 700, 1.0f);
    kv_vista_posicion(v, NULL, &y, NULL, NULL);
    COMPROBAR(cerca(y, -60, 0.01), "al girar la ventana el principio queda en %g", y);

    /* otra separación: el mismo sitio, y los ajustes la descuentan */
    kv_vista_ir_pagina(v, 9);
    y = cima(v, 9);
    z = kv_vista_zoom_actual(v);
    kv_vista_margenes(v, 0, 60, 40, 25);
    COMPROBAR(cerca(cima(v, 9), y, 14), "al quitar la separación la página pasa de %g a %g", y, cima(v, 9));
    COMPROBAR(cerca(kv_vista_zoom_actual(v) / z, 500.0 / 476.0, 0.001), "a sangre, el zoom pasa de %g a %g", z,
              kv_vista_zoom_actual(v));
    kv_vista_ir_pagina(v, 2);
    COMPROBAR(cerca(cima(v, 3) - cima(v, 2), 800 * kv_vista_zoom_actual(v), 1.01), "sin separación, las hojas se tocan");
    kv_vista_liberar(v);
    kv_doc_cerrar(d);
    free(pdf);

    /* más corto que la ventana: centrado, sin márgenes y sin poder moverse; si deja de caber, bajo el margen */
    const char *uno[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                         "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 200] >>"};
    size_t n;
    pdf = pdf_de(uno, 3, &n);
    d = kv_doc_abrir_memoria(pdf, n, NULL);
    for (int m = 0; m < 2; m++) {
        double r;
        v = kv_vista_nueva(d);
        kv_vista_margenes(v, 12, 60, 40, 25);
        kv_vista_ventana(v, 624, 500, 1.0f);
        kv_vista_modo(v, m ? KV_PAGINA : KV_CONTINUO, 1, false);
        kv_vista_ajustar(v, KV_AJUSTE_ANCHO);
        kv_vista_ir_pagina(v, 0);
        COMPROBAR(cerca(cima(v, 0), 150, 1), "modo %d: el corto queda a %g", m, cima(v, 0));
        kv_vista_desplazar(v, 0, 70, NULL, &r);
        COMPROBAR(cerca(r, 70, 0.01) && cerca(cima(v, 0), 150, 1), "modo %d: el corto se mueve %g", m, 70 - r);
        kv_vista_margenes(v, 12, 100, 200, 25);
        COMPROBAR(cerca(cima(v, 0), 150, 1), "modo %d: los márgenes mueven el corto a %g", m, cima(v, 0));
        kv_vista_ventana(v, 624, 180, 1.0f);
        COMPROBAR(cerca(cima(v, 0), 112, 1), "modo %d: deja de caber y queda a %g", m, cima(v, 0));
        kv_vista_ventana(v, 624, 500, 1.0f);
        COMPROBAR(cerca(cima(v, 0), 150, 1), "modo %d: vuelve a caber y queda a %g", m, cima(v, 0));
        kv_vista_liberar(v);
    }
    kv_doc_cerrar(d);
    free(pdf);
}

/* Al cerrar, la interfaz aún pregunta por una vista que ya no está. */
static void sin_vista(void) {
    COMPROBAR(kv_vista_giro_actual(NULL) == 0 && kv_vista_zoom_actual(NULL) == 1.0f && kv_vista_ajuste_actual(NULL) == KV_LIBRE,
              "sin vista: giro %d, zoom %g, ajuste %d", kv_vista_giro_actual(NULL), (double)kv_vista_zoom_actual(NULL),
              (int)kv_vista_ajuste_actual(NULL));
}

int main(void) {
    sin_vista();
    lamina();
    margenes();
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
    double arriba, abajo;
    kv_vista_tramo(v, &arriba, &abajo);
    COMPROBAR(arriba == abajo, "ajustada, el tramo es un punto: de %g a %g", arriba, abajo);
    kv_vista_zoom(v, 3.0f, 500, 400);
    kv_vista_tramo(v, &arriba, &abajo);
    COMPROBAR(abajo > arriba, "ampliada, hay por dónde moverse: de %g a %g", arriba, abajo);
    for (int fin = 0; fin < 2; fin++) {
        kv_vista_poner(v, 0, fin ? abajo : arriba);
        kv_vista_posicion(v, NULL, &y, NULL, NULL);
        COMPROBAR(cerca(y, fin ? abajo : arriba, 0.01) && kv_vista_pagina(v) == 42, "en el extremo %d: %g, página %d", fin, y, kv_vista_pagina(v));
    }
    kv_vista_ajustar(v, KV_AJUSTE_PAGINA);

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
