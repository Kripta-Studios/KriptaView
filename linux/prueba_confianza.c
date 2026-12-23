/* SPDX-License-Identifier: AGPL-3.0-only */
/* Almacén y certificados efímeros. No se toca la configuración del equipo. */
#include "confianza.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXIGIR(x) do { if (!(x)) { \
    fprintf(stderr, "Línea %d, no se cumple %s\n", __LINE__, #x); \
    exit(1); \
} } while (0)

#if defined(KV_CONFIANZA) && !defined(KV_SIN_BIBLIOTECA)

#include <openssl/x509v3.h>

typedef struct ejemplo {
    X509 *crt;
    EVP_PKEY *clave;
    unsigned char *datos;
    size_t largo;
} ejemplo;

static void extension(X509 *c, int id, const char *valor) {
    X509_EXTENSION *e = X509V3_EXT_nconf_nid(NULL, NULL, id, valor);
    EXIGIR(e && X509_add_ext(c, e, -1) == 1);
    X509_EXTENSION_free(e);
}

static ejemplo emitir(const ejemplo *emisor, const char *nombre, bool ca,
                      const char *fin, const char *uso, bool pasado) {
    static long serie;
    ejemplo e = {0};
    X509 *c = e.crt = X509_new();
    e.clave = EVP_PKEY_Q_keygen(NULL, NULL, "EC", "prime256v1");
    EXIGIR(c && e.clave);
    EXIGIR(X509_set_version(c, 2));
    EXIGIR(X509_set_pubkey(c, e.clave));
    EXIGIR(ASN1_INTEGER_set(X509_get_serialNumber(c), ++serie));
    X509_NAME *sujeto = X509_NAME_new();
    EXIGIR(sujeto);
    EXIGIR(X509_NAME_add_entry_by_txt(sujeto, "CN", MBSTRING_ASC,
                                      (const unsigned char *)nombre, -1, -1, 0));
    EXIGIR(X509_set_subject_name(c, sujeto));
    X509_NAME_free(sujeto);
    EXIGIR(X509_set_issuer_name(c, X509_get_subject_name(emisor ? emisor->crt : c)));
    EXIGIR(X509_gmtime_adj(X509_getm_notBefore(c), -86400));
    EXIGIR(X509_gmtime_adj(X509_getm_notAfter(c), pasado ? -3600 : 86400));
    extension(c, NID_basic_constraints, ca ? "critical,CA:TRUE" : "critical,CA:FALSE");
    if (uso) extension(c, NID_key_usage, uso);
    if (fin) extension(c, NID_ext_key_usage, fin);
    EXIGIR(X509_sign(c, emisor ? emisor->clave : e.clave, EVP_sha256()) > 0);
    int n = i2d_X509(c, &e.datos);
    EXIGIR(n > 0);
    e.largo = (size_t)n;
    return e;
}

static void soltar(ejemplo e) {
    EVP_PKEY_free(e.clave);
    X509_free(e.crt);
    OPENSSL_free(e.datos);
}

static kv_certificado der(ejemplo e) {
    return (kv_certificado){e.datos, e.largo};
}

static void probar(void) {
    const char *documento = "1.3.6.1.5.5.7.3.36";
    const char *firma = "digitalSignature";
    ejemplo raiz = emitir(NULL, "Raiz de ensayo", true, NULL, "keyCertSign", false);
    ejemplo ca = emitir(&raiz, "Intermedia de ensayo", true, NULL, "keyCertSign", false);
    ejemplo autora = emitir(&ca, "Autora", false, documento, firma, false);
    ejemplo web = emitir(&ca, "Servidor", false, "serverAuth", firma, false);
    ejemplo tiempo = emitir(&ca, "Hora", false, "critical,timeStamping", firma, false);
    ejemplo pasado = emitir(&ca, "Anterior", false, documento, firma, true);
    ejemplo otro = emitir(&ca, "Otro uso", false, NULL, "keyAgreement", false);
    ejemplo generico = emitir(&ca, "Sin uso especial", false, NULL, "nonRepudiation", false);

    almacen_local a = X509_STORE_new();
    EXIGIR(a);
    kv_certificado v[] = {der(autora), der(ca), der(raiz)};
    EXIGIR(consultar_cadena(a, v, 3, false, NULL) != CA_LOCAL);
    EXIGIR(X509_STORE_add_cert(a, raiz.crt));
    EXIGIR(consultar_cadena(a, v, 1, false, NULL) == CA_DESCONOCIDA);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_LOCAL);
    EXIGIR(consultar_cadena(a, v, 2, true, NULL) == CA_USO);
    EXIGIR(consultar_cadena(a, v, 3, false, NULL) == CA_LOCAL);
    v[0] = der(web);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_USO);
    v[0] = der(tiempo);
    EXIGIR(consultar_cadena(a, v, 2, true, NULL) == CA_LOCAL);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_USO);
    v[0] = der(pasado);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_FECHA);
    time_t cuando = time(NULL)-7200;
    EXIGIR(consultar_cadena(a, v, 2, false, &cuando) == CA_LOCAL);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_FECHA);
    v[0] = der(otro);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_USO);
    v[0] = der(generico);
    EXIGIR(consultar_cadena(a, v, 2, false, NULL) == CA_LOCAL);
    const struct { const char *uso; confianza previsto; } casos[] = {
        {"1.3.6.1.4.1.311.10.3.12", CA_LOCAL}, {"1.2.840.113583.1.1.5", CA_LOCAL},
        {"emailProtection", CA_CORREO}, {"clientAuth,emailProtection", CA_CORREO},
        {"clientAuth,1.3.6.1.4.1.311.10.3.12,1.2.840.113583.1.1.5", CA_LOCAL}, {"clientAuth", CA_USO}
    };
    for (size_t i = 0; i < sizeof(casos)/sizeof(casos[0]); ++i) {
        ejemplo e = emitir(&ca, "Uso ampliado", false, casos[i].uso, firma, false);
        v[0] = der(e);
        EXIGIR(consultar_cadena(a, v, 2, false, NULL) == casos[i].previsto);
        soltar(e);
    }
    EXIGIR(consultar_cadena(a, NULL, 0, false, NULL) == CA_SIN_COMPROBAR);
    cerrar_almacen(a);
    soltar(generico); soltar(otro); soltar(pasado); soltar(tiempo);
    soltar(web); soltar(autora); soltar(ca); soltar(raiz);
}
#endif

int main(void) {
    EXIGIR(consultar_cadena(NULL, NULL, 0, false, NULL) == CA_SIN_COMPROBAR);
#if defined(KV_CONFIANZA) && !defined(KV_SIN_BIBLIOTECA)
    probar();
    puts("Aceptar la autoridad local solo para el uso y la fecha correspondientes.");
#else
    EXIGIR(!abrir_almacen());
    puts("Sin biblioteca, la autoridad queda sin comprobar.");
#endif
    cerrar_almacen(NULL);
    return 0;
}
