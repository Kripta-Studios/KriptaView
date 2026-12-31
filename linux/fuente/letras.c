/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las letras chinas, japonesas y coreanas que un PDF no lleva dentro, de las fuentes instaladas. El motor ya conoce las rutas de las más
 * corrientes; Fontconfig, que GTK ya usa, da las demás. */
#include "lector.h"
#include <fontconfig/fontconfig.h>
#include <string.h>

enum { ESCRITURAS = 4 };

/* Por escritura y estilo, todas las instaladas de más a menos parecida. No cambian mientras el programa está abierto. */
static struct { GMutex mu; FcFontSet *v[ESCRITURAS][4]; } orden;

static FcFontSet *ordenar(int escritura, int estilo) {
    static const char *const idioma[ESCRITURAS] = {"ja", "zh-cn", "zh-tw", "ko"}, *const sufijo[ESCRITURAS] = {"JP", "SC", "TC", "KR"};
    bool serifa = estilo & KV_LETRA_CON_SERIFA;
    FcPattern *p = FcPatternCreate();
    if (!p) return NULL;
    /* las cuatro Noto CJK tienen todas las letras, y solo el nombre dice con qué formas */
    char *noto = g_strdup_printf("Noto %s CJK %s", serifa ? "Serif" : "Sans", sufijo[escritura]);
    FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)noto);
    FcPatternAddString(p, FC_FAMILY, (const FcChar8 *)(serifa ? "serif" : "sans-serif"));
    g_free(noto);
    FcPatternAddString(p, FC_LANG, (const FcChar8 *)idioma[escritura]);
    FcPatternAddInteger(p, FC_WEIGHT, estilo & KV_LETRA_NEGRITA ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(p, FC_SLANT, FC_SLANT_ROMAN);
    FcPatternAddBool(p, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(NULL, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    FcResult r;
    FcFontSet *v = FcFontSort(NULL, p, FcFalse, NULL, &r);
    FcPatternDestroy(p);
    return v;
}

/* Solo las que lee el motor: ficheros TrueType y OpenType, sin comprimir. */
static bool sirve(FcPattern *f, uint32_t u, kv_letra *l) {
    FcCharSet *letras;
    FcChar8 *ruta, *formato, *envuelta;
    FcBool escalable;
    int cara = 0;
    if (FcPatternGetCharSet(f, FC_CHARSET, 0, &letras) != FcResultMatch || !FcCharSetHasChar(letras, u) ||
        FcPatternGetString(f, FC_FILE, 0, &ruta) != FcResultMatch ||
        FcPatternGetBool(f, FC_SCALABLE, 0, &escalable) != FcResultMatch || !escalable ||
        FcPatternGetString(f, FC_FONTFORMAT, 0, &formato) != FcResultMatch ||
        (strcmp((const char *)formato, "TrueType") && strcmp((const char *)formato, "CFF")) ||
        (FcPatternGetString(f, "fontwrapper", 0, &envuelta) == FcResultMatch && strcmp((const char *)envuelta, "SFNT"))) return false;
    FcPatternGetInteger(f, FC_INDEX, 0, &cara);
    l->cara = cara & 0xFFFF; /* arriba va la variante, si es variable */
    return g_strlcpy(l->ruta, (const char *)ruta, sizeof(l->ruta)) < sizeof(l->ruta);
}

static int dar(int escritura, int estilo, uint32_t u, kv_letra *l) {
    static const char *const idioma[ESCRITURAS] = {"ja", "zh-cn", "zh-tw", "ko"};
    if (escritura < 0 || escritura >= ESCRITURAS) return 0;
    int cual = (estilo & KV_LETRA_NEGRITA ? 1 : 0) + (estilo & KV_LETRA_CON_SERIFA ? 2 : 0);
    g_mutex_lock(&orden.mu);
    if (!orden.v[escritura][cual]) orden.v[escritura][cual] = ordenar(escritura, estilo);
    FcFontSet *v = orden.v[escritura][cual];
    bool hay = false;
    for (int vez = 0; vez < 2 && !hay; vez++) /* antes, las que son para ese idioma */
        for (int i = 0; v && i < v->nfont && !hay; i++) {
            FcLangSet *lenguas;
            bool suya = FcPatternGetLangSet(v->fonts[i], FC_LANG, 0, &lenguas) == FcResultMatch &&
                        FcLangSetHasLang(lenguas, (const FcChar8 *)idioma[escritura]) == FcLangEqual;
            hay = suya == !vez && sirve(v->fonts[i], u, l);
        }
    g_mutex_unlock(&orden.mu);
    return hay;
}

void letras_del_sistema(void) { kv_fuentes_pedir(dar); }
