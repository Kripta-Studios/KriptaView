/* SPDX-License-Identifier: AGPL-3.0-only */
/* Firmas digitales: las de datos/firmas, hechas con otro programa (herramientas/generar_firmas.py), y las mismas con cada
 * byte cambiado. */
#include <unistd.h>

#include "prueba.h"

enum { E = KV_FIRMA_ENTERO, S = KV_FIRMA_SELLO_TIEMPO, F = KV_FIRMA_SOLO_FECHA, C = KV_FIRMA_CERTIFICA, A = KV_FIRMA_AUTOFIRMADA,
       K = KV_FIRMA_FUERA_DE_FECHA, D = KV_FIRMA_DEBIL, OTRA = 1 << 20 /* otra firma del fichero de antes */ };
static const struct { const char *fichero; int marcas; kv_firma_estado estado; const char *firmante; } CASOS[] = {
    {"rsa", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"pss", E, KV_FIRMA_CUADRA, "Firma PSS"},
    {"p256", E, KV_FIRMA_CUADRA, "Curva P-256"},
    {"p384", E, KV_FIRMA_CUADRA, "Curva P-384"},
    {"p521", E, KV_FIRMA_CUADRA, "Curva P-521"},
    {"bp256", E, KV_FIRMA_CUADRA, "Curva Brainpool"},
    {"invisible", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"sellada", E | S, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"dos", 0, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"dos", E | OTRA, KV_FIRMA_CUADRA, "Segunda firma"},
    {"sello", 0, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"sello", E | S | F | OTRA, KV_FIRMA_CUADRA, "Sellador de tiempo"},
    {"certifica", E | C, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"caducada", E | K, KV_FIRMA_CUADRA, "Certificado caducado"},
    {"sha1", E | D, KV_FIRMA_CUADRA, "Clave corta"},
    {"autofirmada", E | A, KV_FIRMA_CUADRA, "Hecho en casa"},
    {"x509_sha1", E | D, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"pkcs7_sha1", E | D, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"trozos", E | D, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"ski", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"ber", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"sin_atributos", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"sin_angulos", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"cifrada", E, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"ampliada", 0, KV_FIRMA_CUADRA, "Ana Núñez Ibáñez"},
    {"mal_contenido", E, KV_FIRMA_NO_CUADRA, "Ana Núñez Ibáñez"},
    {"mal_firma", E, KV_FIRMA_NO_CUADRA, "Ana Núñez Ibáñez"},
    {"mal_dentro", E, KV_FIRMA_NO_CUADRA, "Ana Núñez Ibáñez"},   /* firma otra cosa, que lleva dentro */
    {"mal_impostor", 0, KV_FIRMA_NO_CUADRA, "Ana Núñez Ibáñez"}, /* un diccionario añadido que usa la firma de otro */
    {"mal_final", 0, KV_FIRMA_NO_CUADRA, "Nombre que dice el PDF"}, /* no deja nada detrás del hueco */
    {"vacia", E, KV_FIRMA_NO_CUADRA, NULL},
};

static const char *o(const char *s) { return s ? s : "(nada)"; }

static void casos(const char *dir) {
    kv_doc *d = NULL;
    kv_firma *v = NULL;
    int n = 0, i = 0;
    for (size_t k = 0; k < sizeof(CASOS) / sizeof(*CASOS); k++) {
        const char *f = CASOS[k].fichero;
        if (CASOS[k].marcas & OTRA) {
            i++;
        } else {
            char ruta[1024];
            snprintf(ruta, sizeof(ruta), "%s/%s.pdf", dir, f);
            kv_firmas_liberar(v, n);
            kv_doc_cerrar(d);
            kv_err e;
            d = kv_doc_abrir_clave(ruta, -1, strcmp(f, "cifrada") == 0 ? "clavé" : NULL, &e);
            COMPROBAR(d, "%s: no se abre, %d", f, (int)e);
            i = 0;
            n = kv_doc_firmas(d, &v);
            bool sigue = k + 1 < sizeof(CASOS) / sizeof(*CASOS) && CASOS[k + 1].marcas & OTRA;
            COMPROBAR(n == 1 + sigue, "%s: %d firmas", f, n);
            COMPROBAR(kv_doc_rasgos(d) == (KV_DOC_FIRMADO | (strcmp(f, "cifrada") == 0 ? KV_DOC_PROTEGIDO : 0)), "%s: rasgos %d", f, kv_doc_rasgos(d));
        }
        if (i >= n) continue;
        COMPROBAR(v[i].estado == CASOS[k].estado, "%s: estado %d", f, (int)v[i].estado);
        COMPROBAR(v[i].marcas == (CASOS[k].marcas & ~OTRA), "%s: marcas %#x", f, (unsigned)v[i].marcas);
        COMPROBAR(strcmp(o(v[i].firmante), o(CASOS[k].firmante)) == 0, "%s: firma «%s»", f, o(v[i].firmante));
        COMPROBAR(v[i].campo > 0 && v[i].nombre, "%s: sin campo", f);
        COMPROBAR(v[i].pagina == (strcmp(f, "invisible") == 0 || CASOS[k].marcas & F ? -1 : 0), "%s: página %d", f, v[i].pagina);
        COMPROBAR(v[i].n_certificados == 0 || (v[i].certificados[0].n > 100 && v[i].certificados[0].der[0] == 0x30), "%s: certificado", f);
        COMPROBAR(!v[i].sellador == !v[i].certificados_sello, "%s: certificado del sello", f);
    }
    kv_firmas_liberar(v, n);
    kv_doc_cerrar(d);
}

static uint8_t *leer(const char *dir, const char *f, size_t *n) {
    char ruta[1024];
    snprintf(ruta, sizeof(ruta), "%s/%s.pdf", dir, f);
    return leer_fichero(ruta, n);
}

static void datos(const char *dir) {
    size_t n;
    uint8_t *b = leer(dir, "sellada", &n);
    kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
    kv_firma *v;
    int k = kv_doc_firmas(d, &v);
    COMPROBAR(k == 1 && v[0].estado == KV_FIRMA_CUADRA && v[0].marcas == (E | S), "desde memoria");
    if (k == 1) {
        COMPROBAR(strcmp(o(v[0].fecha), "2026-12-01T10:20:30Z") == 0, "fecha %s", o(v[0].fecha));
        COMPROBAR(strcmp(o(v[0].sellador), "Sellador de tiempo") == 0, "sellador %s", o(v[0].sellador));
        COMPROBAR(strcmp(o(v[0].organizacion), "Pruebas, S. L.") == 0 && strcmp(o(v[0].emisor), "Raíz de pruebas") == 0, "%s, %s", o(v[0].organizacion), o(v[0].emisor));
        COMPROBAR(strcmp(o(v[0].motivo), "Conformidad") == 0 && strcmp(o(v[0].lugar), "Bilbao") == 0, "%s, %s", o(v[0].motivo), o(v[0].lugar));
        COMPROBAR(strcmp(o(v[0].desde), "2020-01-01T00:00:00Z") == 0 && strcmp(o(v[0].hasta), "2040-01-01T00:00:00Z") == 0, "%s, %s", o(v[0].desde), o(v[0].hasta));
        COMPROBAR(v[0].largo == (int64_t)n && v[0].n_certificados == 2, "llega a %lld, %d certificados", (long long)v[0].largo, v[0].n_certificados);
        COMPROBAR(v[0].n_certificados_sello == 2 && v[0].certificados_sello[0].der[0] == 0x30, "%d certificados del sello", v[0].n_certificados_sello);
    }
    kv_firmas_liberar(v, k);
    kv_doc_cerrar(d);
    free(b);

    /* lo que se firmó, de un documento ampliado después */
    b = leer(dir, "ampliada", &n);
    d = kv_doc_abrir_memoria(b, n, NULL);
    k = kv_doc_firmas(d, &v);
    char ruta[] = KV_TMP "/kv_firmado_XXXXXX";
    int fd = mkstemp(ruta);
    if (fd < 0) abort();
    close(fd);
    COMPROBAR(k == 1 && kv_doc_copiar_firmado(d, v[0].largo, ruta, -1) == KV_OK, "sacar lo firmado");
    COMPROBAR(kv_doc_copiar_firmado(d, (int64_t)n + 1, ruta, -1) == KV_E_ARGUMENTO && kv_doc_copiar_firmado(d, 0, ruta, -1) == KV_E_ARGUMENTO, "un largo imposible");
    kv_firmas_liberar(v, k);
    kv_doc_cerrar(d);
    free(b);
    d = kv_doc_abrir(ruta, NULL);
    k = kv_doc_firmas(d, &v);
    COMPROBAR(k == 1 && v[0].estado == KV_FIRMA_CUADRA && v[0].marcas == E, "lo firmado, aparte");
    kv_firmas_liberar(v, k);
    kv_doc_cerrar(d);
    unlink(ruta);

    COMPROBAR(kv_doc_firmas(NULL, &v) == -1 && !v, "sin documento");
}

/* Qué se ve distinto desde la primera firma. */
static void distintas(const char *dir, const char *f, const kv_rect *esperada) {
    size_t n;
    uint8_t *b = leer(dir, f, &n);
    kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
    kv_firma *v;
    int k = kv_doc_firmas(d, &v);
    char ruta[] = KV_TMP "/kv_firmado_XXXXXX";
    int fd = mkstemp(ruta);
    if (fd < 0) abort();
    COMPROBAR(k > 0 && kv_doc_copiar_firmado(d, v[0].largo, NULL, fd) == KV_OK, "%s: sacar lo firmado", f);
    kv_doc *a = kv_doc_abrir_fd(fd, NULL);
    kv_rect c = {0};
    int si = kv_doc_comparar(a, 0, d, 0, &c);
    COMPROBAR(si == (esperada ? 1 : 0), "%s: distinta %d", f, si);
    COMPROBAR(!si || !esperada || (c.x0 >= esperada->x0 - 1 && c.y0 >= esperada->y0 - 1 && c.x1 <= esperada->x1 + 1 && c.y1 <= esperada->y1 + 1 && c.x1 > c.x0 + 20),
              "%s: %g %g %g %g", f, (double)c.x0, (double)c.y0, (double)c.x1, (double)c.y1);
    COMPROBAR(kv_doc_comparar(a, 1, d, 0, &c) == 1 && c.x1 == 595.0f, "%s: una página que no está", f);
    COMPROBAR(!kv_doc_comparar(a, 1, d, 1, NULL) && !kv_doc_comparar(NULL, 0, NULL, 0, NULL), "%s: ninguna", f);
    kv_doc_cerrar(a);
    kv_doc_cerrar(d);
    kv_firmas_liberar(v, k);
    close(fd);
    unlink(ruta);
    free(b);
}

/* Con un byte cambiado, la firma no puede cuadrar, salvo en el hueco de la propia firma, que tiene partes sin firmar (los
 * certificados de más y el relleno). Ahí basta con que no se rompa nada, y que no salga otro nombre. */
static void cambiados(const char *dir, const char *f) {
    size_t n, de = 0, a = 0;
    uint8_t *b = leer(dir, f, &n);
    for (size_t i = 0; i + 12 < n && !de; i++)
        if (memcmp(b + i, "/Contents <", 11) == 0) de = i + 11;
    for (a = de; a < n && b[a] != '>'; a++) {}
    size_t fin = a;
    while (fin > de && b[fin - 1] == '0') fin--;
    int miradas = 0;
    for (size_t i = 9; i < n; i += SALTO) {
        if (i > fin + 4 && i < a) i = a;
        uint8_t antes = b[i];
        b[i] = i >= de && i < a ? (uint8_t)(antes == '7' ? '8' : '7') : (uint8_t)(antes ^ (1 << i % 7));
        kv_doc *d = kv_doc_abrir_memoria(b, n, NULL);
        kv_firma *v;
        int k = d ? kv_doc_firmas(d, &v) : 0;
        for (int j = 0; j < k; j++) {
            miradas++;
            bool dentro = i >= de && i < a;
            COMPROBAR(v[j].estado != KV_FIRMA_CUADRA || dentro, "%s: cuadra con el byte %zu cambiado", f, i);
            COMPROBAR(v[j].estado != KV_FIRMA_CUADRA || strstr("Ana Núñez Ibáñez, Curva P-256", o(v[j].firmante)), "%s: con el byte %zu, «%s»", f, i, o(v[j].firmante));
        }
        if (k) kv_firmas_liberar(v, k);
        kv_doc_cerrar(d);
        b[i] = antes;
    }
    COMPROBAR(miradas > (int)(n / 4 / SALTO), "%s: solo %d", f, miradas);
    free(b);
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    casos(argv[1]);
    datos(argv[1]);
    distintas(argv[1], "ampliada", NULL);
    distintas(argv[1], "dos", &(kv_rect){60, 722, 290, 782});
    cambiados(argv[1], "rsa");
    cambiados(argv[1], "p256");
    cambiados(argv[1], "sellada");
    if (fallos == 0) puts("firmas: bien");
    return fallos != 0;
}
