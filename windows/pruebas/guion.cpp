/* SPDX-License-Identifier: AGPL-3.0-only */
/* KriptaView manejado por un guión, con la ventana sin enseñar: los mismos mensajes que mandaría Windows y capturas de lo que se
 * ha dibujado. Nada sale de la ventana: ni cuadros, ni portapapeles, ni otros programas (prueba_*).
 *
 *   prueba_ventana CARPETA < guión      una orden por renglón; lo que falla se escribe y el programa acaba con 1
 */
#include "../fuente/imagen.h"
#include "../fuente/aplicacion.h"

#include <d3d11on12.h>
#include <dxgi1_4.h>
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
bool prueba_al_paso;

/* Disco lleno, o un corte a mitad, después de escribir tantos bytes: el enlazador pone esta función delante de la del núcleo */
static volatile LONG64 cabe = -1;
static bool corta;
static volatile LONG tarda; /* milisegundos que tarda el disco la próxima vez que se escriba */
extern "C" {
SSIZE_T __real_kv_w_write(int fd, const void *b, size_t n);
SSIZE_T __wrap_kv_w_write(int fd, const void *b, size_t n);
SSIZE_T __wrap_kv_w_write(int fd, const void *b, size_t n) {
    if (tarda) Sleep(DWORD(InterlockedExchange(&tarda, 0)));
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

static double TOPE = 120; /* con el ordenador muy cargado, las páginas pesadas tardan */
static int fallos, renglon;
static Txt carpeta;

int letra_del_sistema(int escritura, int estilo, uint32_t u, kv_letra *l); /* letras.cpp */

static void falla(const wchar_t *f, const wchar_t *a) {
    char *s = a8(a);
    char *q = a8(f);
    printf("FALLO renglón %d: %s «%s»\n", renglon, q, s);
    free(q);
    free(s);
    fallos++;
}

static ID3D11Device *de_tarjeta;
static volatile bool perdida_ya;
static ULONG usos;
static ULONG contar();
bool prueba_con_tarjeta();

static void fotograma() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    SendMessageW(vt.h, WM_PAINT, 0, 0); /* a una ventana sin enseñar no se lo manda Windows */
    if (perdida_ya && !usos && !prueba_con_tarjeta()) usos = contar(); /* perdida en marcha: desde aquí no puede bajar */
}

/* Con KV_TARDA, ahí el disco tarda. Con KV_CORTE, como si alguien matase el programa en ese punto, sin cerrar ni volcar nada; en el 7,
 * como si otro programa cambiara el original */
void prueba_punto(int n) {
    wchar_t c[16];
    if (GetEnvironmentVariableW(L"KV_TARDA", c, 16) && wcstol(c, nullptr, 10) == n) Sleep(20000); /* más que los 3 s del arranque, los 5 del cerrojo y los 10 de salir juntos */
    if (!GetEnvironmentVariableW(L"KV_CORTE", c, 16) || wcstol(c, nullptr, 10) != n) return;
    if (n != 7) TerminateProcess(GetCurrentProcess(), 77);
    HANDLE h = CreateFileW(L"casillas.pdf", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD k = 0;
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, "\n", 1, &k, nullptr)) TerminateProcess(GetCurrentProcess(), 78);
    CloseHandle(h);
}

static double salir_en = 1e9; /* segundos */
static Doc *retenido; /* como si un dibujo suyo no acabase: cerrarlo es un trabajo que se queda esperando */

/* Otro proceso, como otra ventana que se abre ahora, que hace solo ese renglón */
static void otro(const wchar_t *orden) {
    wchar_t yo[MAX_PATH];
    HANDLE de = nullptr, a = nullptr;
    SECURITY_ATTRIBUTES s = {sizeof(s), nullptr, TRUE};
    STARTUPINFOW i = {};
    PROCESS_INFORMATION p = {};
    DWORD n = 0, r = 99;
    if (!GetModuleFileNameW(nullptr, yo, MAX_PATH) || !CreatePipe(&de, &a, &s, 0)) return falla(L"no hay otro proceso", orden);
    SetHandleInformation(a, HANDLE_FLAG_INHERIT, 0);
    i.cb = sizeof(i);
    i.dwFlags = STARTF_USESTDHANDLES;
    i.hStdInput = de;
    i.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    i.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    Txt c = forma(L"\"%ls\" f", yo);
    const bool bien = CreateProcessW(yo, c.s, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &i, &p);
    CloseHandle(de);
    char *q = a8(orden);
    if (bien) WriteFile(a, q, DWORD(strlen(q)), &n, nullptr);
    free(q);
    CloseHandle(a);
    if (bien) {
        WaitForSingleObject(p.hProcess, 60000);
        GetExitCodeProcess(p.hProcess, &r);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
    }
    if (r) falla(forma(L"el otro proceso acaba con %lu", r), orden);
}

/* Hasta que no quede trabajo y tres fotogramas seguidos salgan iguales */
static void esperar(double tope) {
    double de = reloj();
    uint64_t antes = 0;
    int iguales = 0;
    Vec<uint8_t> px;
    do {
        if (!IsWindow(vt.h)) return; /* ya se ha cerrado */
        fotograma();
        Sleep(15);
        uint64_t h = 1469598103934665603u;
        dibujo_leer(px);
        for (int i = 0; i + 8 <= px.n; i += 8) {
            uint64_t v;
            memcpy(&v, px.v + i, 8);
            h = (h ^ v) * 1099511628211u;
        }
        iguales = h == antes && tareas_en_marcha() <= (retenido ? 1 : 0) ? iguales + 1 : 0;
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

/* Ninguna prueba usa la del equipo. La de aquí es Direct3D 12 por software, que se puede perder de verdad cuando se pide. */
static ID3D12Device5 *tarjeta;

HRESULT prueba_tarjeta(ID3D11Device **r) {
    if (perdida_ya) {
        printf("FALLO: se vuelve a pedir la tarjeta perdida\n");
        fallos++;
        return E_FAIL;
    }
    IDXGIFactory4 *f = nullptr;
    IDXGIAdapter *a = nullptr;
    ID3D12CommandQueue *q = nullptr;
    auto hacer12 = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(reinterpret_cast<void *>(GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice")));
    auto hacer11 = reinterpret_cast<PFN_D3D11ON12_CREATE_DEVICE>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"d3d11.dll"), "D3D11On12CreateDevice")));
    D3D12_COMMAND_QUEUE_DESC c = {};
    HRESULT e = E_FAIL;
    if (!hacer12 || !hacer11 || FAILED(e = CreateDXGIFactory2(0, __uuidof(IDXGIFactory4), reinterpret_cast<void **>(&f))) ||
        FAILED(e = f->EnumWarpAdapter(__uuidof(IDXGIAdapter), reinterpret_cast<void **>(&a))) ||
        FAILED(e = hacer12(a, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device5), reinterpret_cast<void **>(&tarjeta))) ||
        FAILED(e = tarjeta->CreateCommandQueue(&c, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&q))) ||
        FAILED(e = hacer11(tarjeta, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, reinterpret_cast<IUnknown **>(&q), 1, 0, r, nullptr, nullptr))) {
        printf("no hay tarjeta de pruebas (%08lx): todo por software\n", static_cast<unsigned long>(e)); /* solo fallan las de perderla */
        return e;
    }
    de_tarjeta = *r;
    de_tarjeta->AddRef();
    if (GetEnvironmentVariableW(L"KV_PRUEBA_TARJETA_MUERTA", nullptr, 0)) { /* se pierde entre pedirla y usarla */
        usos = contar();
        tarjeta->RemoveDevice();
        perdida_ya = true;
    }
    return S_OK;
}

/* Lo que cuelga de la tarjeta la sujeta: si después de perderla la cuenta baja, se ha soltado algo dentro de su controlador */
static void tarjeta_entera() {
    if (!perdida_ya || !usos) return; /* sin cuenta: se ha cerrado antes de notarlo */
    ULONG n = contar();
    if (n < usos) falla(L"se ha soltado algo de la tarjeta perdida", forma(L"%lu de %lu", n, usos));
}

static ULONG contar() {
    ULONG n = de_tarjeta->AddRef() - 1;
    de_tarjeta->Release();
    return n;
}

static DWORD WINAPI perder(void *ms) {
    Sleep(DWORD(reinterpret_cast<intptr_t>(ms)));
    tarjeta->RemoveDevice();
    perdida_ya = true;
    return 0;
}

/* Quieta: se pierde, y se tiene que seguir viendo lo mismo, salvo el borde de los iconos */
static void pierde() {
    Vec<uint8_t> a, b;
    if (perdida_ya) return tarjeta_entera(); /* la que se pierde antes de usarla */
    for (double de = reloj(); !prueba_con_tarjeta() && reloj() - de < TOPE;) fotograma(), Sleep(5);
    esperar(TOPE);
    if (!prueba_con_tarjeta()) return falla(L"no se usa la tarjeta", L"pierde");
    dibujo_leer(a);
    usos = contar();
    perder(nullptr);
    esperar(TOPE);
    dibujo_leer(b);
    int distintos = 0;
    for (int i = 0; i < a.n && a.n == b.n; i++) distintos += abs(a[i] - b[i]) > 2;
    if (!a.n || a.n != b.n || distintos > a.n / 100) falla(L"no se ve lo mismo", forma(L"%d y %d bytes, %d distintos", a.n, b.n, distintos));
    if (prueba_con_tarjeta()) falla(L"sigue con la tarjeta", L"pierde");
    tarjeta_entera();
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
    O(DOBLE_ANCHA), O(PONER_ASPECTO), O(BUSCAR), O(BUSCAR_SIG), O(BUSCAR_ANT), O(SALTO_ATRAS), O(SALTO_ADELANTE), O(LAPIZ_ACABAR), O(COMPARTIR),
    O(FIRMA_VER), O(ADJUNTO), O(CERRAR_VENTANA)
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
    } else if (es(L"rojo") || es(L"sin_rojo")) { /* algún píxel de lo que se ve */
        esperar(TOPE);
        Vec<uint8_t> px;
        if (!dibujo_leer(px)) return falla(L"no sale la captura", s);
        int rojos = 0;
        for (int i = 0; i + 3 < px.n; i += 4) rojos += px[i] < 60 && px[i + 1] < 60 && px[i + 2] > 200;
        if ((rojos > 0) != es(L"rojo")) falla(forma(L"%d píxeles rojos", rojos), s);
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
    } else if ((es(L"ventana") || es(L"tamano")) && swscanf(a, L"%f %f %f", &x, &y, &x2) >= 2) { /* ancho y alto de dentro, y la escala; tamano: sin esperar */
        if (x2 > 0) vt.escala = x2;
        RECT r = {0, 0, LONG(x * vt.escala), LONG(y * vt.escala)};
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(vt.h));
        SetWindowPos(vt.h, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        if (es(L"ventana")) esperar(TOPE);
    } else if (es(L"lleno") || es(L"corta")) {
        corta = es(L"corta");
        cabe = _wtoi64(a);
    } else if (es(L"imprime")) { /* en qué fichero, con la impresora de Windows que hace un PDF */
        HDC dc = CreateDCW(L"WINSPOOL", L"Microsoft Print to PDF", nullptr, nullptr);
        prueba_impreso = a;
        if (!dc) falla(L"no hay impresora de PDF", a);
        else imprimir_en(dc, 0, nullptr, 0);
        esperar(TOPE);
    } else if (es(L"pierde") && *a) { /* dentro de tantos milisegundos, sin esperar */
        for (double de = reloj(); !prueba_con_tarjeta() && reloj() - de < TOPE;) fotograma(), Sleep(5);
        if (!prueba_con_tarjeta()) falla(L"no se usa la tarjeta", s);
        else CloseHandle(CreateThread(nullptr, 0, perder, reinterpret_cast<void *>(intptr_t(wcstol(a, nullptr, 10))), 0, nullptr));
    } else if (es(L"pierde")) {
        pierde();
    } else if (es(L"perdida")) { /* ya se tiene que haber perdido, y seguir por software */
        esperar(TOPE);
        if (!perdida_ya || !usos || prueba_con_tarjeta()) falla(L"no se ha perdido", s);
        RECT r = {};
        GetClientRect(FindWindowExW(vt.h, nullptr, L"KriptaViewLienzo", nullptr), &r);
        if (r.right != vt.pw || r.bottom != vt.ph) falla(L"lo que se ve no llena la ventana", forma(L"%ldx%ld de %dx%d", r.right, r.bottom, vt.pw, vt.ph));
        tarjeta_entera();
    } else if (es(L"mide") && !wcsncmp(a, L"abrir ", 6)) {
        prueba_al_paso = true;
        medir_abrir(a + 6);
        prueba_al_paso = false;
    } else if (es(L"mide") && swscanf(a, L"bajar %f %f", &x, &y) == 2) {
        prueba_al_paso = true;
        medir_bajar(x, y);
        prueba_al_paso = false;
    } else if (es(L"retiene") && lec.doc && !retenido) {
        doc_tomar(retenido = lec.doc);
    } else if (es(L"libera") && retenido) {
        doc_dejar(retenido);
        retenido = nullptr;
        if (!*a) esperar(TOPE); /* libera ya: sin esperar */
    } else if (es(L"otro")) {
        otro(a);
    } else if (es(L"tarda")) { /* milisegundos */
        tarda = wcstol(a, nullptr, 10);
    } else if (es(L"tope")) { /* cuántos segundos puede tardar en estarse quieto lo que siga */
        TOPE = wcstod(a, nullptr);
    } else if (es(L"salir_en")) { /* cuántos segundos puede tardar en acabar el programa después del último renglón */
        salir_en = wcstod(a, nullptr);
    } else if (es(L"arranca")) {
        apartados_al_arrancar();
    } else if (es(L"apartados")) { /* cuántos hay en la carpeta */
        WIN32_FIND_DATAW d;
        HANDLE f = FindFirstFileW(L"*(copia de seguridad*).pdf", &d);
        if (f != INVALID_HANDLE_VALUE) {
            do n++; while (FindNextFileW(f, &d));
            FindClose(f);
        }
        if (n != int(wcstol(a, nullptr, 10))) falla(forma(L"hay %d apartados y se esperaban", n), a);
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
    } else if (es(L"letras")) { /* DirectWrite da un fichero que existe para alguna de las cuatro escrituras, en los cuatro estilos */
        int dadas = 0;
        for (int i = 0; i < 16; i++) {
            kv_letra l = {};
            if (!letra_del_sistema(i / 4, (i & 1 ? KV_LETRA_NEGRITA : 0) | (i & 2 ? KV_LETRA_CON_SERIFA : 0), i / 4 == KV_LETRA_COREANA ? 0xAC00 : 0x4E00, &l)) continue;
            const Txt r = a16(l.ruta);
            if (GetFileAttributesW(r) == INVALID_FILE_ATTRIBUTES) falla(L"no existe", r);
            fwprintf(stderr, L"letra %d: %ls, cara %d\n", i, static_cast<const wchar_t *>(r), l.cara);
            dadas++;
        }
        if (!dadas) falla(L"ninguna", s);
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
    if (IsWindow(vt.h)) mandar(O_CERRAR_VENTANA);
    const double sale = reloj();
    acabar_tareas();
    printf("salir: %.1f s\n", reloj() - sale);
    if (reloj() - sale > salir_en) falla(L"tarda en salir", forma(L"%.1f s", reloj() - sale));
    tarjeta_entera();
    printf(fallos ? "%d fallos\n" : "bien\n", fallos);
    fflush(stdout);
    ExitProcess(fallos ? 1 : 0);
}
