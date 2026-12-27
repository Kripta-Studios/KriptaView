/* SPDX-License-Identifier: AGPL-3.0-only */
/* PDF muy anidados: leer cabe en la pila de un hilo cualquiera (512 KB en macOS) y dibujar, en los del planificador. */
#include <pthread.h>

#include "prueba.h"

enum { HONDO = 120 };

/* con los saneadores cada función ocupa varias veces más */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define CORTA (4u << 20)
#elif defined(__GLIBC__) /* que descuenta las variables de cada hilo, unos 400 KB */
#define CORTA (800u << 10)
#else
#define CORTA (512u << 10)
#endif

static void *leer(void *arg) {
    kv_doc *d = arg;
    const kv_texto *t = kv_doc_texto(d, 0);
    kv_texto_soltar(t);
    kv_enlace *e = NULL;
    int ne = kv_doc_enlaces(d, 0, &e);
    kv_enlaces_liberar(e, ne);
    kv_campo *c = NULL;
    int nc = kv_doc_campos(d, 0, &c);
    kv_campos_liberar(c, nc);
    kv_entrada *i = NULL;
    int ni = kv_doc_indice(d, &i);
    kv_indice_liberar(i, ni);
    return NULL;
}

static void *dibujar(void *arg) {
    static uint8_t px[64 * 64 * 4];
    kv_pintar q = {.ancho = 64, .alto = 64, .w = 64, .h = 64, .hilos = 2};
    COMPROBAR(kv_doc_pintar(arg, &q, px, 256) == 0, "dibujar");
    return NULL;
}

static void en_hilo(void *(*f)(void *), kv_doc *d, size_t pila) {
    pthread_attr_t at;
    pthread_t h;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, pila);
    COMPROBAR(pthread_create(&h, &at, f, d) == 0, "hilo");
    pthread_join(h, NULL);
    pthread_attr_destroy(&at);
}

int main(void) {
    char *obj[HONDO + 6];
    obj[0] = strdup("<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [6 0 R] >> /Outlines 6 0 R >>");
    obj[1] = strdup("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    obj[2] = strdup("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents 4 0 R /Annots [6 0 R] "
                    "/Resources << /XObject << /X 7 0 R >> /Font << /F 5 0 R >> >> >>");
    obj[3] = strdup("<< /Length 5 >>\nstream\n/X Do\nendstream");
    obj[4] = strdup("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
    /* vectores dentro de vectores, y una jerarquía que da vueltas */
    size_t cabe = HONDO * 200 + 300;
    char *v = malloc(cabe);
    size_t n = (size_t)snprintf(v, cabe, "<< /Type /Annot /Subtype /Widget /FT /Tx /T (a) /Title (a) /Rect [0 0 9 9] /Kids [6 0 R] /Parent 6 0 R /First 6 0 R /Next 6 0 R /V ");
    for (int i = 0; i < HONDO * 90; i++) v[n++] = '[';
    for (int i = 0; i < HONDO * 90; i++) v[n++] = ']';
    snprintf(v + n, cabe - n, " >>");
    obj[5] = v;
    for (int i = 0; i < HONDO; i++) {
        char o[400];
        const char *c = i + 1 < HONDO ? "/X Do /F 9 Tf BT 9 9 Td (a) Tj ET" : "BT /F 9 Tf 9 9 Td (a) Tj ET       ";
        snprintf(o, sizeof(o), "<< /Type /XObject /Subtype /Form /BBox [0 0 100 100] /Group << /S /Transparency /I true >> "
                 "/Resources << /Font << /F 5 0 R >> /XObject << /X %d 0 R >> >> /Length %zu >>\nstream\n%s\nendstream",
                 i + 1 < HONDO ? i + 8 : 7, strlen(c), c);
        obj[6 + i] = strdup(o);
    }
    size_t largo;
    uint8_t *pdf = pdf_con((const char *const *)obj, HONDO + 6, "", &largo);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, largo, &e);
    COMPROBAR(d, "abrir: %d", e);
    if (d) {
        fprintf(stderr, "leer\n");
        en_hilo(leer, d, CORTA);
        fprintf(stderr, "dibujar\n");
        en_hilo(dibujar, d, 8u << 20);
        kv_doc_cerrar(d);
    }
    free(pdf);
    for (int i = 0; i < HONDO + 6; i++) free(obj[i]);
    return fallos != 0;
}
