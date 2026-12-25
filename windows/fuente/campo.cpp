/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los campos donde se escribe. */
#include "ventana.h"

static Vec<Campo *> todos;

Campo &campo(unsigned id) {
    for (Campo *c : todos) if (c->id == id) return *c;
    Campo *c = new Campo();
    c->id = id;
    c->pista = T_NADA;
    todos.poner(c);
    return *c;
}

struct Antes { unsigned id; Txt s; int cursor; };
static Antes deshacer_[32];
static int n_deshacer;
static double ultimo_cambio;

/* Lo que se escriba a partir de ahora no tiene que ver con lo de antes: puede ser otra casilla del formulario */
void campo_poner(unsigned id, const wchar_t *s, bool todo) {
    Campo &c = campo(id);
    for (Antes &a : deshacer_) if (a.id == id) a.id = 0;
    while (n_deshacer && !deshacer_[(n_deshacer - 1) % 32].id) n_deshacer--;
    Txt copia(s); /* puede ser el suyo */
    c.s = copia;
    c.cursor = c.s.largo();
    c.ancla = todo ? 0 : c.cursor;
    c.dx = c.dy = 0;
    c.error = false;
    repintar();
}

static const wchar_t *a_la_vista(Campo &c, Txt &puntos) {
    if (!c.clave) return c.s;
    int n = c.s.largo();
    wchar_t *p = static_cast<wchar_t *>(pedir((size_t(n) + 1) * sizeof(wchar_t)));
    for (int i = 0; i < n; i++) p[i] = 0x2022;
    puntos.poner(p, n);
    free(p);
    return puntos;
}

static D2D1_RECT_F hueco(const Pieza &p) {
    float m = p.margen;
    return D2D1::RectF(p.c.left + m, p.c.top + (campo(p.id).lineas ? 8.f : 0.f), p.c.right - m, p.c.bottom - (campo(p.id).lineas ? 8.f : 0.f));
}

static IDWriteTextLayout *disposicion(Campo &c, const Pieza &p, D2D1_RECT_F q) {
    Txt puntos;
    const wchar_t *s = a_la_vista(c, puntos);
    IDWriteTextLayout *l = componer(s, int(wcslen(s)), p.tam, false, q.right - q.left, q.bottom - q.top);
    if (!l) return nullptr;
    if (!c.lineas) {
        l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        l->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (p.marcas & P_CENTRO) l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    return l;
}

static bool sitio(Campo &c, IDWriteTextLayout *l, float *x, float *y, float *alto) {
    DWRITE_HIT_TEST_METRICS m;
    return SUCCEEDED(l->HitTestTextPosition(UINT32(c.cursor), FALSE, x, y, &m)) && (*alto = m.height, true);
}

/* Que el cursor se vea: desplaza lo que no cabe */
static void asomar(Campo &c, IDWriteTextLayout *l, D2D1_RECT_F q) {
    float x, y, a, w = q.right - q.left, h = q.bottom - q.top;
    if (!sitio(c, l, &x, &y, &a)) return;
    if (c.lineas) {
        c.dx = 0;
        if (y - c.dy < 0) c.dy = y;
        if (y + a - c.dy > h) c.dy = y + a - h;
        DWRITE_TEXT_METRICS m;
        l->GetMetrics(&m);
        c.dy = entre(0.f, c.dy, mayor(0.f, m.height - h));
    } else {
        c.dy = 0;
        DWRITE_TEXT_METRICS m;
        l->GetMetrics(&m);
        if (m.widthIncludingTrailingWhitespace <= w) c.dx = 0;
        else {
            if (x - c.dx < 0) c.dx = x;
            if (x - c.dx > w - 2) c.dx = x - w + 2;
        }
    }
}

void campo_pintar(const Pieza &p) {
    Campo &c = campo(p.id);
    bool mio = vt.foco == p.id && GetFocus() == vt.h;
    D2D1_ROUNDED_RECT r = D2D1::RoundedRect(D2D1::RectF(p.c.left + 1, p.c.top + 1, p.c.right - 1, p.c.bottom - 1), p.radio, p.radio);
    if (mio || c.error) vt.d->DrawRoundedRectangle(r, pincel(color(c.error ? C_ERROR : C_ACENTO)), 2);
    D2D1_RECT_F q = hueco(p);
    if (c.s.vacio() && c.pista) pinta_texto(t(c.pista), -1, q, p.tam, color(C_SUAVE), (c.lineas ? P_ARRIBA | P_LINEAS : 0) | (p.marcas & P_CENTRO));
    IDWriteTextLayout *l = disposicion(c, p, q);
    if (!l) return;
    asomar(c, l, q);
    vt.d->PushAxisAlignedClip(D2D1::RectF(q.left - 1, q.top, q.right + 1, q.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    int a = menor(c.cursor, c.ancla), b = mayor(c.cursor, c.ancla);
    if (a != b && mio) {
        DWRITE_HIT_TEST_METRICS m[64];
        UINT32 n = 0;
        if (SUCCEEDED(l->HitTestTextRange(UINT32(a), UINT32(b - a), q.left - c.dx, q.top - c.dy, m, 64, &n)))
            for (UINT32 i = 0; i < n; i++) vt.d->FillRectangle(caja(m[i].left, m[i].top, mayor(m[i].width, 3.f), m[i].height), pincel(color(C_ACENTO, 0.3f)));
    }
    vt.d->DrawTextLayout(D2D1::Point2F(q.left - c.dx, q.top - c.dy), l, pincel(color(C_TEXTO)), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    float x, y, h;
    if (mio && sitio(c, l, &x, &y, &h)) {
        UINT ms = GetCaretBlinkTime();
        static int antes = -1;
        static unsigned de;
        static double desde;
        if (antes != c.cursor || de != c.id) desde = reloj(); /* recién movido, siempre se ve */
        antes = c.cursor;
        de = c.id;
        bool si = ms == INFINITE || fmod((reloj() - desde) * 1000, ms * 2.) < ms;
        if (si) {
            x = floorf((q.left + x - c.dx) * vt.escala) / vt.escala;
            vt.d->FillRectangle(caja(x, q.top + y - c.dy, 1.5f, h), pincel(color(C_TEXTO)));
        }
        if (ms != INFINITE) SetTimer(vt.h, 4, ms, nullptr);
    }
    vt.d->PopAxisAlignedClip();
    l->Release();
}

bool campo_cursor(const Pieza &p, D2D1_RECT_F *s) {
    Campo &c = campo(p.id);
    D2D1_RECT_F q = hueco(p);
    IDWriteTextLayout *l = disposicion(c, p, q);
    float x, y, h;
    bool si = l && sitio(c, l, &x, &y, &h);
    if (si) *s = caja(q.left + x - c.dx, q.top + y - c.dy, 1, h);
    if (l) l->Release();
    return si;
}

/* ==================== Cambiar ==================== */

static void apuntar(Campo &c) {
    if (reloj() - ultimo_cambio < 0.8 && n_deshacer && deshacer_[(n_deshacer - 1) % 32].id == c.id) {
        ultimo_cambio = reloj();
        return;
    }
    ultimo_cambio = reloj();
    Antes &a = deshacer_[n_deshacer++ % 32];
    a.id = c.id;
    a.s = c.s;
    a.cursor = c.cursor;
}

static int caracteres(const wchar_t *s, int n) {
    int k = 0;
    for (int i = 0; i < n; i++) k += !IS_LOW_SURROGATE(s[i]);
    return k;
}

static void cambiar(Campo &c, const wchar_t *s, int n) {
    int a = menor(c.cursor, c.ancla), b = mayor(c.cursor, c.ancla), l = c.s.largo();
    if (c.tope) {
        int caben = c.tope - caracteres(c.s, a) - caracteres(static_cast<const wchar_t *>(c.s) + b, l - b), k = 0;
        while (k < n && caben > 0) {
            caben--;
            k += IS_HIGH_SURROGATE(s[k]) && k + 1 < n ? 2 : 1;
        }
        n = k;
    }
    if (a == b && !n) return;
    apuntar(c);
    Txt nuevo;
    nuevo.s = static_cast<wchar_t *>(pedir((size_t(l - (b - a) + n) + 1) * sizeof(wchar_t)));
    memcpy(nuevo.s, static_cast<const wchar_t *>(c.s), size_t(a) * sizeof(wchar_t));
    memcpy(nuevo.s + a, s, size_t(n) * sizeof(wchar_t));
    memcpy(nuevo.s + a + n, static_cast<const wchar_t *>(c.s) + b, size_t(l - b) * sizeof(wchar_t));
    c.s = std::move(nuevo);
    c.cursor = c.ancla = a + n;
    c.error = false;
    if (c.al_cambiar) c.al_cambiar(c);
    repintar();
}

void campo_insertar(Campo &c, const wchar_t *s) { cambiar(c, s, int(wcslen(s))); }

void campo_letra(Campo &c, wchar_t u) {
    static wchar_t alto; /* un emoji llega en dos mensajes */
    if (IS_HIGH_SURROGATE(u)) {
        alto = u;
        return;
    }
    if (IS_LOW_SURROGATE(u)) {
        wchar_t p[2] = {alto, u};
        if (alto) cambiar(c, p, 2);
        alto = 0;
        return;
    }
    cambiar(c, &u, 1);
}

static int paso(const wchar_t *s, int n, int i, int d) {
    i += d;
    while (i > 0 && i < n && (IS_LOW_SURROGATE(s[i]) || (s[i] >= 0x300 && s[i] < 0x370))) i += d;
    return entre(0, i, n);
}

static int palabra(const wchar_t *s, int n, int i, int d) {
    if (d < 0) {
        while (i > 0 && !iswalnum(s[i - 1])) i--;
        while (i > 0 && iswalnum(s[i - 1])) i--;
    } else {
        while (i < n && iswalnum(s[i])) i++;
        while (i < n && !iswalnum(s[i])) i++;
    }
    return i;
}

static void mover_a(Campo &c, int i, bool mayus) {
    c.cursor = i;
    if (!mayus) c.ancla = i;
    repintar();
}

bool portapapeles_poner(const wchar_t *s, int n) {
#ifdef KV_PRUEBAS_UI
    prueba_copiado.poner(s, n);
    if (vt.h) return true;
#endif
    if (!OpenClipboard(vt.h)) return false;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (size_t(n) + 1) * sizeof(wchar_t));
    bool bien = false;
    if (g) {
        wchar_t *p = static_cast<wchar_t *>(GlobalLock(g));
        memcpy(p, s, size_t(n) * sizeof(wchar_t));
        p[n] = 0;
        GlobalUnlock(g);
        bien = SetClipboardData(CF_UNICODETEXT, g);
        if (!bien) GlobalFree(g);
    }
    CloseClipboard();
    return bien;
}

static void pegar(Campo &c) {
    if (!OpenClipboard(vt.h)) return;
    HANDLE g = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *p = g ? static_cast<const wchar_t *>(GlobalLock(g)) : nullptr;
    if (p) {
        size_t cabe = GlobalSize(g) / sizeof(wchar_t), n = wcsnlen(p, menor(cabe, size_t(1) << 20));
        wchar_t *q = static_cast<wchar_t *>(pedir((n + 1) * sizeof(wchar_t)));
        int k = 0;
        for (size_t i = 0; i < n; i++) {
            if (p[i] == L'\r') continue;
            if (p[i] == L'\n' && !c.lineas) q[k++] = L' ';
            else if (p[i] >= 32 || p[i] == L'\n' || p[i] == L'\t') q[k++] = p[i];
        }
        cambiar(c, q, k);
        free(q);
        GlobalUnlock(g);
    }
    CloseClipboard();
}

void campo_orden(int orden) {
    Pieza *p = pieza_de(vt.foco);
    if (!p || p->rol != R_CAMPO) return;
    Campo &c = campo(p->id);
    int a = menor(c.cursor, c.ancla), b = mayor(c.cursor, c.ancla);
    if ((orden == O_ED_COPIAR || orden == O_ED_CORTAR) && a != b && !c.clave) {
        if (portapapeles_poner(static_cast<const wchar_t *>(c.s) + a, b - a) && orden == O_ED_CORTAR) cambiar(c, L"", 0);
    }
    if (orden == O_ED_PEGAR) pegar(c);
    if (orden == O_ED_TODO) {
        c.ancla = 0;
        c.cursor = c.s.largo();
    }
    repintar();
}

/* Un renglón arriba o abajo */
static int renglon(Campo &c, int d) {
    Pieza *p = pieza_de(c.id);
    if (!p) return c.cursor;
    IDWriteTextLayout *l = disposicion(c, *p, hueco(*p));
    float x, y, h;
    int r = c.cursor;
    if (l && sitio(c, l, &x, &y, &h)) {
        BOOL detras, en;
        DWRITE_HIT_TEST_METRICS m;
        if (y + d * h < 0) r = 0;
        else if (SUCCEEDED(l->HitTestPoint(x, y + d * h + h / 2, &detras, &en, &m))) r = int(m.textPosition) + (detras ? int(m.length) : 0);
    }
    if (l) l->Release();
    return r;
}

bool campo_tecla(Campo &c, WPARAM k, bool ctrl, bool mayus) {
    const wchar_t *s = c.s;
    int n = c.s.largo(), a = menor(c.cursor, c.ancla), b = mayor(c.cursor, c.ancla);
    switch (k) {
    case VK_LEFT: mover_a(c, a != b && !mayus ? a : ctrl ? palabra(s, n, c.cursor, -1) : paso(s, n, c.cursor, -1), mayus); return true;
    case VK_RIGHT: mover_a(c, a != b && !mayus ? b : ctrl ? palabra(s, n, c.cursor, 1) : paso(s, n, c.cursor, 1), mayus); return true;
    case VK_UP:
    case VK_DOWN:
        if (!c.lineas) return false;
        mover_a(c, renglon(c, k == VK_UP ? -1 : 1), mayus);
        return true;
    case VK_HOME: {
        int i = c.cursor;
        if (ctrl) i = 0;
        while (i > 0 && s[i - 1] != L'\n') i--;
        mover_a(c, i, mayus);
        return true;
    }
    case VK_END: {
        int i = ctrl ? n : c.cursor;
        while (i < n && s[i] != L'\n') i++;
        mover_a(c, i, mayus);
        return true;
    }
    case VK_BACK:
        if (a == b) c.ancla = ctrl ? palabra(s, n, a, -1) : paso(s, n, a, -1);
        cambiar(c, L"", 0);
        return true;
    case VK_DELETE:
        if (a == b) c.ancla = ctrl ? palabra(s, n, a, 1) : paso(s, n, a, 1);
        else if (mayus) {
            campo_orden(O_ED_CORTAR);
            return true;
        }
        cambiar(c, L"", 0);
        return true;
    case VK_INSERT:
        if (ctrl) campo_orden(O_ED_COPIAR);
        else if (mayus) campo_orden(O_ED_PEGAR);
        return true;
    case VK_TAB:
        if (c.id != N_CAMPO_FORM || ctrl) return false;
        mandar(mayus ? O_CAMPO_ANT : O_CAMPO_SIG); /* de casilla en casilla del formulario, no de botón en botón */
        return true;
    case VK_RETURN:
        if (c.lineas && !ctrl) cambiar(c, L"\n", 1);
        else if (c.al_intro) c.al_intro(c, mayus);
        else return false;
        return true;
    default: break;
    }
    if (ctrl && (k == 'A' || k == 'C' || k == 'X' || k == 'V')) {
        campo_orden(k == 'A' ? O_ED_TODO : k == 'C' ? O_ED_COPIAR : k == 'X' ? O_ED_CORTAR : O_ED_PEGAR);
        return true;
    }
    if (ctrl && k == 'Z' && !mayus) {
        if (n_deshacer && deshacer_[(n_deshacer - 1) % 32].id == c.id) {
            Antes &q = deshacer_[--n_deshacer % 32];
            c.s = q.s;
            c.cursor = c.ancla = q.cursor;
            q.id = 0;
            ultimo_cambio = 0;
            if (c.al_cambiar) c.al_cambiar(c);
            repintar();
        }
        return true;
    }
    /* las letras sueltas llegan por WM_CHAR: que no hagan de atajo del documento */
    return !ctrl && ((k >= '0' && k <= 'Z') || k == VK_SPACE || (k >= VK_NUMPAD0 && k <= VK_DIVIDE) || k >= VK_OEM_1);
}

/* ==================== Con el ratón ==================== */

static int punto(Campo &c, float x, float y) {
    Pieza *p = pieza_de(c.id);
    if (!p) return c.cursor;
    D2D1_RECT_F q = hueco(*p);
    IDWriteTextLayout *l = disposicion(c, *p, q);
    BOOL detras = FALSE, en = FALSE;
    DWRITE_HIT_TEST_METRICS m = {};
    int r = c.cursor;
    if (l && SUCCEEDED(l->HitTestPoint(x - q.left + c.dx, y - q.top + c.dy, &detras, &en, &m))) r = int(m.textPosition) + (detras ? int(m.length) : 0);
    if (l) l->Release();
    return menor(r, c.s.largo());
}

void campo_pulsar(Campo &c, float x, float y, int clics, bool mayus) {
    int i = punto(c, x, y), n = c.s.largo();
    const wchar_t *s = c.s;
    if (clics == 1) mover_a(c, i, mayus);
    else if (clics == 2 && !c.clave) {
        c.ancla = i;
        while (c.ancla > 0 && iswalnum(s[c.ancla - 1])) c.ancla--;
        while (i < n && iswalnum(s[i])) i++;
        c.cursor = i;
    } else {
        c.ancla = 0;
        c.cursor = n;
    }
    repintar();
}

void campo_arrastrar(Campo &c, float x, float y) {
    int i = punto(c, x, y);
    if (i != c.cursor) mover_a(c, i, true);
}
