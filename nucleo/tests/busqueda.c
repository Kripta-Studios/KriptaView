/* SPDX-License-Identifier: AGPL-3.0-only */
/* Búsqueda: en una página (acentos, mayúsculas, ligaduras, saltos de línea) y en todo el documento, en su hilo. */
#include <stdatomic.h>
#include <time.h>

#include "prueba.h"

enum { PAGINAS = 400 };

static atomic_int avisos;
static void aviso(void *ctx) {
    (void)ctx;
    atomic_fetch_add(&avisos, 1);
}

static void dormir(void) {
    struct timespec t = {0, 1000000};
    nanosleep(&t, NULL);
}

static void busca_(int linea, const kv_texto *t, const char *q, unsigned op, int cuantos, const char *primero) {
    kv_hallazgo h[32];
    int n = kv_texto_buscar(t, 3, q, op, h, 32);
    COMPROBAR(n == cuantos, "línea %d: «%s» sale %d veces y no %d", linea, q, n, cuantos);
    if (n > 0 && primero) {
        char *s = kv_texto_utf8(t, h[0].desde, h[0].hasta);
        COMPROBAR(strcmp(s, primero) == 0 && h[0].pagina == 3, "línea %d: «%s»", linea, s);
        free(s);
    }
}
#define BUSCA(...) busca_(__LINE__, t, __VA_ARGS__)

int main(void) {
    /* La 1.ª página lleva el texto de las pruebas de página; las demás, «aguja» si su número es múltiplo de 10. */
    char **obj = calloc(PAGINAS * 2 + 3, sizeof(*obj)), *kids = malloc(PAGINAS * 12 + 64);
    size_t k = (size_t)snprintf(kids, 64, "<< /Type /Pages /Count %d /Kids [", PAGINAS);
    for (int i = 0; i < PAGINAS; i++) k += (size_t)snprintf(kids + k, 12, "%d 0 R ", 4 + 2 * i);
    snprintf(kids + k, 8, "] >>");
    obj[0] = strdup("<< /Type /Catalog /Pages 2 0 R >>");
    obj[1] = kids;
    obj[2] = strdup("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding << /BaseEncoding /WinAnsiEncoding /Differences [1 /fi] >> >>");
    for (int i = 0; i < PAGINAS; i++) {
        char c[600], o[800];
        if (i == 0)
            snprintf(c, sizeof(c), "BT /F1 12 Tf 14 TL 50 700 Td (La Canci\\363n del \\001n: \\277qu\\351 informa-) Tj T* (ci\\363n hay en la canci\\363n?) Tj T* "
                     "(Cancionero de Stra\\337e, cancion.) Tj T* (It\\222s bien-) Tj T* (Venido) Tj ET");
        else if (i == 2 || i == 3)
            snprintf(c, sizeof(c), "BT /F1 12 Tf 14 TL 50 700 Td (%s) Tj T* (alumno) Tj ET", i == 2 ? "Un ex-" : "Ex-alumno y");
        else
            snprintf(c, sizeof(c), "BT /F1 12 Tf 50 700 Td (P\\341gina %d%s) Tj ET", i, i % 10 == 0 ? " con aguja y aguja" : "");
        snprintf(o, sizeof(o), "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Contents %d 0 R /Resources << /Font << /F1 3 0 R >> >> >>", 5 + 2 * i);
        obj[3 + 2 * i] = strdup(o);
        snprintf(o, sizeof(o), "<< /Length %zu >>\nstream\n%s\nendstream", strlen(c), c);
        obj[4 + 2 * i] = strdup(o);
    }
    size_t n;
    uint8_t *pdf = pdf_de((const char *const *)obj, PAGINAS * 2 + 3, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d != NULL, "abrir: %d", (int)e);
    if (!d) return 1;

    const kv_texto *t = kv_doc_texto(d, 0);
    BUSCA("cancion", 0, 4, "Canción");
    BUSCA("canción", KV_BUSCAR_ACENTOS, 2, "Canción");
    BUSCA("cancion", KV_BUSCAR_ACENTOS, 2, "Cancion");
    BUSCA("cancio", KV_BUSCAR_ACENTOS, 2, "Cancio");
    BUSCA("canción", KV_BUSCAR_MAYUSCULAS, 2, "canción");
    BUSCA("canción", KV_BUSCAR_MAYUSCULAS | KV_BUSCAR_ACENTOS, 1, "canción");
    BUSCA("cancion", KV_BUSCAR_PALABRA, 3, "Canción");
    BUSCA("FIN", 0, 1, "fin");
    BUSCA("\xef\xac\x81n", 0, 1, "fin");                       /* ﬁn */
    BUSCA("información", 0, 1, "información");                 /* partida entre dos líneas */
    BUSCA("información", KV_BUSCAR_PALABRA, 1, "información");
    BUSCA("ción", KV_BUSCAR_PALABRA, 0, NULL);
    BUSCA("canción?  cancionero", 0, 1, NULL);                 /* cruza de línea, con espacios de más */
    BUSCA("strasse", 0, 1, "Straße");
    BUSCA("it's", 0, 1, "It\xe2\x80\x99s");
    BUSCA("bien-venido", 0, 1, NULL);
    BUSCA("", 0, 0, NULL);
    BUSCA("   ", 0, 0, NULL);
    BUSCA("nada de esto", 0, 0, NULL);
    kv_hallazgo h[200];
    COMPROBAR(kv_texto_buscar(t, 0, "n", 0, h, 3) == 3, "tope");
    kv_texto_soltar(t);

    /* «ex-» y «alumno» en dos líneas: el guion se queda en cuanto se lee «ex-alumno» en otra página */
    for (int i = 0; i < 2; i++) {
        t = kv_doc_texto(d, 2);
        char *s = kv_texto_utf8(t, 0, kv_texto_n(t));
        COMPROBAR(strcmp(s, i ? "Un ex-alumno" : "Un exalumno") == 0, "«%s»", s);
        free(s);
        BUSCA("exalumno", 0, 1, NULL);
        BUSCA("ex-alumno", KV_BUSCAR_PALABRA, 1, NULL);
        kv_texto_soltar(t);
        kv_texto_soltar(kv_doc_texto(d, 3));
        kv_doc_soltar_memoria(d);
    }

    /* todo el documento, desde la página 205 y dando la vuelta */
    kv_busqueda *b = kv_busqueda_nueva(d, "aguja", 0, 205, aviso, NULL);
    bool fin = false;
    int total = 0, vistas = 0;
    for (int i = 0; i < 20000 && !fin; i++) {
        kv_busqueda_estado(b, &total, &vistas, &fin);
        int m = kv_busqueda_leer(b, 0, h, 200);
        for (int j = 1; j < m; j++)
            COMPROBAR(h[j - 1].pagina < h[j].pagina || (h[j - 1].pagina == h[j].pagina && h[j - 1].desde < h[j].desde), "desorden en %d", j);
        dormir();
    }
    COMPROBAR(fin && vistas == PAGINAS && total == 2 * (PAGINAS / 10 - 1), "terminada %d, vistas %d, hallazgos %d", fin, vistas, total);
    int m = kv_busqueda_leer(b, 5, h, 4);
    COMPROBAR(m == 4 && h[0].pagina == 30 && h[1].pagina == 40, "desde el quinto: %d, página %d", m, h[0].pagina);
    COMPROBAR(kv_busqueda_leer(b, total, h, 4) == 0, "tras el último");
    kv_busqueda_cerrar(b);
    COMPROBAR(atomic_load(&avisos) >= 1, "avisa al terminar");

    /* se corta sin esperar, y no avisa después */
    for (int i = 0; i < 20; i++) {
        b = kv_busqueda_nueva(d, i % 2 ? "página" : "", 0, i * 50, aviso, NULL);
        if (i % 3 == 0) dormir();
        kv_busqueda_cerrar(b);
        int antes = atomic_load(&avisos);
        if (i % 5 == 0) dormir();
        COMPROBAR(antes == atomic_load(&avisos), "aviso tras cerrar");
    }
    /* dos a la vez, con alguien leyendo páginas y otro soltando memoria */
    b = kv_busqueda_nueva(d, "aguja", 0, 0, aviso, NULL);
    kv_busqueda *b2 = kv_busqueda_nueva(d, "PÁGINA 7", KV_BUSCAR_PALABRA, 399, NULL, NULL);
    for (int i = 0; i < 200; i++) {
        kv_texto_soltar(kv_doc_texto(d, i * 7 % PAGINAS));
        if (i % 50 == 0) kv_doc_soltar_memoria(d);
    }
    for (fin = false; !fin; dormir()) kv_busqueda_estado(b2, &total, NULL, &fin);
    COMPROBAR(total == 1, "«página 7», palabra entera: %d", total);
    kv_busqueda_cerrar(b);
    kv_busqueda_cerrar(b2);

    kv_doc_cerrar(d);
    free(pdf);
    for (int i = 0; i < PAGINAS * 2 + 3; i++) free(obj[i]);
    free(obj);
    return fallos != 0;
}
