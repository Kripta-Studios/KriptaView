/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las firmas digitales: el núcleo dice si cuadran con lo que hay, y Windows si conoce a quien da el certificado. Son dos cosas
 * distintas y se dicen por separado. No se pregunta nada por Internet. */
#include "aplicacion.h"

#include <wincrypt.h>

enum { CONFIA, NO_CONFIA, SIN_SABER };
struct Firma { Txt nombre, lineas; int estado; int64_t largo; bool entero; int confianza; };
static Vec<Firma> lista;
static bool leyendo, ilegibles;

static bool momento(const char *iso, FILETIME *f) {
    SYSTEMTIME s = {};
    int a, m, d, h = 0, k = 0, g = 0, zh = 0, zm = 0;
    char signo = 'Z';
    if (!iso || sscanf(iso, "%4d-%2d-%2dT%2d:%2d:%2d%c%2d:%2d", &a, &m, &d, &h, &k, &g, &signo, &zh, &zm) < 3) return false;
    s.wYear = WORD(a);
    s.wMonth = WORD(m);
    s.wDay = WORD(d);
    s.wHour = WORD(h);
    s.wMinute = WORD(k);
    s.wSecond = WORD(g);
    if (!SystemTimeToFileTime(&s, f)) return false;
    ULARGE_INTEGER u = {{f->dwLowDateTime, f->dwHighDateTime}};
    int64_t z = (zh * 60 + zm) * int64_t(600000000);
    u.QuadPart = ULONGLONG(int64_t(u.QuadPart) - (signo == '+' ? z : signo == '-' ? -z : 0));
    f->dwLowDateTime = u.LowPart;
    f->dwHighDateTime = u.HighPart;
    return true;
}

/* Para firmar documentos: los fines de RFC 9336, Microsoft y Adobe, el de correo, que es el que ponían antes, o cualquiera */
static bool vale_para_firmar(PCCERT_CONTEXT c, bool sello) {
    BYTE uso[2] = {};
    if (CertGetIntendedKeyUsage(X509_ASN_ENCODING, c->pCertInfo, uso, 2) && !(uso[0] & (CERT_DIGITAL_SIGNATURE_KEY_USAGE | CERT_NON_REPUDIATION_KEY_USAGE))) return false;
    DWORD n = 0;
    if (!CertGetEnhancedKeyUsage(c, CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG, nullptr, &n)) return GetLastError() == DWORD(CRYPT_E_NOT_FOUND) && !sello;
    CERT_ENHKEY_USAGE *u = static_cast<CERT_ENHKEY_USAGE *>(pedir(n));
    bool r = false;
    if (CertGetEnhancedKeyUsage(c, CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG, u, &n)) {
        static const char *const VALEN[] = {"1.3.6.1.5.5.7.3.36", "1.3.6.1.4.1.311.10.3.12", "1.2.840.113583.1.1.5", "2.5.29.37.0", "1.3.6.1.5.5.7.3.4"};
        for (DWORD i = 0; i < u->cUsageIdentifier; i++) {
            if (sello) r |= !strcmp(u->rgpszUsageIdentifier[i], "1.3.6.1.5.5.7.3.8");
            else for (const char *v : VALEN) r |= !strcmp(u->rgpszUsageIdentifier[i], v);
        }
    }
    free(u);
    return r;
}

static int confianza(const kv_certificado *v, int n, bool sello, const FILETIME *cuando) {
    if (n < 1) return SIN_SABER;
    HCERTSTORE s = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, CERT_STORE_CREATE_NEW_FLAG, nullptr);
    PCCERT_CONTEXT c = nullptr;
    for (int i = 0; i < n && s; i++)
        CertAddEncodedCertificateToStore(s, X509_ASN_ENCODING, v[i].der, DWORD(v[i].n), CERT_STORE_ADD_USE_EXISTING, i ? nullptr : &c);
    int r = SIN_SABER;
    if (c) {
        CERT_CHAIN_PARA p = {};
        p.cbSize = sizeof(p);
        PCCERT_CHAIN_CONTEXT k = nullptr;
        FILETIME f = {};
        if (cuando) f = *cuando;
        if (CertGetCertificateChain(nullptr, c, cuando ? &f : nullptr, s, &p, CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL | CERT_CHAIN_DISABLE_AIA, nullptr, &k)) {
            r = k->TrustStatus.dwErrorStatus == CERT_TRUST_NO_ERROR && vale_para_firmar(c, sello) ? CONFIA : NO_CONFIA;
            CertFreeCertificateChain(k);
        }
        CertFreeCertificateContext(c);
    }
    if (s) CertCloseStore(s, 0);
    return r;
}

static float montar(float x, float y0, float w) {
    float y = y0 + 4, a = w - 48;
    Pieza &q = p_texto(caja(x + 24, y, a, 28), t(T_firmas), 18, C_TEXTO, P_MEDIO);
    q.rol = R_TITULO;
    y += 40;
    if (leyendo || !lista.n) {
        p_texto(caja(x + 24, y, a, 40), t(leyendo ? T_cargando : ilegibles ? T_firma_ilegibles : T_firma_sin_firmas), 15, C_SUAVE);
        return y - y0 + 56;
    }
    for (int i = 0; i < lista.n; i++) {
        Firma &f = lista[i];
        const wchar_t *e = t(f.estado == KV_FIRMA_CUADRA ? T_firma_cuadra : f.estado == KV_FIRMA_NO_CUADRA ? T_firma_no_cuadra : T_firma_sin_comprobar);
        float h1 = medir(f.nombre, 16, true, a - 32).height, h2 = medir(e, 14, true, a - 32).height, h3 = medir(f.lineas, 13, false, a - 32).height;
        float alto = 16 + h1 + 4 + h2 + 4 + h3 + (f.entero || f.largo <= 0 ? 16 : 60);
        Pieza &b = pieza(0, R_NADA, caja(x + 24, y, a, alto));
        b.fondo = C_ALTA;
        b.radio = 16;
        float z = y + 16;
        p_texto(caja(x + 40, z, a - 32, h1), f.nombre, 16, C_TEXTO, P_MEDIO | P_LINEAS);
        z += h1 + 4;
        p_texto(caja(x + 40, z, a - 32, h2), e, 14, f.estado == KV_FIRMA_NO_CUADRA ? C_ERROR : C_TEXTO, P_MEDIO | P_LINEAS);
        z += h2 + 4;
        p_texto(caja(x + 40, z, a - 32, h3), f.lineas, 13, C_SUAVE, P_LINEAS | P_ARRIBA);
        z += h3;
        if (!f.entero && f.largo > 0) {
            const wchar_t *s = t(T_firma_ver);
            p_boton(N_FILAS + unsigned(i), caja(x + 32, z + 8, menor(a - 16, medir(s, 15, true, 0).width + 32), 40), s, O_FIRMA_VER, i);
        }
        y += alto + 12;
    }
    return y - y0 + 4;
}

void hoja_firmas() {
    if (leyendo) return;
    leyendo = true;
    for (Firma &f : lista) f.nombre = f.lineas = L"";
    lista.vaciar();
    struct R { kv_firma *v; int n, *c, *cs; } *r = new R();
    Doc *d = lec.doc;
    doc_tomar(d);
    hoja_abrir(T_firmas, montar, 520);
    fondo([d, r] {
        r->n = kv_doc_firmas(d->d, &r->v);
        r->c = static_cast<int *>(pedir(size_t(mayor(r->n, 0) + 1) * sizeof(int)));
        r->cs = static_cast<int *>(pedir(size_t(mayor(r->n, 0) + 1) * sizeof(int)));
        for (int i = 0; i < r->n; i++) {
            kv_firma &f = r->v[i];
            FILETIME m;
            r->cs[i] = confianza(f.certificados_sello, f.n_certificados_sello, true, nullptr);
            /* en la fecha del sello, si quien lo pone es de fiar; la que dice quien firma no prueba nada */
            bool con = f.marcas & KV_FIRMA_SELLO_TIEMPO && r->cs[i] == CONFIA && momento(f.fecha, &m);
            r->c[i] = f.estado == KV_FIRMA_CUADRA ? confianza(f.certificados, f.n_certificados, f.marcas & KV_FIRMA_SOLO_FECHA, con ? &m : nullptr) : SIN_SABER;
        }
        doc_dejar(d);
    }, [d, r] {
        leyendo = false;
        ilegibles = r->n < 0;
        for (int i = 0; i < r->n && d == lec.doc; i++) {
            const kv_firma &f = r->v[i];
            Firma &x = lista.mas();
            Txt q = a16(f.firmante), org = a16(f.organizacion), s;
            if (q.vacio()) q = a16(f.nombre);
            x.nombre = q.vacio() ? Txt(t(T_firmas)) : org.vacio() || !wcscmp(org, q) ? q : forma(L"%ls (%ls)", static_cast<const wchar_t *>(q), static_cast<const wchar_t *>(org));
            x.estado = f.estado;
            x.largo = f.largo;
            x.entero = f.marcas & KV_FIRMA_ENTERO;
            x.confianza = r->c[i];
            auto linea = [&s](const wchar_t *o) { s = s.vacio() ? Txt(o) : forma(L"%ls\n%ls", static_cast<const wchar_t *>(s), o); };
            auto con = [&linea](Id id, const char *v) { if (v && *v) linea(forma(t(id), static_cast<const wchar_t *>(a16(v)))); };
            if (f.estado == KV_FIRMA_CUADRA) linea(t(x.confianza == CONFIA ? T_firma_confianza : T_firma_sin_confianza));
            if (!x.entero) linea(t(T_firma_despues));
            if (f.marcas & KV_FIRMA_DEBIL) linea(t(T_firma_debil));
            if (f.marcas & KV_FIRMA_FUERA_DE_FECHA) linea(t(T_firma_fecha));
            con(T_firma_emisor, f.emisor);
            if (f.fecha) {
                Txt z = a16(f.fecha);
                bool utc = z.largo() && z[z.largo() - 1] == L'Z';
                linea(forma(utc ? L"%ls (UTC)" : L"%ls", static_cast<const wchar_t *>(fecha_dicha(z))));
            }
            if (f.marcas & KV_FIRMA_SELLO_TIEMPO) con(T_firma_sellado, f.sellador);
            con(T_firma_motivo, f.motivo);
            x.lineas = s;
        }
        if (r->v) kv_firmas_liberar(r->v, r->n);
        free(r->c);
        free(r->cs);
        delete r;
        repintar();
    });
}

/* El documento tal como estaba al firmarlo, en otro fichero */
void firma_ver(int i) {
    if (i < 0 || i >= lista.n) return;
    int64_t largo = lista[i].largo;
    Txt n = lec.nombre, ruta;
    int k = n.largo();
    if (k > 4 && !_wcsicmp(static_cast<const wchar_t *>(n) + k - 4, L".pdf")) n.s[k - 4] = 0;
    if (!elegir_sitio(forma(en_ingles ? L"%ls (as signed).pdf" : L"%ls (firmado).pdf", static_cast<const wchar_t *>(n)), true, carpeta_de(lec.ruta), &ruta)) return;
    struct R { Txt ruta; kv_err e; } *r = new R();
    r->ruta = ruta;
    Doc *d = lec.doc;
    doc_tomar(d);
    fondo([d, r, largo] {
        char *s = a8(r->ruta);
        r->e = kv_doc_copiar_firmado(d->d, largo, s, -1);
        free(s);
        doc_dejar(d);
    }, [r] {
        avisar(t(r->e == KV_OK ? T_guardado : T_no_guardado), r->e != KV_OK);
        delete r;
    }, SAL_ESPERA);
}
