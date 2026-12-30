/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir y cerrar documentos, sus texturas y lo que se lee de cada página. */
#include "aplicacion.h"

/* ==================== Texturas ==================== */

/* Se piden y se sueltan sin parar al desplazarse, y todas miden casi lo mismo: las sueltas se guardan para la siguiente */
static SRWLOCK cerrojo = SRWLOCK_INIT;
static struct Suelta { uint8_t *px; size_t n; } sueltas[6];

static uint8_t *memoria(size_t n) {
    uint8_t *p = nullptr;
    AcquireSRWLockExclusive(&cerrojo);
    for (Suelta &s : sueltas) {
        if (!p && s.px && s.n == n) {
            p = s.px;
            s.px = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&cerrojo);
    return p ? p : static_cast<uint8_t *>(malloc(n));
}

static void guardar_memoria(uint8_t *p, size_t n) {
    AcquireSRWLockExclusive(&cerrojo);
    for (Suelta &s : sueltas) {
        if (p && !s.px) {
            s.px = p;
            s.n = n;
            p = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&cerrojo);
    free(p);
}

static void *tomar(void *, int w, int h, uint8_t **px, size_t *paso) {
    uint8_t *m = memoria(size_t(w) * size_t(h) * 4);
    Textura *t = m ? static_cast<Textura *>(calloc(1, sizeof(Textura))) : nullptr;
    if (!t) {
        free(m);
        return nullptr;
    }
    t->w = w;
    t->h = h;
    t->px = *px = m;
    *paso = size_t(w) * 4;
    return t;
}

static void soltar(void *, void *p) {
    Textura *t = static_cast<Textura *>(p);
    if (!t) return;
    soltar_dibujo(t->b, t->de);
    if (t->px) guardar_memoria(t->px, size_t(t->w) * size_t(t->h) * 4);
    free(t);
}

static void hay_dibujo(void *) { PostMessageW(vt.h, WM_PINTA, 0, 0); }

ID2D1Bitmap *textura(Textura *t) {
    if (t->b && t->de != generacion && t->px) { /* ya está la tarjeta: se sube a ella */
        soltar_dibujo(t->b, t->de);
        t->b = nullptr;
    }
    if (t->px && (!t->b || !provisional)) {
        if (!t->b) {
            vt.d->CreateBitmap(D2D1::SizeU(UINT32(t->w), UINT32(t->h)), t->px, UINT32(t->w) * 4,
                               D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), &t->b);
        }
        t->de = generacion;
        if (t->b && !provisional) {
            guardar_memoria(t->px, size_t(t->w) * size_t(t->h) * 4);
            t->px = nullptr;
        }
    }
    return t->de == generacion ? t->b : nullptr;
}

/* ==================== Documento ==================== */

static size_t tope_teselas() { /* 1/32 de la memoria, entre 64 y 256 MB, como en Android */
    MEMORYSTATUSEX m;
    m.dwLength = sizeof(m);
    GlobalMemoryStatusEx(&m);
    return size_t(entre<DWORDLONG>(64u << 20, m.ullTotalPhys / 32, 256u << 20));
}

void doc_teselas(Doc *d) {
    if (d->teselas && d->graficos == perdida) return;
    if (d->teselas) {
        kv_teselas *t = d->teselas;
        d->teselas = nullptr;
        doc_tomar(d);
        fondo([t] { kv_teselas_liberar(t); }, [d] { doc_dejar(d); }, SAL_DEJA);
    }
    kv_plataforma p = {nullptr, tomar, nullptr, soltar, hay_dibujo, KV_BGRA, true};
    d->teselas = kv_teselas_nuevas(d->d, &p, tope_teselas());
    d->graficos = perdida;
}

Doc *doc_abrir(const wchar_t *ruta, const char *clave, const Doc *de, kv_err *e) {
    char *r = a8(ruta);
    kv_doc *k = de ? kv_doc_abrir_como(de->d, r, -1, e) : clave ? kv_doc_abrir_clave(r, -1, clave, e) : kv_doc_abrir(r, e);
    free(r);
    if (!k) return nullptr;
    Doc *d = new Doc();
    d->d = k;
    d->paginas = kv_doc_paginas(k);
    d->protegido = clave || (de && de->protegido);
    d->firmas = -1;
    /* Si lo que hay en el sitio ya no es lo que se abrió, sin fecha: al guardar se verá que es otro. */
    int64_t tam, s, ns;
    if (fichero_huella(ruta, &d->huella) && (!kv_doc_fichero(k, &tam, &s, &ns) || uint64_t(tam) != d->huella.tam ||
        uint64_t(s + 11644473600) * 10000000 + uint64_t(ns / 100) != d->huella.fecha)) d->huella.fecha = 0;
    return d;
}

void doc_cerrar(Doc *d, void (*despues)(void *), void *ctx, HANDLE cerrado) {
    if (!d) {
        if (cerrado) SetEvent(cerrado);
        if (despues) despues(ctx);
        return;
    }
    fondo([d, cerrado] {
        if (d->teselas) kv_teselas_liberar(d->teselas);
        while (d->usos > 0) Sleep(2);
        kv_adjuntos_liberar(d->adjuntos, d->n_adjuntos);
        for (int i = 0; d->etiquetas && i < d->paginas; i++) free(d->etiquetas[i]);
        free(d->etiquetas);
        kv_doc_cerrar(d->d);
        delete d;
        if (cerrado) SetEvent(cerrado);
    }, [despues, ctx] { if (despues) despues(ctx); }, SAL_DEJA);
}

Txt etiqueta(const Doc *d, int p) {
    if (d->etiquetas && p >= 0 && p < d->paginas && d->etiquetas[p]) return a16(d->etiquetas[p]);
    return forma(L"%d", p + 1);
}

/* ==================== Lo que se lee de cada página ==================== */

enum { PAGS = 24 };
static Vec<Pag *> pags;
static unsigned turno, edad;
static bool leyendo;
static int faltan[8], n_faltan;

static void pag_soltar(Pag *p) {
    if (p->texto) kv_texto_soltar(p->texto);
    kv_enlaces_liberar(p->enlaces, p->n_enlaces);
    kv_enlaces_liberar(p->escritos, p->n_escritos);
    kv_campos_liberar(p->campos, p->n_campos);
    kv_notas_liberar(p->notas, p->n_notas);
    kv_adjuntos_liberar(p->adjuntos, p->n_adjuntos);
    delete p;
}

Pag *pag(int n) {
    for (Pag *p : pags) if (p->pagina == n) return p;
    return nullptr;
}

static void leer_otra() {
    if (leyendo || !lec.doc) return;
    int cual = -1;
    for (int i = 0; i < n_faltan && cual < 0; i++) if (!pag(faltan[i])) cual = faltan[i];
    if (cual < 0) return;
    leyendo = true;
    Doc *d = lec.doc;
    doc_tomar(d);
    unsigned de = edad;
    Pag *p = new Pag();
    p->pagina = cual;
    fondo([d, p] {
        p->texto = kv_doc_texto(d->d, p->pagina);
        p->n_enlaces = kv_doc_enlaces(d->d, p->pagina, &p->enlaces);
        if (p->texto) p->n_escritos = kv_texto_enlaces(p->texto, p->enlaces, p->n_enlaces, &p->escritos);
        p->n_campos = kv_doc_campos(d->d, p->pagina, &p->campos);
        p->n_notas = kv_doc_notas(d->d, p->pagina, &p->notas);
        p->n_adjuntos = kv_doc_adjuntos(d->d, p->pagina, &p->adjuntos);
        doc_dejar(d);
    }, [p, de] {
        leyendo = false;
        if (de != edad) {
            pag_soltar(p);
        } else {
            if (pags.n >= PAGS) {
                int vieja = 0;
                for (int i = 1; i < pags.n; i++) if (pags[i]->usada < pags[vieja]->usada) vieja = i;
                pag_soltar(pags[vieja]);
                pags.quitar(vieja);
            }
            p->usada = ++turno;
            pags.poner(p);
        }
        repintar();
        leer_otra();
    });
}

void pags_pedir(const int *v, int n) {
    n_faltan = 0;
    turno++;
    for (int i = 0; i < n; i++) {
        Pag *p = pag(v[i]);
        if (p) p->usada = turno;
        else if (n_faltan < 8) faltan[n_faltan++] = v[i];
    }
    leer_otra();
}

void pags_vaciar() {
    for (Pag *p : pags) pag_soltar(p);
    pags.vaciar();
    n_faltan = 0;
    edad++;
}
