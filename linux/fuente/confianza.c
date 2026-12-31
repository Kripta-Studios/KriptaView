/* SPDX-License-Identifier: AGPL-3.0-only */
/* Confianza local. El núcleo comprueba por separado la coincidencia entre
 * la firma y los bytes del PDF. No se descargan certificados, listas de
 * revocación ni respuestas OCSP. */
#include "confianza.h"

#ifdef KV_CONFIANZA
#include <dlfcn.h>
#include <limits.h>
#include <openssl/x509v3.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* El visor también funciona cuando solo está instalado GTK. libcrypto
 * se abre una vez, al pedir la primera comprobación de certificados.
 * Los tipos proceden de las cabeceras públicas de la biblioteca. */
#ifndef KV_LIB_CRYPTO
#define A_TEXTO_(x) #x
#define A_TEXTO(x) A_TEXTO_(x)
#define KV_LIB_CRYPTO "libcrypto.so." A_TEXTO(OPENSSL_VERSION_MAJOR)
#endif
#define FUNCIONES(X) \
    X(X509_STORE_new) X(X509_STORE_free) X(X509_STORE_set_default_paths) \
    X(X509_STORE_CTX_new) X(X509_STORE_CTX_init) X(X509_STORE_CTX_free) \
    X(X509_STORE_CTX_set_time) X(X509_STORE_CTX_get0_chain) X(X509_STORE_CTX_get_error) \
    X(X509_STORE_CTX_set_purpose) X(X509_verify_cert) X(d2i_X509) X(X509_free) \
    X(X509_get_key_usage) X(X509_get_ext_d2i) X(EXTENDED_KEY_USAGE_free) X(OBJ_obj2txt) \
    X(OPENSSL_sk_new_null) X(OPENSSL_sk_push) X(OPENSSL_sk_free) X(OPENSSL_sk_num) X(OPENSSL_sk_value)

static struct {
#define DECLARAR(f) __typeof__(f) *f;
    FUNCIONES(DECLARAR)
#undef DECLARAR
    bool lista;
} api;

static pthread_once_t una = PTHREAD_ONCE_INIT;

static void cargar(void) {
    void *lib = dlopen(KV_LIB_CRYPTO, RTLD_LOCAL | RTLD_NOW);
    if (!lib) return;
#define CARGAR(f) do { \
    void *p = dlsym(lib, #f); \
    if (!p) { dlclose(lib); return; } \
    _Static_assert(sizeof(api.f) == sizeof(p), "tamaño de puntero"); \
    memcpy(&api.f, &p, sizeof(p)); \
} while (0);
    FUNCIONES(CARGAR)
#undef CARGAR
    api.lista = true;
}

static bool disponible(void) {
    return !pthread_once(&una, cargar) && api.lista;
}

almacen_local abrir_almacen(void) {
    if (!disponible()) return NULL;
    almacen_local a = api.X509_STORE_new();
    if (a && api.X509_STORE_set_default_paths(a) != 1) { cerrar_almacen(a); return NULL; }
    return a;
}

void cerrar_almacen(almacen_local a) {
    if (a) api.X509_STORE_free(a);
}

/* La firma de documentos tiene identificadores propios en RFC 9336,
 * Microsoft y Adobe. Separar el antiguo uso para correo cuando no haya
 * otro documental. La biblioteca valida el propósito del sello de tiempo. */
static confianza uso_documental(X509 *cert) {
    int critico = -1;
    EXTENDED_KEY_USAGE *fines = api.X509_get_ext_d2i(cert, NID_ext_key_usage, &critico, NULL);
    if (!fines) return critico == -1 ? CA_LOCAL : CA_SIN_COMPROBAR;
    const OPENSSL_STACK *pila = (const OPENSSL_STACK *)fines;
    confianza uso = CA_USO;
    for (int i = 0; i < api.OPENSSL_sk_num(pila); i++) {
        char oid[64];
        int n = api.OBJ_obj2txt(oid, sizeof(oid), api.OPENSSL_sk_value(pila, i), 1);
        if (n <= 0 || n >= (int)sizeof(oid)) continue;
        if (!strcmp(oid, "1.3.6.1.5.5.7.3.36") || !strcmp(oid, "1.3.6.1.4.1.311.10.3.12") ||
            !strcmp(oid, "1.2.840.113583.1.1.5") || !strcmp(oid, "2.5.29.37.0")) {
            uso = CA_LOCAL;
            break;
        }
        if (!strcmp(oid, "1.3.6.1.5.5.7.3.4")) uso = CA_CORREO;
    }
    api.EXTENDED_KEY_USAGE_free(fines);
    return uso;
}

static confianza comprobar(X509_STORE_CTX *ctx, bool sello, const time_t *momento) {
    if (momento) api.X509_STORE_CTX_set_time(ctx, 0, *momento);
    if (sello && !api.X509_STORE_CTX_set_purpose(ctx, X509_PURPOSE_TIMESTAMP_SIGN)) return CA_SIN_COMPROBAR;
    int r = api.X509_verify_cert(ctx);
    if (r < 0) return CA_SIN_COMPROBAR;
    if (r != 1) switch (api.X509_STORE_CTX_get_error(ctx)) {
        case X509_V_ERR_CERT_REVOKED: return CA_REVOCADO;
        case X509_V_ERR_INVALID_PURPOSE: return CA_USO;
        case X509_V_ERR_CERT_NOT_YET_VALID: case X509_V_ERR_CERT_HAS_EXPIRED: return CA_FECHA;
        case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT: case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
        case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT: case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
            return CA_DESCONOCIDA;
        default: return CA_RECHAZADO;
    }
    const OPENSSL_STACK *cadena = (const OPENSSL_STACK *)api.X509_STORE_CTX_get0_chain(ctx);
    if (!cadena || api.OPENSSL_sk_num(cadena) < 1) return CA_SIN_COMPROBAR;
    X509 *titular = api.OPENSSL_sk_value(cadena, 0);
    if (!(api.X509_get_key_usage(titular) & (KU_DIGITAL_SIGNATURE | KU_NON_REPUDIATION))) return CA_USO;
    confianza uso = CA_LOCAL;
    if (!sello) for (int i = 0; i < api.OPENSSL_sk_num(cadena); i++) {
        confianza actual = uso_documental(api.OPENSSL_sk_value(cadena, i));
        if (actual == CA_USO || actual == CA_SIN_COMPROBAR) return actual;
        if (actual == CA_CORREO) uso = actual;
    }
    return uso;
}

confianza consultar_cadena(almacen_local a, const kv_certificado *certs, int n, bool sello, const time_t *momento) {
    if (!a || !certs || n < 1 || !disponible()) return CA_SIN_COMPROBAR;
    confianza resultado = CA_SIN_COMPROBAR;
    X509_STORE_CTX *ctx = api.X509_STORE_CTX_new();
    OPENSSL_STACK *otros = api.OPENSSL_sk_new_null();
    X509 *primero = NULL;
    if (!ctx || !otros) goto fin;
    for (int i = 0; i < n; ++i) {
        const unsigned char *p = certs[i].der;
        if (!p || !certs[i].n || certs[i].n > LONG_MAX) goto fin;
        X509 *c = api.d2i_X509(NULL, &p, (long)certs[i].n);
        if (!c) goto fin;
        if (p != certs[i].der + certs[i].n || (i && api.OPENSSL_sk_push(otros, c) <= 0)) {
            api.X509_free(c);
            goto fin;
        }
        if (!i) primero = c;
    }
    if (api.X509_STORE_CTX_init(ctx, a, primero, (STACK_OF(X509) *)otros) == 1)
        resultado = comprobar(ctx, sello, momento);
fin:
    api.X509_STORE_CTX_free(ctx);
    api.X509_free(primero);
    if (otros) for (int i = 0; i < api.OPENSSL_sk_num(otros); ++i) api.X509_free(api.OPENSSL_sk_value(otros, i));
    api.OPENSSL_sk_free(otros);
    return resultado;
}

#else

almacen_local abrir_almacen(void) { return NULL; }
void cerrar_almacen(almacen_local a) { (void)a; }
confianza consultar_cadena(almacen_local a, const kv_certificado *certs, int n, bool sello, const time_t *momento) {
    (void)a; (void)certs; (void)n; (void)sello; (void)momento;
    return CA_SIN_COMPROBAR;
}
#endif
