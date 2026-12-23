/* SPDX-License-Identifier: AGPL-3.0-only */
/* La imagen de un sello nuevo, como objeto del PDF. Un JPEG va tal cual, sin volver a comprimirlo pero sin lo que lleve
 * escondido (dónde se hizo la foto, con qué, su miniatura); los píxeles, comprimidos, y su transparencia aparte. */
#include "kv_escribir.h"

#include <zlib.h>

enum { TOPE_LADO = 1 << 16, TOPE_PIXELES = 1 << 27 };

typedef struct jpeg {
    int ancho, alto;       /* como están guardados */
    int componentes;
    int orientacion;       /* de Exif, de 1 a 8 */
    bool adobe;
    size_t barrido, fin;   /* de dónde a dónde va la imagen. Detrás, los móviles ponen hasta un vídeo */
} jpeg;

static unsigned de_dos(const uint8_t *s, bool alreves) { return alreves ? s[0] | s[1] << 8 : s[0] << 8 | s[1]; }

static size_t de_cuatro(const uint8_t *s, bool alreves) {
    size_t a = de_dos(s, alreves), b = de_dos(s + 2, alreves);
    return alreves ? b << 16 | a : a << 16 | b;
}

static int orientacion(const uint8_t *s, size_t n) {
    if (n < 14 || memcmp(s, "Exif\0\0", 6) != 0) return 1;
    s += 6;
    n -= 6;
    bool r = s[0] == 'I';
    size_t p = de_cuatro(s + 4, r);
    if (p > n - 2) return 1;
    for (unsigned k = de_dos(s + p, r), i = 0; i < k && p + 2 + 12 * (i + 1) <= n; i++) {
        const uint8_t *e = s + p + 2 + 12 * i;
        if (de_dos(e, r) != 0x112) continue;
        unsigned v = de_dos(e + 8, r);
        return v >= 1 && v <= 8 ? (int)v : 1;
    }
    return 1;
}

/* Dónde acaba la imagen cuyo primer barrido está en `p`: tras su marca de final o, si le falta, con los datos. */
static size_t fin_imagen(const uint8_t *s, size_t n, size_t p) {
    while (p + 4 <= n) {
        size_t largo = de_dos(s + p + 2, false); /* la cabecera de un barrido, o una tabla entre dos */
        if (largo > n - p - 2) return n;
        for (p += largo + 2; p + 1 < n; p++)
            if (s[p] == 0xFF && s[p + 1] != 0 && s[p + 1] != 0xFF && (s[p + 1] < 0xD0 || s[p + 1] > 0xD7)) break;
        if (p + 1 < n && s[p + 1] == 0xD9) return p + 2;
    }
    return n;
}

/* Recorre los segmentos hasta la imagen; con `b`, copia los que hacen falta para leerla. */
static bool leer_jpeg(const uint8_t *s, size_t n, jpeg *j, kv_buf *b) {
    *j = (jpeg){.orientacion = 1};
    if (!s || n < 4 || s[0] != 0xFF || s[1] != 0xD8) return false;
    if (b) kv_buf_mas(b, s, 2);
    for (size_t p = 2; p + 4 <= n;) {
        if (s[p] != 0xFF) return false;
        int m = s[p + 1];
        if (m == 0xFF) { /* relleno */
            p++;
            continue;
        }
        size_t largo = de_dos(s + p + 2, false);
        if (m < 0xC0 || (m >= 0xD0 && m <= 0xD9) || largo < 2 || largo > n - p - 2) return false;
        const uint8_t *d = s + p + 4;
        if (m == 0xDA) {
            j->barrido = p;
            j->fin = fin_imagen(s, n, p);
            return j->ancho > 0;
        }
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (m > 0xC2 || largo < 8 || d[0] != 8 || j->ancho) return false; /* solo los que admite DCTDecode */
            j->alto = (int)de_dos(d + 1, false);
            j->ancho = (int)de_dos(d + 3, false);
            j->componentes = d[5];
            if (!j->ancho || !j->alto || (d[5] != 1 && d[5] != 3 && d[5] != 4)) return false;
        }
        if (m == 0xE1 && j->orientacion == 1) j->orientacion = orientacion(d, largo - 2);
        if (m == 0xEE && largo >= 14 && memcmp(d, "Adobe", 5) == 0) j->adobe = true;
        bool sobra = (m > 0xE0 && m <= 0xEF && m != 0xEE) || m == 0xFE;
        if (b && !sobra) kv_buf_mas(b, s + p, largo + 2);
        p += largo + 2;
    }
    return false;
}

static bool medir(const kv_imagen *im, jpeg *j) {
    if (!im) return false;
    if (im->jpeg) return leer_jpeg(im->jpeg, im->n_jpeg, j, NULL);
    *j = (jpeg){.ancho = im->ancho, .alto = im->alto, .orientacion = 1};
    return im->rgba && im->ancho > 0 && im->alto > 0 && im->ancho <= TOPE_LADO && im->alto <= TOPE_LADO &&
           (int64_t)im->ancho * im->alto <= TOPE_PIXELES;
}

bool kv_imagen_tam(const kv_imagen *im, int *ancho, int *alto) {
    jpeg j;
    if (!medir(im, &j)) return false;
    bool tumbada = j.orientacion >= 5;
    if (ancho) *ancho = tumbada ? j.alto : j.ancho;
    if (alto) *alto = tumbada ? j.ancho : j.alto;
    return true;
}

/* ==================== Píxeles ==================== */

static int paeth(int a, int b, int c) {
    int p = a + b - c, x = abs(p - a), y = abs(p - b), z = abs(p - c);
    return x <= y && x <= z ? a : y <= z ? b : c;
}

/* Una fila con el filtro de PNG que deja los números más pequeños. `w`, sitio para dos. */
static void filtrar(const uint8_t *f, const uint8_t *arriba, int n, int canales, uint8_t *w, uint8_t *sale) {
    uint64_t mejor = UINT64_MAX;
    for (int t = 0; t < 5; t++) {
        uint64_t suma = 0;
        w[0] = (uint8_t)t;
        for (int i = 0; i < n; i++) {
            int a = i >= canales ? f[i - canales] : 0, b = arriba ? arriba[i] : 0, c = arriba && i >= canales ? arriba[i - canales] : 0;
            uint8_t v = (uint8_t)(f[i] - (t == 0 ? 0 : t == 1 ? a : t == 2 ? b : t == 3 ? (a + b) / 2 : paeth(a, b, c)));
            w[i + 1] = v;
            suma += v < 128 ? v : 256 - v;
        }
        if (suma >= mejor) continue;
        mejor = suma;
        memcpy(sale, w, (size_t)n + 1);
    }
}

/* Los `canales` de `s` (que se libera) en un objeto. 0 sin memoria. */
static int poner_pixeles(kv_obra *o, uint8_t *s, int ancho, int alto, int canales, int mascara) {
    int n = ancho * canales, num = 0;
    uint8_t *w = malloc(2 * ((size_t)n + 1)), *z = NULL;
    z_stream c = {0};
    kv_buf b = {0};
    if (s && w && deflateInit(&c, Z_DEFAULT_COMPRESSION) == Z_OK) {
        uLong cabe = deflateBound(&c, (uLong)(n + 1) * (uLong)alto);
        int r = Z_OK;
        z = malloc(cabe);
        c.next_out = z;
        c.avail_out = (uInt)cabe;
        for (int y = 0; z && y < alto && r == Z_OK; y++) {
            filtrar(s + (size_t)y * (size_t)n, y ? s + (size_t)(y - 1) * (size_t)n : NULL, n, canales, w, w + n + 1);
            c.next_in = w + n + 1;
            c.avail_in = (uInt)n + 1;
            r = deflate(&c, y + 1 < alto ? Z_NO_FLUSH : Z_FINISH);
        }
        if (z && r == Z_STREAM_END) {
            kv_buf_f(&b, "<</Type/XObject/Subtype/Image/Width %d/Height %d/BitsPerComponent 8/ColorSpace/%s", ancho, alto,
                     canales == 1 ? "DeviceGray" : "DeviceRGB");
            if (mascara) kv_buf_f(&b, "/SMask %d 0 R", mascara);
            kv_buf_f(&b, "/Filter/FlateDecode/DecodeParms<</Predictor 15/Colors %d/Columns %d>>/Length %lu>>\nstream\n", canales,
                     ancho, (unsigned long)c.total_out);
            kv_buf_mas(&b, z, c.total_out);
            kv_buf_f(&b, "\nendstream");
            num = kv_obra_nuevo(o, &b);
        }
        deflateEnd(&c);
    }
    free(z);
    free(w);
    free(s);
    if (!num) o->mal = true;
    return num;
}

static int poner_rgba(kv_obra *o, const kv_imagen *im) {
    size_t n = (size_t)im->ancho * (size_t)im->alto;
    const uint8_t *s = im->rgba;
    bool gris = true, opaca = true;
    for (size_t i = 0; i < n; i++) {
        opaca &= s[i * 4 + 3] == 255;
        gris &= s[i * 4 + 3] == 0 || (s[i * 4] == s[i * 4 + 1] && s[i * 4] == s[i * 4 + 2]);
    }
    int mascara = 0, canales = gris ? 1 : 3;
    if (!opaca) {
        uint8_t *a = malloc(n);
        for (size_t i = 0; a && i < n; i++) a[i] = s[i * 4 + 3];
        if (!(mascara = poner_pixeles(o, a, im->ancho, im->alto, 1, 0))) return 0;
    }
    /* Los transparentes, del color del visible más cercano en su fila: al reducir la imagen se mezclan con sus vecinos,
     * y con el que traen (negro, casi siempre) dejarían un borde. */
    uint8_t *c = malloc(n * (size_t)canales);
    const uint8_t *ultimo = NULL;
    for (size_t y = 0; c && y < (size_t)im->alto; y++) {
        const uint8_t *f = s + y * (size_t)im->ancho * 4;
        for (int x = 0; x < im->ancho; x++)
            if (f[x * 4 + 3]) {
                ultimo = f + x * 4;
                break;
            }
        for (int x = 0; x < im->ancho; x++) {
            if (f[x * 4 + 3]) ultimo = f + x * 4;
            for (int k = 0; k < canales; k++) c[(y * (size_t)im->ancho + (size_t)x) * (size_t)canales + (size_t)k] = ultimo ? ultimo[k] : 255;
        }
    }
    return poner_pixeles(o, c, im->ancho, im->alto, canales, mascara);
}

int kv_obra_imagen(kv_obra *o, const kv_imagen *im, int *orienta) {
    jpeg j;
    if (!medir(im, &j)) return 0;
    *orienta = j.orientacion;
    if (!im->jpeg) return poner_rgba(o, im);
    kv_buf d = {0}, b = {0};
    (void)leer_jpeg(im->jpeg, im->n_jpeg, &j, &d);
    kv_buf_mas(&d, im->jpeg + j.barrido, j.fin - j.barrido);
    kv_buf_f(&b, "<</Type/XObject/Subtype/Image/Width %d/Height %d/BitsPerComponent 8/ColorSpace/%s", j.ancho, j.alto,
             j.componentes == 1 ? "DeviceGray" : j.componentes == 3 ? "DeviceRGB" : "DeviceCMYK");
    if (j.componentes == 4 && j.adobe) kv_buf_f(&b, "/Decode[1 0 1 0 1 0 1 0]"); /* Photoshop los guarda al revés */
    kv_buf_f(&b, "/Filter/DCTDecode/Length %zu>>\nstream\n", d.n);
    kv_buf_mas(&b, d.s, d.n);
    kv_buf_f(&b, "\nendstream");
    b.mal |= d.mal;
    free(d.s);
    return kv_obra_nuevo(o, &b);
}
