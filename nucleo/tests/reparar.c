/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF con la tabla de referencias estropeada se abre igual y se ve igual que el sano. */
#include "prueba.h"

static uint8_t *leer(const char *ruta, size_t *n) {
    FILE *f = fopen(ruta, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    rewind(f);
    uint8_t *b = malloc((size_t)l + 64);
    *n = b ? fread(b, 1, (size_t)l, f) : 0;
    fclose(f);
    return b;
}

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
    if (fseek(f, 0, SEEK_END)) abort();
    size_t m = (size_t)ftell(f);
    rewind(f);
    uint8_t *p = malloc(m), *q = malloc(m);
    if (!p || !q || fread(p, 1, m, f) != m) abort();
    COMPROBAR(m > n && !memcmp(p, b, n), "faltan el original o la tabla reparada");
    kv_err e;
    kv_doc *otra = kv_doc_abrir_memoria(p, m, &e);
    COMPROBAR(otra && iguales(d, otra, 0), "reabrir la reparada: %d", e);
    COMPROBAR(kv_doc_copiar(otra, NULL, fileno(g)) == KV_OK, "volver a copiar");
    rewind(g);
    COMPROBAR(fread(q, 1, m, g) == m && getc(g) == EOF && !memcmp(p, q, m), "la copia reparada cambió");
    kv_doc_cerrar(otra);
    free(p);
    free(q);
    fclose(f);
    fclose(g);
}

int main(int argc, char **argv) {
    size_t n;
    for (int k = 1; k < argc; k++) {
        uint8_t *b = leer(argv[k], &n);
        COMPROBAR(b, "no se lee %s", argv[k]);
        if (b) probar(argv[k], b, n);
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
    return fallos != 0;
}
