/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF con la tabla de referencias estropeada se abre igual y se ve igual que el sano. */
#include "prueba.h"
#include "esperar.h"

enum { LADO = 200 };

static bool iguales(kv_doc *a, kv_doc *b, int pagina) {
    static uint8_t x[LADO * LADO * 4], y[LADO * LADO * 4];
    kv_pintar q = {.pagina = pagina, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1};
    if (kv_doc_pintar(a, &q, x, LADO * 4) != kv_doc_pintar(b, &q, y, LADO * 4)) return false;
    return memcmp(x, y, sizeof(x)) == 0;
}

static void todos(uint8_t *b, size_t n, const char *t, char c) {
    size_t m = strlen(t);
    for (size_t i = 0; i + m <= n; i++) if (memcmp(b + i, t, m) == 0) b[i] = (uint8_t)c;
}

/* Sin contraseña, un PDF cifrado tiene que seguir pidiéndola. */
static void probar(const char *nombre, const uint8_t *b, size_t n) {
    kv_err e0, e;
    kv_doc *sano = kv_doc_abrir_memoria(b, n, &e0);
    int paginas = sano ? kv_doc_paginas(sano) : 0;
    for (int modo = 0; modo < 4; modo++) {
        uint8_t *m = malloc(n + 64);
        size_t l = n;
        if (!m) break;
        memcpy(m, b, n);
        if (modo == 0) { /* sin puntero a la tabla */
            todos(m, n, "startxref", 'x');
        } else if (modo == 1) { /* basura delante: todo desplazado */
            memmove(m + 7, m, n);
            memcpy(m, "basura\n", 7);
            l += 7;
        } else if (modo == 2) { /* cortado antes del final */
            while (l > 9 && memcmp(m + l - 9, "startxref", 9) != 0) l--;
            l -= 9;
        } else { /* sin tabla */
            todos(m, n, "startxref", 'x');
            todos(m, n, "xref\n", ' ');
        }
        kv_doc *d = kv_doc_abrir_memoria(m, l, &e);
        COMPROBAR(e == e0, "%s, daño %d: %d y no %d", nombre, modo, e, e0);
        if (d && sano) {
            COMPROBAR(kv_doc_paginas(d) == paginas, "%s, daño %d: %d páginas y no %d", nombre, modo, kv_doc_paginas(d), paginas);
            for (int p = 0; p < paginas && p < 8; p++) COMPROBAR(iguales(sano, d, p), "%s, daño %d: la página %d no es igual", nombre, modo, p + 1);
        }
        if (d) kv_doc_cerrar(d);
        free(m);
    }
    if (sano) kv_doc_cerrar(sano);
}

/* La copia incluye la tabla reconstruida. Al abrirla de nuevo no se le añade una segunda tabla. */
static void comprobar_copia(kv_doc *d, const uint8_t *b, size_t n) {
    FILE *f = tmpfile(), *g = tmpfile();
    if (!f || !g) abort();
    COMPROBAR(kv_doc_copiar(d, NULL, fileno(f)) == KV_OK, "copiar tras reparar");
    size_t m, k;
    uint8_t *p = leer_de(f, &m);
    COMPROBAR(m > n && !memcmp(p, b, n), "faltan el original o la tabla reparada");
    kv_err e;
    kv_doc *otra = kv_doc_abrir_memoria(p, m, &e);
    COMPROBAR(otra && iguales(d, otra, 0), "reabrir la reparada: %d", e);
    COMPROBAR(kv_doc_copiar(otra, NULL, fileno(g)) == KV_OK, "volver a copiar");
    uint8_t *q = leer_de(g, &k);
    COMPROBAR(k == m && !memcmp(p, q, m), "la copia reparada cambió");
    kv_doc_cerrar(otra);
    free(p);
    free(q);
    fclose(f);
    fclose(g);
}

/* Un /Count que no cabe en el fichero: se cuentan las páginas que hay, y todas siguen ahí. */
static void cuenta_falsa(void) {
    enum { HOJAS = 5000 }; /* más de 4096: el motor las busca por otro camino */
    static const int casos[][2] = {{1, 99999999}, {3, 2147483647}, {300, 1000000}, {HOJAS, 50000000}, {HOJAS, HOJAS}};
    static char kids[HOJAS * 12 + 100];
    static const char *obj[HOJAS + 2];
    for (size_t c = 0; c < sizeof(casos) / sizeof(casos[0]); c++) {
        int hojas = casos[c][0];
        size_t k = (size_t)snprintf(kids, sizeof(kids), "<< /Type /Pages /Count %d /Kids [", casos[c][1]), n;
        for (int i = 0; i < hojas; i++) {
            k += (size_t)snprintf(kids + k, sizeof(kids) - k, "%d 0 R ", i + 3);
            obj[i + 2] = i == hojas - 1 ? "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 123 45] >>"
                                        : "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 300] >>";
        }
        snprintf(kids + k, sizeof(kids) - k, "] >>");
        obj[0] = "<< /Type /Catalog /Pages 2 0 R >>";
        obj[1] = kids;
        uint8_t *b = pdf_con(obj, hojas + 2, "", &n);
        kv_err e;
        kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
        COMPROBAR(d && kv_doc_paginas(d) == hojas, "/Count %d con %d páginas: salen %d", casos[c][1], hojas, d ? kv_doc_paginas(d) : -1);
        if (d) {
            float w = 0, h = 0;
            ESPERAR((kv_doc_tam(d, hojas - 1, &w, &h), w != 200)); /* las mide otro hilo */
            COMPROBAR(w == 123 && h == 45, "/Count %d: la última mide %g x %g", casos[c][1], (double)w, (double)h);
            kv_doc_cerrar(d);
        }
        free(b);
    }

    /* la misma página más veces de las que se miran, con el /Count bueno */
    enum { VECES = 1200000 };
    size_t cap = VECES * 6 + 100, n;
    char *muchos = malloc(cap);
    if (!muchos) abort();
    size_t k = (size_t)snprintf(muchos, cap, "<< /Type /Pages /Count %d /Kids [", VECES);
    for (int i = 0; i < VECES; i++, k += 6) memcpy(muchos + k, "3 0 R ", 6);
    strcpy(muchos + k, "] >>");
    obj[0] = "<< /Type /Catalog /Pages 2 0 R >>";
    obj[1] = muchos;
    obj[2] = "<< /Type /Page /MediaBox [0 0 123 45] >>";
    uint8_t *b = pdf_con(obj, 3, "", &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
    COMPROBAR(d && kv_doc_paginas(d) == 1 << 20, "la misma %d veces: %d páginas", VECES, d ? kv_doc_paginas(d) : -1);
    if (d) kv_doc_cerrar(d);
    free(b);
    free(muchos);
}

int main(int argc, char **argv) {
    size_t n;
    for (int k = 1; k < argc; k++) {
        uint8_t *b = leer_fichero(argv[k], &n);
        probar(argv[k], b, n);
        free(b);
    }
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 3 0 R] /Count 2 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R >>",
        "<< /Length 26 >>\nstream\n1 0 0 rg 20 30 100 50 re f\nendstream",
    };
    uint8_t *b = pdf_con(obj, 4, "", &n);
    probar("clásico", b, n);

    /* la última copia de un objeto es la que vale */
    static const char nuevo[] = "4 0 obj\n<< /Length 26 >>\nstream\n0 0 1 rg 20 30 100 50 re f\nendstream\nendobj\n";
    uint8_t *m = malloc(n + sizeof(nuevo));
    kv_err e;
    if (m) {
        memcpy(m, b, n);
        todos(m, n, "startxref", 'x');
        memcpy(m + n, nuevo, sizeof(nuevo) - 1);
        kv_doc *d = kv_doc_abrir_memoria(m, n + sizeof(nuevo) - 1, &e);
        static uint8_t px[LADO * LADO * 4];
        kv_pintar q = {.pagina = 1, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1};
        COMPROBAR(d && kv_doc_pintar(d, &q, px, LADO * 4) == KV_OK, "actualizado: no se dibuja");
        const uint8_t *c = px + ((size_t)145 * LADO + 60) * 4;
        COMPROBAR(c[0] < 50 && c[2] > 200, "actualizado: color %d %d %d", c[0], c[1], c[2]);
        if (d) kv_doc_cerrar(d);
        free(m);
    }
    free(b);

    /* todo en un flujo de objetos, sin tabla ni tráiler */
    static const char dentro[] = "1 0 2 32 3 72 <</Type /Catalog /Pages 2 0 R>>\n<</Type /Pages /Kids [3 0 R] /Count 1>>\n<</Type /Page /Parent 2 0 R /MediaBox [0 0 200 300]>>";
    char t[600];
    int l = snprintf(t, sizeof(t), "%%PDF-1.5\n7 0 obj\n<</Type /ObjStm /N 3 /First 14 /Length %zu>>\nstream\n%s\nendstream\nendobj\n", sizeof(dentro) - 1, dentro);
    kv_doc *d = kv_doc_abrir_memoria((const uint8_t *)t, (size_t)l, &e);
    COMPROBAR(d && kv_doc_paginas(d) == 1, "flujo de objetos: %d", e);
    if (d) {
        float w, h;
        kv_doc_tam(d, 0, &w, &h);
        COMPROBAR(w == 200 && h == 300, "flujo de objetos: %g x %g", w, h);
        comprobar_copia(d, (const uint8_t *)t, (size_t)l);
        kv_doc_cerrar(d);
    }

    /* la tabla cambia una página por otra: abre sin quejarse, pero en otro orden */
    static const char *const dos[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 5 0 R >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 6 0 R >>",
        "<< /Length 26 >>\nstream\n1 0 0 rg 20 30 100 50 re f\nendstream",
        "<< /Length 26 >>\nstream\n0 0 1 rg 20 30 100 50 re f\nendstream",
    };
    b = pdf_con(dos, 6, "", &n);
    kv_doc *sano = kv_doc_abrir_memoria(b, n, &e);
    m = malloc(n);
    if (!m || !sano) abort();
    memcpy(m, b, n);
    size_t tabla = 0;
    while (memcmp(m + tabla, "\nxref\n0 7\n", 10) != 0) tabla++;
    tabla += 10 + 3 * 20;
    memcpy(m + tabla, b + tabla + 20, 20);
    memcpy(m + tabla + 20, b + tabla, 20);
    d = kv_doc_abrir_memoria(m, n, &e);
    COMPROBAR(d && kv_doc_paginas(d) == 2 && iguales(sano, d, 0) && iguales(sano, d, 1),
              "tabla cruzada: las páginas no salen en su orden");
    if (d) {
        comprobar_copia(d, m, n);
        kv_doc_cerrar(d);
    }
    kv_doc_cerrar(sano);
    free(m);
    free(b);

    static const char nada[] = "%PDF-1.4\n1 0 obj\n<<>>\nendobj\ntrailer <</Root 1 0 R>>\n";
    d = kv_doc_abrir_memoria((const uint8_t *)nada, sizeof(nada) - 1, &e);
    COMPROBAR(!d && e == KV_E_FORMATO, "sin páginas: %d", e);
    cuenta_falsa();
    return fallos != 0;
}
