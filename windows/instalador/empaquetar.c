/* SPDX-License-Identifier: AGPL-3.0-only */
/* Junta y comprime lo que instala el instalador. Se usa al compilar: empaquetar SALIDA FICHERO NOMBRE [FICHERO NOMBRE...] */
#include "paquete.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static uint8_t *todo;
static size_t n, cap;

static void poner(const void *p, size_t k) {
    if (n + k > cap) {
        cap = (n + k) * 2;
        todo = realloc(todo, cap);
        if (!todo) exit(1);
    }
    memcpy(todo + n, p, k);
    n += k;
}

int wmain(int c, wchar_t **v);
int wmain(int c, wchar_t **v) {
    if (c < 4 || c % 2) return 2;
    for (int i = 2; i < c; i += 2) {
        FILE *f = _wfopen(v[i], L"rb");
        if (!f || _fseeki64(f, 0, SEEK_END)) {
            fwprintf(stderr, L"No se puede leer %ls\n", v[i]);
            return 1;
        }
        const int64_t tam = _ftelli64(f);
        rewind(f);
        uint8_t *p = malloc((size_t)tam + 1);
        if (!p || fread(p, 1, (size_t)tam, f) != (size_t)tam) return 1;
        fclose(f);
        const uint16_t largo = (uint16_t)wcslen(v[i + 1]);
        poner(&largo, 2);
        poner(v[i + 1], largo * sizeof(wchar_t));
        poner(&tam, 8);
        poner(p, (size_t)tam);
        free(p);
    }
    COMPRESSOR_HANDLE h;
    SIZE_T cabe = 0, sale = 0;
    if (n > PAQUETE_TOPE || !CreateCompressor(COMPRESS_ALGORITHM_LZMS, NULL, &h)) return 1;
    Compress(h, todo, n, NULL, 0, &cabe);
    uint8_t *q = malloc(cabe);
    if (!q || !Compress(h, todo, n, q, cabe, &sale)) return 1;
    CloseCompressor(h);
    const uint64_t entero = n;
    FILE *f = _wfopen(v[1], L"wb");
    if (!f || fwrite(&entero, 8, 1, f) != 1 || fwrite(q, 1, sale, f) != sale || fclose(f)) return 1;
    wprintf(L"%llu bytes, %llu comprimidos\n", (unsigned long long)n, (unsigned long long)sale);
    return 0;
}
