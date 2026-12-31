// SPDX-License-Identifier: AGPL-3.0-only
// El motor lee él mismo las fuentes de macOS que conoce por su ruta. Lo que no encuentre ahí, y todo en iOS, se le da con los contornos que
// da CoreText: las de iOS están en otro sitio en cada versión, y PingFang ya no lleva contornos que se puedan leer del fichero.
#include "KVLetras.h"

#include <CoreText/CoreText.h>
#include <pthread.h>
#include <string.h>

#include "kv.h"

enum { ESCRITURAS = 4, FUENTES = 32 };

// Por escritura, el orden de KV_LETRA_…: palo seco, palo seco negrita, con serifa y con serifa negrita. Las que no estén, la que diga el sistema.
static const char *const NOMBRES[ESCRITURAS][4] = {
    {"HiraginoSans-W3", "HiraginoSans-W6", "HiraMinProN-W3", "HiraMinProN-W6"},
    {"PingFangSC-Regular", "PingFangSC-Semibold", "STSongti-SC-Regular", "STSongti-SC-Bold"},
    {"PingFangTC-Regular", "PingFangTC-Semibold", "STSongti-TC-Regular", "STSongti-TC-Bold"},
    {"AppleSDGothicNeo-Regular", "AppleSDGothicNeo-Bold", "AppleMyungjo", "AppleMyungjo"},
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct { CTFontRef f; char nombre[256]; } abiertas[FUENTES];   // con `mu`; no se sueltan: son las pocas que use el sistema
static CTFontRef suya[ESCRITURAS][4];
static bool mirada[ESCRITURAS][4];

static bool nombre_de(CTFontRef f, char *s, size_t n) {
    CFStringRef t = CTFontCopyPostScriptName(f);
    const bool bien = t && CFStringGetCString(t, s, (CFIndex)n, kCFStringEncodingUTF8);
    if (t) CFRelease(t);
    return bien;
}

static CGGlyph glifo(CTFontRef f, uint32_t u) {
    UniChar c[2] = {(UniChar)u, 0};
    CGGlyph g[2] = {0, 0};
    if (u > 0xFFFF) {
        c[0] = (UniChar)(0xD7C0 + (u >> 10));
        c[1] = (UniChar)(0xDC00 + (u & 0x3FF));
    }
    return CTFontGetGlyphsForCharacters(f, c, g, u > 0xFFFF ? 2 : 1) ? g[0] : 0;
}

/// La que tiene ese nombre, o NULL: CoreText, si no está, da otra cualquiera.
static CTFontRef llamada(const char *nombre) {
    CFStringRef s = CFStringCreateWithCString(NULL, nombre, kCFStringEncodingUTF8);
    CTFontRef f = s ? CTFontCreateWithName(s, 1000, NULL) : NULL;
    if (s) CFRelease(s);
    char ese[256];
    if (f && nombre_de(f, ese, sizeof(ese)) && strcmp(ese, nombre) == 0) return f;
    if (f) CFRelease(f);
    return NULL;
}

/// Con `mu`. La abierta con ese nombre; si no lo está y se da `f`, se guarda y se queda con ella.
static CTFontRef abierta(const char *nombre, CTFontRef f) {
    for (int i = 0; i < FUENTES; i++) {
        if (abiertas[i].f && strcmp(abiertas[i].nombre, nombre) == 0) {
            if (f && f != abiertas[i].f) CFRelease(f);
            return abiertas[i].f;
        }
        if (abiertas[i].f || !f) continue;
        abiertas[i].f = f;
        strlcpy(abiertas[i].nombre, nombre, sizeof(abiertas[i].nombre));
        return f;
    }
    if (f) CFRelease(f);
    return NULL;
}

/// La que usaría el sistema para esa letra en ese idioma.
static CTFontRef la_del_sistema(int escritura, int estilo, uint32_t u) {
    static const char *const idioma[ESCRITURAS] = {"ja", "zh-Hans", "zh-Hant", "ko"};
    const UniChar c[2] = {u > 0xFFFF ? (UniChar)(0xD7C0 + (u >> 10)) : (UniChar)u, (UniChar)(0xDC00 + (u & 0x3FF))};
    CFStringRef s = CFStringCreateWithCharacters(NULL, c, u > 0xFFFF ? 2 : 1), i = CFStringCreateWithCString(NULL, idioma[escritura], kCFStringEncodingUTF8);
    CTFontRef base = CTFontCreateUIFontForLanguage(estilo & KV_LETRA_NEGRITA ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem, 1000, i);
    CTFontRef f = base && s ? CTFontCreateForString(base, s, CFRangeMake(0, CFStringGetLength(s))) : NULL;
    if (base) CFRelease(base);
    if (s) CFRelease(s);
    if (i) CFRelease(i);
    char nombre[256];
    if (f && (!glifo(f, u) || !nombre_de(f, nombre, sizeof(nombre)) || strcmp(nombre, "LastResort") == 0)) {
        CFRelease(f);
        f = NULL;
    }
    return f;
}

typedef struct { kv_pluma *p; CGPoint aqui, de; bool abierto; } mano;
static void empezar(mano *m) {   // después de cerrar un contorno se puede seguir sin mover
    if (!m->abierto) kv_pluma_mover(m->p, m->aqui.x, m->aqui.y);
    m->abierto = true;
}
static void trazo(void *ctx, const CGPathElement *e) {
    mano *m = ctx;
    const CGPoint *q = e->points, a = m->aqui;
    switch (e->type) {
    case kCGPathElementMoveToPoint:
        m->de = m->aqui = q[0];
        m->abierto = false;
        break;
    case kCGPathElementAddLineToPoint:
        empezar(m);
        kv_pluma_linea(m->p, q[0].x, q[0].y);
        m->aqui = q[0];
        break;
    case kCGPathElementAddQuadCurveToPoint:
        empezar(m);
        kv_pluma_curva(m->p, a.x + (q[0].x - a.x) * 2 / 3, a.y + (q[0].y - a.y) * 2 / 3, q[1].x + (q[0].x - q[1].x) * 2 / 3, q[1].y + (q[0].y - q[1].y) * 2 / 3, q[1].x, q[1].y);
        m->aqui = q[1];
        break;
    case kCGPathElementAddCurveToPoint:
        empezar(m);
        kv_pluma_curva(m->p, q[0].x, q[0].y, q[1].x, q[1].y, q[2].x, q[2].y);
        m->aqui = q[2];
        break;
    case kCGPathElementCloseSubpath:
        m->aqui = m->de;
        m->abierto = false;
        break;
    }
}
static void dibujar(kv_pluma *p, CTFontRef f, uint32_t u, CGGlyph g, bool vertical) {
    CGPathRef t = CTFontCreatePathForGlyph(f, g, NULL);
    kv_pluma_letra(p, u, CTFontGetAdvancesForGlyphs(f, kCTFontOrientationHorizontal, &g, NULL, 1), vertical);
    mano m = {.p = p};
    if (t) CGPathApply(t, &m, trazo);
    if (t) CGPathRelease(t);
}

/// La forma para escribir en vertical, que CoreText solo da al componer un renglón; el mismo glifo, si no hay otra.
static CGGlyph vertical_de(CTFontRef f, uint32_t u, CGGlyph g) {
    // solo la tienen los signos, los silabarios (las letras pequeñas) y las de anchura completa
    if (!((u >= 0x2010 && u < 0x2600) || (u >= 0x3000 && u < 0x3100) || (u >= 0x31F0 && u < 0x3400) || u >= 0xFE00) || u > 0xFFFF) return g;
    const UniChar c = (UniChar)u;
    CFStringRef s = CFStringCreateWithCharacters(NULL, &c, 1);
    const void *k[] = {kCTFontAttributeName, kCTVerticalFormsAttributeName}, *v[] = {f, kCFBooleanTrue};
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef a = s && d ? CFAttributedStringCreate(NULL, s, d) : NULL;
    CTLineRef l = a ? CTLineCreateWithAttributedString(a) : NULL;
    CFArrayRef r = l ? CTLineGetGlyphRuns(l) : NULL;
    if (r && CFArrayGetCount(r) == 1) {
        CTRunRef uno = CFArrayGetValueAtIndex(r, 0);
        CTFontRef con = CFDictionaryGetValue(CTRunGetAttributes(uno), kCTFontAttributeName);
        CGGlyph otro = 0;
        char suyo[256], este[256];   // la del renglón es otra variante, para vertical, de la misma fuente
        if (CTRunGetGlyphCount(uno) == 1 && con && nombre_de(con, suyo, sizeof(suyo)) && nombre_de(f, este, sizeof(este)) && strcmp(suyo, este) == 0)
            CTRunGetGlyphs(uno, CFRangeMake(0, 1), &otro);
        if (otro) g = otro;
    }
    if (l) CFRelease(l);
    if (a) CFRelease(a);
    if (d) CFRelease(d);
    if (s) CFRelease(s);
    return g;
}

static void trazar(kv_pluma *p, const kv_letra *l, uint32_t desde, uint32_t hasta) {
    pthread_mutex_lock(&mu);
    CTFontRef f = abierta(l->ruta, NULL);
    pthread_mutex_unlock(&mu);
    for (uint32_t u = desde; f && u < hasta; u++) {
        const CGGlyph g = u >= 0xD800 && u < 0xE000 ? 0 : glifo(f, u);
        if (!g) continue;
        dibujar(p, f, u, g, false);
        const CGGlyph w = vertical_de(f, u, g);
        if (w != g) dibujar(p, f, u, w, true);
    }
}

static int dar(int escritura, int estilo, uint32_t u, kv_letra *l) {
    if (escritura < 0 || escritura >= ESCRITURAS) return 0;
    const int cual = (estilo & KV_LETRA_CON_SERIFA ? 2 : 0) + (estilo & KV_LETRA_NEGRITA ? 1 : 0);
    pthread_mutex_lock(&mu);
    CTFontRef f = NULL;
    for (int vez = 0; vez < 2 && !f; vez++) {   // la suya y, si no la tiene, la de palo seco
        const int c = vez ? cual & 1 : cual;
        if (!mirada[escritura][c]) {
            const char *n = NOMBRES[escritura][c];
            CTFontRef una = llamada(n);
            suya[escritura][c] = una ? abierta(n, una) : NULL;
            mirada[escritura][c] = true;
        }
        if (suya[escritura][c] && glifo(suya[escritura][c], u)) f = suya[escritura][c];
    }
    if (!f && (f = la_del_sistema(escritura, estilo, u))) {
        char nombre[256];
        f = nombre_de(f, nombre, sizeof(nombre)) ? abierta(nombre, f) : NULL;
    }
    const bool bien = f && nombre_de(f, l->ruta, sizeof(l->ruta));
    pthread_mutex_unlock(&mu);
    l->trazar = trazar;
    return bien;
}

void KVLetrasDelSistema(void) { kv_fuentes_pedir(dar); }
