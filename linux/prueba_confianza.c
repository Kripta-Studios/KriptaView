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

#include <gnutls/x509.h>
#include <openssl/x509v3.h>

typedef struct ejemplo {
    gnutls_x509_crt_t crt;
    gnutls_x509_privkey_t clave;
    gnutls_datum_t der;
} ejemplo;

static ejemplo emitir(const ejemplo *emisor, const char *nombre, bool ca, const char *fin, unsigned uso, bool pasado) {
    static unsigned char serie;
    ejemplo e = {0};
    gnutls_x509_crt_t c;
    EXIGIR(!gnutls_x509_privkey_init(&e.clave));
    EXIGIR(!gnutls_x509_privkey_generate(e.clave, GNUTLS_PK_ECDSA, GNUTLS_CURVE_TO_BITS(GNUTLS_ECC_CURVE_SECP256R1), 0));
    EXIGIR(!gnutls_x509_crt_init(&c));
    EXIGIR(!gnutls_x509_crt_set_version(c, 3));
    EXIGIR(!gnutls_x509_crt_set_key(c, e.clave));
    serie++;
    EXIGIR(!gnutls_x509_crt_set_serial(c, &serie, 1));
    EXIGIR(!gnutls_x509_crt_set_dn_by_oid(c, GNUTLS_OID_X520_COMMON_NAME, 0, nombre, (unsigned)strlen(nombre)));
    time_t ahora = time(NULL);
    EXIGIR(!gnutls_x509_crt_set_activation_time(c, ahora-86400));
    EXIGIR(!gnutls_x509_crt_set_expiration_time(c, ahora+(pasado ? -3600 : 86400)));
    EXIGIR(!gnutls_x509_crt_set_basic_constraints(c, ca, -1));
    if (uso) EXIGIR(!gnutls_x509_crt_set_key_usage(c, uso));
    if (fin) EXIGIR(!gnutls_x509_crt_set_key_purpose_oid(c, fin, 1));
    EXIGIR(!gnutls_x509_crt_sign2(c, emisor ? emisor->crt : c, emisor ? emisor->clave : e.clave, GNUTLS_DIG_SHA256, 0));
    EXIGIR(!gnutls_x509_crt_export2(c, GNUTLS_X509_FMT_DER, &e.der));
    gnutls_x509_crt_deinit(c);
    EXIGIR(!gnutls_x509_crt_init(&e.crt));
    EXIGIR(!gnutls_x509_crt_import(e.crt, &e.der, GNUTLS_X509_FMT_DER));
    return e;
}

static void soltar(ejemplo e) {
    gnutls_x509_privkey_deinit(e.clave);
    gnutls_x509_crt_deinit(e.crt);
    gnutls_free(e.der.data);
}

static kv_certificado der(ejemplo e) {
    return (kv_certificado){e.der.data, e.der.size};
}

static void probar(void) {
    const char *documento = "1.3.6.1.5.5.7.3.36";
    const unsigned firma = GNUTLS_KEY_DIGITAL_SIGNATURE;
    ejemplo raiz = emitir(NULL, "Raiz de ensayo", true, NULL, GNUTLS_KEY_KEY_CERT_SIGN, false);
    ejemplo ca = emitir(&raiz, "Intermedia de ensayo", true, NULL, GNUTLS_KEY_KEY_CERT_SIGN, false);
    ejemplo autora = emitir(&ca, "Autora", false, documento, firma, false);
    ejemplo web = emitir(&ca, "Servidor", false, GNUTLS_KP_TLS_WWW_SERVER, firma, false);
    ejemplo tiempo = emitir(&ca, "Hora", false, GNUTLS_KP_TIME_STAMPING, firma, false);
    ejemplo pasado = emitir(&ca, "Anterior", false, documento, firma, true);
    ejemplo otro = emitir(&ca, "Otro uso", false, NULL, GNUTLS_KEY_KEY_AGREEMENT, false);
    ejemplo generico = emitir(&ca, "Sin uso especial", false, NULL, GNUTLS_KEY_NON_REPUDIATION, false);

    almacen_local a = X509_STORE_new();
    EXIGIR(a);
    kv_certificado v[] = {der(autora), der(ca), der(raiz)};
    EXIGIR(consultar_cadena(a, v, 3, false, NULL) != CA_LOCAL);
    const unsigned char *p = raiz.der.data;
    X509 *origen = d2i_X509(NULL, &p, raiz.der.size);
    EXIGIR(origen && X509_STORE_add_cert(a, origen));
    X509_free(origen);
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
