/* SPDX-License-Identifier: AGPL-3.0-only */
/* Búsqueda: en una página (acentos, mayúsculas, ligaduras, saltos de línea) y en todo el documento, en su hilo. */
#include <stdatomic.h>

#include "esperar.h"
#include "prueba.h"

enum { PAGINAS = 400 };

static atomic_int avisos;
static void aviso(void *ctx) {
    (void)ctx;
    atomic_fetch_add(&avisos, 1);
}

/* Uno por búsqueda: si llega cuando ya se ha cerrado, está mal. */
static atomic_int tardios;
static void aviso_abierta(void *ctx) {
    if (!atomic_load((atomic_bool *)ctx)) atomic_fetch_add(&tardios, 1);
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

static kv_hallazgo orden[400]; /* todos los de «aguja», por orden */
static int n_orden;
static atomic_int seguros, sin_saber, paradas; /* se mira desde los dos hilos */
static kv_busqueda *_Atomic en_curso;

/* Lo mismo que kv_busqueda_cercano, a mano: página a página desde el sitio. `vista`: páginas recorridas desde `primera`. */
static kv_cerca a_mano(int primera, int vistas, int pagina, int car, int sentido, int *cual) {
    for (int k = 0; k <= PAGINAS; k++) {
        int p = ((sentido < 0 ? pagina - k : pagina + k) % PAGINAS + PAGINAS) % PAGINAS;
        bool vista = (p - primera + PAGINAS) % PAGINAS < vistas;
        if (!vista && !(sentido < 0 && k == 0 && car <= 0)) return KV_CERCA_SIN_SABER;
        for (int j = 0; j < n_orden; j++) {
            int i = sentido < 0 ? n_orden - 1 - j : j;
            if (orden[i].pagina != p) continue;
            bool antes = orden[i].desde < car;
            if ((k == 0 && antes != (sentido < 0)) || (k == PAGINAS && antes == (sentido < 0))) continue;
            *cual = i;
            return KV_CERCA_SEGURO;
        }
    }
    return KV_CERCA_NO_HAY;
}

static void cerca_(kv_busqueda *b, int primera, int vistas, int pagina, int car, int sentido) {
    kv_hallazgo h;
    int numero, total, cual = -1;
    kv_cerca c = kv_busqueda_cercano(b, pagina, car, sentido, &h, &numero, &total);
    COMPROBAR(numero < total && (numero >= 0) == (h.pagina >= 0), "número %d de %d", numero, total);
    seguros += c == KV_CERCA_SEGURO;
    sin_saber += c == KV_CERCA_SIN_SABER;
    if (vistas >= 0) { /* la búsqueda está parada: se sabe qué tiene que salir */
        kv_cerca e = a_mano(primera, vistas, pagina, car, sentido, &cual);
        int delante = 0; /* los ya vistos que van antes que él */
        for (int i = 0; i < cual; i++) delante += (orden[i].pagina - primera + PAGINAS) % PAGINAS < vistas;
        COMPROBAR(c == e && (e != KV_CERCA_SEGURO || (memcmp(&h, &orden[cual], sizeof(h)) == 0 && numero == delante)),
                  "desde %d, vistas %d: (%d, %d) %+d da %d y no %d", primera, vistas, pagina, car, sentido, (int)c, (int)e);
    } else if (c == KV_CERCA_SEGURO) { /* en marcha: si dice que es seguro, tiene que ser el definitivo */
        (void)a_mano(0, PAGINAS, pagina, car, sentido, &cual);
        COMPROBAR(cual >= 0 && memcmp(&h, &orden[cual], sizeof(h)) == 0, "en marcha: (%d, %d) %+d da la página %d", pagina, car, sentido, h.pagina);
    }
}

/* El aviso llega desde el hilo de búsqueda, que entretanto no avanza. */
static void parar_y_mirar(void *ctx) {
    kv_busqueda *b;
    ESPERAR((b = en_curso) != NULL); /* kv_busqueda_nueva puede no haber vuelto todavía */
    int vistas;
    kv_busqueda_estado(b, NULL, &vistas, NULL);
    paradas++;
    static const int cars[] = {0, 1, 15, 16, 24, 1000};
    for (int p = 0; p < PAGINAS; p += p % 10 == 1 ? 8 : 1) /* alrededor de las que tienen «aguja» */
        for (int k = 0; k < 12; k++) cerca_(b, *(int *)ctx, vistas, p, cars[k / 2], k % 2 ? 1 : -1);
}

static void cercanos(kv_doc *d) {
    for (int p = 0; p < PAGINAS; p++) {
        const kv_texto *t = kv_doc_texto(d, p);
        n_orden += kv_texto_buscar(t, p, "aguja", 0, orden + n_orden, 400 - n_orden);
        kv_texto_soltar(t);
    }
    int primeras[] = {0, 5, 205, 210, 211, PAGINAS - 1};
    for (int k = 0; k < 6 * 4; k += SALTO) {
        if (k % 2 == 0) kv_doc_soltar_memoria(d);
        en_curso = NULL;
        int *primera = &primeras[k % 6];
        bool fin = false;
        kv_busqueda *b = kv_busqueda_nueva(d, "aguja", 0, *primera, k < 12 ? parar_y_mirar : NULL, primera);
        en_curso = b;
        for (unsigned x = (unsigned)k; !fin;) { /* a la vez, desde aquí, con la búsqueda en marcha */
            for (int j = 0; j < 50; j++) {
                x = x * 1103515245u + 12345u;
                cerca_(b, *primera, -1, (int)(x >> 16) % PAGINAS, (int)(x >> 8 & 31), x >> 30 & 1 ? 1 : -1);
            }
            kv_busqueda_estado(b, NULL, NULL, &fin);
        }
        int numero, total;
        kv_hallazgo h = orden[0];
        for (int j = 1; j <= n_orden; j++) { /* de uno en uno, hasta dar la vuelta */
            kv_cerca c = kv_busqueda_cercano(b, h.pagina, h.desde + 1, 1, &h, &numero, &total);
            COMPROBAR(c == KV_CERCA_SEGURO && numero == j % n_orden && total == n_orden, "siguiente: %d de %d", numero, total);
        }
        for (int j = n_orden - 1; j >= 0; j--) {
            kv_cerca c = kv_busqueda_cercano(b, h.pagina, h.desde, -1, &h, &numero, NULL);
            COMPROBAR(c == KV_CERCA_SEGURO && numero == j, "anterior: %d y no %d", numero, j);
        }
        kv_busqueda_cerrar(b);
    }
    COMPROBAR(paradas > 0 && seguros > 0 && sin_saber > 0, "paradas %d, seguros %d, sin saber %d", paradas, seguros, sin_saber);
    kv_busqueda *b = kv_busqueda_nueva(d, "no está", 0, 7, NULL, NULL);
    kv_hallazgo h;
    int numero, total;
    kv_cerca c;
    ESPERAR((c = kv_busqueda_cercano(b, 3, 0, 1, &h, &numero, &total)) != KV_CERCA_SIN_SABER);
    COMPROBAR(c == KV_CERCA_NO_HAY && h.pagina == -1 && numero == -1 && total == 0, "no hay ninguno");
    kv_busqueda_cerrar(b);
    COMPROBAR(kv_busqueda_cercano(NULL, 0, 0, 1, &h, &numero, &total) == KV_CERCA_NO_HAY && total == 0, "sin búsqueda");
}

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
    BUSCA("s", KV_BUSCAR_MAYUSCULAS, 2, NULL);                    /* «Straße» tiene una, no dos */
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
    for (int antes = -1; !fin; antes = vistas) { /* cada vez que avanza */
        ESPERAR((kv_busqueda_estado(b, &total, &vistas, &fin), fin || vistas > antes));
        int m = kv_busqueda_leer(b, 0, h, 200);
        for (int j = 1; j < m; j++)
            COMPROBAR(h[j - 1].pagina < h[j].pagina || (h[j - 1].pagina == h[j].pagina && h[j - 1].desde < h[j].desde), "desorden en %d", j);
        /* Al dar la vuelta se añaden páginas por delante de la 210. Una
         * página se publica entera, con ambos «aguja» o ninguno todavía. */
        for (int p = 10; p < PAGINAS; p += 10) {
            int r = kv_busqueda_pagina(b, p, h, 3);
            COMPROBAR((!r && !fin) || (r == 2 && h[0].pagina == p && h[1].pagina == p && h[0].desde < h[1].desde),
                      "hallazgos de la página %d en curso: %d", p, r);
        }
    }
    COMPROBAR(vistas == PAGINAS && total == 2 * (PAGINAS / 10 - 1), "vistas %d, hallazgos %d", vistas, total);
    int m = kv_busqueda_leer(b, 5, h, 4);
    COMPROBAR(m == 4 && h[0].pagina == 30 && h[1].pagina == 40, "desde el quinto: %d, página %d", m, h[0].pagina);
    COMPROBAR(kv_busqueda_leer(b, total, h, 4) == 0, "tras el último");
    COMPROBAR(kv_busqueda_pagina(b, 210, h, 1) == 1 && h[0].pagina == 210, "tope en una página");
    COMPROBAR(!kv_busqueda_pagina(b, 211, h, 2) && !kv_busqueda_pagina(b, -1, h, 2) &&
              !kv_busqueda_pagina(b, PAGINAS, h, 2), "página sin resultados o fuera del documento");
    COMPROBAR(!kv_busqueda_pagina(NULL, 210, h, 1) && !kv_busqueda_pagina(b, 210, NULL, 1) &&
              !kv_busqueda_pagina(b, 210, h, 0), "lectura sin búsqueda o sin destino");
    kv_busqueda_cerrar(b);
    COMPROBAR(atomic_load(&avisos) >= 1, "avisa al terminar");

    /* la segunda búsqueda sale de la copia compacta, y la tercera, otra vez del PDF: lo mismo que página a página */
    static const char *const varias[] = {"a", "n", "página 3", "información", "ex-alumno", "zzz"};
    for (int j = 0; j < 6 * 4; j += SALTO) {
        unsigned op = (unsigned)(j / 6 * 2);
        static kv_hallazgo uno[4000], todos[4000];
        int suma = 0;
        for (int p = 0; p < PAGINAS; p++) {
            t = kv_doc_texto(d, p);
            suma += kv_texto_buscar(t, p, varias[j % 6], op, uno + suma, 4000 - suma);
            kv_texto_soltar(t);
        }
        for (int vez = 0; vez < 3; vez++) {
            if (vez != 1) kv_doc_soltar_memoria(d);
            b = kv_busqueda_nueva(d, varias[j % 6], op, j * 17, NULL, NULL);
            ESPERAR((kv_busqueda_estado(b, &total, NULL, &fin), fin));
            m = kv_busqueda_leer(b, 0, todos, 4000);
            COMPROBAR(m == suma && memcmp(uno, todos, (size_t)m * sizeof(*uno)) == 0, "«%s», opciones %u, vez %d: %d y no %d", varias[j % 6], op, vez, m, suma);
            int leidos = 0;
            for (int p = 0; p < PAGINAS; p++)
                leidos += kv_busqueda_pagina(b, p, todos + leidos, 4000 - leidos);
            COMPROBAR(leidos == suma && memcmp(uno, todos, (size_t)leidos * sizeof(*uno)) == 0,
                      "por página: «%s», opciones %u, vez %d: %d y no %d", varias[j % 6], op, vez, leidos, suma);
            kv_busqueda_cerrar(b);
        }
        b = kv_busqueda_por_trozos(d, varias[j % 6], op, j * 17);
        kv_busqueda_estado(b, &total, &vistas, &fin);
        COMPROBAR(!total && !vistas && !fin, "por trozos, avanza sola: %d hallazgos, %d páginas", total, vistas);
        int trozos = 1;
        while (kv_busqueda_seguir(b, 0)) trozos++;
        kv_busqueda_estado(b, NULL, &vistas, &fin);
        m = kv_busqueda_leer(b, 0, todos, 4000);
        COMPROBAR(fin && vistas == PAGINAS && trozos >= PAGINAS && !kv_busqueda_seguir(b, 0), "por trozos: %d, %d páginas", trozos, vistas);
        COMPROBAR(m == suma && memcmp(uno, todos, (size_t)m * sizeof(*uno)) == 0, "por trozos: «%s», opciones %u: %d y no %d", varias[j % 6], op, m, suma);
        kv_busqueda_cerrar(b);
    }

    cercanos(d);

    /* se corta sin esperar, y no avisa después */
    atomic_bool abiertas[20];
    for (int i = 0; i < 20; i++) {
        atomic_init(&abiertas[i], true);
        b = kv_busqueda_nueva(d, i % 2 ? "página" : "", 0, i * 50, aviso_abierta, &abiertas[i]);
        if (i % 3 == 0) ESPERAR((kv_busqueda_estado(b, NULL, &vistas, &fin), fin || vistas > i));
        kv_busqueda_cerrar(b);
        atomic_store(&abiertas[i], false);
    }
    /* dos a la vez, con alguien leyendo páginas y otro soltando memoria */
    b = kv_busqueda_nueva(d, "aguja", 0, 0, aviso, NULL);
    kv_busqueda *b2 = kv_busqueda_nueva(d, "PÁGINA 7", KV_BUSCAR_PALABRA, 399, NULL, NULL);
    for (int i = 0; i < 200; i++) {
        kv_texto_soltar(kv_doc_texto(d, i * 7 % PAGINAS));
        if (i % 50 == 0) kv_doc_soltar_memoria(d);
    }
    ESPERAR((kv_busqueda_estado(b2, &total, NULL, &fin), fin));
    COMPROBAR(total == 1, "«página 7», palabra entera: %d", total);
    kv_busqueda_cerrar(b);
    kv_busqueda_cerrar(b2);
    COMPROBAR(atomic_load(&tardios) == 0, "%d avisos tras cerrar", atomic_load(&tardios));

    kv_doc_cerrar(d);
    free(pdf);
    for (int i = 0; i < PAGINAS * 2 + 3; i++) free(obj[i]);
    free(obj);
    return fallos != 0;
}
