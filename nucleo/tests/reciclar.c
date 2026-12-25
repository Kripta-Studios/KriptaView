/* SPDX-License-Identifier: AGPL-3.0-only */
/* La memoria que se recicla entre un objeto y el siguiente. El motor apunta en ella las listas largas de números que ya ha
 * leído: aquí las comparten las páginas, sus notas, sus campos y los árboles de nombres, y se leen con objetos grandes por
 * medio, que ocupan el sitio de lo anterior. Todo tiene que salir igual que con las listas puestas en cada sitio. */
#include <math.h>
#include <unistd.h>

#include "prueba.h"

enum { RAMAS = 12, HOJAS = 3, PAGINAS = RAMAS * HOJAS, NOTAS = 4, COMUNES = 9, OBJETOS = COMUNES + RAMAS + PAGINAS * (1 + NOTAS) + RAMAS * 2 };
static char sale[2][300];

#ifndef KV_PRINTF /* en Windows lo da windows/kv_windows.h */
#define KV_PRINTF printf
#endif
__attribute__((format(KV_PRINTF, 1, 2))) static char *cadena(const char *formato, ...) {
    char *s = malloc(9000);
    if (!s) abort();
    va_list a;
    va_start(a, formato);
    vsnprintf(s, 9000, formato, a);
    va_end(a);
    return s;
}

/* Claves que nadie mira, de distinto tamaño en cada objeto. */
static const char *paja(char *s, int i) {
    size_t n = 0;
    s[0] = 0;
    for (int k = 0; k < i * 37 % 90; k++) n += (size_t)snprintf(s + n, 6000 - n, "/ZZ%d [%d (paja %d) /Z%d] ", k, i, k, i + k);
    return s;
}

/* Las listas ocupan más de 128 bytes: desde ahí las apunta el motor. Sin `comunes`, cada sitio lleva la suya. */
#define CAJA "[0.00000000000000000000000000000000 0.00000000000000000000000000000000 240.00000000000000000000000000000 120.0000000000000000000000000000]"
#define CORTE "[10.0000000000000000000000000000000 10.0000000000000000000000000000000 230.00000000000000000000000000000 110.0000000000000000000000000000]"
#define SITIO "[20.0000000000000000000000000000000 30.0000000000000000000000000000000 80.000000000000000000000000000000 50.00000000000000000000000000000]"
#define TIRA(a, b) "20 " a " 80 " a " 20 " b " 80 " b " "
#define CUADROS "[" TIRA("50", "47") TIRA("47", "44") TIRA("44", "41") TIRA("41", "38") TIRA("38", "35") TIRA("35", "32") "]" /* también tras copiarla */
#define COLOR "[1.00000000000000000000000000000000000000000000000 0.50000000000000000000000000000000000000000000000 0.2500000000000000000000000000000]"

static uint8_t *documento(bool comunes, bool flujo, size_t *n) {
    char *obj[OBJETOS], zz[6000], ramas[RAMAS * 9] = "", campos[RAMAS * 9] = "", hojas[RAMAS * 9] = "";
    const char *caja = comunes ? "5 0 R" : CAJA, *corte = comunes ? "6 0 R" : CORTE, *sitio = comunes ? "7 0 R" : SITIO,
               *cuadros = comunes ? "8 0 R" : CUADROS, *color = comunes ? "9 0 R" : COLOR;
    int rama = COMUNES + 1, pagina = rama + RAMAS, nota = pagina + PAGINAS, campo = nota + PAGINAS * NOTAS, hoja = campo + RAMAS;
    for (int i = 0; i < RAMAS; i++) {
        size_t k = strlen(ramas), c = strlen(campos), h = strlen(hojas);
        snprintf(ramas + k, sizeof(ramas) - k, "%d 0 R ", rama + i);
        snprintf(campos + c, sizeof(campos) - c, "%d 0 R ", campo + i);
        snprintf(hojas + h, sizeof(hojas) - h, "%d 0 R ", hoja + i);
    }
    obj[0] = cadena("<</Type/Catalog/Pages 2 0 R/AcroForm<</Fields[%s]>>/Names<</Dests 4 0 R>>>>", campos);
    obj[1] = cadena("<</Type/Pages/Count %d/Kids[%s]>>", PAGINAS, ramas);
    obj[2] = cadena("<</Length 35>>\nstream\n0.4 0 0 rg 0 0 240 120 re f        \nendstream");
    obj[3] = cadena("<</Kids[%s]>>", hojas);
    obj[4] = cadena(CAJA), obj[5] = cadena(CORTE), obj[6] = cadena(SITIO), obj[7] = cadena(CUADROS), obj[8] = cadena(COLOR);
    for (int i = 0; i < RAMAS; i++) {
        obj[rama + i - 1] = cadena("<</Type/Pages/Parent 2 0 R/Count %d/Kids[%d 0 R %d 0 R %d 0 R]/MediaBox %s/CropBox %s %s>>", HOJAS, pagina + i * HOJAS,
                                   pagina + i * HOJAS + 1, pagina + i * HOJAS + 2, caja, corte, paja(zz, i + 1));
        obj[campo + i - 1] = cadena("<</Type/Annot/Subtype/Widget/FT/Tx/T(c%d)/V(valor %d)/Rect %s %s>>", i, i, sitio, paja(zz, i + 3));
        /* una clave que es una lista de números no es un nombre: se lee y se salta */
        obj[hoja + i - 1] = cadena("<</Names[(a%02d)[%d 0 R/Fit] %s[%d 0 R/Fit]] %s>>", i, pagina + i, sitio, pagina, paja(zz, i + 5));
    }
    for (int i = 0; i < PAGINAS; i++) {
        int de = nota + i * NOTAS;
        char widget[20] = "";
        if (i < RAMAS) snprintf(widget, sizeof(widget), "%d 0 R", campo + i);
        obj[pagina + i - 1] = cadena("<</Type/Page/Parent %d 0 R/Contents 3 0 R/Annots[%s %d 0 R %d 0 R %d 0 R %d 0 R]/MediaBox %s %s>>", rama + i / HOJAS, widget,
                                     de, de + 1, de + 2, de + 3, caja, paja(zz, i));
        for (int k = 0; k < NOTAS - 1; k++)
            obj[de + k - 1] = cadena("<</Type/Annot/Subtype/Highlight/Rect %s/QuadPoints %s/C %s/Contents(nota %d) %s>>", sitio, cuadros, color, i * NOTAS + k,
                                     paja(zz, i * NOTAS + k));
        obj[de + NOTAS - 2] = cadena("<</Type/Annot/Subtype/Link/Rect %s/Dest(a%02d) %s>>", sitio, i % RAMAS, paja(zz, i + 7));
    }
    uint8_t *pdf = flujo ? pdf_flujo((const char *const *)obj, OBJETOS, n) : pdf_de((const char *const *)obj, OBJETOS, n);
    for (int i = 0; i < OBJETOS; i++) free(obj[i]);
    return pdf;
}

static bool cerca(float a, double b) { return fabs((double)a - b) < .01; }

/* Las seis tiras de CUADROS, vistas desde la esquina de CORTE. */
static bool entera(const kv_nota *t) {
    if (t->n_cuadros != 6 || t->color != 0xFF8040 || !cerca(t->caja.x1 - t->caja.x0, 60) || !cerca(t->caja.y1 - t->caja.y0, 20)) return false;
    for (int i = 0; i < 6; i++) {
        float x0 = 1e9f, x1 = 0, y0 = 1e9f, y1 = 0;
        for (int k = 0; k < 4; k++) {
            const kv_cuad *q = &t->cuadros[i];
            x0 = fminf(x0, q->x[k]), x1 = fmaxf(x1, q->x[k]), y0 = fminf(y0, q->y[k]), y1 = fmaxf(y1, q->y[k]);
        }
        if (!cerca(x0, 10) || !cerca(x1, 70) || !cerca(y0, 60 + 3 * i) || !cerca(y1, 63 + 3 * i)) return false;
    }
    return true;
}

/* Lo que se ve de cada página. */
static void mirar(kv_doc *d, int n, const char *cual) {
    COMPROBAR(d && kv_doc_paginas(d) == n, "%s: %d páginas de %d", cual, d ? kv_doc_paginas(d) : -1, n);
    if (!d || kv_doc_paginas(d) != n) return;
    for (int i = 0; i < n; i++) {
        float ancho, alto;
        kv_doc_tam(d, i, &ancho, &alto);
        COMPROBAR(cerca(ancho, 220) && cerca(alto, 100), "%s, página %d: mide %g x %g", cual, i, (double)ancho, (double)alto);
        uint8_t px[4] = {0};
        kv_pintar p = {.pagina = i, .ancho = 22, .alto = 10, .x = 18, .y = 1, .w = 1, .h = 1, .hilos = 1};
        COMPROBAR(kv_doc_pintar(d, &p, px, 4) == 0 && px[0] == 102, "%s, página %d: rojo %d", cual, i, px[0]);
        kv_nota *t;
        int m = kv_doc_notas(d, i, &t), bien = 0;
        for (int k = 0; k < m; k++) bien += entera(&t[k]);
        COMPROBAR(m == NOTAS - 1 && bien == m, "%s, página %d: %d notas, %d enteras", cual, i, m, bien);
        kv_notas_liberar(t, m);
        kv_enlace *e;
        m = kv_doc_enlaces(d, i, &e);
        COMPROBAR(m == 1 && e[0].destino.pagina == i % RAMAS, "%s, página %d: %d enlaces, a la %d", cual, i, m, m ? e[0].destino.pagina : -2);
        kv_enlaces_liberar(e, m);
        kv_campo *c;
        char valor[20];
        snprintf(valor, sizeof(valor), "valor %d", i);
        m = kv_doc_campos(d, i, &c);
        COMPROBAR(m == (i % PAGINAS < RAMAS) && (!m || strcmp(c[0].valor, valor) == 0), "%s, página %d: %d campos", cual, i, m);
        kv_campos_liberar(c, m);
    }
}

static kv_doc *reabrir(kv_err e, const char *cual, int k) {
    COMPROBAR(e == KV_OK, "%s: %d", cual, (int)e);
    return e == KV_OK ? kv_doc_abrir(sale[k], NULL) : NULL;
}

/* Lo que recorre el documento entero con la misma memoria: copiar páginas, unir y guardar. */
static void operaciones(kv_doc *d) {
    kv_copiada todas[PAGINAS];
    for (int i = 0; i < PAGINAS; i++) todas[i] = (kv_copiada){.pagina = i};
    kv_doc *g = reabrir(kv_doc_copiar_paginas(d, todas, PAGINAS, sale[0], -1), "copiar", 0);
    mirar(g, PAGINAS, "copia");
    kv_doc_cerrar(g);
    kv_unida juntas[PAGINAS];
    for (int i = 0; i < PAGINAS; i++) juntas[i] = (kv_unida){.doc = i % 2, .pagina = i};
    kv_doc *o = kv_doc_abrir(sale[0], NULL);
    if (o) {
        g = reabrir(kv_doc_unir((kv_doc *[]){d, o}, 2, juntas, PAGINAS, sale[1], -1), "unir", 1);
        COMPROBAR(g && kv_doc_paginas(g) == PAGINAS, "unir: páginas");
        for (int i = 0; g && i < PAGINAS; i++) {
            kv_nota *t;
            int m = kv_doc_notas(g, i, &t), bien = 0;
            for (int k = 0; k < m; k++) bien += entera(&t[k]);
            COMPROBAR(m == NOTAS - 1 && bien == m, "unir, página %d: %d notas, %d enteras", i, m, bien);
            kv_notas_liberar(t, m);
        }
        kv_doc_cerrar(g);
    }
    kv_doc_cerrar(o);
    kv_campo *c;
    int m = kv_doc_campos(d, 5, &c);
    if (m == 1) {
        g = reabrir(kv_doc_guardar(d, &(kv_edicion){.campos = &(kv_cambio){c[0].id, "valor 5"}, .n_campos = 1}, sale[1], -1), "guardar", 1);
        mirar(g, PAGINAS, "guardado");
        kv_doc_cerrar(g);
    }
    kv_campos_liberar(c, m);
}

int main(void) {
    for (int i = 0; i < 2; i++) snprintf(sale[i], sizeof(sale[i]), "%s/kv_reciclar_%d_%d.pdf", KV_TMP, (int)getpid(), i);
    for (int i = 0; i < 4; i++) {
        size_t n;
        uint8_t *pdf = documento(i < 2, i & 1, &n);
        kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
        mirar(d, PAGINAS, i < 2 ? "listas en común" : "listas sueltas");
        if (d) operaciones(d);
        kv_doc_cerrar(d);
        free(pdf);
    }
    remove(sale[0]);
    remove(sale[1]);
    if (fallos == 0) puts("reciclar: bien");
    return fallos != 0;
}
