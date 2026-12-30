/* SPDX-License-Identifier: AGPL-3.0-only */
/* Imprimir: el cuadro de Windows y, en otro hilo, las páginas por franjas. Con los cambios de la ventana, también los que aún no
 * se han guardado, y con las capas como se ven; los colores de lectura, no. */
#include "aplicacion.h"

#include <commdlg.h>

#ifdef KV_PRUEBAS_UI
extern Txt prueba_impreso;
#endif

struct Trabajo {
    HDC dc;
    Doc *d;
    Edicion *e;
    Txt nombre;
    int (*tramos)[2];
    int n_tramos;
    kv_err error;
    volatile bool cancelar;
};
static Trabajo *ahora;

bool imprimiendo() { return ahora != nullptr; }

/* Una página, entera, centrada y sin agrandar: lo que no cabe en la zona que imprime la impresora se encoge */
static bool pagina(HDC dc, kv_doc *d, int p) {
    int W = GetDeviceCaps(dc, HORZRES), H = GetDeviceCaps(dc, VERTRES), rx = GetDeviceCaps(dc, LOGPIXELSX), ry = GetDeviceCaps(dc, LOGPIXELSY);
    int PW = GetDeviceCaps(dc, PHYSICALWIDTH), PH = GetDeviceCaps(dc, PHYSICALHEIGHT), OX = GetDeviceCaps(dc, PHYSICALOFFSETX), OY = GetDeviceCaps(dc, PHYSICALOFFSETY);
    if (W < 1 || H < 1 || rx < 1 || ry < 1) return false;
    if (PW < W) PW = W, OX = 0;
    if (PH < H) PH = H, OY = 0;
    float w, h;
    kv_doc_tam(d, p, &w, &h);
    int giro = (w > h) != (double(PW) / rx > double(PH) / ry) && fabsf(w - h) > 1 ? 90 : 0;
    if (giro) std::swap(w, h);
    /* si la página es la de ese papel, a su tamaño y en su sitio, aunque un margen vacío caiga fuera de lo que se imprime */
    double kx = rx / 72., ky = ry / 72., z = 1;
    bool igual = fabs(w * kx - PW) < 0.02 * PW && fabs(h * ky - PH) < 0.02 * PH;
    if (!igual) z = menor(1., menor(W / (w * kx), H / (h * ky)));
    int dw = mayor(1, int(w * kx * z + 0.5)), dh = mayor(1, int(h * ky * z + 0.5));
    int x0 = igual ? (PW - dw) / 2 - OX : (W - dw) / 2, y0 = igual ? (PH - dh) / 2 - OY : (H - dh) / 2;
    /* más de 600 puntos por pulgada no se distinguen y multiplican lo que hay que mandar */
    int parte = mayor(1, (mayor(rx, ry) + 599) / 600), mw = mayor(1, dw / parte), mh = mayor(1, dh / parte);
    const int FRANJA = 512;
    uint8_t *px = static_cast<uint8_t *>(malloc(size_t(mw) * FRANJA * 4));
    if (!px) return false;
    bool bien = true;
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    for (int y = 0; y < mh && bien && !ahora->cancelar; y += FRANJA) {
        int k = menor(FRANJA, mh - y);
        kv_pintar q = {};
        q.pagina = p;
        q.ancho = mw;
        q.alto = mh;
        q.y = y;
        q.w = mw;
        q.h = k;
        q.giro = giro;
        q.pixel = KV_BGRA;
        /* una que no se puede leer sale en blanco; a medias por falta de memoria, no se imprime */
        if (kv_doc_pintar(d, &q, px, size_t(mw) * 4) == KV_INCOMPLETA) {
            bien = false;
            break;
        }
        BITMAPINFO b = {};
        b.bmiHeader.biSize = sizeof(b.bmiHeader);
        b.bmiHeader.biWidth = mw;
        b.bmiHeader.biHeight = -k;
        b.bmiHeader.biPlanes = 1;
        b.bmiHeader.biBitCount = 32;
        int a = int(int64_t(dh) * y / mh), z2 = int(int64_t(dh) * (y + k) / mh);
        bien = StretchDIBits(dc, x0, y0 + a, dw, z2 - a, 0, 0, mw, k, px, &b, DIB_RGB_COLORS, SRCCOPY) > 0;
    }
    free(px);
    return bien;
}

/* En otro hilo. Con cambios sin guardar se imprime una copia que ya los lleva. */
static void imprimir_todo(Trabajo *t) {
    kv_doc *d = t->d->d, *copia = nullptr;
    Txt tmp;
    if (t->e->campos.n || t->e->nuevas.n || t->e->notas.n) {
        wchar_t c[MAX_PATH + 1], f[MAX_PATH + 1];
        if (!GetTempPathW(MAX_PATH, c) || !GetTempFileNameW(c, L"kv", 0, f)) {
            t->error = KV_E_FICHERO;
            return;
        }
        tmp = f;
        kv_edicion q = {t->e->campos.v, t->e->campos.n, t->e->nuevas.v, t->e->nuevas.n, t->e->notas.v, t->e->notas.n, nullptr};
        char *r = a8(tmp);
        t->error = kv_doc_guardar(d, &q, r, -1);
        if (t->error == KV_OK) copia = kv_doc_abrir_como(d, r, -1, &t->error);
        free(r);
        if (copia) {
            kv_capa *v = nullptr;
            int n = kv_doc_capas(d, &v), m = kv_doc_capas(copia, nullptr);
            for (int i = 0; i < n && m >= 0; i++) if (v[i].id && !v[i].encendida) kv_doc_capa_poner(copia, v[i].id, false);
            for (int i = 0; i < n && m >= 0; i++) if (v[i].id && v[i].encendida) kv_doc_capa_poner(copia, v[i].id, true);
            kv_capas_liberar(v, n);
        }
    }
    if (t->error == KV_OK) {
        DOCINFOW i = {};
        i.cbSize = sizeof(i);
        i.lpszDocName = t->nombre;
#ifdef KV_PRUEBAS_UI
        i.lpszOutput = prueba_impreso;
#endif
        int total = 0, van = 0;
        for (int k = 0; k < t->n_tramos; k++) total += t->tramos[k][1] - t->tramos[k][0] + 1;
        bool bien = StartDocW(t->dc, &i) > 0;
        if (!bien) t->error = GetLastError() == ERROR_CANCELLED ? KV_OK : KV_E_FICHERO; /* «Imprimir a PDF» deja echarse atrás */
        for (int k = 0; k < t->n_tramos && bien; k++) {
            for (int p = t->tramos[k][0]; p <= t->tramos[k][1] && bien && !t->cancelar; p++) {
                int n = ++van;
                if (total > 3) en_interfaz([n, total] { avisar(forma(::t(T_imprimiendo), n, total)); });
                bien = StartPage(t->dc) > 0 && pagina(t->dc, copia ? copia : d, p) && EndPage(t->dc) > 0;
            }
        }
        if (bien && !t->cancelar) bien = EndDoc(t->dc) > 0;
        else if (van) AbortDoc(t->dc);
        if (!bien && van) t->error = KV_E_FICHERO;
    }
    if (copia) kv_doc_cerrar(copia);
    if (!tmp.vacio()) DeleteFileW(tmp);
}

void imprimir() {
    if (!lec.doc) return;
    if (ahora) {
        avisar(t(T_imprimiendo_ya), true);
        return;
    }
    campo_acabar();
    static PRINTPAGERANGE r[32];
    static HGLOBAL modo, nombres; /* lo elegido la vez anterior */
    PRINTDLGEXW p = {};
    p.lStructSize = sizeof(p);
    p.hwndOwner = vt.h;
    p.hDevMode = modo;
    p.hDevNames = nombres;
    p.Flags = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOSELECTION | PD_ALLPAGES;
    p.nMaxPageRanges = 32;
    p.lpPageRanges = r;
    p.nMinPage = 1;
    p.nMaxPage = DWORD(lec.doc->paginas);
    p.nPageRanges = 1;
    r[0].nFromPage = 1;
    r[0].nToPage = p.nMaxPage;
    p.nCopies = 1;
    p.nStartPage = START_PAGE_GENERAL;
    HRESULT h = PrintDlgExW(&p);
    modo = p.hDevMode;
    nombres = p.hDevNames;
    if (h != S_OK || p.dwResultAction != PD_RESULT_PRINT || !p.hDC || !lec.doc) {
        if (p.hDC) DeleteDC(p.hDC);
        if (h != S_OK && h != E_ABORT) avisar(t(T_sin_impresora), true);
        return;
    }
    imprimir_en(p.hDC, p.Flags & PD_CURRENTPAGE ? kv_vista_pagina(lec.vista) + 1 : 0, p.Flags & PD_PAGENUMS ? r : nullptr, int(p.nPageRanges));
}

/* Suelta `dc` al acabar. `una`: solo esa página, desde 1. */
void imprimir_en(HDC dc, int una, const PRINTPAGERANGE *v, int n) {
    Trabajo *q = new Trabajo();
    q->dc = dc;
    q->nombre = lec.nombre;
    q->d = lec.doc;
    q->tramos = static_cast<int(*)[2]>(pedir(size_t(mayor(1, v ? n : 1)) * sizeof(int[2])));
    if (v) {
        for (int i = 0; i < n; i++) {
            int a = entre(1, int(v[i].nFromPage), q->d->paginas), b = entre(1, int(v[i].nToPage), q->d->paginas);
            q->tramos[q->n_tramos][0] = menor(a, b) - 1;
            q->tramos[q->n_tramos++][1] = mayor(a, b) - 1;
        }
    } else {
        q->tramos[0][0] = una ? una - 1 : 0;
        q->tramos[0][1] = una ? una - 1 : q->d->paginas - 1;
        q->n_tramos = 1;
    }
    q->e = edicion_foto();
    ahora = q;
    doc_tomar(q->d);
    fondo([q] {
        imprimir_todo(q);
        DeleteDC(q->dc);
        doc_dejar(q->d);
    }, [q] {
        if (q->error != KV_OK) avisar(t(T_no_imprimir), true);
        ahora = nullptr;
        free(q->tramos);
        delete q->e;
        delete q;
    });
}

void imprimir_cancelar() { if (ahora) ahora->cancelar = true; }
