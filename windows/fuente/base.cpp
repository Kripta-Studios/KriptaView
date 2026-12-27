/* SPDX-License-Identifier: AGPL-3.0-only */
#include "comun.h"
#include "ventana.h"

#include <process.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdarg.h>
#include <stdio.h>

/* ==================== Memoria ==================== */

[[noreturn]] static void sin_memoria() {
    MessageBoxW(nullptr, t(T_err_memoria), L"KriptaView", MB_OK | MB_ICONERROR);
    ExitProcess(3);
}

void *pedir(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) sin_memoria();
    return p;
}

void *repedir(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) sin_memoria();
    return q;
}

/* Sin excepciones: los de la biblioteca de C++ las traerían enteras */
void *operator new(size_t n) { return pedir(n); }
void operator delete(void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
extern "C" void __cxa_pure_virtual() { abort(); }

/* ==================== Textos ==================== */

void Txt::poner(const wchar_t *o) { poner(o, o ? int(wcslen(o)) : 0); }

void Txt::poner(const wchar_t *o, int n) {
    wchar_t *nuevo = nullptr;
    if (n > 0) {
        nuevo = static_cast<wchar_t *>(pedir((size_t(n) + 1) * sizeof(wchar_t)));
        memcpy(nuevo, o, size_t(n) * sizeof(wchar_t));
    }
    free(s);
    s = nuevo;
}

Txt forma(const wchar_t *f, ...) {
    wchar_t corto[512];
    va_list a;
    va_start(a, f);
    int n = vsnwprintf(corto, 512, f, a);
    va_end(a);
    if (n >= 0 && n < 512) return Txt(corto);
    Txt r;
    for (int cap = 2048; cap < (1 << 24); cap *= 4) {
        wchar_t *p = static_cast<wchar_t *>(pedir(size_t(cap) * sizeof(wchar_t)));
        va_start(a, f);
        n = vsnwprintf(p, size_t(cap), f, a);
        va_end(a);
        bool cabe = n >= 0 && n < cap;
        if (cabe) r.poner(p);
        free(p);
        if (cabe) break;
    }
    return r;
}

char *a8(const wchar_t *s, int n) {
    if (!s) s = L"";
    if (n < 0) n = int(wcslen(s));
    int k = n ? WideCharToMultiByte(CP_UTF8, 0, s, n, nullptr, 0, nullptr, nullptr) : 0;
    char *r = static_cast<char *>(pedir(size_t(k) + 1));
    if (k) WideCharToMultiByte(CP_UTF8, 0, s, n, r, k, nullptr, nullptr);
    return r;
}

Txt a16(const char *s) {
    Txt r;
    int k = s && *s ? MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0) : 0;
    if (k <= 1) return r;
    r.s = static_cast<wchar_t *>(pedir(size_t(k) * sizeof(wchar_t)));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, r.s, k);
    return r;
}

Txt recortado(const wchar_t *s) {
    Txt r;
    if (!s) return r;
    while (*s && iswspace(*s)) s++;
    int n = int(wcslen(s));
    while (n && iswspace(s[n - 1])) n--;
    r.poner(s, n);
    return r;
}

bool en_ingles;

static const wchar_t *const TEXTOS[][2] = {
    {L"", L""},
#define T(id, es, en) {es, en},
#include "letreros.inc"
#undef T
};

const wchar_t *t(Id id) { return TEXTOS[id][en_ingles]; }

/* Español para quien tenga Windows en español, catalán, gallego o euskera; los demás, inglés, como en Android */
void idioma_del_sistema() {
    ULONG n = 0, cap = 0;
    en_ingles = true;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &n, nullptr, &cap) || !cap) return;
    wchar_t *v = static_cast<wchar_t *>(pedir(cap * sizeof(wchar_t)));
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &n, v, &cap)) {
        for (wchar_t *p = v; *p; p += wcslen(p) + 1) {
            if (!wcsncmp(p, L"es", 2)) en_ingles = false;
            else if (wcsncmp(p, L"en", 2)) continue;
            break;
        }
    }
    free(v);
}

/* ==================== Trabajos ==================== */

static LONG en_marcha[SAL_CLASES];

static void llevar(Tarea *q, WPARAM lanzada) {
    /* la cola admite 10.000 mensajes; si está llena, se espera a que se vacíe */
    while (!PostMessageW(vt.mensajes, WM_TAREA, lanzada, reinterpret_cast<LPARAM>(q))) {
        if (!IsWindow(vt.mensajes)) return;
        Sleep(10);
    }
}

static unsigned __stdcall correr(void *p) {
    Tarea *q = static_cast<Tarea *>(p);
    q->hacer();
    llevar(q, 1);
    return 0;
}

void tarea_lanzar(Tarea *q) {
    InterlockedIncrement(&en_marcha[q->al_salir]);
    /* 0: la pila del programa, que reserva los 8 MiB que puede pedir un PDF muy anidado */
    uintptr_t h = _beginthreadex(nullptr, 0, correr, q, 0, nullptr);
    if (h) {
        CloseHandle(reinterpret_cast<HANDLE>(h));
        return;
    }
    q->hacer(); /* sin hilos: peor es no hacerlo */
    llevar(q, 1);
}

void tarea_interfaz(Tarea *q) { llevar(q, 0); }

int tareas_en_marcha(Al_salir cuales) { return int(en_marcha[cuales]); }

int tareas_en_marcha() { return tareas_en_marcha(SAL_PLAZO) + tareas_en_marcha(SAL_ESPERA) + tareas_en_marcha(SAL_DEJA); }

LRESULT CALLBACK mensajes_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m != WM_TAREA) return DefWindowProcW(h, m, w, l);
    Tarea *q = reinterpret_cast<Tarea *>(l);
    if (w) InterlockedDecrement(&en_marcha[q->al_salir]);
    q->despues();
    delete q;
    return 0;
}

/* ==================== Ficheros ==================== */

bool fichero_leer(const wchar_t *ruta, Vec<uint8_t> &v, int64_t tope) {
    HANDLE h = CreateFileW(ruta_larga(ruta), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER tam;
    bool bien = GetFileSizeEx(h, &tam) && tam.QuadPart <= tope && tam.QuadPart < INT_MAX;
    if (bien) {
        v.vaciar();
        v.sitio(int(tam.QuadPart) + 1);
        while (v.n < int(tam.QuadPart)) {
            DWORD k = 0;
            if (!ReadFile(h, v.v + v.n, DWORD(tam.QuadPart - v.n), &k, nullptr) || !k) break;
            v.n += int(k);
        }
        bien = v.n == int(tam.QuadPart);
    }
    CloseHandle(h);
    return bien;
}

bool fichero_poner(const wchar_t *ruta, const void *p, size_t n) {
    Txt aparte = forma(L"%ls.%lu.nuevo", ruta, GetCurrentProcessId());
    HANDLE h = CreateFileW(aparte, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD k = 0;
    bool bien = WriteFile(h, p, DWORD(n), &k, nullptr) && k == n && FlushFileBuffers(h);
    CloseHandle(h);
    for (int i = 0; bien; i++) { /* otra ventana del lector puede estar leyéndolo justo ahora */
        if (MoveFileExW(aparte, ruta, MOVEFILE_REPLACE_EXISTING)) return true;
        if (i == 10) bien = false;
        Sleep(20);
    }
    DeleteFileW(aparte);
    return false;
}

bool fichero_tam(const wchar_t *ruta, int64_t *tam) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(ruta_larga(ruta), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
    if (tam) *tam = int64_t(a.nFileSizeHigh) << 32 | a.nFileSizeLow;
    return true;
}

const wchar_t *nombre_de(const wchar_t *ruta) {
    const wchar_t *r = ruta;
    for (const wchar_t *p = ruta; *p; p++) if ((*p == L'\\' || *p == L'/') && p[1]) r = p + 1;
    return r;
}

Txt carpeta_de(const wchar_t *ruta) {
    Txt r;
    r.poner(ruta, int(nombre_de(ruta) - ruta));
    return r;
}

Txt carpeta_programa() {
    wchar_t *p = static_cast<wchar_t *>(pedir(32768 * sizeof(wchar_t)));
    GetModuleFileNameW(nullptr, p, 32768);
    Txt r = carpeta_de(p);
    free(p);
    return r;
}

Txt carpeta_datos() {
    static Txt hecha;
    if (!hecha.vacio()) return hecha;
    wchar_t otra[1024];
    DWORD k = GetEnvironmentVariableW(L"KRIPTAVIEW_DATOS", otra, 1024); /* las pruebas no tocan los del usuario */
    if (k && k < 1024) {
        hecha = forma(L"%ls\\", otra);
    } else {
        Txt al_lado = forma(L"%lsdatos\\", static_cast<const wchar_t *>(carpeta_programa()));
        DWORD a = GetFileAttributesW(al_lado);
        PWSTR base = nullptr;
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) hecha = al_lado; /* el portátil la trae */
        else if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) hecha = forma(L"%ls\\KriptaView\\", base);
        CoTaskMemFree(base);
    }
    SHCreateDirectoryExW(nullptr, hecha, nullptr);
    return hecha;
}

Txt ruta_larga(const wchar_t *ruta) {
    if (wcslen(ruta) < MAX_PATH - 12 || !wcsncmp(ruta, L"\\\\?\\", 4)) return Txt(ruta);
    Txt r = ruta_entera(ruta);
    if (r[0] == L'\\' && r[1] == L'\\') return forma(L"\\\\?\\UNC\\%ls", static_cast<const wchar_t *>(r) + 2);
    return forma(L"\\\\?\\%ls", static_cast<const wchar_t *>(r));
}

Txt ruta_entera(const wchar_t *ruta) {
    DWORD n = GetFullPathNameW(ruta, 0, nullptr, nullptr);
    if (!n) return Txt(ruta);
    Txt r;
    r.s = static_cast<wchar_t *>(pedir((size_t(n) + 1) * sizeof(wchar_t)));
    GetFullPathNameW(ruta, n + 1, r.s, nullptr);
    return r;
}

Txt tam_dicho(int64_t b) {
    wchar_t s[64];
    return StrFormatByteSizeW(b, s, 64) ? Txt(s) : Txt();
}

uint64_t ahora_ms() {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return ((uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ull) / 10000;
}

double reloj() {
    static LARGE_INTEGER f;
    LARGE_INTEGER x;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&x);
    return double(x.QuadPart) / double(f.QuadPart);
}
