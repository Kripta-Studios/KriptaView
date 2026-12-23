/* SPDX-License-Identifier: AGPL-3.0-only */
/* Ficheros adjuntos: la lista, los nombres con trampa y guardarlos, enteros, a medias y dañados. */
#include <time.h>
#include <unistd.h>

#include "prueba.h"

typedef struct trozo { uint8_t *s; size_t n; } trozo;

static trozo texto(const char *s) {
    trozo t = {malloc(strlen(s)), strlen(s)};
    memcpy(t.s, s, t.n);
    return t;
}

static trozo flujo(const char *dic, const uint8_t *s, size_t n) {
    trozo t = {malloc(n + strlen(dic) + 100), 0};
    t.n = (size_t)sprintf((char *)t.s, "<< /Length %zu %s >>\nstream\n", n, dic);
    memcpy(t.s + t.n, s, n);
    t.n += n;
    t.n += (size_t)sprintf((char *)t.s + t.n, "\nendstream");
    return t;
}

/* Como pdf_de, pero con objetos que pueden llevar cualquier byte. Se queda con ellos. */
static uint8_t *armar(trozo *obj, int n, size_t *largo) {
    size_t cap = 1024, m = 0;
    for (int i = 0; i < n; i++) cap += obj[i].n + 64;
    char *b = malloc(cap);
    size_t *off = malloc((size_t)n * sizeof(*off));
    m += (size_t)sprintf(b, "%%PDF-1.7\n");
    for (int i = 0; i < n; i++) {
        off[i] = m;
        m += (size_t)sprintf(b + m, "%d 0 obj\n", i + 1);
        memcpy(b + m, obj[i].s, obj[i].n);
        m += obj[i].n;
        m += (size_t)sprintf(b + m, "\nendobj\n");
        free(obj[i].s);
    }
    size_t xref = m;
    m += (size_t)sprintf(b + m, "xref\n0 %d\n0000000000 65535 f \n", n + 1);
    for (int i = 0; i < n; i++) m += (size_t)sprintf(b + m, "%010zu 00000 n \n", off[i]);
    m += (size_t)sprintf(b + m, "trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%zu\n%%%%EOF\n", n + 1, xref);
    free(off);
    *largo = m;
    return (uint8_t *)b;
}

/* zlib con 1 + 258 * veces letras «a», en un bloque de Huffman fijo: unas 160 veces menos. */
static uint8_t *comprimir(size_t veces, size_t *n) {
    uint8_t *z = calloc(veces * 2 + 64, 1);
    size_t bit = 16;
    z[0] = 0x78;
    z[1] = 0x01;
#define ECHAR(valor, cuantos) for (int i_ = (cuantos) - 1; i_ >= 0; i_--, bit++) z[bit / 8] |= (uint8_t)(((valor) >> i_ & 1) << bit % 8)
    ECHAR(6, 3);                                                             /* último; tipo 1 (del bit bajo al alto) */
    ECHAR(0x30 + 'a', 8);
    for (size_t i = 0; i < veces; i++) { ECHAR(0xC5, 8); ECHAR(0, 5); }      /* 258 a distancia 1 */
    ECHAR(0, 7);
    size_t k = (bit + 7) / 8;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < 1 + 258 * veces; i++) { a = (a + 'a') % 65521; b = (b + a) % 65521; }
    z[k++] = (uint8_t)(b >> 8);
    z[k++] = (uint8_t)b;
    z[k++] = (uint8_t)(a >> 8);
    z[k++] = (uint8_t)a;
    *n = k;
    return z;
}

/* Guarda en un temporal y lo lee. */
static uint8_t *guardar(kv_doc *d, int id, int64_t tope, kv_err *e, int64_t *n) {
    FILE *f = tmpfile();
    *e = kv_doc_adjunto_guardar(d, id, fileno(f), tope, n);
    uint8_t *b = malloc((size_t)*n + 1);
    rewind(f);
    COMPROBAR(fread(b, 1, (size_t)*n + 1, f) == (size_t)*n, "lo escrito no es lo que dice");
    fclose(f);
    b[*n] = 0;
    return b;
}

static void lista_y_guardar(void) {
    enum { VECES = 20000, GRANDE = 1 + 258 * VECES };
    size_t nz, n;
    uint8_t *z = comprimir(VECES, &nz);
    trozo o[] = {
        texto("<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles 5 0 R >> >>"),
        texto("<< /Type /Pages /Kids [3 0 R] /Count 1 >>"),
        texto("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Annots [4 0 R 12 0 R] >>"),
        texto("<< /Type /Annot /Subtype /FileAttachment /Rect [10 20 30 40] /Contents (Una nota) /FS << /F (nota.txt) /EF << /F 7 0 R >> >> >>"),
        texto("<< /Kids [6 0 R 5 0 R] >>"), /* con un ciclo */
        texto("<< /Names [(a) << /Type /Filespec /F (viejo.txt) /UF <FEFF00F1002E007400780074> /Desc (Primera\\nl\\355nea) /EF << /F 7 0 R >> >>"
              " (b) 8 0 R (clave.bin) << /EF << /F 11 0 R >> >> (fuera) << /F (C:\\\\otro.exe) >> (mal) 99 0 R (d) << /F (cortado) /EF << /F 13 0 R >> >>] >>"),
        flujo("/Subtype /text#2Fplain /Params << /Size 999 /ModDate (D:20240131120000+01'00') >>", (const uint8_t *)"hola\0fin", 8),
        texto("<< /Type /Filespec /F (/etc/../a|b.txt) /EF << /UF 9 0 R /F 7 0 R >> >>"),
        flujo("/Filter /FlateDecode /Subtype (no es un tipo) /Params << /Size 5160001 /CreationDate (D:2020) >>", z, nz),
        texto("null"),
        flujo("/Filter [/ASCIIHexDecode]", (const uint8_t *)"48 6F 6C 61>", 12),
        texto("<< /Type /Annot /Subtype /FileAttachment /F 2 /Rect [10 20 30 40] /FS << /F (oculta.txt) /EF << /F 7 0 R >> >> >>"),
        flujo("/Filter /FlateDecode", z, nz / 2),
    };
    uint8_t *pdf = armar(o, sizeof(o) / sizeof(*o), &n);
    free(z);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d, "abrir: %d", e);
    if (!d) return;
    kv_adjunto *v;
    int k = kv_doc_adjuntos(d, -1, &v);
    COMPROBAR(k == 4, "son %d", k);
    if (k == 4) {
        COMPROBAR(!strcmp(v[0].nombre, "\xC3\xB1.txt") && !strcmp(v[0].descripcion, "Primera l\xC3\xADnea"), "%s, %s", v[0].nombre, v[0].descripcion);
        COMPROBAR(!strcmp(v[0].tipo, "text/plain") && !strcmp(v[0].fecha, "2024-01-31T12:00:00+01:00"), "%s, %s", v[0].tipo, v[0].fecha);
        COMPROBAR(v[0].tam == 8, "sin filtro, el tamaño es el que hay, no %lld", (long long)v[0].tam);
        COMPROBAR(!strcmp(v[1].nombre, "a_b.txt") && !v[1].tipo && !v[1].descripcion && v[1].tam == GRANDE && !strcmp(v[1].fecha, "2020"),
                  "%s, %s, %lld", v[1].nombre, v[1].fecha, (long long)v[1].tam);
        COMPROBAR(!strcmp(v[2].nombre, "clave.bin") && v[2].tam == -1 && !v[2].fecha, "%s, %lld", v[2].nombre, (long long)v[2].tam);
        int64_t m;
        uint8_t *b = guardar(d, v[0].id, 100, &e, &m);
        COMPROBAR(e == KV_OK && m == 8 && !memcmp(b, "hola\0fin", 8), "sin filtro: %d, %lld", e, (long long)m);
        free(b);
        b = guardar(d, v[0].id, 8, &e, &m);
        COMPROBAR(e == KV_OK && m == 8, "justo en el tope: %d", e);
        free(b);
        b = guardar(d, v[1].id, INT64_MAX, &e, &m);
        bool todo = m == GRANDE;
        for (int64_t i = 0; i < m && todo; i++) todo = b[i] == 'a';
        COMPROBAR(e == KV_OK && todo, "comprimido: %d, %lld", e, (long long)m);
        free(b);
        b = guardar(d, v[1].id, 100000, &e, &m);
        COMPROBAR(e == KV_E_ARGUMENTO && m == 100000, "tope: %d, %lld", e, (long long)m);
        free(b);
        b = guardar(d, v[2].id, 100, &e, &m);
        COMPROBAR(e == KV_OK && !strcmp((char *)b, "Hola"), "hexadecimal: %d, %s", e, b);
        free(b);
        b = guardar(d, v[3].id, INT64_MAX, &e, &m);
        COMPROBAR(e == KV_OK && m > 1000 && m < GRANDE, "cortado: %d, %lld", e, (long long)m);
        free(b);
        int fd[2];
        COMPROBAR(pipe(fd) == 0, "pipe");
        COMPROBAR(kv_doc_adjunto_guardar(d, v[0].id, fd[0], 100, &m) == KV_E_FICHERO && m == 0, "en un descriptor de solo lectura");
        close(fd[0]);
        close(fd[1]);
    }
    kv_adjuntos_liberar(v, k);
    COMPROBAR(kv_doc_adjunto_guardar(d, 2, 1, 100, NULL) == KV_E_ARGUMENTO && kv_doc_adjunto_guardar(d, 5000, 1, 100, NULL) == KV_E_ARGUMENTO &&
              kv_doc_adjunto_guardar(d, 7, 1, 0, NULL) == KV_E_ARGUMENTO, "lo que no es un adjunto");

    k = kv_doc_adjuntos(d, 0, &v);
    COMPROBAR(k == 1 && !strcmp(v[0].nombre, "nota.txt") && !strcmp(v[0].descripcion, "Una nota"), "la anotación: %d", k);
    if (k == 1) COMPROBAR(v[0].caja.x0 == 10 && v[0].caja.y0 == 60 && v[0].caja.x1 == 30 && v[0].caja.y1 == 80, "su caja");
    kv_adjuntos_liberar(v, k);
    COMPROBAR(kv_doc_adjuntos(d, 7, &v) == 0 && !v, "página que no hay");
    kv_doc_cerrar(d);
    free(pdf);
}

static void nombres(void) {
    char largo[400];
    memset(largo, 'x', sizeof(largo));
    strcpy(largo + 300, ".pdf");
    const char *const v[][2] = {
        {"../../.ssh/authorized_keys", "authorized_keys"}, {"..\\\\..\\\\Windows\\\\a.dll", "a.dll"}, {".bashrc", "bashrc"}, {"-rf", "rf"},
        {"..", "adjunto"}, {"/", "adjunto"}, {"", "adjunto"}, {"  a  b . ", "a b"}, {"carpeta/", "carpeta"}, {"C:x*?.txt", "C_x__.txt"},
        {"a\\001\\nb.txt", "a b.txt"}, {"<script>.html", "_script_.html"},
        {"\xEF\xBB\xBF" "factura\xE2\x80\xAE" "fdp.exe", "facturafdp.exe"}, {"\xEF\xBB\xBF" "a\xE2\x80\x8B\xE2\x81\xA6.txt", "a.txt"},
        {largo, NULL},
    };
    for (size_t i = 0; i < sizeof(v) / sizeof(*v); i++) {
        char esp[600];
        snprintf(esp, sizeof(esp), "<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles << /Names [() << /F (%s) /EF << /F 4 0 R >> >>] >> >> >>", v[i][0]);
        trozo o[] = {texto(esp), texto("<< /Type /Pages /Kids [3 0 R] /Count 1 >>"),
                     texto("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 9 9] >>"), flujo("", (const uint8_t *)"x", 1)};
        size_t n;
        uint8_t *pdf = armar(o, 4, &n);
        kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
        kv_adjunto *a;
        int k = kv_doc_adjuntos(d, -1, &a);
        COMPROBAR(k == 1, "%s: %d", v[i][0], k);
        if (k == 1 && v[i][1]) COMPROBAR(!strcmp(a[0].nombre, v[i][1]), "«%s» da «%s»", v[i][0], a[0].nombre);
        if (k == 1 && !v[i][1]) COMPROBAR(strlen(a[0].nombre) == 200 && !strcmp(a[0].nombre + 196, ".pdf"), "largo: %s", a[0].nombre);
        kv_adjuntos_liberar(a, k);
        kv_doc_cerrar(d);
        free(pdf);
    }
}

/* Un árbol que repite cien mil veces el mismo adjunto, con una descripción enorme. */
static void abuso(void) {
    enum { N = 100000, DESC = 5000 };
    char *hoja = malloc(N * 12 + 64), *esp = malloc(DESC + 64);
    size_t k = (size_t)sprintf(hoja, "<< /Names [");
    for (int i = 0; i < N; i++) k += (size_t)sprintf(hoja + k, "() 5 0 R ");
    sprintf(hoja + k, "] >>");
    memset(esp, 'd', DESC);
    memcpy(esp, "<< /EF << /F 6 0 R >> /Desc (", 29);
    strcpy(esp + DESC, ") >>");
    trozo o[] = {texto("<< /Type /Catalog /Pages 2 0 R /Names << /EmbeddedFiles 4 0 R >> >>"), texto("<< /Type /Pages /Kids [3 0 R] /Count 1 >>"),
                 texto("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 9 9] >>"), texto(hoja), texto(esp), flujo("", (const uint8_t *)"x", 1)};
    free(hoja);
    free(esp);
    size_t n;
    uint8_t *pdf = armar(o, 6, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, NULL);
    kv_adjunto *a;
    int m = kv_doc_adjuntos(d, -1, &a);
    COMPROBAR(m > 0 && m <= 1 << 14 && strlen(a[0].descripcion) < 5000, "abuso: %d", m);
    kv_adjuntos_liberar(a, m);
    kv_doc_cerrar(d);
    free(pdf);
}

int main(void) {
    lista_y_guardar();
    nombres();
    abuso();
    return fallos != 0;
}
