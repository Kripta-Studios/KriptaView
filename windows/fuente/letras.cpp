/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las letras chinas, japonesas y coreanas que un PDF no lleva dentro. El motor ya conoce las de Windows por su ruta; DirectWrite da las
 * instaladas en otra carpeta, las de la cuenta del usuario y las de las letras raras. */
#include "ventana.h"

namespace {

enum { ESCRITURAS = 4 };
const wchar_t *const IDIOMA[ESCRITURAS] = {L"ja-JP", L"zh-Hans", L"zh-Hant", L"ko-KR"};
/* por escritura, con el orden de KV_LETRA_: palo seco y con serifa */
const wchar_t *const FAMILIA[ESCRITURAS][2] = {{L"Yu Gothic", L"Yu Mincho"}, {L"Microsoft YaHei", L"SimSun"},
                                               {L"Microsoft JhengHei", L"MingLiU"}, {L"Malgun Gothic", L"Batang"}};

IDWriteFactory3 *fabrica_letras; /* propia, y no se suelta: puede haber hilos dibujando al salir */

/* Una sola letra en un idioma: lo que pide MapCharacters. Vive en la pila mientras dura la llamada. */
struct Una : IDWriteTextAnalysisSource {
    wchar_t s[2];
    UINT32 n;
    const wchar_t *idioma;
    Una(uint32_t u, const wchar_t *i) : s{}, n(u > 0xFFFF ? 2 : 1), idioma(i) {
        s[0] = wchar_t(u > 0xFFFF ? 0xD7C0 + (u >> 10) : u);
        s[1] = wchar_t(0xDC00 + (u & 0x3FF));
    }
    virtual ~Una() = default;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **p) override {
        const bool mia = id == __uuidof(IUnknown) || id == __uuidof(IDWriteTextAnalysisSource);
        *p = mia ? this : nullptr;
        return mia ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 en, const WCHAR **t, UINT32 *cuantos) override {
        *t = en < n ? s + en : nullptr;
        *cuantos = en < n ? n - en : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 en, const WCHAR **t, UINT32 *cuantos) override {
        *t = en && en <= n ? s : nullptr;
        *cuantos = en <= n ? en : 0;
        return S_OK;
    }
    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override { return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT; }
    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 en, UINT32 *cuantos, const WCHAR **nombre) override {
        *cuantos = en < n ? n - en : 0;
        *nombre = idioma;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 en, UINT32 *cuantos, IDWriteNumberSubstitution **p) override {
        *cuantos = en < n ? n - en : 0;
        *p = nullptr;
        return S_OK;
    }
};

/* Su fichero, si tiene la letra y es de los que lee el motor. */
bool fichero(IDWriteFont *f, uint32_t u, kv_letra *l) {
    BOOL hay = FALSE;
    Com<IDWriteFontFace> cara;
    if (FAILED(f->HasCharacter(u, &hay)) || !hay || FAILED(f->CreateFontFace(cara.sale()))) return false;
    const DWRITE_FONT_FACE_TYPE t = cara->GetType();
    if (t != DWRITE_FONT_FACE_TYPE_CFF && t != DWRITE_FONT_FACE_TYPE_TRUETYPE && t != DWRITE_FONT_FACE_TYPE_TRUETYPE_COLLECTION) return false;
    UINT32 n = 1, letras_ruta = 0, k = 0;
    const void *clave = nullptr;
    Com<IDWriteFontFile> fich;
    Com<IDWriteFontFileLoader> quien;
    Com<IDWriteLocalFontFileLoader> local; /* las que no son de este equipo no tienen ruta */
    wchar_t ruta[1024];
    if (FAILED(cara->GetFiles(&n, fich.sale())) || !fich.p || FAILED(fich->GetReferenceKey(&clave, &k)) || FAILED(fich->GetLoader(quien.sale())) ||
        FAILED(quien->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void **>(local.sale()))) ||
        FAILED(local->GetFilePathLengthFromKey(clave, k, &letras_ruta)) || letras_ruta >= 1024 || FAILED(local->GetFilePathFromKey(clave, k, ruta, 1024))) return false;
    char *s = a8(ruta);
    const bool cabe = strlen(s) < sizeof(l->ruta);
    if (cabe) memcpy(l->ruta, s, strlen(s) + 1);
    free(s);
    l->cara = int(cara->GetIndex());
    return cabe;
}

/* Desde los hilos que dibujan: la fábrica de DirectWrite se puede usar desde varios. */
int dar(int escritura, int estilo, uint32_t u, kv_letra *l) {
    if (escritura < 0 || escritura >= ESCRITURAS || !fabrica_letras) return 0;
    const wchar_t *familia = FAMILIA[escritura][estilo & KV_LETRA_CON_SERIFA ? 1 : 0];
    const DWRITE_FONT_WEIGHT peso = estilo & KV_LETRA_NEGRITA ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
    Com<IDWriteFontCollection> todas;
    if (FAILED(static_cast<IDWriteFactory *>(fabrica_letras)->GetSystemFontCollection(todas.sale(), FALSE))) return 0;
    UINT32 i = 0;
    BOOL hay = FALSE;
    Com<IDWriteFontFamily> esa;
    Com<IDWriteFont> f;
    if (SUCCEEDED(todas->FindFamilyName(familia, &i, &hay)) && hay && SUCCEEDED(todas->GetFontFamily(i, esa.sale())) &&
        SUCCEEDED(esa->GetFirstMatchingFont(peso, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, f.sale())) && fichero(f.p, u, l)) return 1;
    /* y si no, la que usaría Windows en ese idioma */
    Com<IDWriteFontFallback> otras;
    Com<IDWriteFont> g;
    Una una(u, IDIOMA[escritura]);
    UINT32 cuantos = 0;
    FLOAT escala = 1;
    return SUCCEEDED(fabrica_letras->GetSystemFontFallback(otras.sale())) &&
           SUCCEEDED(otras->MapCharacters(&una, 0, una.n, todas.p, familia, peso, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, &cuantos, g.sale(), &escala)) &&
           g.p && fichero(g.p, u, l);
}

} /* namespace */

void letras_del_sistema() {
    fabrica_letras = letras();
    if (!fabrica_letras) return;
    fabrica_letras->AddRef();
    kv_fuentes_pedir(dar);
}

#ifdef KV_PRUEBAS_UI
int letra_del_sistema(int escritura, int estilo, uint32_t u, kv_letra *l) { return dar(escritura, estilo, u, l); }
#endif
