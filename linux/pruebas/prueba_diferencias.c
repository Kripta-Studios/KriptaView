/* SPDX-License-Identifier: AGPL-3.0-only */
/* Dos documentos en memoria, sin escritorio ni almacén de certificados. */
#include "diferencias.h"
#include "prueba.h"

static kv_doc *ejemplo(bool antes, uint8_t **bytes) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        antes ? "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R 6 0 R] /Count 4 /MediaBox [0 0 400 600] >>" :
                "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 /MediaBox [0 0 400 600] >>",
        "<< /Type /Page /Parent 2 0 R >>",
        "<< /Type /Page /Parent 2 0 R /Contents 7 0 R >>",
        antes ? "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 420 300] >>" :
                "<< /Type /Page /Parent 2 0 R >>",
        "<< /Type /Page /Parent 2 0 R >>",
        antes ? "<< /Length 26 >>\nstream\n1 0 0 rg 320 60 20 20 re f\nendstream" :
                "<< /Length 26 >>\nstream\n0 0 1 rg 320 60 20 20 re f\nendstream"
    };
    size_t largo;
    *bytes = pdf_de(obj, G_N_ELEMENTS(obj), &largo);
    kv_err error;
    kv_doc *d = kv_doc_abrir_memoria(*bytes, largo, &error);
    COMPROBAR(d && error == KV_OK, "abrir la versión de prueba (%d)", error);
    return d;
}

static void comprobar_muestra(kv_doc *d, const kv_rect *corte, bool roja) {
    cairo_surface_t *s = muestra_pagina(d, 1, corte);
    COMPROBAR(s, "previsualizar el cambio");
    if (!s) return;
    int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s);
    COMPROBAR(w > 0 && w <= LADO_MUESTRA && h > 0 && h <= LADO_MUESTRA, "límites del recorte %d × %d", w, h);
    kv_rect z = corte ? *corte : (kv_rect){0, 0, 1, 1};
    int x = (int)((330.f/400-z.x0)/(z.x1-z.x0)*w);
    int y = (int)((530.f/600-z.y0)/(z.y1-z.y0)*h);
    COMPROBAR(x >= 0 && x < w && y >= 0 && y < h, "el centro del cambio está a la vista");
    if (x >= 0 && x < w && y >= 0 && y < h) {
        cairo_surface_flush(s);
        const uint8_t *p = cairo_image_surface_get_data(s) + y*cairo_image_surface_get_stride(s) + 4*x;
        COMPROBAR(p[roja ? 2 : 0] > 245 && p[roja ? 0 : 2] < 10 && p[1] < 10,
                  "el recorte conserva la marca %s", roja ? "roja" : "azul");
    }
    cairo_surface_destroy(s);
}

static void recorrer(kv_doc *a, kv_doc *b, bool antes) {
    lote_diferencias lote;
    gint cancelar = 1;
    comparar_lote(a, b, 0, &cancelar, &lote);
    COMPROBAR(!lote.siguiente && !lote.n, "cancelar antes de empezar");
    cancelar = 0;
    int desde = 0, vistas = 0;
    while (desde < 4) {
        comparar_lote(a, b, desde, &cancelar, &lote);
        COMPROBAR(lote.siguiente > desde && lote.siguiente <= 4, "avance por lotes");
        if (lote.siguiente <= desde) return;
        desde = lote.siguiente;
        for (int i = 0; i < lote.n; i++) {
            diferencia f = lote.filas[i];
            vistas++;
            COMPROBAR(f.pagina == vistas, "se omite la primera hoja, idéntica");
            if (f.pagina == 1) {
                kv_rect z = f.zona;
                COMPROBAR(f.clase == CAMBIO_VISIBLE && z.x0 > .7f && z.x1 < .95f && z.y0 > .75f && z.y1 < .98f,
                          "el cambio está abajo a la derecha");
                kv_rect r = ampliar_cambio(z);
                COMPROBAR(r.x1-r.x0 < .5f && r.y1-r.y0 < .5f, "aumentar la zona del cambio");
                comprobar_muestra(a, NULL, antes);
                comprobar_muestra(b, NULL, !antes);
                comprobar_muestra(a, &r, antes);
                comprobar_muestra(b, &r, !antes);
            } else if (f.pagina == 2) COMPROBAR(f.clase == OTRO_TAMANO, "tamaño distinto");
            else COMPROBAR(f.clase == (antes ? SOLO_ANTES : SOLO_AHORA), "página sin pareja");
        }
    }
    COMPROBAR(vistas == 3, "tres páginas que revisar, obtenidas %d", vistas);
}

static void comprobar_encuadre(void) {
    for (int x = 0; x <= 100; x++) for (int y = 0; y <= 100; y++) {
        float izq = x/101.f, arriba = y/101.f;
        kv_rect p = {izq, arriba, izq+.001f, arriba+.001f};
        kv_rect r = ampliar_cambio(p);
        COMPROBAR(r.x0 >= 0 && r.y0 >= 0 && r.x1 <= 1 && r.y1 <= 1 &&
                  r.x0 <= p.x0 && r.y0 <= p.y0 && r.x1 >= p.x1 && r.y1 >= p.y1,
                  "encuadre del cambio en la posición %d, %d", x, y);
    }
    kv_rect alargada = ampliar_cambio((kv_rect){.10f, .85f, .49f, .93f});
    COMPROBAR(alargada.x1-alargada.x0 < .5f && alargada.y1-alargada.y0 < .2f,
              "previsualizar una firma horizontal sin perder espacio en altura");
    kv_rect r = ampliar_cambio((kv_rect){0, 0, 1, 1});
    COMPROBAR(r.x0 == 0 && r.y0 == 0 && r.x1 == 1 && r.y1 == 1, "conservar la hoja completa");
}

int main(void) {
    comprobar_encuadre();
    uint8_t *x, *y;
    kv_doc *a = ejemplo(true, &x), *b = ejemplo(false, &y);
    if (a && b) { recorrer(a, b, true); recorrer(b, a, false); }
    if (a) kv_doc_cerrar(a);
    if (b) kv_doc_cerrar(b);
    free(x);
    free(y);
    return fallos ? 1 : 0;
}
