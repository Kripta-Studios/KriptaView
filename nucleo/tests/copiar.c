/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar una copia debe reproducir el fichero abierto, aunque ya haya otro en su sitio. */
#include "prueba.h"

#include <sys/stat.h>
#include <unistd.h>

static bool igual(int fd, const uint8_t *b, size_t n) {
    struct stat st;
    uint8_t p[4096];
    if (fstat(fd, &st) || (size_t)st.st_size != n) return false;
    for (size_t i = 0; i < n; i += sizeof(p)) {
        size_t k = n - i < sizeof(p) ? n - i : sizeof(p);
        if (pread(fd, p, k, (off_t)i) != (ssize_t)k || memcmp(p, b + i, k)) return false;
    }
    return true;
}

static void sustituido(const uint8_t *b, size_t n) {
    char ruta[] = "kv-copia-XXXXXX";
    int fd = mkstemp(ruta);
    if (fd < 0 || write(fd, b, n) != (ssize_t)n) abort();
    kv_err e;
    kv_doc *d = kv_doc_abrir_fd(fd, &e);
    COMPROBAR(d && e == KV_OK, "abrir por descriptor: %d", e);
    COMPROBAR(kv_doc_copiar(d, NULL, -1) == KV_E_ARGUMENTO, "sin destino");
    COMPROBAR(kv_doc_copiar(d, NULL, fd) == KV_E_ARGUMENTO && igual(fd, b, n), "el mismo fichero");
    COMPROBAR(kv_doc_guardar(d, NULL, NULL, fd) == KV_E_ARGUMENTO && igual(fd, b, n), "guardar en el mismo descriptor");

    /* La escritura atómica sustituye la ruta, pero no el descriptor ya abierto. */
    COMPROBAR(kv_doc_copiar(d, ruta, -1) == KV_OK, "sustituir");
    FILE *f = fopen(ruta, "r+b");
    if (!f) abort();
    COMPROBAR(igual(fileno(f), b, n), "ruta: la primera copia no coincide");
    if (pwrite(fileno(f), "otro", 4, 0) != 4) abort();
    COMPROBAR(igual(fd, b, n), "la sustitución alteró el original");
    fclose(f);
    /* En los pequeños también hay una foto fija ante cambios en el mismo fichero. */
    if (pwrite(fd, "otro", 4, 0) != 4) abort();
    f = tmpfile();
    if (!f) abort();
    COMPROBAR(kv_doc_copiar(d, NULL, fileno(f)) == KV_OK && igual(fileno(f), b, n), "descriptor: no es la foto inicial");
    COMPROBAR(lseek(fd, 0, SEEK_CUR) == (off_t)n, "se movió el origen");
    fclose(f);
    kv_doc_cerrar(d);
    close(fd);
    unlink(ruta);
}

/* Una tabla grande no es necesaria para superar el límite de la foto en memoria: basta un hueco delante de ella. */
static void grande(const uint8_t *b) {
    const char *tabla = strstr((const char *)b, "xref\n"), *final = strstr(tabla, "startxref\n");
    size_t i = (size_t)(tabla - (const char *)b), k = (size_t)(final - tabla);
    enum { POS = 16 * 1024 * 1024 };
    FILE *f = tmpfile(), *c = tmpfile();
    if (!f || !c) abort();
    if (fwrite(b, 1, i, f) != i || fseek(f, POS, SEEK_SET) || fwrite(tabla, 1, k, f) != k ||
        fprintf(f, "startxref\n%d\n%%%%EOF\n", POS) < 0 || fflush(f)) abort();
    size_t n = (size_t)ftell(f);
    uint8_t *original = malloc(n);
    if (!original || pread(fileno(f), original, n, 0) != (ssize_t)n) abort();
    kv_err e;
    kv_doc *d = kv_doc_abrir_fd(fileno(f), &e);
    COMPROBAR(d && e == KV_OK, "abrir el grande: %d", e);
    COMPROBAR(kv_doc_copiar(d, NULL, fileno(c)) == KV_OK && igual(fileno(c), original, n), "copia grande");
    COMPROBAR(ftell(f) == (long)n, "se movió el descriptor original");
    fclose(c);

    /* Si no hay clon, al cambiar el origen se conserva el destino anterior. */
    char ruta[] = "kv-grande-XXXXXX";
    int fd = mkstemp(ruta);
    if (fd < 0 || write(fd, "viejo", 5) != 5 || pwrite(fileno(f), "\n", 1, (off_t)n) != 1) abort();
    close(fd);
    e = kv_doc_copiar(d, ruta, -1);
    c = fopen(ruta, "rb");
    if (!c) abort();
    COMPROBAR((e == KV_OK && igual(fileno(c), original, n)) ||
              (e == KV_E_CAMBIADO && igual(fileno(c), (const uint8_t *)"viejo", 5)), "cambió el origen: %d", e);
    fclose(c);
    unlink(ruta);
    kv_doc_cerrar(d);
    free(original);
    fclose(f);
}

/* El más largo que admite el sistema de ficheros: el temporal de al lado también tiene que caber. */
static void nombre_largo(const uint8_t *b, size_t n) {
    char ruta[256];
    memset(ruta, 'n', 251);
    memcpy(ruta + 251, ".pdf", 5);
    kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
    kv_err e = kv_doc_copiar(d, ruta, -1);
    COMPROBAR(e == KV_OK, "nombre largo: %d", e);
    FILE *f = fopen(ruta, "rb");
    COMPROBAR(f && igual(fileno(f), b, n), "nombre largo: el contenido");
    if (f) fclose(f);
    unlink(ruta);
    kv_doc_cerrar(d);
}

int main(void) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] >>",
    };
    size_t n;
    uint8_t *b = pdf_de(obj, 3, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(b, n, &e);
    FILE *c = tmpfile();
    if (!c) abort();
    COMPROBAR(kv_doc_copiar(NULL, NULL, fileno(c)) == KV_E_ARGUMENTO, "sin documento");
    COMPROBAR(kv_doc_copiar(d, NULL, fileno(c)) == KV_OK && igual(fileno(c), b, n), "desde memoria");
    fclose(c);
    kv_doc_cerrar(d);
    sustituido(b, n);
    nombre_largo(b, n);
    grande(b);
    free(b);
    return fallos != 0;
}
