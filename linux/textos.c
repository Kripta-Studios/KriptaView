/* SPDX-License-Identifier: AGPL-3.0-only */
/* La interfaz se escribe en español. Con el escritorio en otro idioma sale en inglés, como en el teléfono. Una tabla propia
 * evita llevar ficheros de idioma con el programa. */
#include "lector.h"
#include <locale.h>
#include <string.h>

static const char *const ingles[][2] = {
#include "textos.inc"
};

static GHashTable *tabla;

const char *traducir(const char *es) {
    static gsize listo;
    if (g_once_init_enter(&listo)) {
        const char *idioma = g_getenv("KV_IDIOMA");
        if (!idioma || !*idioma) idioma = g_get_language_names()[0];
        /* «C» no es un idioma elegido por nadie: se queda en el de origen. */
        if (!g_str_has_prefix(idioma, "es") && strcmp(idioma, "C") && strcmp(idioma, "POSIX")) {
            tabla = g_hash_table_new(g_str_hash, g_str_equal);
            for (guint i = 0; i < G_N_ELEMENTS(ingles); i++)
                g_hash_table_insert(tabla, (char *)(uintptr_t)ingles[i][0], (char *)(uintptr_t)ingles[i][1]);
        }
        g_once_init_leave(&listo, 1);
    }
    const char *en = tabla && es ? g_hash_table_lookup(tabla, es) : NULL;
    return en ? en : es;
}
