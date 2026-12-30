/* SPDX-License-Identifier: AGPL-3.0-only */
/* Al motor le falta memoria de verdad mientras dibuja: desde cada una de las reservas grandes que hace, fallan todas. Tiene que
 * verse lo que haya podido pintar, nunca lo que hubiera antes en el búfer, y con memoria otra vez, la página de siempre. */
#include <errno.h>
#include <limits.h>
#include <stdatomic.h>

#include "prueba.h"

enum { LADO = 200, GRANDE = 4096 };

static atomic_int quedan = INT_MAX; /* reservas grandes que aún salen bien */
static atomic_bool falta;

static bool cabe(size_t n) {
    if (n < GRANDE || atomic_load(&quedan) == INT_MAX) return true;
    if (atomic_fetch_sub(&quedan, 1) > 0) return true;
    atomic_store(&falta, true);
    errno = ENOMEM;
    return false;
}

void *__real_malloc(size_t n);
void *__real_calloc(size_t a, size_t b);
void *__real_realloc(void *p, size_t n);
int __real_posix_memalign(void **p, size_t a, size_t n);
void *__real_aligned_alloc(size_t a, size_t n);
void *__wrap_malloc(size_t n);
void *__wrap_calloc(size_t a, size_t b);
void *__wrap_realloc(void *p, size_t n);
int __wrap_posix_memalign(void **p, size_t a, size_t n);
void *__wrap_aligned_alloc(size_t a, size_t n);
void *__wrap_malloc(size_t n) { return cabe(n) ? __real_malloc(n) : NULL; }
void *__wrap_calloc(size_t a, size_t b) { return cabe(b && a > SIZE_MAX / b ? SIZE_MAX : a * b) ? __real_calloc(a, b) : NULL; }
void *__wrap_realloc(void *p, size_t n) { return cabe(n) ? __real_realloc(p, n) : NULL; }
int __wrap_posix_memalign(void **p, size_t a, size_t n) { return cabe(n) ? __real_posix_memalign(p, a, n) : ENOMEM; }
void *__wrap_aligned_alloc(size_t a, size_t n) { return cabe(n) ? __real_aligned_alloc(a, n) : NULL; }

/* Una franja roja arriba, directa, y debajo un grupo con máscara suave, que pide memoria aparte. */
static uint8_t *documento(size_t *n) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Resources << /ExtGState << /G 5 0 R >> /XObject << /X 6 0 R >> >> >>",
        "<< /Length 52 >>\nstream\n1 0 0 rg 0 150 200 50 re f q /G gs /X Do Q          \nendstream",
        "<< /SMask << /Type /Mask /S /Luminosity /G 7 0 R >> /ca .5 >>",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 200 100] /Group << /S /Transparency /I true >> /Length 56 >>\nstream\n"
        "0 0 1 rg 0 0 150 100 re f 0 1 0 rg 50 0 150 100 re f    \nendstream",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 200 100] /Group << /S /Transparency /CS /DeviceGray >> /Length 28 >>\nstream\n"
        "1 g 20 20 160 60 re f       \nendstream",
    };
    return pdf_de(obj, sizeof(obj) / sizeof(*obj), n);
}

int main(void) {
    size_t n;
    uint8_t *b = documento(&n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
    COMPROBAR(d, "abrir: %d", (int)e);
    if (!d) return 1;
    static uint8_t bueno[LADO * LADO * 4], px[LADO * LADO * 4];
    kv_pintar p = {.ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 1};
    COMPROBAR(kv_doc_pintar(d, &p, bueno, LADO * 4) == 0 && bueno[0] == 255 && bueno[1] == 0, "con memoria");

    int parciales = 0, vacias = 0, vueltas = 0;
    for (bool sigue = true; sigue && vueltas < 2000; vueltas++) {
        for (size_t i = 0; i < sizeof(px); i += 4) memcpy(px + i, "\x12\x34\x56\xff", 4); /* lo de otra página */
        atomic_store(&falta, false);
        atomic_store(&quedan, vueltas);
        const int r = kv_doc_pintar(d, &p, px, LADO * 4);
        atomic_store(&quedan, INT_MAX);
        sigue = atomic_load(&falta);
        size_t sucios = 0, blancos = 0;
        for (size_t i = 0; i < sizeof(px); i += 4) {
            sucios += memcmp(px + i, "\x12\x34\x56\xff", 4) == 0 || px[i + 3] != 255;
            blancos += memcmp(px + i, "\xff\xff\xff\xff", 4) == 0;
        }
        COMPROBAR(r >= 0, "vuelta %d: da %d", vueltas, r);
        COMPROBAR(sucios == 0, "vuelta %d (%d): %zu píxeles de antes o transparentes", vueltas, r, sucios);
        COMPROBAR(r != 0 || memcmp(px, bueno, sizeof(px)) == 0, "vuelta %d: distinta y no lo dice", vueltas);
        if (r == KV_INCOMPLETA) {
            if (blancos == LADO * LADO) vacias++;
            else parciales++;
        }
        COMPROBAR(kv_doc_pintar(d, &p, px, LADO * 4) == 0 && memcmp(px, bueno, sizeof(px)) == 0, "vuelta %d: ya con memoria no sale como siempre", vueltas);
    }
    printf("sin_memoria: %d vueltas, %d incompletas y %d sin nada\n", vueltas, parciales, vacias);
    COMPROBAR(vueltas > 1 && vueltas < 2000, "no ha faltado memoria nunca, o siempre");
    COMPROBAR(parciales > 0 && vacias > 0, "sin alguno de los dos casos, la prueba no vale");

    /* girada, el búfer de en medio lo pide el visor */
    p.giro = 90;
    p.tema = KV_SEPIA;
    atomic_store(&quedan, 0);
    const int r = kv_doc_pintar(d, &p, px, LADO * 4);
    atomic_store(&quedan, INT_MAX);
    const uint32_t papel = kv_tema_color(KV_SEPIA, 0xFFFFFF);
    COMPROBAR(r == KV_INCOMPLETA && px[0] == (uint8_t)(papel >> 16) && px[1] == (uint8_t)(papel >> 8) && px[2] == (uint8_t)papel, "girada: %d, %d %d %d", r, px[0], px[1], px[2]);
    kv_doc_cerrar(d);
    free(b);
    return fallos != 0;
}
