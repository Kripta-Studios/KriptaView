/* SPDX-License-Identifier: AGPL-3.0-only */
/* Contraseñas: los cinco cifrados estándar, con la de usuario («clavé»), la de propietario («dueño») y una mala.
 * En aes_256_flujos el árbol de páginas también va cifrado, dentro de un flujo de objetos. */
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
        if (d) { /* un motor que no sabe si va cifrado */
            kv_doc_cerrar(d);
            fprintf(stderr, "motor sin cifrado: prueba omitida\n");
            return 77;
        }
        COMPROBAR(e == KV_E_CONTRASENA || e == KV_E_FORMATO, "%s sin contraseña: %d", nombres[i], e);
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
        }
    }
    solo_adjuntos(argv[1]);
    return fallos != 0;
}
