/* SPDX-License-Identifier: AGPL-3.0-only */
/* Otro PDF con algunas páginas: cuáles, en qué orden y cómo quedan los enlaces, el índice, las etiquetas y los campos. */
#include <unistd.h>

#include "prueba.h"

static char sale[300];

static bool contiene(const char *s) {
    static char b[1 << 20];
    FILE *f = fopen(sale, "rb");
    size_t n = f ? fread(b, 1, sizeof(b), f) : 0, m = strlen(s);
    if (f) fclose(f);
    for (size_t i = 0; i + m <= n; i++)
        if (memcmp(b + i, s, m) == 0) return true;
    return false;
}

static int rojo(kv_doc *d, int pagina) {
    uint8_t px[4] = {0};
    kv_pintar p = {.pagina = pagina, .ancho = 10, .alto = 10, .x = 5, .y = 5, .w = 1, .h = 1, .hilos = 1};
    return kv_doc_pintar(d, &p, px, 4) == 0 ? px[0] : -1;
}

/* Cinco páginas con rojo 0, 51, 102, 153 y 204. */
static const char *const LIBRO[] = {
    "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [15 0 R 16 0 R 18 0 R 19 0 R] /SigFlags 3 /XFA (ZZxfa) >> /Outlines 20 0 R /Names << /Dests 25 0 R >>"
    " /PageLabels << /Nums [0 << /S /r >> 2 << /S /D /P (A-) >>] >> /OpenAction [5 0 R /Fit] /MarkInfo << /Marked true >>"
    " /StructTreeRoot << /Type /StructTreeRoot >> /Perms << /DocMDP 19 0 R >> >>",
    "<< /Type /Pages /Kids [3 0 R 26 0 R] /Count 5 /MediaBox [0 0 200 100] /Resources << /Font << >> >> >>",
    "<< /Type /Page /Parent 2 0 R /Contents 8 0 R /Annots [13 0 R 14 0 R 27 0 R] >>",
    "<< /Type /Page /Parent 26 0 R /Contents 9 0 R /Annots [15 0 R 17 0 R] /Rotate 0 >>",
    "<< /Type /Page /Parent 26 0 R /Contents 10 0 R /Annots [16 0 R] /MediaBox [0 0 50 60] >>",
    "<< /Type /Page /Parent 26 0 R /Contents 11 0 R /Annots [29 0 R 19 0 R] >>",
    "<< /Type /Page /Parent 26 0 R /Contents 12 0 R /B [28 0 R] >>",
    "<< /Length 25 >>\nstream\n0 0 0 rg 0 0 200 100 re f\nendstream",
    "<< /Length 27 >>\nstream\n0.2 0 0 rg 0 0 200 100 re f\nendstream",
    "<< /Length 38 >>\nstream\n0.4 0 0 rg 0 0 200 100 re f %ZZtercera\nendstream",
    "<< /Length 27 >>\nstream\n0.6 0 0 rg 0 0 200 100 re f\nendstream",
    "<< /Length 27 >>\nstream\n0.8 0 0 rg 0 0 200 100 re f\nendstream",
    "<< /Type /Annot /Subtype /Link /Rect [0 0 10 10] /Dest [5 0 R /Fit] >>",
    "<< /Type /Annot /Subtype /Link /Rect [10 0 20 10] /A << /S /GoTo /D (cuatro) >> >>",
    "<< /Type /Annot /Subtype /Widget /FT /Tx /T (uno) /V (valor uno) /Rect [0 0 50 20] /P 4 0 R >>",
    "<< /Type /Annot /Subtype /Widget /FT /Tx /T (dos) /V (ZZdos) /Rect [0 0 50 20] /P 5 0 R >>",
    "<< /Type /Annot /Subtype /Widget /Parent 18 0 R /Rect [60 0 90 20] >>",
    "<< /FT /Tx /T (tres) /V (valor tres) /Kids [17 0 R 29 0 R] >>",
    "<< /Type /Annot /Subtype /Widget /FT /Sig /T (firma) /V << /Type /Sig /Contents <00> >> /Rect [0 50 50 70] /AP << /N 31 0 R >> >>",
    "<< /Type /Outlines /First 21 0 R /Last 24 0 R /Count 3 >>",
    "<< /Title (Primera) /Parent 20 0 R /Next 22 0 R /Dest [3 0 R /Fit] >>",
    "<< /Title (Tercera) /Parent 20 0 R /Prev 21 0 R /Next 24 0 R /First 23 0 R /Last 23 0 R /Count -1 /Dest [5 0 R /Fit] >>",
    "<< /Title (Cuarta) /Parent 22 0 R /Dest (cuatro) >>",
    "<< /Title (ZZ otra vez) /Parent 20 0 R /Prev 22 0 R /Dest [5 0 R /Fit] >>",
    "<< /Names [(cuatro) [6 0 R /Fit] (tres) [5 0 R /Fit]] >>",
    "<< /Type /Pages /Parent 2 0 R /Kids [4 0 R 5 0 R 6 0 R 7 0 R] /Count 4 /Rotate 90 >>",
    "<< /Type /Annot /Subtype /Highlight /QuadPoints [30 60 60 60 30 30 60 30] /Rect [30 30 60 60] /C [0 1 0] /Contents (nota) /P 3 0 R >>",
    "<< /T 30 0 R /P 7 0 R /N 28 0 R /V 28 0 R >>",
    "<< /Type /Annot /Subtype /Widget /Parent 18 0 R /Rect [0 0 30 20] >>",
    "<< /F 28 0 R /I << /Title (ZZ hilo) >> >>",
    "<< /Type /XObject /Subtype /Form /BBox [0 0 50 20] /Length 25 >>\nstream\n0 0 1 rg 0 0 50 20 re f  \nendstream",
};
enum { N_LIBRO = sizeof(LIBRO) / sizeof(*LIBRO) };

static kv_doc *copiar(kv_doc *d, const kv_copiada *v, int n) {
    kv_err e = kv_doc_copiar_paginas(d, v, n, sale, -1);
    COMPROBAR(e == KV_OK, "copiar: %d", (int)e);
    kv_doc *g = e == KV_OK ? kv_doc_abrir(sale, &e) : NULL;
    COMPROBAR(g && kv_doc_paginas(g) == n, "reabrir: %d, %d páginas de %d", (int)e, g ? kv_doc_paginas(g) : 0, n);
    if (g && kv_doc_paginas(g) == n) return g;
    kv_doc_cerrar(g);
    return NULL;
}

static void etiqueta(kv_doc *d, int pagina, const char *buena) {
    char *s = kv_doc_etiqueta(d, pagina);
    COMPROBAR(s && strcmp(s, buena) == 0, "página %d: etiqueta «%s» en vez de «%s»", pagina, s ? s : "", buena);
    free(s);
}

static int campos(kv_doc *d, int pagina, const char *valor) {
    kv_campo *c;
    int n = kv_doc_campos(d, pagina, &c);
    for (int i = 0; i < n && valor; i++) COMPROBAR(strcmp(c[i].valor, valor) == 0, "campo con «%s»", c[i].valor);
    kv_campos_liberar(c, n);
    return n;
}

static int notas(kv_doc *d, int pagina) {
    kv_nota *v;
    int n = kv_doc_notas(d, pagina, &v);
    kv_notas_liberar(v, n);
    return n;
}

static void todas(kv_doc *d) {
    static const kv_copiada v[] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
    kv_doc *g = copiar(d, v, 5);
    if (!g) return;
    for (int i = 0; i < 5; i++) {
        float a, b, x, y;
        kv_doc_tam(d, i, &a, &b);
        kv_doc_tam(g, i, &x, &y);
        COMPROBAR(rojo(g, i) == i * 51 && a == x && b == y, "página %d: rojo %d, %gx%g", i, rojo(g, i), x, y);
    }
    etiqueta(g, 1, "ii");
    etiqueta(g, 4, "A-3");
    kv_entrada *e;
    int n = kv_doc_indice(g, &e);
    COMPROBAR(n == 4 && e[2].destino.pagina == 3 && e[2].nivel == 1, "índice de %d", n);
    kv_indice_liberar(e, n);
    COMPROBAR(campos(g, 1, NULL) == 2 && campos(g, 2, "ZZdos") == 1 && campos(g, 3, NULL) == 1 && notas(g, 3) == 1, "faltan campos o el dibujo de la firma");
    COMPROBAR(kv_doc_rasgos(d) == (KV_DOC_FIRMADO | KV_DOC_ETIQUETADO) && kv_doc_rasgos(g) == KV_DOC_ETIQUETADO, "rasgos %d y %d",
              kv_doc_rasgos(d), kv_doc_rasgos(g));
    kv_doc_cerrar(g);
}

/* Fuera la tercera: ni lo suyo ni lo que llevaba a ella. */
static void quitar(kv_doc *d) {
    static const kv_copiada v[] = {{3, 0}, {1, 90}, {0, -90}};
    kv_doc *g = copiar(d, v, 3);
    if (!g) return;
    COMPROBAR(kv_doc_rasgos(g) == 0, "rasgos %d", kv_doc_rasgos(g));
    COMPROBAR(rojo(g, 0) == 153 && rojo(g, 1) == 51 && rojo(g, 2) == 0, "orden: %d %d %d", rojo(g, 0), rojo(g, 1), rojo(g, 2));
    float x, y;
    kv_doc_tam(g, 0, &x, &y); /* 90 heredados de su rama */
    COMPROBAR(x == 100 && y == 200, "giro heredado: %gx%g", x, y);
    kv_doc_tam(g, 1, &x, &y); /* 0 propios y 90 más */
    COMPROBAR(x == 100 && y == 200, "giro propio: %gx%g", x, y);
    kv_doc_tam(g, 2, &x, &y);
    COMPROBAR(x == 100 && y == 200, "giro hacia atrás: %gx%g", x, y);
    etiqueta(g, 0, "A-2");
    etiqueta(g, 1, "ii");
    etiqueta(g, 2, "i");
    kv_entrada *e;
    int n = kv_doc_indice(g, &e);
    COMPROBAR(n == 3 && strcmp(e[0].titulo, "Primera") == 0 && e[0].destino.pagina == 2 && strcmp(e[1].titulo, "Tercera") == 0 &&
                  e[1].destino.pagina == -1 && !e[1].abierta && e[2].nivel == 1 && e[2].destino.pagina == 0, "índice de %d", n);
    kv_indice_liberar(e, n);
    kv_enlace *l;
    n = kv_doc_enlaces(g, 2, &l);
    int van = 0;
    for (int i = 0; i < n; i++) van += l[i].destino.pagina == 0;
    COMPROBAR(van == 1, "%d enlaces a la cuarta", van);
    kv_enlaces_liberar(l, n);
    COMPROBAR(campos(g, 1, NULL) == 2 && campos(g, 0, NULL) == 1 && notas(g, 0) == 1, "faltan campos o el dibujo de la firma");
    kv_campo *c;
    n = kv_doc_campos(g, 1, &c);
    if (n == 2) COMPROBAR(kv_doc_guardar(g, &(kv_edicion){.campos = &(kv_cambio){c[0].id, "nuevo"}, .n_campos = 1}, sale, -1) == KV_OK, "rellenar la copia");
    kv_campos_liberar(c, n);
    kv_doc_cerrar(g);
}

static void nada_de_lo_quitado(kv_doc *d) {
    kv_doc *g = copiar(d, &(kv_copiada){1, 0}, 1);
    COMPROBAR(!contiene("ZZtercera") && contiene("0.2 0 0 rg") && !contiene("0.6 0 0 rg"), "quedan páginas quitadas");
    if (!g) return;
    kv_entrada *e;
    int n = kv_doc_indice(g, &e);
    COMPROBAR(n == 0, "índice de %d", n);
    kv_indice_liberar(e, n);
    COMPROBAR(campos(g, 0, NULL) == 2, "faltan campos");
    kv_doc_cerrar(g);
}

static void repetir(kv_doc *d) {
    static const kv_copiada v[] = {{0, 0}, {1, 0}, {0, 180}, {1, 0}};
    kv_doc *g = copiar(d, v, 4);
    if (!g) return;
    COMPROBAR(rojo(g, 2) == 0 && rojo(g, 3) == 51, "repetidas: %d %d", rojo(g, 2), rojo(g, 3));
    COMPROBAR(campos(g, 1, NULL) == 2 && campos(g, 3, NULL) == 2, "campos repetidos");
    kv_campo *c1, *c3;
    int n1 = kv_doc_campos(g, 1, &c1), n3 = kv_doc_campos(g, 3, &c3);
    for (int i = 0; i < 2 && n1 == 2 && n3 == 2; i++)
        COMPROBAR(strcmp(c1[i].nombre, c3[i].nombre) == 0 && strcmp(c1[i].valor, c3[i].valor) == 0 && memcmp(&c1[i].caja, &c3[i].caja, sizeof(kv_rect)) == 0,
                  "campo %d: «%s» con «%s» y «%s» con «%s»", i, c1[i].nombre, c1[i].valor, c3[i].nombre, c3[i].valor);
    if (n3 == 2) { /* se rellena uno y cambian los dos */
        kv_cambio x[] = {{c3[0].id, "otro"}, {c3[1].id, "otro"}};
        COMPROBAR(kv_doc_guardar(g, &(kv_edicion){.campos = x, .n_campos = 2}, sale, -1) == KV_OK, "rellenar la repetida");
        kv_doc *h = kv_doc_abrir(sale, NULL);
        COMPROBAR(h && campos(h, 1, "otro") == 2 && campos(h, 3, "otro") == 2, "no cambian a la vez");
        kv_doc_cerrar(h);
    }
    kv_campos_liberar(c1, n1);
    kv_campos_liberar(c3, n3);
    kv_nota *a, *b;
    int n = kv_doc_notas(g, 0, &a), m = kv_doc_notas(g, 2, &b);
    COMPROBAR(n == 1 && m == 1 && a[0].id != b[0].id && strcmp(b[0].texto, "nota") == 0, "%d y %d notas, %d y %d, «%s»", n, m, n ? a[0].id : 0, m ? b[0].id : 0, m ? b[0].texto : "");
    if (n == 1 && m == 1) { /* borrar una no quita la otra */
        kv_nota_cambio x = {.pagina = 2, .id = b[0].id, .borrar = true};
        COMPROBAR(kv_doc_guardar(g, &(kv_edicion){.notas = &x, .n_notas = 1}, sale, -1) == KV_OK, "borrar la segunda");
        kv_doc *h = kv_doc_abrir(sale, NULL);
        kv_nota *q;
        int k = h ? kv_doc_notas(h, 0, &q) : 0;
        COMPROBAR(k == 1, "%d notas en la primera", k);
        if (h) kv_notas_liberar(q, k);
        kv_doc_cerrar(h);
    }
    kv_notas_liberar(a, n);
    kv_notas_liberar(b, m);
    kv_doc_cerrar(g);
}

/* Más páginas de las que caben en una rama, y varios object streams. */
static void muchas(kv_doc *d) {
    enum { N = 1000 };
    static kv_copiada v[N];
    for (int i = 0; i < N; i++) v[i] = (kv_copiada){i % 5, 0};
    kv_doc *g = copiar(d, v, N);
    if (!g) return;
    COMPROBAR(rojo(g, 999) == 204 && rojo(g, 501) == 51, "de mil: %d %d", rojo(g, 999), rojo(g, 501));
    kv_doc_cerrar(g);
}

static void malos(kv_doc *d) {
    static const kv_copiada v[] = {{0, 0}, {5, 0}, {0, 45}, {-1, 0}};
    COMPROBAR(kv_doc_copiar_paginas(d, v, 0, sale, -1) == KV_E_ARGUMENTO, "ninguna");
    for (int i = 1; i < 4; i++) COMPROBAR(kv_doc_copiar_paginas(d, v + i, 1, sale, -1) == KV_E_ARGUMENTO, "mala %d", i);
    COMPROBAR(kv_doc_copiar_paginas(d, v, 1, NULL, -1) == KV_E_ARGUMENTO, "sin sitio");
    COMPROBAR(kv_doc_copiar_paginas(d, v, 1, "/no/existe/x.pdf", -1) == KV_E_FICHERO, "carpeta que no existe");
}

/* Encima del propio original: se sigue leyendo el de antes, y lo que hay en el disco es la copia. */
static void encima(kv_doc *d) {
    static const kv_copiada v[] = {{4, 0}, {3, 0}, {2, 0}};
    kv_doc *g = copiar(d, v, 3);
    if (!g) return;
    COMPROBAR(kv_doc_copiar_paginas(g, v + 2, 1, sale, -1) == KV_OK, "encima del original");
    COMPROBAR(kv_doc_paginas(g) == 3 && rojo(g, 1) == 153, "el abierto ha cambiado");
    kv_doc_cerrar(g);
    g = kv_doc_abrir(sale, NULL);
    COMPROBAR(g && kv_doc_paginas(g) == 1 && rojo(g, 0) == 102, "lo que queda");
    kv_doc_cerrar(g);
}

/* Dos páginas (rojo 255 y 230), con un campo «uno», una capa apagada que las tapa, un adjunto y un enlace por nombre. */
static const char *const OTRO[] = {
    "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [7 0 R] /DA (/Rara 9 Tf 0 g) /DR << /Font << /Rara 8 0 R >> >> >>"
    " /OCProperties << /OCGs [9 0 R 10 0 R] /D << /BaseState /OFF /ON [10 0 R] /Order [9 0 R 10 0 R] >> >>"
    " /Names << /Dests << /Names [(cuatro) [4 0 R /XYZ 0 50 null]] >> /EmbeddedFiles << /Names [(a) 11 0 R] >> >> /Outlines 13 0 R >>",
    "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 80 100] >>",
    "<< /Type /Page /Parent 2 0 R /Contents 5 0 R /Annots [7 0 R 15 0 R] /Resources << /Properties << /M 9 0 R >> >> >>",
    "<< /Type /Page /Parent 2 0 R /Contents 6 0 R >>",
    "<< /Length 74 >>\nstream\n1 0 0 rg 0 0 80 100 re f /OC /M BDC 0 0 1 rg 0 0 80 100 re f EMC          \nendstream",
    "<< /Length 27 >>\nstream\n0.9 0 0 rg 0 0 200 100 re f\nendstream",
    "<< /Type /Annot /Subtype /Widget /FT /Tx /T (uno) /V (otro) /Rect [0 0 50 20] >>",
    "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    "<< /Type /OCG /Name (tapa) >>",
    "<< /Type /OCG /Name (nada) >>",
    "<< /Type /Filespec /F (a.txt) /UF (a.txt) /EF << /F 12 0 R >> >>",
    "<< /Type /EmbeddedFile /Length 4 >>\nstream\nhola\nendstream",
    "<< /Type /Outlines /First 14 0 R /Last 14 0 R /Count 1 >>",
    "<< /Title (Del otro) /Parent 13 0 R /Dest (cuatro) >>",
    "<< /Type /Annot /Subtype /Link /Rect [0 80 10 90] /A << /S /GoTo /D (cuatro) >> >>",
};
enum { N_OTRO = sizeof(OTRO) / sizeof(*OTRO) };

static void unir(kv_doc *d) {
    size_t n;
    uint8_t *pdf = pdf_de(OTRO, N_OTRO, &n);
    kv_err e;
    kv_doc *o = kv_doc_abrir_memoria(pdf, n, &e), *docs[] = {d, o};
    COMPROBAR(o, "abrir el otro: %d", (int)e);
    if (!o) {
        free(pdf);
        return;
    }
    static const kv_unida v[] = {{1, 0, 0}, {0, 1, 0}, {1, 1, 90}, {0, 3, 0}, {0, 0, 0}};
    for (int vuelta = 0; vuelta < 2; vuelta++) { /* la segunda añade el otro, tal cual, a lo ya unido */
        e = kv_doc_unir(docs, 2, v, 5, sale, -1);
        COMPROBAR(e == KV_OK, "unir: %d", (int)e);
        kv_doc *g = e == KV_OK ? kv_doc_abrir(sale, &e) : NULL;
        COMPROBAR(g && kv_doc_paginas(g) == 5, "reabrir: %d", (int)e);
        if (!g) break;
        COMPROBAR(rojo(g, 0) == 255 && rojo(g, 1) == 51 && rojo(g, 2) >= 229 && rojo(g, 3) == 153 && rojo(g, 4) == 0, "orden: %d %d %d %d %d",
                  rojo(g, 0), rojo(g, 1), rojo(g, 2), rojo(g, 3), rojo(g, 4));
        kv_campo *c;
        int m = kv_doc_campos(g, 0, &c);
        COMPROBAR(m == 1 && strcmp(c[0].valor, "otro") == 0, "%d campos del otro", m);
        if (m == 1) { /* rellenarlo no toca el del mismo nombre */
            char ruta[320];
            snprintf(ruta, sizeof(ruta), "%s.2", sale);
            COMPROBAR(kv_doc_guardar(g, &(kv_edicion){.campos = &(kv_cambio){c[0].id, "nuevo"}, .n_campos = 1}, ruta, -1) == KV_OK, "rellenar");
            kv_doc *h = kv_doc_abrir(ruta, NULL);
            COMPROBAR(h && campos(h, 0, "nuevo") == 1, "no se ha rellenado");
            kv_campo *w;
            int k = h ? kv_doc_campos(h, 1, &w) : 0;
            COMPROBAR(k == 2 && strcmp(w[0].valor, "valor uno") == 0, "%d campos en la segunda", k);
            if (h) kv_campos_liberar(w, k);
            kv_doc_cerrar(h);
            remove(ruta);
        }
        kv_campos_liberar(c, m);
        kv_enlace *l;
        m = kv_doc_enlaces(g, 0, &l);
        COMPROBAR(m == 1 && l[0].destino.pagina == 2, "%d enlaces en la primera, a la %d", m, m ? l[0].destino.pagina : -2);
        kv_enlaces_liberar(l, m);
        m = kv_doc_enlaces(g, 4, &l);
        int van = 0;
        for (int i = 0; i < m; i++) van += l[i].destino.pagina == 3;
        COMPROBAR(van == 1, "el enlace por nombre del principal: %d", van);
        kv_enlaces_liberar(l, m);
        kv_entrada *en;
        m = kv_doc_indice(g, &en);
        COMPROBAR(m == 4 && strcmp(en[3].titulo, "Del otro") == 0 && en[3].destino.pagina == 2 && en[3].nivel == 0, "índice de %d", m);
        kv_indice_liberar(en, m);
        kv_capa *ca;
        m = kv_doc_capas(g, &ca);
        COMPROBAR(m == 2 && !ca[0].encendida && ca[1].encendida, "%d capas", m);
        kv_capas_liberar(ca, m);
        kv_adjunto *a;
        m = kv_doc_adjuntos(g, -1, &a);
        COMPROBAR(m == 1 && strcmp(a[0].nombre, "a.txt") == 0, "%d adjuntos", m);
        kv_adjuntos_liberar(a, m);
        etiqueta(g, 4, "i");
        etiqueta(g, 2, "2");
        kv_doc *dos[] = {g, o};
        static const kv_unida mas[] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}};
        char ruta[320];
        snprintf(ruta, sizeof(ruta), "%s.3", sale);
        COMPROBAR(kv_doc_unir(dos, 2, mas, 3, ruta, -1) == KV_OK, "volver a unir");
        kv_doc *h = kv_doc_abrir(ruta, &e);
        m = h ? kv_doc_adjuntos(h, -1, &a) : 0;
        COMPROBAR(m == 2 && campos(h, 0, "otro") == 1 && campos(h, 1, "otro") == 1, "%d adjuntos tras la segunda", m);
        if (h) kv_adjuntos_liberar(a, m);
        kv_doc_cerrar(h);
        remove(ruta);
        kv_doc_cerrar(g);
    }
    COMPROBAR(kv_doc_unir((kv_doc *[]){d, d}, 2, v, 5, sale, -1) == KV_E_ARGUMENTO, "dos veces el mismo");
    COMPROBAR(kv_doc_unir(docs, 1, v, 5, sale, -1) == KV_E_ARGUMENTO, "un documento que no está");
    kv_doc_cerrar(o);
    free(pdf);
}

/* Un formulario XFA se reconoce si es dinámico; el estático se ve y se rellena como los demás. */
static void xfa(void) {
    for (int i = 0; i < 2; i++) {
        const char *obj[] = {i ? "<</Type/Catalog/Pages 2 0 R/NeedsRendering true/AcroForm<</Fields[]/XFA(x)>>>>"
                               : "<</Type/Catalog/Pages 2 0 R/AcroForm<</Fields[]/XFA(x)>>>>",
                             "<</Type/Pages/Kids[3 0 R]/Count 1>>", "<</Type/Page/Parent 2 0 R/MediaBox[0 0 100 100]>>"};
        size_t n;
        uint8_t *b = pdf_de(obj, 3, &n);
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        COMPROBAR(kv_doc_rasgos(d) == (i ? KV_DOC_XFA : 0), "XFA %d: rasgos %d", i, kv_doc_rasgos(d));
        kv_doc_cerrar(d);
        free(b);
    }
}

int main(void) {
    xfa();
    snprintf(sale, sizeof(sale), "%s/kv_paginas_%d.pdf", getenv("KV_PRUEBA_GUARDA") ? getenv("KV_PRUEBA_GUARDA") : "/tmp", (int)getpid());
    for (int i = 0; i < 2; i++) {
        size_t n;
        uint8_t *pdf = i ? pdf_flujo(LIBRO, N_LIBRO, &n) : pdf_de(LIBRO, N_LIBRO, &n);
        kv_err e;
        kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
        COMPROBAR(d && kv_doc_paginas(d) == 5, "abrir: %d", (int)e);
        if (!d) return 1;
        todas(d);
        quitar(d);
        nada_de_lo_quitado(d);
        repetir(d);
        muchas(d);
        encima(d);
        malos(d);
        unir(d);
        kv_doc_cerrar(d);
        free(pdf);
    }
    if (!getenv("KV_PRUEBA_GUARDA")) remove(sale);
    if (fallos == 0) puts("páginas: bien");
    return fallos != 0;
}
