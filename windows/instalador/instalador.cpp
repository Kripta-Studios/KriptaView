/* SPDX-License-Identifier: AGPL-3.0-only */
/* El instalador y el desinstalador de KriptaView. Todo va en la cuenta de quien lo abre: sin permisos de administrador, sin
 * servicios y sin nada que se quede en marcha.
 *
 *   instalador [/S] [/D=carpeta]         /S: sin preguntar nada
 *   desinstalar.exe [/S] [/datos]        /datos: borra también los ajustes y la lista de recientes
 *
 * Deja la carpeta del programa, el acceso directo del menú Inicio y, en HKEY_CURRENT_USER, la entrada de «Aplicaciones
 * instaladas» y la que ofrece KriptaView en «Abrir con». No cambia con qué se abren los PDF: eso solo lo elige el usuario. */
#include <windows.h>

#include "paquete.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>

#define VERSION_(a, b, c) L"" #a "." #b "." #c
#define VERSION(a, b, c) VERSION_(a, b, c)
static const wchar_t VER[] = VERSION(KV_V1, KV_V2, KV_V3);
static const wchar_t QUITAR[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\KriptaView";
enum { RUTA = 2048 };

static bool en, callado;
static wchar_t carpeta[RUTA];
static const wchar_t *di(const wchar_t *es, const wchar_t *ing) { return en ? ing : es; }

/* ==================== Avisos ==================== */

static int preguntar(const wchar_t *titulo, const wchar_t *texto, const wchar_t *si, const wchar_t *casilla, bool *marcada, PCWSTR icono) {
    if (callado) return IDOK;
    TASKDIALOGCONFIG c = {};
    const TASKDIALOG_BUTTON b[] = {{IDOK, si}};
    int sale = IDCANCEL;
    BOOL m = marcada && *marcada;
    c.cbSize = sizeof(c);
    c.hInstance = GetModuleHandleW(nullptr);
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT | (m ? TDF_VERIFICATION_FLAG_CHECKED : 0);
    c.pszWindowTitle = L"KriptaView";
    c.pszMainInstruction = titulo;
    c.pszContent = texto;
    c.pszMainIcon = icono ? icono : MAKEINTRESOURCEW(1);
    c.pButtons = b;
    c.cButtons = 1;
    c.dwCommonButtons = icono == TD_ERROR_ICON ? 0 : casilla || icono ? TDCBF_CANCEL_BUTTON : 0;
    c.pszVerificationText = casilla;
    if (FAILED(TaskDialogIndirect(&c, &sale, nullptr, &m))) return IDCANCEL;
    if (marcada) *marcada = m;
    return sale;
}

static int mal(const wchar_t *que) {
    preguntar(di(L"No se ha podido terminar", L"It couldn't be completed"), que, di(L"Cerrar", L"Close"), nullptr, nullptr, TD_ERROR_ICON);
    return 1;
}

/* ==================== Ficheros ==================== */

static bool unir(wchar_t *r, const wchar_t *a, const wchar_t *b) { return _snwprintf(r, RUTA, L"%ls\\%ls", a, b) > 0 && wcslen(a) + wcslen(b) + 2 < RUTA; }

/* El de antes puede estar abierto: un programa en marcha no se puede borrar, pero sí cambiar de nombre */
static bool apartar(const wchar_t *r) {
    if (GetFileAttributesW(r) == INVALID_FILE_ATTRIBUTES || DeleteFileW(r)) return true;
    for (int i = 0; i < 100; i++) {
        wchar_t v[RUTA];
        if (_snwprintf(v, RUTA, L"%ls.%d.viejo", r, i) < 0) return false;
        if (MoveFileExW(r, v, MOVEFILE_REPLACE_EXISTING)) return true;
    }
    return false;
}

/* Lo que pone el instalador, por su nombre: en la carpeta puede haber cosas del usuario */
static const wchar_t *const FICHEROS[] = {
#define AVISO(nombre, fichero, recurso) fichero,
#include "avisos.inc" /* lo escribe avisos.cmake */
#undef AVISO
    L"KriptaView.exe", L"LEEME.txt", L"desinstalar.exe", L"fuentes\\OFL.txt", L"fuentes\\Arimo-Regular.ttf", L"fuentes\\Arimo-Bold.ttf",
    L"fuentes\\Arimo-Italic.ttf", L"fuentes\\Arimo-BoldItalic.ttf", L"fuentes\\Tinos-Regular.ttf", L"fuentes\\Tinos-Bold.ttf", L"fuentes\\Tinos-Italic.ttf",
    L"fuentes\\Tinos-BoldItalic.ttf", L"fuentes\\Cousine-Regular.ttf", L"fuentes\\Cousine-Bold.ttf", L"fuentes\\Cousine-Italic.ttf", L"fuentes\\Cousine-BoldItalic.ttf"};

/* Los que se apartaron otra vez, si ya nadie los usa, y los avisos de otra versión, que pueden llevar otro número */
static void limpiar(const wchar_t *c) {
    wchar_t r[RUTA], v[RUTA];
    for (const wchar_t *f : FICHEROS) {
        for (int i = 0; i < 100 && unir(r, c, f) && _snwprintf(v, RUTA, L"%ls.%d.viejo", r, i) > 0; i++) DeleteFileW(v);
        const wchar_t *nombre = wcsncmp(f, L"avisos\\", 7) ? nullptr : wcschr(f, L'_');
        for (int i = 1; nombre && i < 100; i++)
            if (_snwprintf(r, RUTA, L"avisos\\%d%ls", i, nombre) > 0 && unir(v, c, r)) DeleteFileW(v);
    }
}

static bool escribir(const wchar_t *r, const uint8_t *p, uint64_t n) {
    wchar_t t[RUTA];
    if (_snwprintf(t, RUTA, L"%ls.nuevo", r) < 0) return false;
    HANDLE h = CreateFileW(t, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool bien = true;
    while (n && bien) {
        DWORD k = n > (1u << 20) ? 1u << 20 : DWORD(n), van = 0;
        bien = WriteFile(h, p, k, &van, nullptr) && van == k;
        p += k;
        n -= k;
    }
    bien = CloseHandle(h) && bien && apartar(r) && MoveFileExW(t, r, MOVEFILE_REPLACE_EXISTING);
    if (!bien) DeleteFileW(t);
    return bien;
}

/* La carpeta que se elige puede ser de otra cosa y tener su propio LICENSE: si no es la de KriptaView, se pone una dentro */
static bool mi_carpeta() {
    wchar_t r[RUTA];
    if (!PathIsDirectoryW(carpeta) || PathIsDirectoryEmptyW(carpeta) || !_wcsicmp(PathFindFileNameW(carpeta), L"KriptaView")) return true;
    if (unir(r, carpeta, L"KriptaView.exe") && PathFileExistsW(r)) return true;
    if (!unir(r, carpeta, L"KriptaView")) return false;
    wcscpy(carpeta, r);
    return true;
}

/* Recorre el paquete: a cada fichero, su nombre y su contenido */
template <class F> static bool paquete(F f) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(10), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
    uint8_t *p = g ? static_cast<uint8_t *>(LockResource(g)) : nullptr;
    const size_t n = r ? SizeofResource(nullptr, r) : 0;
    uint64_t entero = 0;
    if (!p || n < 9) return false;
    memcpy(&entero, p, 8);
    if (entero > PAQUETE_TOPE) return false;
    uint8_t *q = static_cast<uint8_t *>(malloc(size_t(entero)));
    /* con su nombre entero, que una Cabinet.dll dejada en Descargas no se cuele */
    HMODULE cab = LoadLibraryExW(L"cabinet.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto crear = cab ? reinterpret_cast<decltype(&CreateDecompressor)>(reinterpret_cast<void *>(GetProcAddress(cab, "CreateDecompressor"))) : nullptr;
    auto sacar = cab ? reinterpret_cast<BOOL(WINAPI *)(DECOMPRESSOR_HANDLE, LPCVOID, SIZE_T, PVOID, SIZE_T, PSIZE_T)>(reinterpret_cast<void *>(GetProcAddress(cab, "Decompress"))) : nullptr;
    auto cerrar = cab ? reinterpret_cast<decltype(&CloseDecompressor)>(reinterpret_cast<void *>(GetProcAddress(cab, "CloseDecompressor"))) : nullptr;
    DECOMPRESSOR_HANDLE d;
    SIZE_T sale = 0;
    if (!q || !crear || !sacar || !cerrar || !crear(COMPRESS_ALGORITHM_LZMS, nullptr, &d)) return free(q), false;
    bool bien = sacar(d, p + 8, n - 8, q, size_t(entero), &sale) && sale == entero;
    cerrar(d);
    for (size_t i = 0; bien && i < sale;) {
        uint16_t l;
        uint64_t t;
        wchar_t nombre[260];
        bien = sale - i >= 2;
        if (!bien) break;
        memcpy(&l, q + i, 2);
        i += 2;
        bien = l && l < 260 && sale - i >= l * sizeof(wchar_t) + 8;
        if (!bien) break;
        memcpy(nombre, q + i, l * sizeof(wchar_t));
        nombre[l] = 0;
        i += l * sizeof(wchar_t);
        memcpy(&t, q + i, 8);
        i += 8;
        bien = t <= sale - i && f(nombre, q + i, t);
        i += size_t(t);
    }
    free(q);
    return bien;
}

/* ==================== Registro ==================== */

static bool poner(const wchar_t *clave, const wchar_t *nombre, const wchar_t *s) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, clave, nombre, REG_SZ, s, DWORD((wcslen(s) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
static bool poner(const wchar_t *clave, const wchar_t *nombre, DWORD v) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, clave, nombre, REG_DWORD, &v, sizeof(v)) == ERROR_SUCCESS;
}

static void acceso(wchar_t *r) {
    PWSTR p = nullptr;
    *r = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &p)) && !unir(r, p, L"KriptaView.lnk")) *r = 0;
    CoTaskMemFree(p);
}

static bool registrar(uint64_t bytes) {
    wchar_t exe[RUTA], s[RUTA + 64], quita[RUTA], l[RUTA];
    if (!unir(exe, carpeta, L"KriptaView.exe") || !unir(quita, carpeta, L"desinstalar.exe")) return false;
    bool bien = true;
    /* «Aplicaciones instaladas» */
    bien &= poner(QUITAR, L"DisplayName", L"KriptaView");
    bien &= poner(QUITAR, L"DisplayVersion", VER);
    bien &= poner(QUITAR, L"Publisher", L"Kripta Studios");
    bien &= poner(QUITAR, L"DisplayIcon", exe);
    bien &= poner(QUITAR, L"InstallLocation", carpeta);
    _snwprintf(s, RUTA + 64, L"\"%ls\"", quita);
    bien &= poner(QUITAR, L"UninstallString", s);
    _snwprintf(s, RUTA + 64, L"\"%ls\" /S", quita);
    bien &= poner(QUITAR, L"QuietUninstallString", s);
    bien &= poner(QUITAR, L"EstimatedSize", DWORD(bytes / 1024));
    bien &= poner(QUITAR, L"NoModify", 1);
    bien &= poner(QUITAR, L"NoRepair", 1);
    /* «Abrir con» y «Aplicaciones predeterminadas» */
    _snwprintf(s, RUTA + 64, L"\"%ls\" \"%%1\"", exe);
    bien &= poner(L"Software\\Classes\\KriptaView.pdf\\shell\\open\\command", nullptr, s);
    bien &= poner(L"Software\\Classes\\Applications\\KriptaView.exe\\shell\\open\\command", nullptr, s);
    _snwprintf(s, RUTA + 64, L"\"%ls\",0", exe);
    bien &= poner(L"Software\\Classes\\KriptaView.pdf\\DefaultIcon", nullptr, s);
    bien &= poner(L"Software\\Classes\\KriptaView.pdf", nullptr, di(L"Documento PDF", L"PDF document"));
    bien &= poner(L"Software\\Classes\\Applications\\KriptaView.exe", L"FriendlyAppName", L"KriptaView");
    bien &= poner(L"Software\\Classes\\Applications\\KriptaView.exe\\SupportedTypes", L".pdf", L"");
    bien &= poner(L"Software\\Classes\\.pdf\\OpenWithProgids", L"KriptaView.pdf", L"");
    bien &= poner(L"Software\\KriptaView\\Capabilities", L"ApplicationName", L"KriptaView");
    bien &= poner(L"Software\\KriptaView\\Capabilities", L"ApplicationDescription", di(L"Lector de PDF", L"PDF reader"));
    bien &= poner(L"Software\\KriptaView\\Capabilities\\FileAssociations", L".pdf", L"KriptaView.pdf");
    bien &= poner(L"Software\\RegisteredApplications", L"KriptaView", L"Software\\KriptaView\\Capabilities");
    /* El acceso directo del menú Inicio */
    acceso(l);
    IShellLinkW *e = nullptr;
    IPersistFile *f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&e)))) {
        e->SetPath(exe);
        e->SetWorkingDirectory(carpeta);
        e->SetDescription(di(L"Lector de PDF", L"PDF reader"));
        if (*l && SUCCEEDED(e->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&f)))) {
            bien &= SUCCEEDED(f->Save(l, TRUE));
            f->Release();
        }
        e->Release();
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return bien;
}

/* Hasta dos segundos: otro programa puede tenerlo abierto un momento */
static void borrar(const wchar_t *r) {
    for (int i = 0; i < 40 && !DeleteFileW(r) && GetFileAttributesW(r) != INVALID_FILE_ATTRIBUTES; i++) Sleep(50);
}

static void olvidar() {
    wchar_t l[RUTA];
    acceso(l);
    if (*l) borrar(l); /* recién puesto, el menú Inicio lo está leyendo */
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\KriptaView.pdf");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\KriptaView.exe");
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.pdf\\OpenWithProgids", L"KriptaView.pdf");
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"KriptaView");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\KriptaView");
    RegDeleteTreeW(HKEY_CURRENT_USER, QUITAR);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

/* Las copias del desinstalador que hayan quedado de otras veces */
static void limpiar_temporales() {
    wchar_t t[RUTA], m[RUTA], r[RUTA];
    WIN32_FIND_DATAW d;
    if (!GetTempPathW(RUTA, t) || _snwprintf(m, RUTA, L"%lsKriptaView-desinstalar-*.exe", t) < 0) return;
    HANDLE h = FindFirstFileW(m, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (_snwprintf(r, RUTA, L"%ls%ls", t, d.cFileName) > 0) DeleteFileW(r);
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

/* ==================== Instalar ==================== */

static int instalar() {
    bool abrir = true;
    if (!mi_carpeta()) return mal(di(L"No se puede crear la carpeta.", L"The folder can't be created."));
    wchar_t s[RUTA + 512];
    _snwprintf(s, RUTA + 512, di(L"Se instala solo para tu cuenta, sin permisos de administrador, en:\n%ls\n\nKriptaView aparecerá en «Abrir con». Para que abra siempre "
                              L"los PDF, elígelo en Configuración, Aplicaciones predeterminadas.",
                              L"It is installed for your account only, without administrator rights, in:\n%ls\n\nKriptaView will show up in “Open with”. To always open PDFs "
                              L"with it, choose it in Settings, Default apps."), carpeta);
    wchar_t t[80];
    _snwprintf(t, 80, di(L"Instalar KriptaView %ls", L"Install KriptaView %ls"), VER);
    if (preguntar(t, s, di(L"Instalar", L"Install"), di(L"Abrir KriptaView al terminar", L"Open KriptaView when done"), &abrir, nullptr) != IDOK) return 2;
    if (SHCreateDirectoryExW(nullptr, carpeta, nullptr) != ERROR_SUCCESS && !PathIsDirectoryW(carpeta)) return mal(di(L"No se puede crear la carpeta.", L"The folder can't be created."));
    limpiar(carpeta);
    limpiar_temporales();
    uint64_t bytes = 0;
    bool bien = paquete([&](const wchar_t *nombre, const uint8_t *p, uint64_t n) {
        wchar_t r[RUTA], c[RUTA];
        if (wcsstr(nombre, L"..") || !unir(r, carpeta, nombre)) return false;
        wcscpy(c, r);
        PathRemoveFileSpecW(c);
        SHCreateDirectoryExW(nullptr, c, nullptr);
        bytes += n;
        return escribir(r, p, n);
    });
    if (!bien) return mal(di(L"No se han podido escribir los ficheros. Mira si queda sitio en el disco y vuelve a intentarlo.",
                             L"The files couldn't be written. Check the free disk space and try again."));
    if (!registrar(bytes)) return mal(di(L"KriptaView está en su carpeta, pero no se ha podido añadir al menú Inicio o a «Abrir con».",
                                         L"KriptaView is in its folder, but it couldn't be added to the Start menu or to “Open with”."));
    wchar_t exe[RUTA];
    if (abrir && !callado && unir(exe, carpeta, L"KriptaView.exe")) ShellExecuteW(nullptr, L"open", exe, nullptr, carpeta, SW_SHOWNORMAL);
    return 0;
}

/* ==================== Desinstalar ==================== */

/* Lo que escribe el programa en su carpeta de datos (almacen.cpp), por su nombre: puede haber cosas de otro */
static void borrar_datos(const wchar_t *c) {
    static const wchar_t *const SUYOS[] = {L"ajustes.txt", L"ajustes.txt.*.nuevo", L"recientes.txt", L"recientes.txt.*.nuevo",
                                           L"apartados.txt", L"apartados.txt.*.nuevo",
                                           L"portadas\\????????????????.jpg", L"portadas\\????????????????.jpg.*.nuevo"};
    wchar_t p[RUTA], m[RUTA], r[RUTA];
    if (!unir(p, c, L"portadas")) return;
    const DWORD a = GetFileAttributesW(p);
    const bool enlace = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT); /* a otro sitio: no se sigue ni se toca */
    for (const wchar_t *f : SUYOS) {
        const bool portada = wcschr(f, L'\\');
        WIN32_FIND_DATAW d;
        if ((portada && enlace) || !unir(m, c, f)) continue;
        HANDLE h = FindFirstFileW(m, &d);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (d.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            if (portada && wcsspn(d.cFileName, L"0123456789abcdef") != 16) continue;
            if (unir(r, portada ? p : c, d.cFileName)) DeleteFileW(r);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    if (!enlace) RemoveDirectoryW(p); /* solo si se quedan vacías */
    RemoveDirectoryW(c);
}

static int quitar(const wchar_t *de, bool datos) {
    wchar_t r[RUTA];
    olvidar();
    for (const wchar_t *f : FICHEROS) {
        if (unir(r, de, f)) borrar(r); /* el desinstalador tarda un momento en cerrarse */
    }
    limpiar(de);
    if (unir(r, de, L"fuentes")) RemoveDirectoryW(r);
    if (unir(r, de, L"avisos")) RemoveDirectoryW(r);
    RemoveDirectoryW(de);
    if (datos) {
        PWSTR p = nullptr;
        const DWORD k = GetEnvironmentVariableW(L"KRIPTAVIEW_DATOS", r, RUTA); /* como el programa: las pruebas no tocan los del usuario */
        if (k) {
            if (k < RUTA) borrar_datos(r);
        } else if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)) && unir(r, p, L"KriptaView")) borrar_datos(r);
        CoTaskMemFree(p);
    }
    unir(r, de, L"KriptaView.exe");
    if (GetFileAttributesW(r) != INVALID_FILE_ATTRIBUTES) return mal(di(L"KriptaView está abierto. Ciérralo y borra después su carpeta.", L"KriptaView is open. Close it and then delete its folder."));
    if (!callado) preguntar(di(L"KriptaView ya no está", L"KriptaView has been removed"), nullptr, di(L"Cerrar", L"Close"), nullptr, nullptr, nullptr);
    return 0;
}

/* Un programa no puede borrarse a sí mismo: sigue una copia suya desde la carpeta temporal. A la copia la borra Windows al
 * cerrarse el último que la tiene abierta con FILE_FLAG_DELETE_ON_CLOSE, que es ella misma. */
static int desinstalar(bool datos) {
    if (preguntar(di(L"Desinstalar KriptaView", L"Uninstall KriptaView"), di(L"Se quita de tu cuenta. Tus documentos no se tocan.", L"It is removed from your account. Your documents are not touched."),
                  di(L"Desinstalar", L"Uninstall"), di(L"Borrar también los ajustes, los marcadores y la lista de recientes", L"Also delete settings, bookmarks and the recent list"),
                  &datos, nullptr) != IDOK) return 2;
    wchar_t yo[RUTA], t[RUTA], c[RUTA], orden[RUTA * 2 + 64];
    GetModuleFileNameW(nullptr, yo, RUTA);
    if (!GetTempPathW(RUTA, t) || _snwprintf(c, RUTA, L"%lsKriptaView-desinstalar-%lu.exe", t, GetCurrentProcessId()) < 0 || !CopyFileW(yo, c, FALSE))
        return mal(di(L"No se puede escribir en la carpeta temporal.", L"The temporary folder can't be written to."));
    _snwprintf(orden, RUTA * 2 + 64, L"\"%ls\" /quitar%ls%ls \"/D=%ls\"", c, callado ? L" /S" : L"", datos ? L" /datos" : L"", carpeta);
    STARTUPINFOW s = {};
    PROCESS_INFORMATION p;
    s.cb = sizeof(s);
    SECURITY_ATTRIBUTES hereda = {sizeof(hereda), nullptr, TRUE};
    HANDLE h = CreateFileW(c, 0, FILE_SHARE_READ | FILE_SHARE_DELETE, &hereda, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    const bool va = CreateProcessW(c, orden, nullptr, nullptr, h != INVALID_HANDLE_VALUE, 0, nullptr, t, &s, &p);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!va) return mal(di(L"No se puede seguir desde la carpeta temporal.", L"It can't go on from the temporary folder."));
    AllowSetForegroundWindow(p.dwProcessId);
    CloseHandle(p.hProcess);
    CloseHandle(p.hThread);
    return 0;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    SetDllDirectoryW(L"");
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    en = PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_SPANISH && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_GALICIAN &&
         PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_CATALAN && PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_BASQUE;
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) unir(carpeta, p, L"Programs\\KriptaView");
    CoTaskMemFree(p);
    bool quitando = false, datos = false;
    int n = 0;
    wchar_t elegida[RUTA] = L"";
    wchar_t **v = CommandLineToArgvW(GetCommandLineW(), &n);
    const bool lleva = FindResourceW(nullptr, MAKEINTRESOURCEW(10), RT_RCDATA) != nullptr;
    if (!lleva) { /* el desinstalador está en la carpeta que hay que quitar */
        GetModuleFileNameW(nullptr, carpeta, RUTA);
        PathRemoveFileSpecW(carpeta);
    }
    for (int i = 1; v && i < n; i++) {
        if (!_wcsicmp(v[i], L"/S")) callado = true;
        else if (!_wcsicmp(v[i], L"/datos")) datos = true;
        else if (!_wcsicmp(v[i], L"/quitar")) quitando = true;
        else if (!_wcsnicmp(v[i], L"/D=", 3) || (*elegida && *v[i] != L'/')) { /* sin comillas, los espacios la parten */
            const bool sigue = *elegida != 0;
            const wchar_t *s = sigue ? v[i] : v[i] + 3;
            if (wcslen(elegida) + wcslen(s) + 2 > RUTA) return 2;
            if (sigue) wcscat(elegida, L" ");
            wcscat(elegida, s);
        }
    }
    if (*elegida && !GetFullPathNameW(elegida, RUTA, carpeta, nullptr)) return 2;
    if (!*carpeta) return mal(di(L"No se encuentra la carpeta de programas de tu cuenta.", L"Your account's programs folder can't be found."));
    if (lleva) return instalar();
    if (!quitando) return desinstalar(datos);
    return quitar(carpeta, datos);
}
