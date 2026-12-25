/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que ve un lector de pantalla (UI Automation): la misma lista de piezas que se dibuja. Todo se atiende en el hilo de la
 * ventana (UseComThreading), así que se puede leer lo montado sin copiarlo. */
#include "aplicacion.h"

#include <uiautomation.h>

struct Nodo;
static Nodo *raiz;
static bool escuchan;

static Pieza *la(unsigned id) {
    for (Pieza &p : vt.piezas) if (p.id == id) return &p;
    return nullptr;
}

/* Las que cuentan algo: con nombre o con texto, y alcanzables tal como está la ventana */
static bool cuenta(const Pieza &p) {
    if (p.capa < capa_de_arriba() && p.capa != K_AVISO) return false;
    return p.rol != R_NADA && ((p.nombre && *p.nombre) || (p.texto && *p.texto));
}
/* Un texto suelto no tiene id: se nombra por su orden, negativo */
static int nombre_de_pieza(int i) { return vt.piezas[i].id ? int(vt.piezas[i].id) : -1 - i; }

static Txt texto_de_la_pagina() {
    if (!lec.doc || !lec.vista) return Txt();
    int p = kv_vista_pagina(lec.vista);
    Pag *q = pag(p);
    Txt e = etiqueta(lec.doc, p);
    if (!q) return forma(t(T_pagina_leyendo), static_cast<const wchar_t *>(e));
    char *s = q->texto ? kv_texto_utf8(q->texto, 0, menor(kv_texto_n(q->texto), 40000)) : nullptr;
    Txt r = s ? recortado(a16(s)) : Txt();
    free(s);
    return r.vacio() ? forma(t(T_pagina_sin_texto), static_cast<const wchar_t *>(e)) : forma(L"%ls\n%ls", static_cast<const wchar_t *>(forma(t(T_pagina_n), static_cast<const wchar_t *>(e))), static_cast<const wchar_t *>(r));
}

struct Nodo final : IRawElementProviderSimple, IRawElementProviderFragment, IRawElementProviderFragmentRoot, IInvokeProvider, IToggleProvider,
              IValueProvider, IRangeValueProvider, ISelectionItemProvider {
    LONG refs = 1;
    int cual;                  /* 0: la ventana */
    explicit Nodo(int c) : cual(c) {}
    virtual ~Nodo() {}

    Pieza *mia() const {
        if (cual > 0) return la(unsigned(cual));
        int i = -1 - cual;
        return cual < 0 && i < vt.piezas.n && !vt.piezas[i].id ? &vt.piezas[i] : nullptr;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&refs)); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return ULONG(n);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID q, void **s) override {
        *s = nullptr;
        if (q == IID_IUnknown || q == IID_IRawElementProviderSimple) *s = static_cast<IRawElementProviderSimple *>(this);
        else if (q == IID_IRawElementProviderFragment) *s = static_cast<IRawElementProviderFragment *>(this);
        else if (q == IID_IRawElementProviderFragmentRoot && !cual) *s = static_cast<IRawElementProviderFragmentRoot *>(this);
        else if (q == IID_IInvokeProvider) *s = static_cast<IInvokeProvider *>(this);
        else if (q == IID_IToggleProvider) *s = static_cast<IToggleProvider *>(this);
        else if (q == IID_IValueProvider) *s = static_cast<IValueProvider *>(this);
        else if (q == IID_IRangeValueProvider) *s = static_cast<IRangeValueProvider *>(this);
        else if (q == IID_ISelectionItemProvider) *s = static_cast<ISelectionItemProvider *>(this);
        if (!*s) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    /* ---------- IRawElementProviderSimple ---------- */
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions *o) override {
        *o = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown **s) override {
        *s = nullptr;
        Pieza *p = mia();
        if (!p) return S_OK;
        bool si = (id == UIA_InvokePatternId && (p->rol == R_BOTON || p->rol == R_FILA)) || (id == UIA_TogglePatternId && (p->rol == R_CASILLA || p->rol == R_INTERRUPTOR)) ||
                  (id == UIA_ValuePatternId && (p->rol == R_CAMPO || p->rol == R_DOCUMENTO)) || (id == UIA_RangeValuePatternId && p->rol == R_DESLIZADOR) ||
                  (id == UIA_SelectionItemPatternId && p->rol == R_OPCION);
        if (si) {
            *s = static_cast<IRawElementProviderSimple *>(this);
            AddRef();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT *v) override {
        v->vt = VT_EMPTY;
        auto si = [v](bool b) {
            v->vt = VT_BOOL;
            v->boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
        };
        auto texto = [v](const wchar_t *s) {
            v->vt = VT_BSTR;
            v->bstrVal = SysAllocString(s);
        };
        if (!cual) {
            if (id == UIA_ControlTypePropertyId) {
                v->vt = VT_I4;
                v->lVal = UIA_WindowControlTypeId;
            }
            return S_OK;
        }
        Pieza *p = mia();
        if (!p) return UIA_E_ELEMENTNOTAVAILABLE;
        switch (id) {
        case UIA_NamePropertyId: {
            const wchar_t *n = p->nombre && *p->nombre ? p->nombre : p->texto;
            if (n) texto(n);
            break;
        }
        case UIA_ControlTypePropertyId: {
            static const long R[] = {UIA_PaneControlTypeId, UIA_TextControlTypeId, UIA_HeaderControlTypeId, UIA_ButtonControlTypeId, UIA_RadioButtonControlTypeId,
                                     UIA_CheckBoxControlTypeId, UIA_CheckBoxControlTypeId, UIA_EditControlTypeId, UIA_SliderControlTypeId, UIA_ListItemControlTypeId,
                                     UIA_DocumentControlTypeId, UIA_TextControlTypeId};
            v->vt = VT_I4;
            v->lVal = p->capa == K_MENU && p->rol == R_OPCION ? UIA_MenuItemControlTypeId : R[p->rol];
            break;
        }
        case UIA_IsKeyboardFocusablePropertyId: si(p->id && (p->orden || p->rol >= R_CAMPO) && p->rol != R_ESTADO); break;
        case UIA_HasKeyboardFocusPropertyId: si(p->id && vt.foco == p->id); break;
        case UIA_IsEnabledPropertyId: si(!(p->marcas & P_APAGADA)); break;
        case UIA_IsPasswordPropertyId: si(p->rol == R_CAMPO && campo(p->id).clave); break;
        case UIA_AutomationIdPropertyId: {
            wchar_t s[16];
            _snwprintf(s, 16, L"%d", cual);
            texto(s);
            break;
        }
        case UIA_LiveSettingPropertyId:
            v->vt = VT_I4;
            v->lVal = p->rol == R_ESTADO ? 1 : 0;
            break;
        case UIA_HeadingLevelPropertyId:
            v->vt = VT_I4;
            v->lVal = p->rol == R_TITULO ? 80051 : 80050; /* de nivel 1; ninguno */
            break;
        default: break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple **s) override {
        *s = nullptr;
        return cual ? S_OK : UiaHostProviderFromHwnd(vt.h, s);
    }

    /* ---------- IRawElementProviderFragment ---------- */
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection d, IRawElementProviderFragment **s) override {
        *s = nullptr;
        int n = vt.piezas.n, i = -1, paso = 1;
        if (!cual) {
            if (d == NavigateDirection_LastChild) i = n, paso = -1;
            else if (d != NavigateDirection_FirstChild) return S_OK;
        } else {
            if (d == NavigateDirection_Parent) {
                *s = static_cast<IRawElementProviderFragment *>(raiz);
                raiz->AddRef();
                return S_OK;
            }
            if (d != NavigateDirection_NextSibling && d != NavigateDirection_PreviousSibling) return S_OK;
            Pieza *p = mia();
            if (!p) return S_OK;
            i = int(p - vt.piezas.v);
            if (d == NavigateDirection_PreviousSibling) paso = -1;
        }
        for (i += paso; i >= 0 && i < n; i += paso) {
            if (!cuenta(vt.piezas[i])) continue;
            *s = static_cast<IRawElementProviderFragment *>(new Nodo(nombre_de_pieza(i)));
            break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY **s) override {
        *s = nullptr;
        if (!cual) return S_OK;
        int v[2] = {UiaAppendRuntimeId, cual};
        *s = SafeArrayCreateVector(VT_I4, 0, 2);
        for (LONG i = 0; *s && i < 2; i++) SafeArrayPutElement(*s, &i, &v[i]);
        return *s ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect *r) override {
        D2D1_RECT_F c = D2D1::RectF(0, 0, vt.w, vt.h_);
        if (cual) {
            Pieza *p = mia();
            if (!p) return UIA_E_ELEMENTNOTAVAILABLE;
            c = p->c;
        }
        POINT o = {0, 0};
        ClientToScreen(vt.h, &o);
        *r = {o.x + double(c.left) * vt.escala, o.y + double(c.top) * vt.escala, double(c.right - c.left) * vt.escala, double(c.bottom - c.top) * vt.escala};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY **s) override {
        *s = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFocus() override {
        Pieza *p = mia();
        if (p && p->id) enfocar(p->id, true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot **s) override {
        *s = raiz;
        if (raiz) raiz->AddRef();
        return S_OK;
    }

    /* ---------- IRawElementProviderFragmentRoot ---------- */
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment **s) override {
        POINT o = {LONG(x), LONG(y)};
        ScreenToClient(vt.h, &o);
        float a = float(o.x) / vt.escala, b = float(o.y) / vt.escala;
        *s = nullptr;
        for (int i = vt.piezas.n - 1; i >= 0; i--) {
            Pieza &p = vt.piezas[i];
            if (!cuenta(p) || a < p.c.left || a >= p.c.right || b < p.c.top || b >= p.c.bottom) continue;
            if (p.recortada && (b < p.ventanilla.top || b >= p.ventanilla.bottom)) continue;
            *s = static_cast<IRawElementProviderFragment *>(new Nodo(nombre_de_pieza(i)));
            return S_OK;
        }
        *s = static_cast<IRawElementProviderFragment *>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment **s) override {
        *s = vt.foco && la(vt.foco) ? static_cast<IRawElementProviderFragment *>(new Nodo(int(vt.foco))) : nullptr;
        return S_OK;
    }

    /* ---------- lo que se puede hacer ---------- */
    HRESULT usar() {
        Pieza *p = mia();
        if (!p) return UIA_E_ELEMENTNOTAVAILABLE;
        if (p->marcas & P_APAGADA) return UIA_E_ELEMENTNOTENABLED;
        int o = p->orden;
        intptr_t dato = p->dato;
        en_interfaz([o, dato] { mandar(o, dato); }); /* puede abrir un cuadro: no se hace esperar a quien lo pide */
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke() override { return usar(); }
    HRESULT STDMETHODCALLTYPE Toggle() override { return usar(); }
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState *s) override {
        Pieza *p = mia();
        *s = p && p->marcas & P_PUESTA ? ToggleState_On : ToggleState_Off;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR s) override {
        Pieza *p = mia();
        if (!p || p->rol != R_CAMPO) return UIA_E_ELEMENTNOTENABLED;
        campo_poner(p->id, s, false);
        Campo &c = campo(p->id);
        if (c.al_cambiar) c.al_cambiar(c);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(BSTR *s) override {
        Pieza *p = mia();
        *s = SysAllocString(!p ? L"" : p->rol == R_DOCUMENTO ? static_cast<const wchar_t *>(texto_de_la_pagina()) :
                            p->rol == R_CAMPO && !campo(p->id).clave ? static_cast<const wchar_t *>(campo(p->id).s) : L"");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(WINBOOL *s) override {
        Pieza *p = mia();
        *s = !p || p->rol == R_DOCUMENTO;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetValue(double v) override {
        Pieza *p = mia();
        if (!p || p->rol != R_DESLIZADOR) return UIA_E_ELEMENTNOTENABLED;
        lector_deslizador(p->id, float(entre(0., v, double(p->tope))), true);
        repintar();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(double *v) override { return numero(v, [](Pieza *p) { return p->valor; }); }
    HRESULT STDMETHODCALLTYPE get_Maximum(double *v) override { return numero(v, [](Pieza *p) { return p->tope; }); }
    HRESULT STDMETHODCALLTYPE get_Minimum(double *v) override { return numero(v, [](Pieza *) { return 0.f; }); }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double *v) override { return numero(v, [](Pieza *p) { return p->tope / 10; }); }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double *v) override { return numero(v, [](Pieza *p) { return p->tope / 50; }); }
    template <class F> HRESULT numero(double *v, F f) {
        Pieza *p = mia();
        *v = p ? double(f(p)) : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Select() override { return usar(); }
    HRESULT STDMETHODCALLTYPE AddToSelection() override { return usar(); }
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    HRESULT STDMETHODCALLTYPE get_IsSelected(WINBOOL *s) override {
        Pieza *p = mia();
        *s = p && p->marcas & P_PUESTA;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple **s) override {
        *s = nullptr;
        return S_OK;
    }
};

LRESULT accesible_mensaje(WPARAM w, LPARAM l) {
    if (!raiz) raiz = new Nodo(0);
    escuchan = true;
    return UiaReturnRawElementProvider(vt.h, w, l, raiz);
}

/* Solo si ha cambiado de verdad lo que hay: se monta en cada fotograma */
void accesible_cambio() {
    if (!escuchan || !UiaClientsAreListening()) return;
    static uint64_t antes;
    uint64_t h = 1469598103934665603u;
    for (int i = 0; i < vt.piezas.n; i++) if (cuenta(vt.piezas[i])) h = (h ^ uint64_t(nombre_de_pieza(i))) * 1099511628211u;
    if (h == antes) return;
    antes = h;
    int nada[] = {UiaAppendRuntimeId, 0};
    UiaRaiseStructureChangedEvent(raiz, StructureChangeType_ChildrenInvalidated, nada, 2);
}

/* Después del montaje que viene: ahora puede que la pieza aún no exista */
void accesible_foco() {
    if (!escuchan) return;
    en_interfaz([] {
        if (!raiz || !la(vt.foco)) return;
        Nodo *n = new Nodo(int(vt.foco));
        UiaRaiseAutomationEvent(n, UIA_AutomationFocusChangedEventId);
        n->Release();
    });
}

void anunciar(const wchar_t *s) {
    if (!escuchan || !raiz) return;
    /* está desde Windows 10 1709 */
    typedef HRESULT(WINAPI * Notificar)(IRawElementProviderSimple *, int, int, BSTR, BSTR);
    static Notificar f = reinterpret_cast<Notificar>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"uiautomationcore.dll"), "UiaRaiseNotificationEvent")));
    if (!f) return;
    BSTR a = SysAllocString(s), b = SysAllocString(L"KriptaView");
    f(raiz, 4 /* otra cosa */, 2 /* la última de todas */, a, b);
    SysFreeString(a);
    SysFreeString(b);
}

void accesible_fin() {
    if (!raiz) return;
    UiaReturnRawElementProvider(vt.h, 0, 0, nullptr);
    UiaDisconnectProvider(raiz);
    raiz->Release();
    raiz = nullptr;
    escuchan = false;
}
