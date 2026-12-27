/* SPDX-License-Identifier: AGPL-3.0-only */
/* El arranque y los cuadros de Windows para elegir ficheros. */
#include "aplicacion.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

/* ==================== Cuadros de Windows ==================== */

static bool elegido(IFileDialog *d, Txt *ruta) {
#ifdef KV_PRUEBAS_UI
    if (d) {
        *ruta = prueba_elige;
        return !prueba_elige.vacio();
    }
#endif
    Com<IShellItem> i;
    wchar_t *s = nullptr;
    if (!d || FAILED(d->Show(vt.h)) || FAILED(d->GetResult(i.sale())) || FAILED(i->GetDisplayName(SIGDN_FILESYSPATH, &s))) return false;
    *ruta = s;
    CoTaskMemFree(s);
    return true;
}

bool elegir_pdf(Txt *ruta) {
    Com<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, d.vacio()))) return false;
    const COMDLG_FILTERSPEC f[] = {{t(T_filtro_pdf), L"*.pdf"}, {t(T_filtro_todos), L"*.*"}};
    d->SetFileTypes(2, f);
    d->SetOptions(FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM);
    return elegido(d, ruta);
}

bool elegir_sitio(const wchar_t *nombre, bool pdf, const wchar_t *carpeta, Txt *ruta) {
    Com<IFileSaveDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileSaveDialog, d.vacio()))) return false;
    const COMDLG_FILTERSPEC f[] = {{t(T_filtro_pdf), L"*.pdf"}, {t(T_filtro_todos), L"*.*"}};
    if (pdf) {
        d->SetFileTypes(2, f);
        d->SetDefaultExtension(L"pdf");
    } else d->SetFileTypes(1, f + 1);
    d->SetOptions(FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOREADONLYRETURN);
    d->SetFileName(nombre);
    Com<IShellItem> c;
    if (carpeta && *carpeta && SUCCEEDED(SHCreateItemFromParsingName(carpeta, nullptr, IID_IShellItem, c.vacio()))) d->SetDefaultFolder(c);
    return elegido(d, ruta);
}

void mostrar_en_carpeta(const wchar_t *ruta) {
#ifdef KV_PRUEBAS_UI
    prueba_fuera = forma(L"carpeta %ls", ruta);
    if (vt.h) return;
#endif
    if (!fichero_tam(ruta, nullptr)) {
        avisar(t(T_no_esta), true);
        return;
    }
    LPITEMIDLIST i = nullptr;
    if (FAILED(SHParseDisplayName(ruta, nullptr, &i, 0, nullptr)) || FAILED(SHOpenFolderAndSelectItems(i, 0, nullptr, 0))) avisar(t(T_carpeta_sin), true);
    if (i) CoTaskMemFree(i);
}

/* Ficheros soltados sobre la ventana: el primero, en ella si está libre; los demás, cada uno en la suya */
void soltados(HDROP d) {
    UINT n = DragQueryFileW(d, 0xffffffff, nullptr, 0);
    int k = 0;
    for (UINT i = 0; i < n && k < 20; i++) {
        Txt r;
        UINT l = DragQueryFileW(d, i, nullptr, 0);
        r.s = static_cast<wchar_t *>(pedir((size_t(l) + 1) * sizeof(wchar_t)));
        DragQueryFileW(d, i, r.s, l + 1);
        if (!fichero_tam(r, nullptr)) continue; /* una carpeta */
        if (k++) otra_ventana(r);
        else abrir_ruta(r);
    }
    DragFinish(d);
}

/* ==================== Arranque ==================== */

#ifndef KV_PRUEBAS_UI
static
#endif
void preparar() {
    SetDllDirectoryW(L""); /* que nadie cuele una DLL en la carpeta desde la que se abre un documento */
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    SetErrorMode(SEM_FAILCRITICALERRORS); /* una unidad vacía no saca un cuadro */
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    idioma_del_sistema();
    ajustes_leer();
    char *f = a8(forma(L"%ls\\fuentes", static_cast<const wchar_t *>(carpeta_programa())));
    kv_fuentes(f);
    free(f);
}

/* Lo que quede a medias. Guardar, borrar una copia de seguridad e imprimir, hasta que acabe; lo demás no debería tardar. Un dibujo no se
 * puede interrumpir, y los hay que no acaban: a esos, y a cerrar el documento, que los espera, se les da un segundo. */
#ifndef KV_PRUEBAS_UI
static
#endif
void acabar_tareas() {
    double de = reloj();
    MSG m;
    for (;;) {
        if (imprimiendo() || tareas_en_marcha(SAL_ESPERA)) de = reloj(); /* al acabar puede dejar otro trabajo */
        else if (!tareas_en_marcha() || reloj() - de > (tareas_en_marcha(SAL_PLAZO) ? 10 : 1)) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    }
}

#ifndef KV_PRUEBAS_UI
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int mostrar) {
    preparar();
    int n = 0;
    wchar_t **v = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!ventana_crear(mostrar)) return 1;
    apartados_al_arrancar();
    int k = 0;
    for (int i = 1; v && i < n; i++) {
        if (!*v[i]) continue;
        if (k++) otra_ventana(v[i]);
        else lector_abrir(v[i]);
    }
    if (!k) ir_a(V_INICIO);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    acabar_tareas();
    ExitProcess(0); /* sin esperar a los hilos de dibujo: no dejan nada a medias */
}
#endif
