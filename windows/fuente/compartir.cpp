/* SPDX-License-Identifier: AGPL-3.0-only */
/* Compartir: la hoja de Windows (correo, dispositivos cercanos, otras aplicaciones). combase.dll se carga al usarla. Si no se
 * puede, porque falta el servicio o el fichero está en un sitio que no admite, quien llama enseña el fichero en su carpeta. */
#include "ventana.h"

#include <asyncinfo.h>
#include <inspectable.h>
#include <shlwapi.h>
#include <shobjidl.h>

/* De las cabeceras de WinRT, solo lo que se usa: las de mingw-w64 se compilan en C, pero no en C++. Cada interfaz llega hasta su
 * última función que hace falta; las de en medio que no se llaman son huecos. */
#define HUECO(n) virtual HRESULT STDMETHODCALLTYPE hueco##n() = 0
struct Elemento : IInspectable {}; /* IStorageItem */
struct Iterador : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Current(Elemento **v) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_HasCurrent(boolean *v) = 0;
    virtual HRESULT STDMETHODCALLTYPE MoveNext(boolean *v) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMany(UINT32 k, Elemento **v, UINT32 *van) = 0;
};
struct Iterable : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE First(Iterador **v) = 0;
};
struct BuscaFichero : IInspectable { /* IAsyncOperation<StorageFile> */
    HUECO(1); HUECO(2);
    virtual HRESULT STDMETHODCALLTYPE GetResults(IInspectable **v) = 0;
};
struct Ficheros : IInspectable { /* IStorageFileStatics */
    virtual HRESULT STDMETHODCALLTYPE GetFileFromPathAsync(HSTRING ruta, BuscaFichero **v) = 0;
};
struct Propiedades : IInspectable { /* IDataPackagePropertySet */
    HUECO(1);
    virtual HRESULT STDMETHODCALLTYPE put_Title(HSTRING v) = 0;
};
struct Paquete : IInspectable { /* IDataPackage */
    HUECO(1);
    virtual HRESULT STDMETHODCALLTYPE get_Properties(Propiedades **v) = 0;
    HUECO(3); HUECO(4); HUECO(5); HUECO(6); HUECO(7); HUECO(8); HUECO(9); HUECO(10); HUECO(11); HUECO(12); HUECO(13); HUECO(14); HUECO(15);
    HUECO(16);
    virtual HRESULT STDMETHODCALLTYPE SetStorageItemsReadOnly(Iterable *v) = 0;
};
struct Peticion : IInspectable { /* IDataRequest */
    virtual HRESULT STDMETHODCALLTYPE get_Data(Paquete **v) = 0;
};
struct Llegada : IInspectable { /* IDataRequestedEventArgs */
    virtual HRESULT STDMETHODCALLTYPE get_Request(Peticion **v) = 0;
};
struct Aviso : IUnknown { /* ITypedEventHandler<DataTransferManager, DataRequestedEventArgs> */
    virtual HRESULT STDMETHODCALLTYPE Invoke(IInspectable *de, Llegada *a) = 0;
};
struct Gestor : IInspectable { /* IDataTransferManager */
    virtual HRESULT STDMETHODCALLTYPE add_DataRequested(Aviso *a, INT64 *ficha) = 0;
};
__CRT_UUID_DECL(Elemento, 0x4207a996, 0xca2f, 0x42f7, 0xbd, 0xe8, 0x8b, 0x10, 0x45, 0x7a, 0x7f, 0x30)
__CRT_UUID_DECL(Iterador, 0x05b487c2, 0x3830, 0x5d3c, 0x98, 0xda, 0x25, 0xfa, 0x11, 0x54, 0x2d, 0xbd)
__CRT_UUID_DECL(Iterable, 0xbb8b8418, 0x65d1, 0x544b, 0xb0, 0x83, 0x6d, 0x17, 0x2f, 0x56, 0x8c, 0x73)
__CRT_UUID_DECL(Ficheros, 0x5984c710, 0xdaf2, 0x43c8, 0x8b, 0xb4, 0xa4, 0xd3, 0xea, 0xcf, 0xd0, 0x3f)
__CRT_UUID_DECL(Aviso, 0xec6f9cc8, 0x46d0, 0x5e0e, 0xb4, 0xd2, 0x7d, 0x77, 0x73, 0xae, 0x37, 0xa0)
__CRT_UUID_DECL(Gestor, 0xa5caee9b, 0x8708, 0x49d1, 0x8d, 0x36, 0x67, 0xd2, 0x5a, 0x8d, 0xa0, 0x0c)

static HRESULT(WINAPI *activar)(HSTRING, REFIID, void **);
static HRESULT(WINAPI *cadena)(PCWSTR, UINT32, HSTRING *);
static HRESULT(WINAPI *soltar_cadena)(HSTRING);

static bool cargar() {
    static int puede;
    if (puede) return puede > 0;
    puede = -1;
    HMODULE m = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return false;
    auto usar_mta = reinterpret_cast<HRESULT(WINAPI *)(void **)>(reinterpret_cast<void *>(GetProcAddress(m, "CoIncrementMTAUsage")));
    activar = reinterpret_cast<decltype(activar)>(reinterpret_cast<void *>(GetProcAddress(m, "RoGetActivationFactory")));
    cadena = reinterpret_cast<decltype(cadena)>(reinterpret_cast<void *>(GetProcAddress(m, "WindowsCreateString")));
    soltar_cadena = reinterpret_cast<decltype(soltar_cadena)>(reinterpret_cast<void *>(GetProcAddress(m, "WindowsDeleteString")));
    void *galleta;
    if (!usar_mta || !activar || !cadena || !soltar_cadena || FAILED(usar_mta(&galleta))) return false;
    puede = 1;
    return true;
}

struct Cadena {
    HSTRING h = nullptr;
    explicit Cadena(const wchar_t *s) {
        if (FAILED(cadena(s, UINT32(wcslen(s)), &h))) h = nullptr;
    }
    ~Cadena() { soltar_cadena(h); }
    Cadena(const Cadena &) = delete;
    Cadena &operator=(const Cadena &) = delete;
};

/* Una lista con un fichero, que es lo que pide SetStorageItems */
struct Lista final : Iterable {
    LONG n = 1;
    Elemento *f;
    explicit Lista(Elemento *q) : f(q) { f->AddRef(); }
    ~Lista() { f->Release(); }
    Lista(const Lista &) = delete;
    Lista &operator=(const Lista &) = delete;

    struct Paso final : Iterador {
        LONG n = 1;
        Lista *l;
        bool hay = true;
        explicit Paso(Lista *q) : l(q) { l->AddRef(); }
        ~Paso() { l->Release(); }
        Paso(const Paso &) = delete;
        Paso &operator=(const Paso &) = delete;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **v) override {
            if (id != __uuidof(IUnknown) && id != __uuidof(IInspectable) && id != __uuidof(IAgileObject) && id != __uuidof(Iterador)) {
                *v = nullptr;
                return E_NOINTERFACE;
            }
            *v = static_cast<Iterador *>(this);
            AddRef();
            return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&n)); }
        ULONG STDMETHODCALLTYPE Release() override {
            LONG k = InterlockedDecrement(&n);
            if (!k) delete this;
            return ULONG(k);
        }
        HRESULT STDMETHODCALLTYPE GetIids(ULONG *k, IID **v) override { return *k = 0, *v = nullptr, S_OK; }
        HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING *s) override { return *s = nullptr, S_OK; }
        HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel *v) override { return *v = BaseTrust, S_OK; }
        HRESULT STDMETHODCALLTYPE get_Current(Elemento **v) override {
            *v = nullptr;
            if (!hay) return E_BOUNDS;
            *v = l->f;
            l->f->AddRef();
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE get_HasCurrent(boolean *v) override { return *v = hay, S_OK; }
        HRESULT STDMETHODCALLTYPE MoveNext(boolean *v) override { return hay = false, *v = false, S_OK; }
        HRESULT STDMETHODCALLTYPE GetMany(UINT32 k, Elemento **v, UINT32 *van) override {
            *van = 0;
            if (hay && k) {
                get_Current(v);
                hay = false;
                *van = 1;
            }
            return S_OK;
        }
    };

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **v) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IInspectable) && id != __uuidof(IAgileObject) && id != __uuidof(Iterable)) {
            *v = nullptr;
            return E_NOINTERFACE;
        }
        *v = static_cast<Iterable *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&n)); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG k = InterlockedDecrement(&n);
        if (!k) delete this;
        return ULONG(k);
    }
    HRESULT STDMETHODCALLTYPE GetIids(ULONG *k, IID **v) override { return *k = 0, *v = nullptr, S_OK; }
    HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING *s) override { return *s = nullptr, S_OK; }
    HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel *v) override { return *v = BaseTrust, S_OK; }
    HRESULT STDMETHODCALLTYPE First(Iterador **v) override { return *v = new Paso(this), S_OK; }
};

static Com<Elemento> fichero;
static Txt nombre;

struct Pedido final : Aviso {
    LONG n = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **v) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IAgileObject) && id != __uuidof(Aviso)) {
            *v = nullptr;
            return E_NOINTERFACE;
        }
        *v = static_cast<Aviso *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&n)); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG k = InterlockedDecrement(&n);
        if (!k) delete this;
        return ULONG(k);
    }
    HRESULT STDMETHODCALLTYPE Invoke(IInspectable *, Llegada *a) override {
        Com<Peticion> r;
        Com<Paquete> p;
        Com<Propiedades> pr;
        HRESULT h = a->get_Request(r.sale());
        if (SUCCEEDED(h)) h = r->get_Data(p.sale());
        if (SUCCEEDED(h)) h = p->get_Properties(pr.sale());
        if (FAILED(h)) return h;
        Cadena titulo(nombre);
        pr->put_Title(titulo.h);
        if (!fichero) return S_OK;
        Com<Iterable> l;
        *l.sale() = new Lista(fichero);
        return p->SetStorageItemsReadOnly(l);
    }
};

static bool enviar() {
    static Com<IDataTransferManagerInterop> puente;
    static Com<Gestor> gestor;
    if (!gestor) {
        Cadena clase(L"Windows.ApplicationModel.DataTransfer.DataTransferManager");
        if (FAILED(activar(clase.h, __uuidof(IDataTransferManagerInterop), puente.vacio()))) return false;
        if (FAILED(puente->GetForWindow(vt.h, __uuidof(Gestor), gestor.vacio()))) return gestor.soltar(), false;
        Com<Aviso> a;
        *a.sale() = new Pedido;
        INT64 f;
        if (FAILED(gestor->add_DataRequested(a, &f))) return gestor.soltar(), false;
    }
    return SUCCEEDED(puente->ShowShareUIForWindow(vt.h));
}

/* Buscar el fichero lleva unas milésimas, pero en un disco de red puede tardar: en otro hilo. */
static Elemento *buscar(const wchar_t *ruta) {
    Elemento *sale = nullptr;
    Com<Ficheros> fs;
    Cadena clase(L"Windows.Storage.StorageFile"), r(ruta);
    if (FAILED(activar(clase.h, __uuidof(Ficheros), fs.vacio()))) return nullptr;
    Com<BuscaFichero> op;
    Com<IAsyncInfo> info;
    Com<IInspectable> f;
    if (FAILED(fs->GetFileFromPathAsync(r.h, op.sale())) || FAILED(op->QueryInterface(__uuidof(IAsyncInfo), info.vacio()))) return nullptr;
    AsyncStatus e = AsyncStatus::Started;
    for (int i = 0; i < 1000 && SUCCEEDED(info->get_Status(&e)) && e == AsyncStatus::Started; i++) Sleep(5);
    if (e != AsyncStatus::Completed || FAILED(op->GetResults(f.sale()))) return nullptr;
    if (FAILED(f->QueryInterface(__uuidof(Elemento), reinterpret_cast<void **>(&sale)))) return nullptr;
    return sale;
}

void compartir(const wchar_t *ruta) {
    struct Van {
        Txt ruta;
        Elemento *f = nullptr;
    };
    Van *v = new Van;
    /* StorageFile no admite el prefijo de las rutas largas */
    if (!wcsncmp(ruta, L"\\\\?\\UNC\\", 8)) v->ruta = forma(L"\\%ls", ruta + 7);
    else v->ruta.poner(wcsncmp(ruta, L"\\\\?\\", 4) ? ruta : ruta + 4);
    if (!cargar()) {
        mostrar_en_carpeta(v->ruta);
        delete v;
        return;
    }
    fondo([v] { v->f = buscar(v->ruta); },
          [v] {
              *fichero.sale() = v->f;
              nombre.poner(PathFindFileNameW(v->ruta));
              if (!v->f || !enviar()) mostrar_en_carpeta(v->ruta);
              delete v;
          });
}
