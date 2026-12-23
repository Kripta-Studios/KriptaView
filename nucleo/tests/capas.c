/* SPDX-License-Identifier: AGPL-3.0-only */
/* Capas: la lista, el cambio en el dibujo, el texto y los enlaces, con varios hilos a la vez, y listas hostiles. */
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#include "kv_motor.h"
#include "prueba.h"

/* Página de 100 x 100: arriba a la izquierda, rojo (capa 5); arriba a la derecha, verde (capa 6, apagada); abajo a la
 * izquierda, un formulario azul con /OC (capa 7), y abajo a la derecha, negro si están 5 o 6 (un OCMD con /VE). */
static const char CONTENIDO[] =
    "<< /Length 292 >>\nstream\n"
    "/OC /A BDC 1 0 0 rg 0 50 50 50 re f BT /F1 10 Tf 5 55 Td (uno) Tj ET EMC "
    "/OC /B BDC 0 1 0 rg 50 50 50 50 re f BT /F1 10 Tf 55 55 Td (dos) Tj ET EMC "
    "/X Do /OC /M BDC 0 0 0 rg 50 0 50 50 re f EMC\nendstream";

static uint8_t *documento(size_t *n) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs [5 0 R 6 0 R 7 0 R 12 0 R 13 0 R 14 0 R] /D << /OFF [6 0 R 14 0 R]"
        " /Order [5 0 R [6 0 R 8 0 R] [(R\\363tulo) 7 0 R [12 0 R]] 15 0 R 99 0 R 6 0 R] /Locked [13 0 R 14 0 R]"
        " /RBGroups [[12 0 R 6 0 R] [6 0 R] [13 0 R 14 0 R 12 0 R]] >> >> >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents 4 0 R /Annots [10 0 R] /Resources << /Font << /F1 9 0 R >>"
        " /Properties << /A 5 0 R /B 6 0 R /M 8 0 R >> /XObject << /X 11 0 R >> >> >>",
        CONTENIDO,
        "<< /Type /OCG /Name (Rojo) >>",
        "<< /Type /OCG /Name <FEFF00D10061> >>",
        "<< /Type /OCG /Name (Azul\\nclaro) >>",
        "<< /Type /OCMD /VE [/Or 5 0 R 6 0 R] >>",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        "<< /Type /Annot /Subtype /Link /Rect [0 0 50 50] /OC 6 0 R /A << /S /URI /URI (https://example.com/) >> >>",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 50 50] /OC 7 0 R /Resources << /Properties << /B 6 0 R >> >> /Length 65 >>\nstream\n"
        "0 0 1 rg 0 0 50 50 re f /OC /B BDC 1 1 0 rg 0 0 50 50 re f EMC   \nendstream",
        "<< /Type /OCG >>",
        "<< /Type /OCG /Name (Fija) >>",
        "<< /Type /OCG /Name (Fija apagada) >>",
        "[15 0 R 5 0 R]", /* se contiene a sí misma */
    };
    return pdf_de(obj, sizeof(obj) / sizeof(*obj), n);
}

/* Los cuatro cuadrantes, una letra cada uno: r, g, b, n (negro), a (amarillo), - (blanco). */
static const char *colores(kv_doc *d, char s[5]) {
    static _Thread_local uint8_t px[40 * 40 * 4];
    kv_pintar p = {.ancho = 40, .alto = 40, .w = 40, .h = 40, .hilos = 1};
    COMPROBAR(kv_doc_pintar(d, &p, px, 160) == 0, "pintar");
    for (int i = 0; i < 4; i++) {
        const uint8_t *c = px + ((i & 2 ? 36 : 3) * 40 + (i & 1 ? 36 : 3)) * 4;
        int k = (c[0] > 128) | (c[1] > 128) << 1 | (c[2] > 128) << 2;
        s[i] = "nrgab..-"[k];
    }
    s[4] = 0;
    return s;
}

static bool dice(kv_doc *d, const char *que) {
    const kv_texto *t = kv_doc_texto(d, 0);
    char *s = kv_texto_utf8(t, 0, kv_texto_n(t));
    bool r = s && strstr(s, que) != NULL;
    free(s);
    kv_texto_soltar(t);
    return r;
}

/* Lo mismo, con la búsqueda del documento, que guarda las letras aparte. */
static int hallados(kv_doc *d, const char *que) {
    kv_busqueda *b = kv_busqueda_nueva(d, que, 0, 0, NULL, NULL);
    int n = -1;
    bool fin = false;
    for (int i = 0; b && !fin && i < 20000; i++) {
        kv_busqueda_estado(b, &n, NULL, &fin);
        if (!fin) nanosleep(&(struct timespec){0, 500000}, NULL);
    }
    kv_busqueda_cerrar(b);
    return fin ? n : -1;
}

static int enlaces(kv_doc *d) {
    kv_enlace *v;
    int n = kv_doc_enlaces(d, 0, &v);
    kv_enlaces_liberar(v, n);
    return n;
}

/* Las capas encendidas, con un número por capa: «5 7 ». */
static const char *encendidas(kv_doc *d, char s[64]) {
    kv_capa *v;
    int n = kv_doc_capas(d, &v);
    size_t k = 0;
    s[0] = 0;
    for (int i = 0; i < n; i++)
        if (v[i].encendida) k += (size_t)snprintf(s + k, 64 - k, "%d ", v[i].id);
    kv_capas_liberar(v, n);
    return s;
}

static void lista(kv_doc *d) {
    static const kv_capa bien[] = {
        {"Rojo", 0, 5, 0, true, false, false},        {"\xC3\x91" "a", 1, 6, 1, false, false, false},
        {"R\xC3\xB3tulo", 0, 0, 0, false, false, false}, {"Azul claro", 1, 7, 0, true, false, false},
        {"", 2, 12, 1, true, false, false},           {"Rojo", 0, 5, 0, true, false, false},
        {"\xC3\x91" "a", 0, 6, 1, false, false, false}, {"Fija", 0, 13, 2, true, true, true},
        {"Fija apagada", 0, 14, 2, false, true, true},
    };
    enum { N = sizeof(bien) / sizeof(*bien) };
    kv_capa *v;
    int n = kv_doc_capas(d, &v);
    COMPROBAR(n == N, "son %d", n);
    for (int i = 0; i < n && i < N; i++) {
        const kv_capa *a = &v[i], *b = &bien[i];
        COMPROBAR(!strcmp(a->nombre, b->nombre) && a->nivel == b->nivel && a->id == b->id && a->grupo == b->grupo &&
                      a->encendida == b->encendida && a->bloqueada == b->bloqueada && a->aparte == b->aparte,
                  "fila %d: %s, nivel %d, id %d, grupo %d, %d %d %d", i, a->nombre, a->nivel, a->id, a->grupo, a->encendida,
                  a->bloqueada, a->aparte);
    }
    kv_capas_liberar(v, n);
}

static void cambiar(kv_doc *d) {
    char s[64];
    COMPROBAR(!strcmp(colores(d, s), "r-bn"), "al abrir: %s", s);
    COMPROBAR(dice(d, "uno") && !dice(d, "dos") && enlaces(d) == 0, "texto y enlaces al abrir");
    COMPROBAR(hallados(d, "uno") == 1 && hallados(d, "dos") == 0, "búsqueda al abrir");
    COMPROBAR(kv_doc_version(d) == 0, "versión al abrir");
    lista(d);

    const kv_texto *antes = kv_doc_texto(d, 0);
    COMPROBAR(kv_doc_capa_poner(d, 5, true) == KV_OK && kv_doc_version(d) == 0, "ya estaba así");
    COMPROBAR(kv_doc_capa_poner(d, 5, false) == KV_OK && kv_doc_version(d) != 0, "apagar");
    COMPROBAR(kv_doc_texto_si_esta(d, 0) == NULL, "queda el texto de antes");
    COMPROBAR(kv_texto_n(antes) >= 3, "el que alguien tenga sigue valiendo");
    kv_texto_soltar(antes);
    COMPROBAR(!strcmp(colores(d, s), "--b-"), "sin la 5: %s", s);
    COMPROBAR(!dice(d, "uno") && !dice(d, "dos"), "texto sin la 5");

    /* la 6 y la 12 son del mismo grupo; y el formulario azul, que ya se dibujó, tiene dentro algo de la 6 */
    COMPROBAR(kv_doc_capa_poner(d, 6, true) == KV_OK, "encender la 6");
    COMPROBAR(!strcmp(encendidas(d, s), "6 7 6 13 "), "grupo de radio: %s", s);
    COMPROBAR(!strcmp(colores(d, s), "-gan"), "con la 6: %s", s);
    COMPROBAR(!dice(d, "uno") && dice(d, "dos") && enlaces(d) == 1, "texto y enlaces con la 6");
    COMPROBAR(hallados(d, "uno") == 0 && hallados(d, "dos") == 1, "búsqueda con la 6");
    kv_doc_soltar_memoria(d);
    COMPROBAR(!strcmp(colores(d, s), "-gan") && dice(d, "dos"), "tras soltar memoria: %s", s);
    COMPROBAR(kv_doc_capa_poner(d, 7, false) == KV_OK && !strcmp(colores(d, s), "-g-n"), "sin la 7: %s", s);

    unsigned v = kv_doc_version(d);
    COMPROBAR(kv_doc_capa_poner(d, 13, false) == KV_E_ARGUMENTO && kv_doc_capa_poner(d, 14, true) == KV_E_ARGUMENTO, "bloqueadas");
    COMPROBAR(kv_doc_capa_poner(d, 12, true) == KV_E_ARGUMENTO, "habría que apagar una bloqueada");
    COMPROBAR(!strcmp(encendidas(d, s), "6 6 13 "), "y no se queda a medias: %s", s);
    COMPROBAR(kv_doc_capa_poner(d, 0, true) == KV_E_ARGUMENTO && kv_doc_capa_poner(d, 3, true) == KV_E_ARGUMENTO, "lo que no es una capa");
    COMPROBAR(kv_doc_version(d) == v, "un error no cambia nada");
    kv_doc_capas_reponer(d);
    COMPROBAR(!strcmp(colores(d, s), "r-bn") && dice(d, "uno") && enlaces(d) == 0 && kv_doc_version(d) != v, "reponer: %s", s);
    v = kv_doc_version(d);
    kv_doc_capas_reponer(d);
    COMPROBAR(kv_doc_version(d) == v, "ya estaban así");
}

/* Con todas encendidas al abrir, el motor no tiene lista de apagadas ni memoria de lo visto. */
static void sin_apagadas(void) {
    const char *obj[] = {"<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs [5 0 R 6 0 R] /D << >> >> >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
                         "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Contents 4 0 R /Resources << /Properties << /A 5 0 R >> >> >>",
                         "<< /Length 50 >>\nstream\n/OC /A BDC 1 0 0 rg 0 0 100 100 re f EMC           \nendstream",
                         "<< /Type /OCG /Name (A) >>", "<< /Type /OCG /Name (B) >>"};
    size_t n;
    uint8_t *pdf = pdf_de(obj, 6, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
    char s[64];
    kv_capa *v;
    int k = kv_doc_capas(d, &v);
    COMPROBAR(k == 2 && !v[0].aparte && v[0].encendida, "sin /Order: %d", k);
    kv_capas_liberar(v, k);
    COMPROBAR(!strcmp(colores(d, s), "rrrr"), "%s", s);
    for (int i = 0; i < 3; i++) {
        COMPROBAR(kv_doc_capa_poner(d, 5, false) == KV_OK && !strcmp(colores(d, s), "----"), "%s", s);
        COMPROBAR(kv_doc_capa_poner(d, 5, true) == KV_OK && !strcmp(colores(d, s), "rrrr"), "%s", s);
    }
    kv_doc_cerrar(d);
    free(pdf);

    pdf = pdf_de((const char *[]){"<< /Type /Catalog /Pages 2 0 R >>", obj[1], "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 9 9] >>"}, 3, &n);
    d = kv_doc_abrir_memoria(pdf, n, NULL);
    COMPROBAR(kv_doc_capas(d, &v) == 0 && !v && kv_doc_capa_poner(d, 1, false) == KV_E_ARGUMENTO, "documento sin capas");
    kv_doc_cerrar(d);
    free(pdf);
}

/* ==================== Motor ajeno ==================== */

static int32_t m_abrir(const kv_motor_fuente *f, void **doc) { (void)f; *doc = (void *)CONTENIDO; return KV_ME_OK; }
static void m_cerrar(void *doc) { (void)doc; }
static int32_t m_paginas(void *doc) { (void)doc; return 1; }
static int32_t m_pagina(void *doc, int32_t i, kv_motor_pagina *p) {
    (void)doc, (void)i;
    p->ancho = p->alto = 100;
    memcpy(p->m, (double[6]){1, 0, 0, -1, 0, 100}, sizeof(p->m));
    return KV_ME_OK;
}
static int32_t m_dibujar(void *doc, const kv_motor_dibujo *q) {
    (void)doc;
    for (int y = 0; y < q->h; y++)
        for (int x = 0; x < q->w; x++) memcpy(q->px + (size_t)y * q->paso + x * 4, (uint8_t[4]){0, 255, 0, 255}, 4);
    return KV_ME_OK;
}

static void ajeno(kv_doc *d) {
    kv_motor m = {.abi = KV_MOTOR_ABI, .tam = sizeof(m), .nombre = "x", .version = "1", .licencia = "MIT", .capacidades = KV_MC_RECORTE,
                  .abrir = m_abrir, .cerrar = m_cerrar, .paginas = m_paginas, .pagina = m_pagina, .dibujar = m_dibujar};
    char s[64];
    COMPROBAR(kv_doc_acoplar_motor(d, &m, NULL) == KV_OK && !strcmp(colores(d, s), "gggg"), "acoplado: %s", s);
    COMPROBAR(kv_doc_capa_poner(d, 5, false) == KV_OK && !strcmp(colores(d, s), "--b-"), "con otras capas, KriptaPDF: %s", s);
    kv_doc_capas_reponer(d);
    COMPROBAR(!strcmp(colores(d, s), "gggg"), "y al reponerlas, el ajeno: %s", s);
    kv_doc_acoplar_motor(d, NULL, NULL);
}

/* ==================== Varios hilos ==================== */

static kv_doc *doc;
static atomic_bool parar;
static atomic_int malas;

static void *usar(void *arg) {
    int que = *(const int *)arg;
    while (!atomic_load(&parar)) {
        char s[5];
        if (que < 2) { /* siempre uno de los dos estados, nunca una mezcla */
            colores(doc, s);
            if (strcmp(s, "r-bn") && strcmp(s, "--b-")) atomic_fetch_add(&malas, 1);
        } else if (que == 2) {
            (void)dice(doc, "uno");
            (void)enlaces(doc);
            (void)hallados(doc, "uno");
        } else {
            kv_doc_soltar_memoria(doc);
            nanosleep(&(struct timespec){0, 300000}, NULL);
        }
    }
    return NULL;
}

static void hilos(const uint8_t *pdf, size_t n) {
    doc = kv_doc_abrir_memoria(pdf, n, NULL);
    pthread_t h[4];
    int que[4] = {0, 1, 2, 3};
    char s[64];
    for (int i = 0; i < 4; i++) pthread_create(&h[i], NULL, usar, &que[i]);
    for (int i = 0; i < 200; i++) {
        bool si = i % 2;
        COMPROBAR(kv_doc_capa_poner(doc, 5, si) == KV_OK, "poner");
        if (i % 10 < 2) COMPROBAR(!strcmp(colores(doc, s), si ? "r-bn" : "--b-") && dice(doc, "uno") == si && hallados(doc, "uno") == si, "vuelta %d: %s", i, s);
    }
    atomic_store(&parar, true);
    for (int i = 0; i < 4; i++) pthread_join(h[i], NULL);
    COMPROBAR(atomic_load(&malas) == 0, "%d dibujos con capas mezcladas", atomic_load(&malas));
    COMPROBAR(!strcmp(colores(doc, s), "r-bn") && dice(doc, "uno"), "al final: %s", s);
    kv_doc_cerrar(doc);
}

/* ==================== Hostiles ==================== */

static void abuso(void) {
    enum { N = 60000, HONDO = 3000 };
    char *orden = malloc(N * 8 + HONDO * 2 + 64), *radio = malloc(N * 8 + 64), *cat = malloc(512), *nombre = malloc(5100);
    size_t k = 0, r = 0;
    orden[k++] = '[';
    for (int i = 0; i < 200; i++) k += (size_t)sprintf(orden + k, "[");
    for (int i = 0; i < 200; i++) k += (size_t)sprintf(orden + k, "]");
    for (int i = 0; i < N; i++) k += (size_t)sprintf(orden + k, "7 0 R ");
    orden[k++] = ']';
    orden[k] = 0;
    radio[r++] = '[';
    for (int i = 0; i < N; i++) r += (size_t)sprintf(radio + r, "%s ", i % 2 ? "8 0 R" : "7 0 R");
    radio[r++] = ']';
    radio[r] = 0;
    memset(nombre, 'x', 5000);
    memcpy(nombre, "<< /Type /OCG /Name (", 21);
    strcpy(nombre + 5000, ") >>");
    sprintf(cat, "<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs 6 0 R /D << /OFF 6 0 R /Order 4 0 R /RBGroups 5 0 R >> >> >>");
    /* /RBGroups [6 0 R 6 0 R ...], cada uno con N miembros */
    char *grupos = malloc(N * 8 + 64);
    size_t g = 0;
    grupos[g++] = '[';
    for (int i = 0; i < N; i++) g += (size_t)sprintf(grupos + g, "6 0 R ");
    strcpy(grupos + g, "]");
    const char *obj[] = {cat, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>", "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] >>",
                         orden, grupos, radio, nombre, "<< /Type /OCG /Name (y) >>"};
    size_t n;
    uint8_t *pdf = pdf_de(obj, 8, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
    kv_capa *v;
    int m = kv_doc_capas(d, &v);
    COMPROBAR(m > 0 && m <= 1 << 14 && strlen(v[0].nombre) < 5000, "abuso: %d", m);
    kv_capas_liberar(v, m);
    COMPROBAR(kv_doc_capa_poner(d, 7, true) == KV_OK && kv_doc_capa_poner(d, 8, true) == KV_OK, "encender");
    char s[5];
    colores(d, s);
    m = kv_doc_capas(d, &v);
    COMPROBAR(m > 0 && !v[0].encendida, "la 8 apaga la 7");
    kv_capas_liberar(v, m);
    kv_doc_cerrar(d);
    free(pdf);
    free(orden);
    free(radio);
    free(cat);
    free(nombre);
    free(grupos);
}

int main(void) {
    size_t n;
    uint8_t *pdf = documento(&n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
    COMPROBAR(d, "abrir");
    if (!d) return 1;
    cambiar(d);
    ajeno(d);
    kv_doc_cerrar(d);
    sin_apagadas();
    hilos(pdf, n);
    abuso();
    free(pdf);
    return fallos != 0;
}
