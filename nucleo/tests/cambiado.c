/* SPDX-License-Identifier: AGPL-3.0-only */
/* Otro programa cambia el fichero mientras está abierto. Lo que se copia al abrir (los pequeños, y todos en APFS) sigue
 * igual; de lo demás, ninguna lectura cierra el programa, y kv_doc_cambiado lo dice. */
#include <unistd.h>

#include "prueba.h"

enum { PAGINAS = 3, LADO = 16 };
typedef enum cambio { VACIAR, CORTAR, CRECER, NADA } cambio;

/* Tres páginas rojas con un renglón, detrás de `relleno` bytes que nadie usa. */
static uint8_t *hacer(size_t relleno, size_t *n) {
    static const char CAB[] = "<< /Length %zu >>\nstream\n", FIN[] = "\nendstream";
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /PageLabels << /Nums [0 << /S /r >>] >> >>",
        "<< /Type /Pages /Kids [5 0 R 6 0 R 7 0 R] /Count 3 /MediaBox [0 0 100 100] /Resources << /Font << /F << /Type /Font "
        "/Subtype /Type1 /BaseFont /Helvetica >> >> >> >>",
        "", "<< /Length 57 >>\nstream\n1 0 0 rg 0 0 100 100 re f BT /F 10 Tf 9 50 Td (Hola) Tj ET \nendstream",
        "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>", "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>",
        "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>"};
    trozo t[7];
    char *b = malloc(relleno + 100);
    if (!b) abort();
    size_t k = (size_t)snprintf(b, 100, CAB, relleno);
    memset(b + k, ' ', relleno);
    memcpy(b + k + relleno, FIN, sizeof(FIN) - 1);
    for (int i = 0; i < 7; i++) t[i] = (trozo){(const uint8_t *)obj[i], strlen(obj[i])};
    t[2] = (trozo){(uint8_t *)b, k + relleno + sizeof(FIN) - 1};
    uint8_t *p = pdf_trozos(t, 7, "", n);
    free(b);
    return p;
}

static bool roja(kv_doc *d, int pagina, uint8_t blanco) {
    uint8_t px[LADO * LADO * 4];
    kv_pintar q = {.pagina = pagina, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO};
    int r = kv_doc_pintar(d, &q, px, LADO * 4);
    COMPROBAR(px[0] == 255 && px[1] == (r == 0 ? 0 : blanco), "página %d: %d, y sale %d,%d,%d", pagina + 1, r, px[0], px[1], px[2]);
    return r == 0;
}

/* Todo lo que lee del documento, sin mirar qué da: basta con que vuelva. */
static void leer_todo(kv_doc *d) {
    for (int i = 0; i < PAGINAS; i++) {
        float w, h;
        kv_doc_tam(d, i, &w, &h);
        const kv_texto *t = kv_doc_texto(d, i);
        kv_enlace *e;
        kv_enlaces_liberar(e, kv_doc_enlaces(d, i, &e));
        kv_nota *no;
        kv_notas_liberar(no, kv_doc_notas(d, i, &no));
        kv_campo *c;
        kv_campos_liberar(c, kv_doc_campos(d, i, &c));
        kv_texto_soltar(t);
        free(kv_doc_etiqueta(d, i));
    }
    free(kv_doc_meta(d, "Title"));
    kv_adjunto *a;
    kv_adjuntos_liberar(a, kv_doc_adjuntos(d, -1, &a));
    kv_capa *k;
    kv_capas_liberar(k, kv_doc_capas(d, &k));
    (void)kv_doc_rasgos(d);
    (void)kv_doc_guardable(d);
    FILE *f = tmpfile();
    if (f) (void)kv_doc_copiar(d, NULL, fileno(f));
    if (f) fclose(f);
}

static void probar(size_t relleno, cambio que, bool leido) {
    char ruta[300];
    size_t n;
    uint8_t *b = hacer(relleno, &n);
    snprintf(ruta, sizeof(ruta), "%s/kv_cambiado_%d.pdf", KV_TMP, (int)getpid());
    FILE *f = fopen(ruta, "wb");
    COMPROBAR(f && fwrite(b, 1, n, f) == n, "no se puede escribir %s", ruta);
    if (f) fclose(f);
    kv_err e;
    kv_doc *d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d && kv_doc_paginas(d) == PAGINAS, "abrir: %d", (int)e);
    if (d) {
        COMPROBAR(roja(d, 0, 0) && !kv_doc_cambiado(d), "recién abierto");
        if (leido) leer_todo(d); /* con las otras dos aperturas del motor ya hechas, o por hacer */
        bool hecho = true;
        if (que == CRECER) {
            f = fopen(ruta, "ab");
            hecho = f && fwrite("\n", 1, 1, f) == 1;
            if (f) fclose(f);
        } else if (que != NADA) {
            hecho = truncate(ruta, que == VACIAR ? 0 : 4096) == 0; /* Windows no deja */
        }
        leer_todo(d);
        int bien = 0;
        for (int i = 0; i < PAGINAS; i++) bien += roja(d, i, 255);
        bool corto = hecho && (que == VACIAR || que == CORTAR), dicho = kv_doc_cambiado(d);
        /* o se copió al abrirlo y no se nota nada, o se dice; y si falta un trozo, no sale ninguna */
        COMPROBAR(dicho ? hecho && que != NADA && bien == (corto ? 0 : PAGINAS) : bien == PAGINAS,
                  "%zu MB, cambio %d: dicho %d, %d páginas", relleno >> 20, (int)que, dicho, bien);
        COMPROBAR(!dicho || relleno > 16u << 20, "los pequeños se copian al abrirlos");
#ifdef __linux__
        COMPROBAR(dicho == (relleno > 16u << 20 && que != NADA), "%zu MB, cambio %d: dicho %d", relleno >> 20, (int)que, dicho);
#endif
        kv_doc_soltar_memoria(d);
        kv_doc_cerrar(d);
    }
    remove(ruta);
    free(b);
}

int main(void) {
    static const size_t rellenos[] = {1000, 17u << 20};
    for (int r = 0; r < 2; r++)
        for (int que = VACIAR; que <= NADA; que++)
            for (int leido = 0; leido < 2; leido++) probar(rellenos[r], (cambio)que, leido);
    COMPROBAR(!kv_doc_cambiado(NULL), "sin documento");
    return fallos != 0;
}
