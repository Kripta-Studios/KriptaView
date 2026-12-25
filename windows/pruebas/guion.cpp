/* SPDX-License-Identifier: AGPL-3.0-only */
/* KriptaView manejado por un guión, con la ventana sin enseñar: los mismos mensajes que mandaría Windows y capturas de lo que se
 * ha dibujado. Nada sale de la ventana: ni cuadros, ni portapapeles, ni otros programas (prueba_*).
 *
 *   prueba_ventana CARPETA < guión      una orden por renglón; lo que falla se escribe y el programa acaba con 1
 */
#include "../fuente/imagen.h"
#include "../fuente/aplicacion.h"

#include <errno.h>
#include <objbase.h>
#include <shlobj.h>
#include <stdio.h>
#include <windowsx.h>

void preparar();
void acabar_tareas();
bool dibujo_leer(Vec<uint8_t> &px);

extern double prueba_algo, prueba_nitido;
Txt prueba_elige, prueba_copiado, prueba_fuera, prueba_impreso;

/* Disco lleno, o un corte a mitad, después de escribir tantos bytes: el enlazador pone esta función delante de la del núcleo */
static volatile LONG64 cabe = -1;
static bool corta;
extern "C" {
SSIZE_T __real_kv_w_write(int fd, const void *b, size_t n);
SSIZE_T __wrap_kv_w_write(int fd, const void *b, size_t n);
SSIZE_T __wrap_kv_w_write(int fd, const void *b, size_t n) {
    if (cabe < 0) return __real_kv_w_write(fd, b, n);
    if (int64_t(n) > cabe) {
        if (cabe) __real_kv_w_write(fd, b, size_t(cabe));
        cabe = 0;
        if (corta) TerminateProcess(GetCurrentProcess(), 77);
        *_errno() = ENOSPC;
        return -1;
    }
    cabe -= int64_t(n);
    return __real_kv_w_write(fd, b, n);
}
}

static const double TOPE = 120; /* con el ordenador muy cargado, las páginas pesadas tardan */
static int fallos, renglon;
static Txt carpeta;

static void falla(const wchar_t *f, const wchar_t *a) {
    char *s = a8(a);
    char *q = a8(f);
    printf("FALLO renglón %d: %s «%s»\n", renglon, q, s);
    free(q);
    free(s);
    fallos++;
}

static void fotograma() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    SendMessageW(vt.h, WM_PAINT, 0, 0); /* a una ventana sin enseñar no se lo manda Windows */
}

/* Hasta que no quede trabajo y tres fotogramas seguidos salgan iguales */
static void esperar(double tope) {
    double de = reloj();
    uint64_t antes = 0;
    int iguales = 0;
    Vec<uint8_t> px;
    do {
        fotograma();
        Sleep(15);
        uint64_t h = 1469598103934665603u;
        dibujo_leer(px);
        for (int i = 0; i + 8 <= px.n; i += 8) {
            uint64_t v;
            memcpy(&v, px.v + i, 8);
            h = (h ^ v) * 1099511628211u;
        }
        iguales = h == antes && !tareas_en_marcha() ? iguales + 1 : 0;
        antes = h;
        if (reloj() - de > tope) {
            falla(L"no se está quieto", L"esperar");
            return;
        }
    } while (iguales < 8);
}

/* mide abrir RUTA: milisegundos hasta ver la página y hasta verla a su tamaño, con el programa ya en marcha
 * mide bajar SEGUNDOS MUESCAS: con la rueda, lo que tarda cada fotograma y en cuántos falta algo por dibujar */
static int por_tamano(const void *a, const void *b) {
    double x = *static_cast<const double *>(a), y = *static_cast<const double *>(b);
    return x < y ? -1 : x > y;
}
static void medir_abrir(const wchar_t *ruta) {
    if (lec.doc || lec.abriendo > 0) lector_cerrar();
    esperar(TOPE);
    prueba_algo = prueba_nitido = 0;
    double de = reloj(), algo = 0, bien = 0;
    lector_abrir(ruta);
    while (!bien && reloj() - de < 60) {
        fotograma();
        double t = (reloj() - de) * 1e3;
        if (!algo && prueba_algo > 0.99) algo = t;
        if (prueba_nitido > 0.99) bien = t;
        Sleep(1);
    }
    printf("abrir: algo %.0f ms, nítida %.0f ms, %d páginas\n", algo, bien, lec.doc ? lec.doc->paginas : 0);
}
static void medir_bajar(double segundos, double muescas) {
    Vec<double> v;
    int borrosos = 0, huecos = 0;
    double de = reloj(), proximo = de;
    POINT p = {LONG(200 * vt.escala), LONG(300 * vt.escala)};
    ClientToScreen(vt.h, &p);
    while (reloj() - de < segundos) {
        SendMessageW(vt.h, WM_MOUSEWHEEL, MAKEWPARAM(0, int(-muescas * WHEEL_DELTA)), MAKELPARAM(p.x, p.y));
        double a = reloj();
        fotograma();
        v.poner((reloj() - a) * 1e3);
        borrosos += prueba_nitido < 0.99;
        huecos += prueba_algo < 0.99;
        proximo += 1. / 60;
        while (reloj() < proximo) Sleep(1);
    }
    double suma = 0;
    for (double x : v) suma += x;
    qsort(v.v, size_t(v.n), sizeof(double), por_tamano);
    printf("bajar: %d fotogramas, media %.2f ms, p95 %.2f, peor %.2f; sin nitidez %.1f %%, con huecos %.1f %%\n", v.n, suma / v.n, v.v[v.n * 95 / 100],
           v.v[v.n - 1], 100. * borrosos / v.n, 100. * huecos / v.n);
}

static Pieza *busca(const wchar_t *s, bool pulsable) {
    int k = pulsable ? capa_de_arriba() : 0;
    size_t n = wcslen(s);
    bool trozo = n && s[n - 1] == L'*';
    if (trozo) n--;
    for (int vuelta = 0; vuelta < 2; vuelta++)
        for (int i = vt.piezas.n - 1; i >= 0; i--) {
            Pieza &p = vt.piezas[i];
            if (p.capa < k || (pulsable && (!p.id || !(p.orden || p.rol >= R_CAMPO)))) continue;
            const wchar_t *q = vuelta ? p.nombre : p.texto;
            if (trozo ? !wcsncmp(q, s, n) : !wcscmp(q, s)) return &p;
        }
    return nullptr;
}

static LPARAM sitio(float x, float y) { return MAKELPARAM(int(x * vt.escala + 0.5f), int(y * vt.escala + 0.5f)); }
static void raton(int que, float x, float y, WPARAM w = 0) {
    static const UINT M[] = {WM_LBUTTONDOWN, WM_MOUSEMOVE, WM_LBUTTONUP, WM_RBUTTONUP, WM_LBUTTONDBLCLK};
    SendMessageW(vt.h, M[que], w, sitio(x, y));
}
static void clic(float x, float y, WPARAM w = 0) {
    raton(1, x, y);
    raton(0, x, y, w | MK_LBUTTON);
    raton(2, x, y, w);
}

static void tecla(const wchar_t *s) { /* ctrl+mayus+F3 */
    static const struct { const wchar_t *n; int k; } T[] = {
        {L"esc", VK_ESCAPE}, {L"intro", VK_RETURN}, {L"tab", VK_TAB}, {L"izq", VK_LEFT}, {L"der", VK_RIGHT}, {L"arriba", VK_UP}, {L"abajo", VK_DOWN},
        {L"inicio", VK_HOME}, {L"fin", VK_END}, {L"repag", VK_PRIOR}, {L"avpag", VK_NEXT}, {L"supr", VK_DELETE}, {L"borrar", VK_BACK},
        {L"espacio", VK_SPACE}, {L"mas", VK_OEM_PLUS}, {L"menos", VK_OEM_MINUS}, {L"menu", VK_APPS}};
    BYTE e[256] = {};
    int k = 0;
    for (const wchar_t *p = s; *p;) {
        size_t n = wcscspn(p, L"+");
        auto es = [&](const wchar_t *q) { return wcslen(q) == n && !_wcsnicmp(p, q, n); };
        if (es(L"ctrl")) e[VK_CONTROL] = 0x80;
        else if (es(L"mayus")) e[VK_SHIFT] = 0x80;
        else if (es(L"alt")) e[VK_MENU] = 0x80;
        else if (n == 1) k = towupper(*p);
        else if ((*p == L'f' || *p == L'F') && n < 4 && iswdigit(p[1])) k = VK_F1 + int(wcstol(p + 1, nullptr, 10)) - 1;
        else for (auto &t : T) if (es(t.n)) k = t.k;
        p += n;
        if (*p) p++;
    }
    if (!k) {
        falla(L"no sé qué tecla es", s);
        return;
    }
    BYTE nada[256] = {};
    SetKeyboardState(e);
    SendMessageW(vt.h, e[VK_MENU] ? WM_SYSKEYDOWN : WM_KEYDOWN, WPARAM(k), 1);
    SetKeyboardState(nada);
    MSG m; /* sin las letras que TranslateMessage no ha llegado a hacer */
    while (PeekMessageW(&m, vt.h, WM_CHAR, WM_CHAR, PM_REMOVE)) { }
}

static const struct { const wchar_t *n; int o; } ORDENES[] = {
#define O(n) {L"" #n, O_##n}
    O(ATRAS), O(GUARDAR), O(GUARDAR_COPIA), O(ABRIR), O(COPIAR), O(TODO), O(TODA_PAGINA), O(RESALTAR), O(SUBRAYAR), O(TACHAR), O(DESHACER), O(REHACER),
    O(PANEL), O(PESTANA), O(IR_PAGINA), O(AJUSTES), O(PROPIEDADES), O(CAPAS), O(ADJUNTOS), O(FIRMAS), O(ATAJOS), O(ACERCA), O(DIBUJAR), O(NOTA),
    O(GIRAR), O(GIRAR_IZQ), O(DISPOSICION), O(COLOR), O(COMPLETA), O(PRESENTAR), O(ZOOM), O(AJUSTAR_ANCHO), O(AJUSTAR_PAGINA), O(TAM_REAL), O(PORTADA),
    O(DOBLE_ANCHA), O(PONER_ASPECTO), O(BUSCAR), O(BUSCAR_SIG), O(BUSCAR_ANT), O(SALTO_ATRAS), O(SALTO_ADELANTE), O(LAPIZ_ACABAR), O(COMPARTIR)
#undef O
};

static void hacer(wchar_t *s) {
    wchar_t *a = s + wcscspn(s, L" ");
    if (*a) *a++ = 0;
    auto es = [&](const wchar_t *q) { return !wcscmp(s, q); };
    float x = 0, y = 0, x2 = 0, y2 = 0;
    int n = 0;
    if (es(L"abrir")) {
        if (lec.doc || lec.abriendo > 0) lector_cerrar();
        lector_abrir(a);
        esperar(TOPE);
    } else if (es(L"lanza")) { /* abrir sin esperar */
        if (lec.doc || lec.abriendo > 0) lector_cerrar();
        if (*a) lector_abrir(a);
        else ir_a(V_INICIO);
    } else if (es(L"suelta")) { /* un fichero soltado sobre la ventana */
        size_t b = (wcslen(a) + 2) * sizeof(wchar_t);
        HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + b);
        DROPFILES *d = static_cast<DROPFILES *>(GlobalLock(g));
        d->pFiles = sizeof(*d);
        d->fWide = TRUE;
        memcpy(d + 1, a, b - sizeof(wchar_t));
        GlobalUnlock(g);
        SendMessageW(vt.h, WM_DROPFILES, WPARAM(g), 0);
        esperar(TOPE);
    } else if (es(L"esperar")) {
        esperar(*a ? wcstod(a, nullptr) : TOPE);
    } else if (es(L"pausa")) {
        for (double de = reloj(), k = wcstod(a, nullptr); reloj() - de < k;) fotograma(), Sleep(10);
    } else if (es(L"foto")) {
        esperar(TOPE);
        Vec<uint8_t> px;
        if (!dibujo_leer(px) || !imagen_escribir(forma(L"%ls\\%ls.png", static_cast<const wchar_t *>(carpeta), a), px.v, vt.pw, vt.ph, false)) falla(L"no sale la captura", a);
    } else if (es(L"pulsa") || es(L"derecho")) {
        fotograma();
        Pieza *p = busca(a, true);
        if (!p) {
            falla(L"no está", a);
            return;
        }
        if (p->marcas & P_APAGADA) falla(L"está apagado", a);
        x = (p->c.left + p->c.right) / 2;
        y = (p->c.top + p->c.bottom) / 2;
        if (p->recortada && (x < p->ventanilla.left || x > p->ventanilla.right || y < p->ventanilla.top || y > p->ventanilla.bottom)) falla(L"no se ve", a);
        if (es(L"derecho")) raton(1, x, y), raton(3, x, y);
        else clic(x, y);
        esperar(TOPE);
    } else if (es(L"clic") && swscanf(a, L"%f %f", &x, &y) == 2) {
        clic(x, y, wcsstr(a, L"mayus") ? MK_SHIFT : 0);
        if (wcsstr(a, L"doble")) raton(4, x, y, MK_LBUTTON), raton(2, x, y);
        esperar(TOPE);
    } else if (es(L"menu") && swscanf(a, L"%f %f", &x, &y) == 2) {
        raton(1, x, y);
        raton(3, x, y);
        esperar(TOPE);
    } else if (es(L"encima") && swscanf(a, L"%f %f", &x, &y) == 2) {
        raton(1, x, y);
        esperar(TOPE);
    } else if (es(L"arrastra") && swscanf(a, L"%f %f %f %f", &x, &y, &x2, &y2) == 4) {
        raton(1, x, y);
        raton(0, x, y, MK_LBUTTON);
        for (int i = 1; i <= 12; i++) {
            raton(1, x + (x2 - x) * float(i) / 12, y + (y2 - y) * float(i) / 12, MK_LBUTTON);
            fotograma();
            Sleep(8);
        }
        raton(2, x2, y2);
        esperar(TOPE);
    } else if (es(L"dedo") && swscanf(a, L"%f %f %f %f", &x, &y, &x2, &y2) == 4) {
        dedo_en(0, 1, x, y, false, false);
        for (int i = 1; i <= 12; i++) {
            dedo_en(1, 1, x + (x2 - x) * float(i) / 12, y + (y2 - y) * float(i) / 12, false, false);
            fotograma();
            Sleep(8);
        }
        dedo_en(2, 1, x2, y2, false, false);
        esperar(TOPE);
    } else if (es(L"pellizco") && swscanf(a, L"%f %f %f %f", &x, &y, &x2, &y2) == 4) { /* centro y separación, de una a otra */
        dedo_en(0, 1, x - x2 / 2, y, false, false);
        dedo_en(0, 2, x + x2 / 2, y, false, false);
        for (int i = 1; i <= 16; i++) {
            float k = x2 + (y2 - x2) * float(i) / 16;
            dedo_en(1, 1, x - k / 2, y, false, false);
            dedo_en(1, 2, x + k / 2, y, false, false);
            fotograma();
            Sleep(8);
        }
        dedo_en(2, 2, x + y2 / 2, y, false, false);
        dedo_en(2, 1, x - y2 / 2, y, false, false);
        esperar(TOPE);
    } else if (es(L"rueda") && swscanf(a, L"%f %f %f %f", &x, &y, &x2, &y2) == 4) { /* dónde, muescas y 1 si con Ctrl */
        POINT p = {LONG(x * vt.escala), LONG(y * vt.escala)};
        ClientToScreen(vt.h, &p);
        SendMessageW(vt.h, WM_MOUSEWHEEL, MAKEWPARAM(y2 != 0 ? MK_CONTROL : 0, int(x2 * WHEEL_DELTA)), MAKELPARAM(p.x, p.y));
        esperar(TOPE);
    } else if (es(L"tecla")) {
        tecla(a);
        esperar(TOPE);
    } else if (es(L"escribe")) {
        for (const wchar_t *p = a; *p; p++) SendMessageW(vt.h, WM_CHAR, WPARAM(*p), 1);
        esperar(TOPE);
    } else if (es(L"orden") || es(L"manda")) { /* manda: sin esperar a que acabe */
        int cual = -1;
        size_t k = wcscspn(a, L" ");
        for (auto &o : ORDENES) if (wcslen(o.n) == k && !wcsncmp(o.n, a, k)) cual = o.o;
        if (cual < 0) falla(L"no sé qué orden es", a);
        else mandar(cual, wcstol(a + k, nullptr, 10));
        if (es(L"orden")) esperar(TOPE);
    } else if (es(L"ventana") && swscanf(a, L"%f %f %f", &x, &y, &x2) >= 2) { /* ancho y alto de dentro, y la escala */
        if (x2 > 0) vt.escala = x2;
        RECT r = {0, 0, LONG(x * vt.escala), LONG(y * vt.escala)};
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(vt.h));
        SetWindowPos(vt.h, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        esperar(TOPE);
    } else if (es(L"lleno") || es(L"corta")) {
        corta = es(L"corta");
        cabe = _wtoi64(a);
    } else if (es(L"imprime")) { /* en qué fichero, con la impresora de Windows que hace un PDF */
        HDC dc = CreateDCW(L"WINSPOOL", L"Microsoft Print to PDF", nullptr, nullptr);
        prueba_impreso = a;
        if (!dc) falla(L"no hay impresora de PDF", a);
        else imprimir_en(dc, 0, nullptr, 0);
        esperar(TOPE);
    } else if (es(L"mide") && !wcsncmp(a, L"abrir ", 6)) {
        medir_abrir(a + 6);
    } else if (es(L"mide") && swscanf(a, L"bajar %f %f", &x, &y) == 2) {
        medir_bajar(x, y);
    } else if (es(L"elige")) {
        prueba_elige = a;
    } else if (es(L"hay") || es(L"falta")) {
        esperar(TOPE);
        if (!busca(a, false) == es(L"hay")) falla(es(L"hay") ? L"tendría que estar" : L"no tendría que estar", a);
    } else if (es(L"copiado") || es(L"fuera")) {
        const Txt &q = es(L"copiado") ? prueba_copiado : prueba_fuera;
        n = int(wcslen(a));
        if (n && a[n - 1] == L'*' ? wcsncmp(q, a, size_t(n - 1)) : wcscmp(q, a)) falla(forma(L"se esperaba «%ls» y es", a), q);
    } else if (es(L"piezas")) {
        fotograma();
        for (Pieza &p : vt.piezas) {
            if (!*p.texto && !*p.nombre) continue;
            char *u = a8(p.texto), *v = a8(p.nombre);
            printf("  %d %c%c %4.0f %4.0f %4.0fx%-4.0f %s%s%s\n", p.capa, p.orden ? '>' : ' ', p.marcas & P_APAGADA ? '-' : p.marcas & P_PUESTA ? '*' : ' ', p.c.left, p.c.top,
                   p.c.right - p.c.left, p.c.bottom - p.c.top, u, *u && *v ? " | " : "", v);
            free(u);
            free(v);
        }
    } else if (es(L"contraste")) { /* como si Windows estuviera en contraste alto, con los colores que tenga */
        vt.contraste = *a == L'1';
        repintar();
        esperar(TOPE);
    } else if (es(L"idioma")) {
        en_ingles = !wcscmp(a, L"en");
    } else falla(L"no sé qué es", s);
}

int wmain(int n, wchar_t **v) {
    if (n < 2) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    carpeta = v[1];
    if (GetEnvironmentVariableW(L"KRIPTAVIEW_DATOS", nullptr, 0) < 2) {
        printf("Falta KRIPTAVIEW_DATOS: la carpeta de los datos de la prueba\n");
        return 2;
    }
    FILETIME nace, x, ya;
    GetProcessTimes(GetCurrentProcess(), &nace, &x, &x, &x);
    GetSystemTimePreciseAsFileTime(&ya);
    const double cargar = double((uint64_t(ya.dwHighDateTime) << 32 | ya.dwLowDateTime) - (uint64_t(nace.dwHighDateTime) << 32 | nace.dwLowDateTime)) / 1e4;
    const double de = reloj();
    preparar();
    en_ingles = false;
    const double listo = reloj();
    if (!ventana_crear(SW_HIDE)) return 2;
    const double creada = reloj();
    fotograma();
    printf("arranque: cargar %.0f ms, preparar %.0f, ventana %.0f, primer dibujo %.0f\n", cargar, (listo - de) * 1e3, (creada - listo) * 1e3, (reloj() - creada) * 1e3);
    vt.animaciones = true;
    ir_a(V_INICIO);
    static char s[8192];
    while (fgets(s, sizeof(s), stdin)) {
        renglon++;
        s[strcspn(s, "\r\n")] = 0;
        if (!*s || *s == '#') continue;
        Txt w = a16(s);
        hacer(w.s);
        fflush(stdout);
    }
    mandar(O_CERRAR_VENTANA);
    acabar_tareas();
    printf(fallos ? "%d fallos\n" : "bien\n", fallos);
    fflush(stdout);
    ExitProcess(fallos ? 1 : 0);
}
