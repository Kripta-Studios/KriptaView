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
    return fallos != 0;
}
