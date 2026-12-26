/* SPDX-License-Identifier: AGPL-3.0-only */
/* Navegación: metadatos, etiquetas, destinos, índice, enlaces y notas, también en documentos rotos y cíclicos. */
#include <time.h>

#include "esperar.h"
#include "prueba.h"

static uint8_t *pdf;

static kv_doc *abrir(const char *const *obj, int n, const char *trailer) {
    size_t largo;
    kv_err e;
    pdf = pdf_con(obj, n, trailer, &largo);
    kv_doc *d = kv_doc_abrir_memoria(pdf, largo, &e);
    COMPROBAR(d, "abrir: %d", e);
    if (!d) exit(1);
    return d;
}

static void cerrar(kv_doc *d) {
    kv_doc_cerrar(d);
    free(pdf);
}

static bool igual(const char *a, const char *b) { return a && b ? strcmp(a, b) == 0 : a == b; }
static bool cerca(float a, float b) { return (isnan(a) && isnan(b)) || fabsf(a - b) < 0.01f; }

#define TEXTO(expr, bueno)                                                                       \
    do {                                                                                         \
        char *t_ = (expr);                                                                       \
        COMPROBAR(igual(t_, bueno), "«%s» en vez de «%s»", t_ ? t_ : "(nada)", (bueno) ? (const char *)(bueno) : "(nada)"); \
        free(t_);                                                                                \
    } while (0)
#define DESTINO(d, p, x_, y_, z)                                                                             \
    COMPROBAR((d).pagina == (p) && cerca((d).x, x_) && cerca((d).y, y_) && cerca((d).zoom, z),               \
              "página %d (%g, %g) zoom %g", (d).pagina, (double)(d).x, (double)(d).y, (double)(d).zoom)
#define CAJA(c, a, b, e, f)                                                                                  \
    COMPROBAR(cerca((c).x0, a) && cerca((c).y0, b) && cerca((c).x1, e) && cerca((c).y1, f), "[%g %g %g %g]", \
              (double)(c).x0, (double)(c).y0, (double)(c).x1, (double)(c).y1)

/* ---------- metadatos ---------- */

static void metadatos(void) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /Version /2.0 /Metadata 5 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R >>",
        "<< /Title <FEFF00480069001B00650073001B0020D83DDE000020000D000A00790061> /Author <FFFE4C006500F300>"
        " /Subject <EFBBBFC3B16F> /Keywords (\\200\\240\\237\\030\\222 a\\351) /Producer (\303\261)"
        " /CreationDate (D:20240131123456+01'30') /ModDate (D:2024) /Otra (  a \\t b\\001  ) /Vacia () >>",
        ("<< /Type /Metadata /Length 600 >>\nstream\n<x:xmpmeta><rdf:Description xmp:CreatorTool='Uno &amp; &#x64;os'>"
        "<dc:title><rdf:Alt><rdf:li xml:lang='x-default'>no</rdf:li></rdf:Alt></dc:title></rdf:Description></x:xmpmeta>\nendstream"),
    };
    kv_doc *d = abrir(obj, 5, "/Info 4 0 R");
    TEXTO(kv_doc_meta(d, "Title"), "Hi 😀 ya");
    TEXTO(kv_doc_meta(d, "Author"), "Leó");
    TEXTO(kv_doc_meta(d, "Subject"), "ño");
    TEXTO(kv_doc_meta(d, "Keywords"), "•€\uFFFD˘™ aé");
    TEXTO(kv_doc_meta(d, "Producer"), "ñ");
    TEXTO(kv_doc_meta(d, "Creator"), "Uno & dos");
    TEXTO(kv_doc_meta(d, "CreationDate"), "2024-01-31T12:34:56+01:30");
    TEXTO(kv_doc_meta(d, "ModDate"), "2024");
    TEXTO(kv_doc_meta(d, "Otra"), "a b");
    TEXTO(kv_doc_meta(d, "Vacia"), NULL);
    TEXTO(kv_doc_meta(d, "Version"), "2.0");
    TEXTO(kv_doc_meta(d, NULL), NULL);
    cerrar(d);

    /* sin /Info */
    const char *xmp[] = {
        "<< /Type /Catalog /Pages 2 0 R /Metadata 4 0 R /Version /1.2 >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R >>",
        "<< /Type /Metadata /Length 700 >>\nstream\n<rdf:RDF><rdf:Description>"
        "<dc:title><rdf:Alt><rdf:li xml:lang=\"en\">Book</rdf:li><rdf:li xml:lang=\"x-default\">Libro\n &lt;1&gt;</rdf:li></rdf:Alt></dc:title>"
        "<dc:creator><rdf:Seq><rdf:li>Ana</rdf:li><rdf:li>Luis</rdf:li></rdf:Seq></dc:creator>"
        "<dc:subject><rdf:Bag><rdf:li>x</rdf:li><rdf:li>y</rdf:li></rdf:Bag></dc:subject>"
        "<xmp:CreateDate>2020-02-03T04:05:06Z</xmp:CreateDate><xmp:CreatorTool>()</xmp:CreatorTool><pdf:Producer/><dc:description>sin cerrar</rdf:RDF>\nendstream",
    };
    d = abrir(xmp, 4, "");
    TEXTO(kv_doc_meta(d, "Title"), "Libro <1>");
    TEXTO(kv_doc_meta(d, "Author"), "Ana, Luis");
    TEXTO(kv_doc_meta(d, "Keywords"), "x, y");
    TEXTO(kv_doc_meta(d, "CreationDate"), "2020-02-03T04:05:06Z");
    TEXTO(kv_doc_meta(d, "Producer"), NULL);
    TEXTO(kv_doc_meta(d, "Subject"), NULL);
    TEXTO(kv_doc_meta(d, "Creator"), NULL);
    TEXTO(kv_doc_meta(d, "Version"), "1.7");
    cerrar(d);
}

/* ---------- etiquetas ---------- */

static void etiquetas(void) {
    enum { P = 2000 };
    static char kids[P * 6 + 100]; /* la misma página, P veces */
    size_t k = (size_t)snprintf(kids, 64, "<< /Type /Pages /Count %d /Kids [", P);
    for (int i = 0; i < P; i++) k += (size_t)snprintf(kids + k, 7, "3 0 R ");
    strcpy(kids + k, "] >>");
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /PageLabels << /Kids [4 0 R 5 0 R 4 0 R 99 0 R] >> >>",
        kids,
        "<< /Type /Page /Parent 2 0 R >>",
        "<< /Nums [0 << /S /r >> 4 << /S /D /P (A-) /St 7 >> 6 << /P (Portada) >> 8 << /S /A >>] /Kids [5 0 R] >>",
        "<< /Nums [100 << /S /R /St 1999 >> 110 << /S /a /St 27 >> 120 << >> 130 << /S /R /St 0 >> -5 << /S /D >> (x) 3 200] >>",
    };
    static const struct { int p; const char *s; } casos[] = {
        {0, "i"}, {3, "iv"}, {4, "A-7"}, {5, "A-8"}, {6, "Portada"}, {7, "Portada"}, {8, "A"}, {33, "Z"}, {34, "AA"},
        {60, "AAA"}, {100, "MCMXCIX"}, {101, "MM"}, {110, "aa"}, {111, "bb"}, {120, NULL}, {130, "I"}, {-1, NULL}, {2000, NULL},
    };
    kv_doc *d = abrir(obj, 5, "");
    for (size_t i = 0; i < sizeof(casos) / sizeof(*casos); i++) TEXTO(kv_doc_etiqueta(d, casos[i].p), casos[i].s);
    cerrar(d);
}

/* ---------- índice y destinos ---------- */

enum { PAGINAS = 4 };
#define ARBOL                                                                                                 \
    "<< /Type /Pages /Kids [3 0 R 4 0 R 6 0 R] /Count 4 /MediaBox [0 0 200 400] >>",                          \
    "<< /Type /Page /Parent 2 0 R >>",                                                                        \
    "<< /Type /Pages /Parent 2 0 R /Kids [5 0 R 7 0 R] /Count 2 /Rotate 90 >>",                               \
    "<< /Type /Page /Parent 4 0 R /CropBox [10 20 110 220] >>",                                               \
    "<< /Type /Page /Parent 2 0 R /UserUnit 2 /Rotate 180 >>",                                                \
    "<< /Type /Page /Parent 4 0 R /Rotate 0 >>"

static void indice(void) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /Outlines 8 0 R /Dests << /viejo [6 0 R /FitBV 30] >> /Names << /Dests 20 0 R >> >>",
        ARBOL,
        "<< /First 9 0 R >>",
        "<< /Title (Uno\\r\\n  dos\\003) /First 10 0 R /Next 11 0 R /Count -1 /Dest [3 0 R /XYZ 50 300 1.5] >>",
        "<< /Title (Dentro) /Next 9 0 R /Dest [5 0 R /XYZ 20 120 null] >>", /* /Next cíclico */
        "<< /Title (Tres) /Next 12 0 R /Count 3 /A << /S /GoTo /D (b) >> >>",
        "<< /Title (Viejo) /Next 13 0 R /A << /S /GoTo /D /viejo >> >>",
        "<< /Title (Red) /Next 14 0 R /A << /S /URI /URI (HTTP://ejemplo.es/a b) >> >>",
        "<< /Title (Programa) /Next 15 0 R /A << /S /Launch /F (cmd.exe) >> >>",
        "<< /Next 16 0 R /A << /S /Named /N /LastPage >> >>",
        "<< /Title (Sin nombre) /Next 17 0 R /Dest (nada) >>",
        "<< /Title (Caja) /Next 18 0 R /Dest [7 0 R /FitR 100 300 20 380] >>",
        "<< /Title (Ancho) /Next 19 0 R /Dest [6 0 R /FitH 100] >>",
        "<< /Title (Fuera) /Next 88 0 R /Dest [8 0 R /Fit] >>",
        "<< /Kids [21 0 R 22 0 R] >>",
        "<< /Limits [(a) (c)] /Names [(a) [3 0 R /Fit] (b) 23 0 R (c) [3 0 R /Fit]] >>",
        "<< /Limits [(d) (f)] /Names [(d) (e) (e) (d) (f) << /D [2 /FitV 40] >>] /Kids [20 0 R] >>",
        "<< /D [5 0 R /Fit] >>",
    };
    kv_doc *d = abrir(obj, 23, "");
    kv_entrada *v;
    int n = kv_doc_indice(d, &v);
    COMPROBAR(n == 11, "%d entradas", n);
    static const char *const titulos[] = {"Uno dos", "Dentro", "Tres", "Viejo", "Red", "Programa", "", "Sin nombre", "Caja", "Ancho", "Fuera"};
    for (int i = 0; i < n && i < 11; i++) {
        COMPROBAR(igual(v[i].titulo, titulos[i]), "título %d: «%s»", i, v[i].titulo);
        COMPROBAR(v[i].nivel == (i == 1), "nivel %d: %d", i, v[i].nivel);
        COMPROBAR(v[i].abierta == (i != 0), "abierta %d", i);
        COMPROBAR((v[i].uri != NULL) == (i == 4), "uri %d", i);
    }
    if (n == 11) {
        DESTINO(v[0].destino, 0, 50, 100, 1.5f);
        DESTINO(v[1].destino, 1, 100, 10, 0);
        DESTINO(v[2].destino, 1, NAN, NAN, -1);
        DESTINO(v[3].destino, 3, 340, NAN, -1);
        TEXTO(strdup(v[4].uri), "http://ejemplo.es/a%20b");
        DESTINO(v[4].destino, -1, NAN, NAN, 0);
        DESTINO(v[5].destino, -1, NAN, NAN, 0);
        DESTINO(v[6].destino, 3, NAN, NAN, 0);
        DESTINO(v[7].destino, -1, NAN, NAN, 0);
        DESTINO(v[8].destino, 2, 20, 20, 0);
        DESTINO(v[9].destino, 3, NAN, 200, -2);
        DESTINO(v[10].destino, -1, NAN, NAN, 0);
    }
    kv_indice_liberar(v, n);
    cerrar(d);
}

/* ---------- enlaces ---------- */

static int enlaces_de(const char *anotaciones, const char *catalogo, kv_doc **d, kv_enlace **v) {
    static char pagina[8192], cat[512];
    const char *obj[] = {cat, ARBOL, "<< /Names [(z) [3 0 R /Fit] (a) [6 0 R /Fit]] >>", "<< /FT /Btn /Ff 65536 >>"};
    snprintf(cat, sizeof(cat), "<< /Type /Catalog /Pages 2 0 R %s >>", catalogo);
    snprintf(pagina, sizeof(pagina), "<< /Type /Page /Parent 2 0 R /Annots [%s] >>", anotaciones);
    obj[2] = pagina;
    *d = abrir(obj, 9, "");
    return kv_doc_enlaces(*d, 0, v);
}

static void uri(const char *en, const char *base, const char *bueno) {
    char a[700], c[200];
    kv_doc *d;
    kv_enlace *v;
    snprintf(a, sizeof(a), "<< /Subtype /Link /Rect [0 0 9 9] /A << /S /URI /URI (%s) >> >>", en);
    snprintf(c, sizeof(c), base ? "/URI << /Base (%s) >>" : "%s", base ? base : "");
    int n = enlaces_de(a, c, &d, &v);
    COMPROBAR(n == (bueno != NULL) && (n == 0 || igual(v[0].uri, bueno)), "«%s» con base «%s»: «%s» en vez de «%s»", en,
              base ? base : "", n ? v[0].uri : "(nada)", bueno ? bueno : "(nada)");
    kv_enlaces_liberar(v, n);
    cerrar(d);
}

static void enlaces(void) {
    kv_doc *d;
    kv_enlace *v;
    int n = enlaces_de(
        "<< /Subtype /Link /Rect [60 300 10 250] /Dest [5 0 R /Fit] >>"
        "<< /Subtype /Link /Rect [0 0 100 100] /QuadPoints [10 90 60 90 10 80 60 80 10 40 30 40 10 30 30 30] /Dest (a) >>"
        "<< /Subtype /Link /Rect [0 0 100 100] /QuadPoints [10 90 160 90 10 80 60 80] /Dest (z) >>" /* se sale: vale /Rect */
        "<< /Subtype /Link /Rect [0 0 9 9] /F 2 /Dest [5 0 R /Fit] >>"
        "<< /Subtype /Link /Rect [0 0 9 9] /F 32 /Dest [5 0 R /Fit] >>"
        "<< /Subtype /Link /Rect [300 0 400 9] /Dest [5 0 R /Fit] >>"  /* fuera de la página */
        "<< /Subtype /Link /Rect [0 0 9] /Dest [5 0 R /Fit] >>"
        "<< /Subtype /Link /Rect [0 0 9 9] /A << /S /JavaScript /JS (app.alert(1)) >> >>"
        "<< /Subtype /Link /Rect [0 0 9 9] /A << /S /GoToR /F (otro.pdf) /D [0 /Fit] >> >>"
        "<< /Subtype /Link /Rect [0 0 9 9] /A << /S /Named /N /PrevPage >> >>"
        "<< /Subtype /Link /Rect [0 0 9 9] /A << /S /Named /N /NextPage >> >>"
        "<< /Subtype /Widget /Rect [0 0 9 9] /Parent 9 0 R /A << /S /URI /URI (tel:112) >> >>"
        "<< /Subtype /Widget /Rect [0 0 9 9] /FT /Tx /A << /S /URI /URI (tel:112) >> >>"
        "7 (x) 99 0 R null",
        "/Names << /Dests 8 0 R >>", &d, &v);
    COMPROBAR(n == 6, "%d enlaces", n);
    if (n == 6) {
        CAJA(v[0].caja, 10, 100, 60, 150);
        DESTINO(v[0].destino, 1, NAN, NAN, -1);
        CAJA(v[1].caja, 10, 310, 60, 320);
        CAJA(v[2].caja, 10, 360, 30, 370);
        DESTINO(v[2].destino, 3, NAN, NAN, -1);
        CAJA(v[3].caja, 0, 300, 100, 400);
        DESTINO(v[3].destino, 0, NAN, NAN, -1);
        DESTINO(v[4].destino, 1, NAN, NAN, 0);
        TEXTO(strdup(v[5].uri ? v[5].uri : ""), "tel:112");
    }
    kv_enlaces_liberar(v, n);
    COMPROBAR(kv_doc_enlaces(d, -1, &v) == 0 && !v && kv_doc_enlaces(d, 99, &v) == 0 && !v, "página que no existe");
    cerrar(d);

    uri("https://a.es/x?y=1#z", NULL, "https://a.es/x?y=1#z");
    uri("  Mailto:a@b.es", NULL, "mailto:a@b.es");
    uri("ftp://a/b", NULL, "ftp://a/b");
    uri("www.a.es", NULL, "http://www.a.es");
    uri("http://a.es/\\361", NULL, "http://a.es/%C3%B1");
    uri("java\\nscript:alert\\(1\\)", NULL, NULL);
    uri("file:///etc/passwd", NULL, NULL);
    uri("data:text/html,x", NULL, NULL);
    uri("http:/a", NULL, NULL);
    uri("http://", NULL, NULL);
    uri("mailto:", NULL, NULL);
    uri("x.html", NULL, NULL);
    uri("", "http://a.es/", NULL);
    uri("x.html", "http://a.es/b/c.html?q", "http://a.es/b/x.html");
    uri("../../../x/./y/..", "http://a.es/b/c/d", "http://a.es/x/");
    uri("/x", "http://a.es/b", "http://a.es/x");
    uri("//b.es/x", "https://a.es/b", "https://b.es/x");
    uri("?q", "http://a.es/b?p#f", "http://a.es/b?q");
    uri("#g", "http://a.es/b?p#f", "http://a.es/b?p#g");
    uri("x", "http://a.es", "http://a.es/x");
    uri("x", "file:///c:/", NULL);
    uri("x", "mailto:a@b", NULL);
}

/* Árboles cuyas cuentas no cuadran, o con una página que no se puede leer: los enlaces van a la que se dibuja. Cada página
 * mide distinto, y así se sabe cuál es. */
static void cuentas(void) {
    static const struct { const char *raiz, *rama, *otra; int pierde; } casos[] = {
        {"/Kids [4 0 R 7 0 R] /Count 3", "/Kids [5 0 R 6 0 R] /Count 5", "/Type /Page", 1 << 2},
        {"/Kids [4 0 R 7 0 R] /Count 3", "/Kids [5 0 R 6 0 R] /Count 1", "/Type /Page", 1 << 1},
        {"/Kids [4 0 R 7 0 R] /Count 3", "/Kids [5 0 R 6 0 R]", "/Type /Page", 1 << 0 | 1 << 1},
        {"/Kids [4 0 R 7 0 R] /Count 3", "/Kids [5 0 R 6 0 R 2 0 R 4 0 R] /Count 2", "/Type /Page", 0},
        {"/Kids [4 0 R 7 0 R] /Count 90", "/Kids [5 0 R 6 0 R] /Count 2", "/Type /Page", 0},
        {"/Kids [4 0 R 7 0 R] /Count 4", "/Kids [5 0 R 99 0 R 6 0 R] /Count 3", "/Type /Page", 0}, /* falta una */
        {"/Kids [4 0 R 7 0 R] /Count 3", "/Kids [5 0 R 99 0 R 6 0 R] /Count 2", "/Type /Page", 0}, /* sobra */
        {"/Kids [4 0 R 7 0 R] /Count 4", "/Kids [5 0 R null 6 0 R] /Count 3", "/Type /Page", 0},
        {"/Kids [98 0 R 4 0 R 7 0 R] /Count 4", "/Kids [5 0 R 6 0 R] /Count 2", "/Type /Page", 0},
        {"/Kids [4 0 R 7 0 R] /Count 3", "/Kids [5 0 R 6 0 R] /Count 2", "/Type /Page", 0},
    };
    for (size_t c = 0; c < sizeof(casos) / sizeof(*casos); c++) {
        char raiz[200], rama[200], otra[200];
        snprintf(raiz, sizeof(raiz), "<< /Type /Pages %s >>", casos[c].raiz);
        snprintf(rama, sizeof(rama), "<< /Type /Pages /Parent 2 0 R %s >>", casos[c].rama);
        snprintf(otra, sizeof(otra), "<< %s /Parent 2 0 R /MediaBox [0 0 107 100] >>", casos[c].otra);
        const char *obj[] = {
            "<< /Type /Catalog /Pages 2 0 R /Outlines 3 0 R >>", raiz,
            "<< /First 8 0 R >>", rama,
            "<< /Type /Page /Parent 4 0 R /MediaBox [0 0 105 100] >>",
            "<< /Type /Page /Parent 4 0 R /MediaBox [0 0 106 100] >>", otra,
            "<< /Title (5) /Next 9 0 R /Dest [5 0 R /Fit] >>",
            "<< /Title (6) /Next 10 0 R /Dest [6 0 R /Fit] >>",
            "<< /Title (7) /Dest [7 0 R /Fit] >>",
        };
        kv_doc *d = abrir(obj, 10, "");
        kv_entrada *v;
        int n = kv_doc_indice(d, &v), paginas = kv_doc_paginas(d);
        COMPROBAR(n == 3, "caso %zu: %d entradas", c, n);
        for (int i = 0; i < n && i < 3; i++) {
            float w = 0.0f, h = 0.0f;
            int buena = -1;
            for (int p = 0; p < paginas; p++) {
                kv_doc_tam(d, p, &w, &h);
                if (buena < 0 && cerca(w, 105.0f + (float)i)) buena = p;
            }
            COMPROBAR(v[i].destino.pagina == buena, "caso %zu, página %d: va a la %d y se dibuja en la %d", c, i,
                      v[i].destino.pagina, buena);
            /* `pierde`: a las que el motor puede no llegar, con el /Count de una rama mal; ninguna otra */
            COMPROBAR(buena >= 0 || (casos[c].pierde >> i & 1), "caso %zu: la página %d no se ve en ningún sitio, de %d", c, i, paginas);
        }
        kv_indice_liberar(v, n);
        cerrar(d);
    }
}

/* Doce ramas, cada una con ocho veces la siguiente, y la última vacía: 8^12 caminos que no llevan a nada. */
static void ramas_vacias(void) {
    enum { NIVELES = 12 };
    char t[NIVELES][140];
    const char *obj[NIVELES + 4] = {"<< /Type /Catalog /Pages 2 0 R /Outlines 3 0 R >>",
                                    "<< /Type /Pages /Kids [5 0 R 4 0 R] /Count 3 >>",
                                    "<< /First << /Title (x) >> >>", "<< /Type /Page /Parent 2 0 R >>"};
    for (int i = 0; i < NIVELES; i++) {
        size_t k = (size_t)snprintf(t[i], sizeof(t[i]), "<< /Type /Pages /Parent %d 0 R /Count 1 /Kids [", i ? i + 4 : 2);
        for (int j = 0; j < 8 && i < NIVELES - 1; j++) k += (size_t)snprintf(t[i] + k, sizeof(t[i]) - k, "%d 0 R ", i + 6);
        snprintf(t[i] + k, sizeof(t[i]) - k, "] >>");
        obj[4 + i] = t[i];
    }
    kv_doc *d = abrir(obj, NIVELES + 4, "");
    kv_enlace *v;
    double s = segundos();
    int n = kv_doc_enlaces(d, 0, &v);
    kv_enlaces_liberar(v, n);
    s = segundos() - s;
    COMPROBAR(s < 1.0, "%.1f s", s);
    cerrar(d);
}

/* ---------- notas ---------- */

static void notas(void) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 100 100] >>",
        "<< /Type /Page /Parent 2 0 R /Annots ["
        "<< /Subtype /Text /Rect [10 10 20 30] /T (Ana) /Contents (uno\\rdos\\r\\ntres  \\n) >>"
        "<< /Subtype /Highlight /Rect [10 10 20 30] /Popup 4 0 R >> 4 0 R "
        "<< /Subtype /FreeText /Rect [0 0 0 0] /RC (<?xml version='1.0'?><body><p>a &amp; b</p><p>c</p></body>) >>"
        "<< /Subtype /Square /Rect [0 0 5 5] >>"
        "<< /Subtype /Text /Contents (oculta) /F 2 /Rect [0 0 5 5] >>"
        "<< /Subtype /Text /Contents (Aceptado) /StateModel (Review) /Rect [0 0 5 5] >>"
        "<< /Subtype /Link /Contents (x) /Rect [0 0 5 5] >>] >>",
        "<< /Subtype /Popup /Parent 3 0 R /Contents (del globo) /Rect [0 0 9 9] >>",
    };
    kv_doc *d = abrir(obj, 4, "");
    kv_nota *v;
    int n = kv_doc_notas(d, 0, &v);
    COMPROBAR(n == 3, "%d notas", n);
    if (n == 3) {
        COMPROBAR(igual(v[0].texto, "uno\ndos\ntres") && igual(v[0].autor, "Ana") && igual(v[0].tipo, "Text"), "«%s»", v[0].texto);
        CAJA(v[0].caja, 10, 70, 20, 90);
        COMPROBAR(igual(v[1].texto, "del globo") && !v[1].autor && igual(v[1].tipo, "Highlight"), "«%s»", v[1].texto);
        COMPROBAR(igual(v[2].texto, "a & b\nc"), "«%s»", v[2].texto);
        CAJA(v[2].caja, 0, 0, 0, 0);
    }
    kv_notas_liberar(v, n);
    cerrar(d);
}

/* ---------- grandes y hostiles ---------- */

__attribute__((format(KV_PRINTF, 2, 3))) static const char *formato(char **s, const char *f, ...) {
    va_list v;
    *s = malloc(400);
    va_start(v, f);
    vsnprintf(*s, 400, f, v);
    va_end(v);
    return *s;
}

/* Índice en cadena de N entradas, cada una con un destino con nombre; páginas en un solo nivel. */
static void grande(void) {
    enum { N = 6000, P = 5000 };
    int total = 4 + P + N;
    const char **obj = malloc((size_t)total * sizeof(*obj));
    char **mios = calloc((size_t)total, sizeof(*mios));
    char *kids = malloc(P * 12 + 100), *nombres = malloc(N * 48 + 100);
    size_t k = (size_t)snprintf(kids, 64, "<< /Type /Pages /Count %d /Kids [", P), m = (size_t)snprintf(nombres, 64, "<< /Names [");
    for (int i = 0; i < P; i++) k += (size_t)snprintf(kids + k, 12, "%d 0 R ", 5 + i);
    for (int i = 0; i < N; i++) m += (size_t)snprintf(nombres + m, 48, "(n%05d) [%d 0 R /XYZ 0 700 0]", i, 5 + i % P);
    strcpy(kids + k, "] >>");
    strcpy(nombres + m, "] >>");
    obj[0] = "<< /Type /Catalog /Pages 2 0 R /Outlines 4 0 R /Names << /Dests 3 0 R >> >>";
    obj[1] = kids;
    obj[2] = nombres;
    obj[3] = formato(&mios[3], "<< /First %d 0 R >>", 5 + P);
    for (int i = 0; i < P; i++) obj[4 + i] = "<< /Type /Page /Parent 2 0 R >>";
    for (int i = 0; i < N; i++)
        obj[4 + P + i] = formato(&mios[4 + P + i], i % 2 ? "<< /Title (t%d) /Dest (n%05d) /Next %d 0 R >>"
                                                         : "<< /Title (t%d) /Dest (n%05d) /First %d 0 R >>", i, i, 6 + P + i);
    kv_doc *d = abrir(obj, total, "");
    kv_entrada *v;
    double t = segundos();
    int n = kv_doc_indice(d, &v), malas = 0;
    t = segundos() - t;
    COMPROBAR(n == N, "%d entradas", n);
    for (int i = 0; i < n; i++) malas += v[i].destino.pagina != i % P || v[i].destino.y != 92.0f || v[i].nivel > 64;
    COMPROBAR(malas == 0, "%d destinos malos", malas);
    COMPROBAR(t < 4.0, "%.1f s", t);
    kv_indice_liberar(v, n);
    cerrar(d);
    for (int i = 0; i < total; i++) free(mios[i]);
    free(mios);
    free(obj);
    free(kids);
    free(nombres);
}

/* La lista es indirecta. Solo la última página contiene elementos y tiene
 * que heredar el tamaño y el giro para situar cada uno de ellos. */
static void anotaciones_en_libro(void) {
    enum { P = 8192, PRIMERA = 10 };
    const char **obj = malloc((P + PRIMERA - 1) * sizeof(*obj));
    enum { CABE = P * 12 + 160 };
    char *kids = malloc(CABE);
    size_t k = 0;
    pon(kids, CABE, &k, "<< /Type /Pages /MediaBox [0 0 300 500] /Rotate 90 /Count %d /Kids [", P);
    for (int i = 0; i < P; i++) {
        pon(kids, CABE, &k, "%d 0 R ", PRIMERA + i);
        obj[PRIMERA - 1 + i] = "<< /Type /Page /Parent 2 0 R >>";
    }
    strcpy(kids + k, "] >>");
    obj[0] = "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [6 0 R] >> >>";
    obj[1] = kids;
    obj[2] = "[4 0 R 5 0 R 6 0 R 7 0 R 8 0 R]";
    obj[3] = "<< /Subtype /Link /Rect [20 110 40 130] /Dest [10 0 R /Fit] >>";
    obj[4] = "<< /Subtype /Text /Rect [32 180 56 204] /Contents (Una) >>";
    obj[5] = "<< /Subtype /Widget /FT /Tx /Rect [95 130 220 145] /T (Poblacion) /V (Oviedo) >>";
    obj[6] = "<< /Subtype /FileAttachment /Rect [40 240 60 260] /FS << /F (fin.txt) /EF << /F 9 0 R >> >> >>";
    obj[7] = "<< /Subtype /Text /Rect [64 300 84 320] /Contents (Dos) >>";
    obj[8] = "<< /Type /EmbeddedFile /Length 3 >>\nstream\nfin\nendstream";
    obj[PRIMERA - 1] = "<< /Type /Page /Parent 2 0 R /Annots [] >>";
    obj[PRIMERA - 1 + P - 1] = "<< /Type /Page /Parent 2 0 R /Annots 3 0 R >>";
    kv_doc *d = abrir(obj, P + PRIMERA - 1, "");
    free(kids);
    free(obj);
    for (int i = 0; i < 2; i++) {
        kv_enlace *v;
        int n = kv_doc_enlaces(d, i, &v);
        COMPROBAR(n == 0 && !v, "página sin enlaces");
        kv_enlaces_liberar(v, n);
    }
    kv_adjunto *a;
    int n = kv_doc_adjuntos(d, P - 1, &a);
    COMPROBAR(n == 1 && igual(a->nombre, "fin.txt") && cerca(a->caja.x0, 240) && cerca(a->caja.y0, 40), "adjunto girado");
    kv_adjuntos_liberar(a, n);
    kv_nota *o;
    n = kv_doc_notas(d, P - 1, &o);
    COMPROBAR(n == 2 && cerca(o[0].caja.x0, 180) && cerca(o[1].caja.x0, 300), "dos notas con el mismo giro");
    kv_notas_liberar(o, n);
    kv_campo *c;
    n = kv_doc_campos(d, P - 1, &c);
    COMPROBAR(n == 1 && igual(c->valor, "Oviedo") && cerca(c->caja.x0, 130) && cerca(c->caja.y0, 95), "campo girado");
    kv_campos_liberar(c, n);
    kv_enlace *v;
    n = kv_doc_enlaces(d, P - 1, &v);
    COMPROBAR(n == 1 && v->destino.pagina == 0 && cerca(v->caja.x0, 110) && cerca(v->caja.y0, 20), "enlace girado");
    kv_enlaces_liberar(v, n);
    cerrar(d);
}

/* /CropBox heredada y que se sale de la hoja: lo que el motor dibuja, lo que se mide y dónde caen los enlaces. */
static void recorte(void) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 200 400] /CropBox [50 100 900 900] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [5 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /CropBox [500 500 600 700] /Annots [5 0 R] >>", /* nada en común: vale tal cual */
        "<< /Subtype /Link /Rect [60 110 80 130] /Dest [4 0 R /Fit] >>",
    };
    kv_doc *d = abrir(obj, 5, "");
    float w, h;
    kv_doc_tam(d, 0, &w, &h);
    COMPROBAR(cerca(w, 150) && cerca(h, 300), "recorte heredado: %g x %g", w, h);
    kv_enlace *v;
    int n = kv_doc_enlaces(d, 0, &v);
    COMPROBAR(n == 1 && cerca(v[0].caja.x0, 10) && cerca(v[0].caja.y0, 270) && cerca(v[0].caja.x1, 30), "enlace en el recorte: %d", n);
    kv_enlaces_liberar(v, n);
    kv_doc_tam(d, 1, &w, &h);
    COMPROBAR(cerca(w, 100) && cerca(h, 200), "recorte ajeno a la hoja: %g x %g", w, h);
    n = kv_doc_enlaces(d, 1, &v);
    COMPROBAR(n == 0, "%d enlaces fuera", n);
    kv_enlaces_liberar(v, n);
    cerrar(d);
}

static void hostiles(void) {
    /* páginas, nombres y etiquetas que se contienen a sí mismos, /Count enorme, nombres que se llaman entre ellos */
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /Outlines 5 0 R /PageLabels 6 0 R /Names << /Dests 6 0 R >> /Dests 8 0 R /URI 1 0 R /Metadata 2 0 R >>",
        "<< /Type /Pages /Kids [2 0 R 3 0 R 4 0 R 2 0 R] /Count 2000000 >>",
        "<< /Type /Pages /Kids [2 0 R 3 0 R] /Count 1000000 >>",
        "<< /Type /Page /Parent 4 0 R /Annots 7 0 R /MediaBox [0 0 1e300 -1e300] /UserUnit 1e300 >>",
        "<< /First 5 0 R /Next 5 0 R /Title 5 0 R /Dest (a) >>",
        "<< /Kids [6 0 R 6 0 R] /Limits [(a) (z)] /Names 6 0 R /Nums [0 6 0 R] >>",
        ("[7 0 R << /Subtype /Link /Rect [0 0 1e999 5] /Dest /a >> << /Subtype /Link /Rect [0 0 5 5] /Dest /a /Parent 7 0 R >>"
        " << /Subtype /Text /Contents 7 0 R /Popup 7 0 R >>]"),
        "<< /a /b /b << /D (a) >> /c 9 0 R >>",
        "9 0 R",
    };
    kv_doc *d = abrir(obj, 9, "/Info 9 0 R");
    double t = segundos();
    kv_entrada *in;
    int n = kv_doc_indice(d, &in);
    COMPROBAR(n == 1 && in[0].destino.pagina == -1, "%d entradas", n);
    kv_indice_liberar(in, n);
    for (int p = 999999; p < 1000002; p++) {
        kv_enlace *e;
        kv_nota *o;
        n = kv_doc_enlaces(d, p, &e);
        kv_enlaces_liberar(e, n);
        n = kv_doc_notas(d, p, &o);
        kv_notas_liberar(o, n);
        free(kv_doc_etiqueta(d, p));
    }
    TEXTO(kv_doc_meta(d, "Title"), NULL);
    t = segundos() - t;
    COMPROBAR(t < 20.0, "%.1f s", t);
    cerrar(d);
}

int main(void) {
    metadatos();
    etiquetas();
    indice();
    enlaces();
    cuentas();
    ramas_vacias();
    notas();
    grande();
    anotaciones_en_libro();
    recorte();
    hostiles();
    return fallos != 0;
}
