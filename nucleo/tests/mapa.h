/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef KV_COMPROBAR_MAPA_H
#define KV_COMPROBAR_MAPA_H
#include "kv.h"
#include <stdlib.h>
#include <string.h>

/* El cursor de la vista de lectura avanza un puesto por punto de código, incluidos los que ocupan cuatro bytes. */
static inline bool mapa_valido(const kv_texto *t) {
    int *p = NULL, n = kv_texto_n(t);
    char *s = kv_texto_utf8_mapa(t, 0, n, &p);
    char *sin = kv_texto_utf8(t, 0, n);
    bool ok = s && p && sin && strcmp(s, sin) == 0 && p[0] >= 0;
    size_t i = 0;
    for (size_t k = 0; ok && s[k]; k++) {
        if ((s[k] & 0xC0) == 0x80) continue;
        ok = p[i] <= p[i+1] && p[i+1] <= n;
        i++;
    }
    ok = ok && p[i] == n;
    free(s);
    free(sin);
    free(p);
    return ok;
}
#endif
