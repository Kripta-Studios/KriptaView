/* SPDX-License-Identifier: AGPL-3.0-only */
/* Contraseñas: los cinco cifrados estándar, con la de usuario («clavé»), la de propietario («dueño») y una mala.
 * En aes_256_flujos el árbol de páginas también va cifrado, dentro de un flujo de objetos. */
#include <unistd.h>

#include "prueba.h"

static bool misma_copia(kv_doc *d, const char *ruta) {
    FILE *a = fopen(ruta, "rb"), *b = tmpfile();
    if (!a || !b) abort();
    bool igual = kv_doc_copiar(d, NULL, fileno(b)) == KV_OK;
    rewind(b);
    int c;
    while (igual && (c = getc(a)) != EOF) igual = c == getc(b);
    igual = igual && getc(b) == EOF && !ferror(a) && !ferror(b);
    fclose(a);
    fclose(b);
    return igual;
}

/* Cambios en un documento cifrado: quien no tenga la contraseña no los ve, y quien la tenga ve lo de antes y lo nuevo. */
static bool contiene(const uint8_t *p, size_t n, const char *s) {
    size_t m = strlen(s);
    for (size_t i = 0; i + m <= n; i++)
        if (memcmp(p + i, s, m) == 0) return true;
    return false;
}

/* Una copia de sus páginas pide las mismas contraseñas, y dentro no se ve nada. */
static void copiar_paginas(const char *ruta, const char *nombre, const char *clave) {
    char sale[300];
    snprintf(sale, sizeof(sale), "%s/kv_cifp_%d_%s.pdf", getenv("KV_PRUEBA_GUARDA") ? getenv("KV_PRUEBA_GUARDA") : "/tmp", (int)getpid(), nombre);
    kv_err e;
    kv_doc *d = kv_doc_abrir_clave(ruta, -1, clave, &e);
    if (!d) return;
    static const kv_copiada v[] = {{0, 0}, {0, 180}};
    COMPROBAR((e = kv_doc_copiar_paginas(d, v, 2, sale, -1)) == KV_OK, "%s, copiar páginas: %d", nombre, (int)e);
    kv_doc *g = kv_doc_abrir_como(d, sale, -1, &e);
    COMPROBAR(g && kv_doc_paginas(g) == 2, "%s: abrir la copia con la clave del original: %d", nombre, (int)e);
    kv_doc_cerrar(g);
    kv_doc_cerrar(d);
    for (int i = 0; i < 2; i++) {
        const char *con = !*clave ? clave : i ? "dueño" : "clavé";
        g = kv_doc_abrir_clave(sale, -1, con, &e);
        uint8_t px[4] = {0};
        kv_pintar q = {.pagina = 1, .ancho = 12, .alto = 8, .x = 5, .y = 4, .w = 1, .h = 1};
        COMPROBAR(g && kv_doc_pintar(g, &q, px, 4) == 0 && px[0] == 255 && px[1] == 0, "%s: la copia con «%s»: %d", nombre, con, (int)e);
        kv_doc_cerrar(g);
    }
    if (*clave) COMPROBAR(!kv_doc_abrir(sale, &e) && e == KV_E_CONTRASENA, "%s: la copia no pide la contraseña", nombre);
    static uint8_t p[65536];
    FILE *f = fopen(sale, "rb");
    size_t largo = f ? fread(p, 1, sizeof(p), f) : 0;
    if (f) fclose(f);
    COMPROBAR(largo > 300 && !contiene(p, largo, " rg") && !contiene(p, largo, "/MediaBox"), "%s: la copia deja algo a la vista", nombre);
    if (!getenv("KV_PRUEBA_GUARDA")) remove(sale);
}

static void cambiar(const char *ruta, const char *nombre, const char *clave, const char *campo) {
    char sale[2][300];
    kv_err e;
    for (int i = 0; i < 2; i++) snprintf(sale[i], sizeof(sale[i]), "%s/kv_cif_%d_%s_%d.pdf", getenv("KV_PRUEBA_GUARDA") ? getenv("KV_PRUEBA_GUARDA") : "/tmp", (int)getpid(), nombre, i);
    for (int vuelta = 0; vuelta < 2; vuelta++) { /* la segunda, sobre lo que escribió la primera */
        kv_doc *d = kv_doc_abrir_clave(vuelta ? sale[0] : ruta, -1, clave, &e);
        COMPROBAR(d, "%s, vuelta %d: %d", nombre, vuelta, (int)e);
        if (!d) return;
        COMPROBAR((e = kv_doc_guardable(d)) == KV_OK, "%s se puede guardar: %d", nombre, (int)e);
        static const kv_punto pts[] = {{2, 2}, {6, 6}};
        kv_nota_nueva a = {.clase = KV_NOTA_TRAZO, .puntos = pts, .n_puntos = 2, .texto = vuelta ? "ZZsegunda" : "ZZprimera", .color = 0xFFD400};
        kv_campo *c;
        int n = kv_doc_campos(d, 0, &c);
        kv_cambio v = {.id = n ? c[0].id : 0, .valor = vuelta ? "ZZotro" : "ZZvalor ñ"};
        COMPROBAR(n == (campo ? 1 : 0) && (!n || strcmp(c[0].valor, vuelta ? "ZZvalor ñ" : campo) == 0), "%s: %d campos, «%s»", nombre, n, n ? c[0].valor : "");
        kv_campos_liberar(c, n);
        e = kv_doc_guardar(d, &(kv_edicion){.campos = &v, .n_campos = n ? 1 : 0, .nuevas = &a, .n_nuevas = 1}, sale[vuelta], -1);
        COMPROBAR(e == KV_OK, "%s, guardar: %d", nombre, (int)e);
        if (e == KV_OK) { /* sin volver a dar la contraseña, y la clave sirve para otra vuelta más */
            kv_doc *g = kv_doc_abrir_como(d, sale[vuelta], -1, &e), *h = NULL;
            COMPROBAR(g, "%s: reabrir con la clave del original: %d", nombre, (int)e);
            if (g) h = kv_doc_abrir_como(g, sale[vuelta], -1, NULL);
            kv_nota *no;
            n = h ? kv_doc_notas(h, 0, &no) : 0;
            COMPROBAR(n == vuelta + 1, "%s: %d notas al reabrir", nombre, n);
            if (h) kv_notas_liberar(no, n);
            kv_doc_cerrar(g);
            kv_doc_cerrar(h);
        }
        kv_doc_cerrar(d);
        if (e != KV_OK) return;
    }
    static uint8_t p[65536];
    FILE *f = fopen(sale[1], "rb");
    size_t largo = f ? fread(p, 1, sizeof(p), f) : 0;
    if (f) fclose(f);
    COMPROBAR(largo > 1000 && largo < sizeof(p) && !contiene(p, largo, "ZZprimera") && !contiene(p, largo, "5A5A7072696D") && !contiene(p, largo, "ZZotro") &&
              !contiene(p, largo, "5A5A6F74726F"), "%s: lo nuevo queda a la vista", nombre);
    if (*clave) COMPROBAR(!kv_doc_abrir(sale[1], &e) && e == KV_E_CONTRASENA, "%s: deja de pedir la contraseña", nombre);
    kv_doc *d = kv_doc_abrir_clave(sale[1], -1, clave, &e);
    COMPROBAR(d, "%s, abrir lo guardado: %d", nombre, (int)e);
    if (!d) return;
    kv_nota *v;
    int n = kv_doc_notas(d, 0, &v);
    COMPROBAR(n == 2 && strcmp(v[0].texto, "ZZprimera") == 0 && strcmp(v[1].texto, "ZZsegunda") == 0, "%s: %d notas", nombre, n);
    kv_notas_liberar(v, n);
    kv_campo *c;
    n = kv_doc_campos(d, 0, &c);
    COMPROBAR(!campo || (n == 1 && strcmp(c[0].valor, "ZZotro") == 0), "%s: el campo", nombre);
    kv_campos_liberar(c, n);
    uint8_t px[4];
    kv_pintar q = {.ancho = 12, .alto = 8, .x = 11, .y = 7, .w = 1, .h = 1};
    if (!campo) COMPROBAR(kv_doc_pintar(d, &q, px, 4) == 0 && px[0] == 255 && px[1] == 0 && px[2] == 0, "%s: ya no se dibuja", nombre);
    kv_doc_cerrar(d);
    if (getenv("KV_PRUEBA_GUARDA")) return; /* para mirarlo con otro lector */
    remove(sale[0]);
    remove(sale[1]);
}

/* /StmF y /StrF en Identity y /EFF no: se lee sin contraseña, menos el adjunto. */
static void solo_adjuntos(const char *dir) {
    char ruta[1024];
    snprintf(ruta, sizeof(ruta), "%s/aes_256_adjunto.pdf", dir);
    for (int i = 0; i < 2; i++) {
        kv_err e;
        kv_doc *d = kv_doc_abrir_clave(ruta, -1, i ? "clavé" : NULL, &e);
        COMPROBAR(d, "solo los adjuntos, contraseña %d: %d", i, (int)e);
        if (!d) continue;
        const kv_texto *t = kv_doc_texto(d, 0);
        char *s = kv_texto_utf8(t, 0, kv_texto_n(t)), b[32] = "";
        COMPROBAR(strcmp(s, "Hola") == 0, "se lee «%s»", s);
        free(s);
        kv_texto_soltar(t);
        kv_adjunto *a;
        int n = kv_doc_adjuntos(d, -1, &a);
        COMPROBAR(n == 1 && strcmp(a[0].nombre, "nota.txt") == 0, "%d adjuntos", n);
        FILE *f = tmpfile();
        if (n) e = kv_doc_adjunto_guardar(d, a[0].id, fileno(f), 100, NULL);
        rewind(f);
        size_t k = fread(b, 1, sizeof(b) - 1, f);
        COMPROBAR(i ? e == KV_OK && strcmp(b, "secreto") == 0 : e == KV_E_CONTRASENA && k == 0, "contraseña %d: %d, «%s»", i, (int)e, b);
        fclose(f);
        kv_adjuntos_liberar(a, n);
        COMPROBAR(misma_copia(d, ruta), "la copia no conserva el original");
        kv_doc_cerrar(d);
    }
    kv_err e;
    COMPROBAR(!kv_doc_abrir_clave(ruta, -1, "otra", &e) && e == KV_E_CONTRASENA, "solo los adjuntos, con una mala: %d", (int)e);
}

int main(int argc, char **argv) {
    static const char *const nombres[] = {"rc4_40", "rc4_128", "aes_128", "aes_256_r5", "aes_256", "aes_256_flujos"};
    if (argc < 2) return 2;
    for (int i = 0; i < 6; i++) {
        char ruta[1024];
        kv_err e;
        snprintf(ruta, sizeof(ruta), "%s/%s.pdf", argv[1], nombres[i]);
        kv_doc *d = kv_doc_abrir(ruta, &e);
        COMPROBAR(!d && e == KV_E_CONTRASENA, "%s sin contraseña: %d", nombres[i], e);
        COMPROBAR(!kv_doc_abrir_clave(ruta, -1, "otra", &e) && e == KV_E_CONTRASENA, "%s con una mala: %d", nombres[i], e);
        static const char *const claves[] = {"clavé", "dueño"};
        for (int k = 0; k < 2; k++) {
            d = kv_doc_abrir_clave(ruta, -1, claves[k], &e);
            COMPROBAR(d && e == KV_OK, "%s con «%s»: %d", nombres[i], claves[k], e);
            if (!d) continue;
            COMPROBAR(misma_copia(d, ruta), "%s: la copia no conserva el original cifrado", nombres[i]);
            uint8_t px[12 * 8 * 4];
            kv_pintar p = {.ancho = 12, .alto = 8, .w = 12, .h = 8};
            COMPROBAR(kv_doc_paginas(d) == 1 && kv_doc_pintar(d, &p, px, 48) == 0 && px[0] == 255 && px[1] == 0 && px[2] == 0,
                      "%s con «%s»: la página no sale roja", nombres[i], claves[k]);
            kv_doc_cerrar(d);
            cambiar(ruta, nombres[i], claves[k], NULL);
            copiar_paginas(ruta, nombres[i], claves[k]);
        }
    }
    /* sin contraseña para abrir, solo la del propietario: los corrientes entre los formularios oficiales */
    static const char *const vacias[] = {"vacia_rc4_128", "vacia_aes_256_flujos"};
    for (int i = 0; i < 2; i++) {
        char ruta[1024];
        snprintf(ruta, sizeof(ruta), "%s/%s.pdf", argv[1], vacias[i]);
        cambiar(ruta, vacias[i], "", "Año");
    }
    solo_adjuntos(argv[1]);
    for (int i = 0; i < 6; i++) { /* la clave de otro no vale aunque la contraseña sea la misma */
        char uno[1024], otro[1024];
        kv_err e;
        snprintf(uno, sizeof(uno), "%s/%s.pdf", argv[1], nombres[i]);
        snprintf(otro, sizeof(otro), "%s/%s.pdf", argv[1], nombres[(i + 2) % 6]);
        kv_doc *d = kv_doc_abrir_clave(uno, -1, "clavé", NULL);
        COMPROBAR(!kv_doc_abrir_como(d, otro, -1, &e) && e == KV_E_CONTRASENA, "%s con la clave de %s: %d", otro, uno, (int)e);
        kv_doc_cerrar(d);
    }
    return fallos != 0;
}
