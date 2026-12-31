/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las letras chinas, japonesas y coreanas que un PDF no lleva dentro. El motor conoce por su ruta las de casi todos los teléfonos; las demás
 * las dice Android, que desde la versión 10 da el fichero con el que dibujaría una letra en un idioma. */
#include <android/font.h>
#include <android/font_matcher.h>
#include <string.h>

#include "letras.h"

static int dar(int escritura, int estilo, uint32_t u, kv_letra *l) {
    static const char *const idioma[] = {"ja", "zh-Hans", "zh-Hant", "ko"}; /* en el orden de KV_LETRA_ */
    if (escritura < 0 || escritura > KV_LETRA_COREANA) return 0;
    const uint16_t s[2] = {(uint16_t)(u > 0xFFFF ? 0xD7C0 + (u >> 10) : u), (uint16_t)(0xDC00 + (u & 0x3FF))};
    AFontMatcher *m = AFontMatcher_create();
    AFontMatcher_setStyle(m, estilo & KV_LETRA_NEGRITA ? AFONT_WEIGHT_BOLD : AFONT_WEIGHT_NORMAL, false);
    AFontMatcher_setLocales(m, idioma[escritura]);
    uint32_t cuantas = 0;
    AFont *f = AFontMatcher_match(m, estilo & KV_LETRA_CON_SERIFA ? "serif" : "sans-serif", s, u > 0xFFFF ? 2 : 1, &cuantas);
    AFontMatcher_destroy(m);
    if (!f) return 0;
    const char *ruta = AFont_getFontFilePath(f);
    const size_t n = ruta ? strlen(ruta) : 0;
    const int cabe = n > 0 && n < sizeof(l->ruta); /* si ninguna tiene la letra, da otra cualquiera: el motor lo mira */
    if (cabe) memcpy(l->ruta, ruta, n + 1);
    l->cara = (int)AFont_getCollectionIndex(f);
    AFont_close(f);
    return cabe;
}

void letras_del_sistema(void) { kv_fuentes_pedir(dar); }
