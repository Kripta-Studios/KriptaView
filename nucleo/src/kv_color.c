/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los colores con que se enseña la página: de los del documento a los de un papel y una tinta. */
#include "kv_color.h"

#include <math.h>

typedef struct paleta {
    int papel[3], tinta[3];
    bool invertir; /* papel oscuro: antes se invierte la luminosidad (HSL), y así un enlace azul sigue siendo azul */
} paleta;

static double luminancia(uint32_t rgb) { /* WCAG 2 */
    double l = 0.0;
    static const double peso[3] = {.2126, .7152, .0722};
    for (int i = 0; i < 3; i++) {
        double c = (rgb >> (16 - 8 * i) & 255) / 255.0;
        l += peso[i] * (c <= .04045 ? c / 12.92 : pow((c + .055) / 1.055, 2.4));
    }
    return l;
}

static paleta de(kv_tema t) {
    static const paleta sepia = {{244, 236, 216}, {48, 38, 26}, false}, oscuro = {{24, 24, 24}, {232, 232, 232}, true},
                        negro = {{0, 0, 0}, {255, 255, 255}, true};
    if (t == KV_SEPIA) return sepia;
    if (t == KV_OSCURO) return oscuro;
    if (t == KV_INVERTIR) return negro;
    /* con la tinta que más contrasta de las dos, el texto negro queda siempre a 4,5:1 o más */
    double l = luminancia((uint32_t)t);
    paleta p = {.invertir = 1.05 / (l + .05) > (l + .05) / .05};
    for (int i = 0; i < 3; i++) {
        p.papel[i] = (int)t >> (16 - 8 * i) & 255;
        p.tinta[i] = p.invertir ? 255 : 0;
    }
    return p;
}

kv_tema kv_tema_fondo_propio(uint32_t rgb) { return (kv_tema)(KV_FONDO_PROPIO | (rgb & 0xFFFFFF)); }

bool kv_tema_vale(kv_tema t) { return t == KV_CLARO || t == KV_SEPIA || t == KV_OSCURO || t == KV_INVERTIR || (unsigned)t >> 24 == 1; }

bool kv_tema_es_oscuro(kv_tema t) { return t != KV_CLARO && de(t).invertir; }

void kv_colorear(kv_tema t, uint8_t *px, size_t n) {
    if (t == KV_CLARO) return;
    const paleta p = de(t);
    int base[3], mas[3];
    for (int i = 0; i < 3; i++) {
        base[i] = p.invertir ? p.papel[i] : p.tinta[i];
        mas[i] = p.invertir ? p.tinta[i] - p.papel[i] : p.papel[i] - p.tinta[i];
    }
    for (size_t i = 0; i < n; i++, px += 4) {
        int r = px[0], g = px[1], b = px[2], s = 0;
        if (p.invertir) {
            int mx = r > g ? r : g, mn = r < g ? r : g;
            mx = mx > b ? mx : b;
            mn = mn < b ? mn : b;
            s = 255 - mx - mn;
        }
        px[0] = (uint8_t)(base[0] + ((r + s) * mas[0] + 127) / 255);
        px[1] = (uint8_t)(base[1] + ((g + s) * mas[1] + 127) / 255);
        px[2] = (uint8_t)(base[2] + ((b + s) * mas[2] + 127) / 255);
    }
}

uint32_t kv_tema_color(kv_tema t, uint32_t rgb) {
    uint8_t c[4] = {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255};
    kv_colorear(t, c, 1);
    return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}
