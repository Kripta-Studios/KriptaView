/* SPDX-License-Identifier: AGPL-3.0-only */
#include "imagen.h"

#include <wincodec.h>

struct ComListo { /* en el hilo que sea */
    HRESULT r = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComListo() { if (SUCCEEDED(r)) CoUninitialize(); }
};

bool imagen_escribir(const wchar_t *ruta, const uint8_t *px, int w, int h, bool jpeg) {
    ComListo q;
    Com<IWICImagingFactory> f;
    Com<IWICBitmapEncoder> e;
    Com<IWICBitmapFrameEncode> m;
    Com<IWICBitmap> b;
    Com<IWICFormatConverter> c;
    Txt aparte = forma(L"%ls.%lu.nuevo", ruta, GetCurrentProcessId());
    bool bien = false;
    {
        Com<IWICStream> s;
        WICPixelFormatGUID g = jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
        bien = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), f.vacio())) &&
               SUCCEEDED(f->CreateStream(s.sale())) && SUCCEEDED(s->InitializeFromFilename(aparte, GENERIC_WRITE)) &&
               SUCCEEDED(f->CreateEncoder(jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, e.sale())) &&
               SUCCEEDED(e->Initialize(s, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(m.sale(), nullptr)) &&
               SUCCEEDED(m->Initialize(nullptr)) && SUCCEEDED(m->SetSize(UINT(w), UINT(h))) &&
               SUCCEEDED(f->CreateBitmapFromMemory(UINT(w), UINT(h), GUID_WICPixelFormat32bppBGRA, UINT(w) * 4, UINT(w * h) * 4, const_cast<BYTE *>(px), b.sale())) &&
               SUCCEEDED(f->CreateFormatConverter(c.sale())) &&
               SUCCEEDED(c->Initialize(b, g, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(m->SetPixelFormat(&g)) &&
               SUCCEEDED(m->WriteSource(c, nullptr)) && SUCCEEDED(m->Commit()) && SUCCEEDED(e->Commit());
        m.soltar();
        e.soltar();
    }
    if (bien) bien = MoveFileExW(aparte, ruta, MOVEFILE_REPLACE_EXISTING);
    if (!bien) DeleteFileW(aparte);
    return bien;
}

uint8_t *imagen_leer(const wchar_t *ruta, int *w, int *h) {
    ComListo q;
    Com<IWICImagingFactory> f;
    Com<IWICBitmapDecoder> d;
    Com<IWICBitmapFrameDecode> m;
    Com<IWICFormatConverter> c;
    UINT a = 0, b = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), f.vacio())) ||
        FAILED(f->CreateDecoderFromFilename(ruta, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, d.sale())) || FAILED(d->GetFrame(0, m.sale())) ||
        FAILED(m->GetSize(&a, &b)) || !a || !b || a > 4096 || b > 4096 || FAILED(f->CreateFormatConverter(c.sale())) ||
        FAILED(c->Initialize(m, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return nullptr;
    uint8_t *px = static_cast<uint8_t *>(pedir(size_t(a) * b * 4));
    if (FAILED(c->CopyPixels(nullptr, a * 4, a * b * 4, px))) {
        free(px);
        return nullptr;
    }
    *w = int(a);
    *h = int(b);
    return px;
}
