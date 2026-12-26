/* SPDX-License-Identifier: AGPL-3.0-only */
/* La tarjeta gráfica, los colores, las letras y los iconos. */
#include "ventana.h"
#include "ajustes.h"

#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_3.h>

static Com<ID2D1Factory3> d2;
static Com<IDWriteFactory3> dw;
static Com<ID3D11Device> d3;
static Com<ID3D11DeviceContext> d3c;
static Com<ID2D1Device2> dev;
static Com<ID2D1DeviceContext> ctx;
static Com<IDXGISwapChain1> cadena;
static Com<ID2D1Bitmap1> lienzo;
static Com<ID2D1SolidColorBrush> brocha;
static Com<ID2D1StrokeStyle> redondo;
static const wchar_t *familia = L"Segoe UI";
unsigned generacion = 1, perdida = 1;
bool provisional;

ID2D1Factory3 *fabrica() {
    /* de varios hilos: las teselas se sueltan desde los de dibujo */
    if (!d2.p) D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory3), nullptr, d2.vacio());
    return d2;
}

IDWriteFactory3 *letras() {
    if (!dw.p) {
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown **>(dw.sale()));
        Com<IDWriteFontCollection> v;
        UINT32 i = 0;
        BOOL hay = FALSE;
        if (dw.p && SUCCEEDED(static_cast<IDWriteFactory *>(dw.p)->GetSystemFontCollection(v.sale(), FALSE)) && SUCCEEDED(v->FindFamilyName(L"Segoe UI Variable Text", &i, &hay)) && hay)
            familia = L"Segoe UI Variable Text"; /* la de Windows 11 */
    }
    return dw;
}

/* ==================== Colores ==================== */

static bool es_oscuro;
static const uint32_t CLAROS[] = {0x4a4fa3, 0xffffff, 0xe1e0ff, 0x1c1d4f, 0xfbf8ff, 0xf0edf7, 0xe4e1ec, 0x1b1b21, 0x5c5b66, 0xc8c5d0, 0xba1a1a, 0xe3e2e8, 0xffc400, 0xff7a00};
static const uint32_t OSCUROS[] = {0xc0c2ff, 0x1b1f72, 0x33378a, 0xe1e0ff, 0x131318, 0x1f1f25, 0x2e2d35, 0xe5e1e9, 0xb0adb9, 0x47464f, 0xffb4ab, 0x0e0e11, 0xffc400, 0xff7a00};

D2D1_COLOR_F rgb(uint32_t c, float a) { return D2D1::ColorF(c & 0xffffff, a); }

D2D1_COLOR_F color(int c, float a) {
    if (c == C_HALLAZGO) a *= 0.4f;
    if (c == C_HALLAZGO_ACTUAL) a *= 0.6f;
    if (vt.contraste && c < C_HALLAZGO) {
        static const int DE[] = {COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT, COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW,
                                 COLOR_WINDOWTEXT, COLOR_WINDOWTEXT, COLOR_WINDOWTEXT, COLOR_HOTLIGHT, COLOR_WINDOW};
        COLORREF k = GetSysColor(DE[c]);
        return rgb(uint32_t(GetRValue(k)) << 16 | uint32_t(GetGValue(k)) << 8 | GetBValue(k), a);
    }
    return rgb((es_oscuro ? OSCUROS : CLAROS)[c], a);
}

bool oscuro() { return es_oscuro; }

void tema_leer() {
    HIGHCONTRASTW hc = {};
    hc.cbSize = sizeof(hc);
    vt.contraste = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
    BOOL anima = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anima, 0);
    vt.animaciones = anima;
    DWORD claro = 1, k = sizeof(claro);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                 nullptr, &claro, &k);
    es_oscuro = ajustes.aspecto == 2 || (ajustes.aspecto == 0 && !claro);
    if (vt.contraste) {
        COLORREF f = GetSysColor(COLOR_WINDOW);
        es_oscuro = GetRValue(f) + GetGValue(f) + GetBValue(f) < 384;
    }
    if (!vt.h) return;
    BOOL si = es_oscuro;
    DwmSetWindowAttribute(vt.h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &si, sizeof(si));
    D2D1_COLOR_F c = color(C_ALTA);
    COLORREF barra = vt.contraste ? 0xffffffff /* la suya */ : RGB(c.r * 255 + 0.5f, c.g * 255 + 0.5f, c.b * 255 + 0.5f);
    DwmSetWindowAttribute(vt.h, 35 /* DWMWA_CAPTION_COLOR, desde Windows 11 */, &barra, sizeof(barra));
    repintar();
}

/* ==================== Letras ==================== */

IDWriteTextFormat *formato(float tam, bool medio) {
    struct F { float tam; bool medio; IDWriteTextFormat *f; };
    static Vec<F> v;
    for (F &f : v) if (f.tam == tam && f.medio == medio) return f.f;
    F &f = v.mas();
    f.tam = tam;
    f.medio = medio;
    letras()->CreateTextFormat(familia, nullptr, medio ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                               DWRITE_FONT_STRETCH_NORMAL, tam, en_ingles ? L"en" : L"es", &f.f);
    return f.f;
}

IDWriteTextLayout *componer(const wchar_t *s, int n, float tam, bool medio, float w, float h) {
    IDWriteTextLayout *l = nullptr;
    letras()->CreateTextLayout(s, UINT32(n), formato(tam, medio), mayor(w, 0.f), mayor(h, 0.f), &l);
    return l;
}

D2D1_SIZE_F medir(const wchar_t *s, float tam, bool medio, float ancho) {
    IDWriteTextLayout *l = componer(s, int(wcslen(s)), tam, medio, ancho > 0 ? ancho : 1e5f, 1e5f);
    DWRITE_TEXT_METRICS m = {};
    if (l) {
        if (ancho <= 0) l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        l->GetMetrics(&m);
        l->Release();
    }
    return D2D1::SizeF(ceilf(m.widthIncludingTrailingWhitespace), ceilf(m.height));
}

/* «documento…final.pdf» */
static Txt por_medio(const wchar_t *s, int n, float tam, bool medio, float w, float h, bool lineas) {
    auto cabe = [&](const wchar_t *q, int k) {
        IDWriteTextLayout *l = componer(q, k, tam, medio, w, 1e5f);
        if (!l) return true;
        if (!lineas) l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TEXT_METRICS m = {};
        l->GetMetrics(&m);
        l->Release();
        return m.width <= w && m.height <= h + 1;
    };
    Txt r;
    r.poner(s, n);
    if (n < 4 || cabe(s, n)) return r;
    int a = 1, b = n - 1; /* cuántas letras quedan */
    while (a < b) {
        int k = (a + b + 1) / 2;
        Txt q = forma(L"%.*ls…%ls", (k + 1) / 2, s, s + n - k / 2);
        if (cabe(q, q.largo())) a = k;
        else b = k - 1;
    }
    return forma(L"%.*ls…%ls", (a + 1) / 2, s, s + n - a / 2);
}

/* Componer un texto cuesta bastante más que dibujarlo, y casi todos se repiten de un fotograma a otro */
struct Hecho { uint64_t clave; IDWriteTextLayout *l; };
static Vec<Hecho> hechos;

static IDWriteTextLayout *compuesto(const wchar_t *s, int n, float w, float h, float tam, int marcas) {
    uint64_t k = 14695981039346656037ull;
    auto mete = [&](const void *p, size_t c) {
        for (size_t i = 0; i < c; i++) k = (k ^ static_cast<const uint8_t *>(p)[i]) * 1099511628211ull;
    };
    marcas &= P_MEDIO | P_CENTRO | P_DERECHA | P_LINEAS | P_CORTE_MEDIO | P_ARRIBA;
    mete(s, size_t(n) * sizeof(*s));
    mete(&w, sizeof(w));
    mete(&h, sizeof(h));
    mete(&tam, sizeof(tam));
    mete(&marcas, sizeof(marcas));
    for (Hecho &x : hechos) if (x.clave == k) return x.l;
    if (hechos.n > 400) {
        for (Hecho &x : hechos) x.l->Release();
        hechos.vaciar();
    }
    bool medio = marcas & P_MEDIO;
    Txt corto;
    if (marcas & P_CORTE_MEDIO) {
        corto = por_medio(s, n, tam, medio, w, h, marcas & P_LINEAS);
        s = corto;
        n = corto.largo();
    }
    IDWriteTextLayout *l = componer(s, n, tam, medio, w, h);
    if (!l) return nullptr;
    if (!(marcas & P_LINEAS)) l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    l->SetTextAlignment(marcas & P_CENTRO ? DWRITE_TEXT_ALIGNMENT_CENTER : marcas & P_DERECHA ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
    l->SetParagraphAlignment(marcas & P_ARRIBA ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    Com<IDWriteInlineObject> puntos;
    letras()->CreateEllipsisTrimmingSign(formato(tam, medio), puntos.sale());
    DWRITE_TRIMMING tr = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    l->SetTrimming(&tr, puntos);
    Hecho &x = hechos.mas();
    x.clave = k;
    x.l = l;
    return l;
}

void pinta_texto(const wchar_t *s, int n, D2D1_RECT_F c, float tam, D2D1_COLOR_F col, int marcas) {
    if (n < 0) n = int(wcslen(s));
    if (!n || c.right <= c.left) return;
    IDWriteTextLayout *l = compuesto(s, n, c.right - c.left, c.bottom - c.top, tam, marcas);
    if (l) vt.d->DrawTextLayout(D2D1::Point2F(c.left, c.top), l, pincel(col), D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

/* ==================== Iconos ==================== */

static const char *const TRAZADOS[] = {
    "",
#define I(id, trazado) trazado,
#include "iconos.inc"
#undef I
};

static bool numero(const char *&p, float *x) {
    while (*p == ' ' || *p == ',' || *p == '\n') p++;
    char *fin;
    const char *q = p;
    if (*q == '-' || *q == '+') q++;
    if ((*q < '0' || *q > '9') && *q != '.') return false;
    /* «0 1,0» va separado, pero «.5.5» son dos números: strtod para en el segundo punto */
    *x = float(strtod(p, &fin));
    p = fin;
    return true;
}

ID2D1PathGeometry *trazado(const char *p) {
    ID2D1PathGeometry *g = nullptr;
    ID2D1GeometrySink *s = nullptr;
    if (FAILED(fabrica()->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return g;
    s->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
    float x = 0, y = 0, x0 = 0, y0 = 0, a[7];
    bool dentro = false;
    char orden = 0;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\n') p++;
        if (!*p) break;
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) orden = *p++;
        bool rel = orden >= 'a';
        char o = rel ? char(orden - 32) : orden;
        int n = o == 'Z' ? 0 : o == 'H' || o == 'V' ? 1 : o == 'M' || o == 'L' ? 2 : o == 'C' ? 6 : o == 'A' ? 7 : -1;
        if (n < 0) break;
        bool bien = true;
        for (int i = 0; i < n; i++) bien = bien && numero(p, &a[i]);
        if (!bien) break;
        float bx = rel ? x : 0, by = rel ? y : 0;
        if (o == 'M') {
            if (dentro) s->EndFigure(D2D1_FIGURE_END_OPEN);
            x0 = x = bx + a[0];
            y0 = y = by + a[1];
            s->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_FILLED);
            dentro = true;
            orden = rel ? 'l' : 'L';
        } else if (o == 'Z') {
            if (dentro) s->EndFigure(D2D1_FIGURE_END_CLOSED);
            dentro = false;
            x = x0;
            y = y0;
            orden = 0;
        } else if (o == 'C') {
            s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(bx + a[0], by + a[1]), D2D1::Point2F(bx + a[2], by + a[3]), D2D1::Point2F(bx + a[4], by + a[5])));
            x = bx + a[4];
            y = by + a[5];
        } else if (o == 'A') {
            x = bx + a[5];
            y = by + a[6];
            s->AddArc(D2D1::ArcSegment(D2D1::Point2F(x, y), D2D1::SizeF(a[0], a[1]), a[2],
                                       a[4] != 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                       a[3] != 0 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
        } else {
            if (o == 'L') { x = bx + a[0]; y = by + a[1]; }
            else if (o == 'H') x = bx + a[0];
            else y = by + a[0];
            s->AddLine(D2D1::Point2F(x, y));
        }
    }
    if (dentro) s->EndFigure(D2D1_FIGURE_END_OPEN);
    s->Close();
    s->Release();
    return g;
}

void pinta_icono(int icono, float x, float y, float lado, D2D1_COLOR_F c, float giro) {
    struct G { ID2D1PathGeometry *g; bool lleno, trazo; };
    static G hechos_[I_TOPE][6];
    static bool leido[I_TOPE];
    if (icono <= I_NADA || icono >= I_TOPE) return;
    if (!leido[icono]) {
        leido[icono] = true;
        const char *p = TRAZADOS[icono];
        for (int i = 0; *p && i < 6; i++) {
            const char *z = strchr(p, '|');
            size_t n = z ? size_t(z - p) : strlen(p);
            char uno[512] = "";
            memcpy(uno, p, menor(n, sizeof(uno) - 1));
            char *q = uno;
            G &g = hechos_[icono][i];
            for (; *q && *q != ' '; q++) (*q == 'F' ? g.lleno : g.trazo) = true;
            g.g = trazado(q);
            p += n + (z ? 1 : 0);
        }
    }
    D2D1_MATRIX_3X2_F antes;
    vt.d->GetTransform(&antes);
    vt.d->SetTransform(D2D1::Matrix3x2F::Rotation(giro, D2D1::Point2F(12, 12)) * D2D1::Matrix3x2F::Scale(lado / 24, lado / 24) *
                       D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&antes));
    for (G &g : hechos_[icono]) {
        if (!g.g) continue;
        if (g.lleno) vt.d->FillGeometry(g.g, pincel(c));
        if (g.trazo) vt.d->DrawGeometry(g.g, pincel(c), 1.8f, redondo);
    }
    vt.d->SetTransform(antes);
}

ID2D1SolidColorBrush *pincel(D2D1_COLOR_F c) {
    brocha->SetColor(c);
    return brocha;
}

/* ==================== La tarjeta ==================== */

/* El controlador de la tarjeta puede tardar medio segundo en estar listo, y dibujar por software, 50 ms. Se empieza por software
 * y, con lo primero ya en pantalla, se prepara la tarjeta en otro hilo: las dos cosas a la vez se esperarían una a la otra. */
static ID3D11Device *volatile preparada;
static volatile LONG preparando;
static volatile bool sin_tarjeta;
static bool con_tarjeta;                /* lo que hay en d3 es ella, y no el software */
static ID3D11Device *volatile tarjeta;  /* no se suelta nunca: solo se deja si falla, y entonces no se pide otra */
static volatile unsigned suya;          /* la `generacion` de lo que se ha subido a ella */
static volatile bool abandonada;
static HWND hija;
#ifdef KV_PRUEBAS_UI
HRESULT prueba_tarjeta(ID3D11Device **r);
bool prueba_con_tarjeta() { return con_tarjeta; }
#endif

static HRESULT dispositivo(D3D_DRIVER_TYPE q, ID3D11Device **r) {
#ifdef KV_PRUEBAS_UI
    if (q == D3D_DRIVER_TYPE_HARDWARE) return prueba_tarjeta(r); /* las pruebas no usan la del equipo */
#endif
    return D3D11CreateDevice(nullptr, q, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, r, nullptr, nullptr);
}

static DWORD WINAPI prepararla(void *) {
    ID3D11Device *d = nullptr;
    if (FAILED(dispositivo(D3D_DRIVER_TYPE_HARDWARE, &d))) sin_tarjeta = true; /* se sigue por software */
    InterlockedExchangePointer(reinterpret_cast<void *volatile *>(&preparada), d);
    InterlockedExchange(&preparando, 0);
    if (d && vt.h) InvalidateRect(vt.h, nullptr, FALSE);
    return 0;
}

static void preparar_tarjeta() {
    if (preparada || sin_tarjeta || InterlockedExchange(&preparando, 1)) return;
    HANDLE h = CreateThread(nullptr, 0, prepararla, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
    else sin_tarjeta = true, preparando = 0;
}

static bool rota() { return abandonada || (tarjeta && tarjeta->GetDeviceRemovedReason() != S_OK); }

static bool crear() {
    d3.p = static_cast<ID3D11Device *>(InterlockedExchangePointer(reinterpret_cast<void *volatile *>(&preparada), nullptr));
    con_tarjeta = d3.p;
    if (con_tarjeta) {
        suya = generacion;
        tarjeta = d3.p;
        if (rota()) return false;
    }
    HRESULT r = S_OK;
    provisional = !d3.p && !sin_tarjeta;
    if (!d3.p) r = dispositivo(D3D_DRIVER_TYPE_WARP, d3.sale());
    if (SUCCEEDED(r)) d3->GetImmediateContext(d3c.sale());
    Com<IDXGIDevice1> x;
    if (FAILED(r) || !fabrica() || FAILED(d3->QueryInterface(__uuidof(IDXGIDevice1), x.vacio()))) return false;
    x->SetMaximumFrameLatency(1);
    if (FAILED(d2->CreateDevice(x, dev.sale()))) return false;
    if (FAILED(dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, ctx.sale()))) return false;
    ctx->CreateSolidColorBrush(D2D1::ColorF(0), brocha.sale());
    if (!redondo.p) {
        d2->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0,
                              redondo.sale());
    }
    Com<IDXGIAdapter> a;
    Com<IDXGIFactory2> f;
    if (FAILED(x->GetAdapter(a.sale())) || FAILED(a->GetParent(__uuidof(IDXGIFactory2), f.vacio()))) return false;
    DXGI_SWAP_CHAIN_DESC1 s = {};
    s.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    s.SampleDesc.Count = 1;
    s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    s.BufferCount = 2;
    s.Scaling = DXGI_SCALING_NONE;
    s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    s.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    if (FAILED(f->CreateSwapChainForHwnd(d3, hija ? hija : vt.h, &s, nullptr, nullptr, cadena.sale()))) return false;
    f->MakeWindowAssociation(vt.h, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    vt.d = ctx;
    return true;
}

static LRESULT CALLBACK hija_proc(HWND h, UINT m, WPARAM w, LPARAM l) { return m == WM_NCHITTEST ? HTTRANSPARENT : DefWindowProcW(h, m, w, l); }

/* La tarjeta ha fallado. Soltar lo que tenía entra en su controlador, que a medio caer se lleva el programa y los cambios sin
 * guardar: se deja todo como está y se sigue por software hasta cerrar. La ventana no admite otra cadena mientras viva la de la
 * tarjeta, así que se dibuja en una hija que la cubre y no recibe nada. */
static void abandonar() {
    abandonada = sin_tarjeta = true;
    con_tarjeta = false;
    lienzo.p = nullptr;
    brocha.p = nullptr;
    ctx.p = nullptr;
    cadena.p = nullptr;
    dev.p = nullptr;
    d3c.p = nullptr;
    d3.p = nullptr;
    WNDCLASSW c = {};
    c.lpfnWndProc = hija_proc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"KriptaViewLienzo";
    RegisterClassW(&c);
    hija = CreateWindowExW(WS_EX_NOPARENTNOTIFY, c.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_DISABLED, 0, 0, vt.pw, vt.ph, vt.h, nullptr, c.hInstance, nullptr);
    if (hija) SetPropW(hija, L"UIA_WindowVisibilityOverridden", reinterpret_cast<HANDLE>(2)); /* que un lector de pantalla no la vea */
    repintar();
}

/* de varios hilos */
void soltar_dibujo(ID2D1Bitmap *b, unsigned de) {
    if (b && !(de == suya && rota())) b->Release();
}

static void soltar(bool se_pierde = true) {
    if (con_tarjeta) abandonar();
    if (d3c.p && ctx.p) { /* la ventana no admite otra cadena mientras quede algo de esta por acabar */
        ctx->SetTarget(nullptr);
        lienzo.soltar();
        cadena.soltar();
        d3c->ClearState();
        d3c->Flush();
    }
    lienzo.soltar();
    brocha.soltar();
    ctx.soltar();
    cadena.soltar();
    dev.soltar();
    d3c.soltar();
    d3.soltar();
    vt.d = nullptr;
    generacion++;
    if (se_pierde) perdida++;
}

static bool poner_lienzo() {
    if (lienzo.p) return true;
    Com<IDXGISurface> s;
    if (FAILED(cadena->GetBuffer(0, __uuidof(IDXGISurface), s.vacio()))) return false;
    float ppp = 96 * vt.escala;
    D2D1_BITMAP_PROPERTIES1 p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                       D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), ppp, ppp);
    if (FAILED(ctx->CreateBitmapFromDxgiSurface(s, &p, lienzo.sale()))) return false;
    ctx->SetTarget(lienzo);
    ctx->SetDpi(ppp, ppp);
    return true;
}

void lienzo_cambia() {
    if (con_tarjeta && rota()) soltar();
    if (hija) SetWindowPos(hija, nullptr, 0, 0, vt.pw, vt.ph, SWP_NOZORDER | SWP_NOACTIVATE);
    if (!cadena.p) return;
    ctx->SetTarget(nullptr);
    lienzo.soltar();
    if (FAILED(cadena->ResizeBuffers(0, UINT(mayor(vt.pw, 1)), UINT(mayor(vt.ph, 1)), DXGI_FORMAT_UNKNOWN, 0))) soltar();
}

bool dibujo_empezar() {
    if (provisional && sin_tarjeta) provisional = false;
    if (provisional && preparada) soltar(false);
    if (con_tarjeta && rota()) soltar();
    if (!cadena.p) {
        if (d3.p) soltar();
        if (!crear()) {
            if (con_tarjeta) soltar(); /* el fotograma siguiente, por software */
            return false;
        }
    }
    if (!poner_lienzo()) {
        soltar();
        return false;
    }
    ctx->BeginDraw();
    ctx->SetTransform(D2D1::Matrix3x2F::Identity());
    return true;
}

/* false: la ventana no se ve y no hay que darse prisa */
bool dibujo_acabar() {
    HRESULT r = ctx->EndDraw();
#ifdef KV_PRUEBAS_UI
    extern bool prueba_al_paso; /* con la pantalla en reposo, Windows la refresca cuatro veces por segundo: solo se espera al medir */
    if (SUCCEEDED(r)) r = cadena->Present(prueba_al_paso ? 1 : 0, 0);
#else
    if (SUCCEEDED(r)) r = cadena->Present(1, 0);
#endif
    if (r == DXGI_STATUS_OCCLUDED) return false;
    if (FAILED(r)) { /* controlador actualizado, tarjeta desconectada... */
        soltar();
        repintar();
    } else if (provisional) preparar_tarjeta();
    return true;
}

bool dibujo_leer(Vec<uint8_t> &px) {
    Com<ID3D11Texture2D> de, a;
    if (!cadena.p || FAILED(cadena->GetBuffer(0, __uuidof(ID3D11Texture2D), de.vacio()))) return false;
    D3D11_TEXTURE2D_DESC q;
    de->GetDesc(&q);
    q.BindFlags = 0;
    q.MiscFlags = 0;
    q.Usage = D3D11_USAGE_STAGING;
    q.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(d3->CreateTexture2D(&q, nullptr, a.sale()))) return false;
    d3c->CopyResource(a, de);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(d3c->Map(a, 0, D3D11_MAP_READ, 0, &m))) return false;
    px.vaciar();
    px.sitio(int(q.Width * q.Height * 4));
    for (UINT y = 0; y < q.Height; y++) memcpy(px.v + y * q.Width * 4, static_cast<uint8_t *>(m.pData) + y * m.RowPitch, q.Width * 4);
    px.n = int(q.Width * q.Height * 4);
    d3c->Unmap(a, 0);
    return true;
}
