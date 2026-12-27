/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los ajustes, los documentos recientes y sus portadas, en carpeta_datos(). Cada ventana es un proceso: se escribe con un
 * cerrojo entre todos y siempre partiendo de lo que haya en el disco en ese momento. */
#include "ajustes.h"
#include "imagen.h"

#include <stdio.h>

Ajustes ajustes;

struct Cerrojo {
    HANDLE h;
    Cerrojo() : h(CreateMutexW(nullptr, FALSE, L"Local\\KriptaViewDatos")) { if (h) WaitForSingleObject(h, 5000); }
    ~Cerrojo() {
        if (!h) return;
        ReleaseMutex(h);
        CloseHandle(h);
    }
};

/* ==================== Ajustes ==================== */

static const struct { const char *nombre; int Ajustes::*donde; } CLAVES[] = {
    {"aspecto", &Ajustes::aspecto}, {"color_pagina", &Ajustes::color_pagina}, {"color_propio", &Ajustes::color_propio},
    {"pestana", &Ajustes::pestana}, {"modo", &Ajustes::modo}, {"doble_ancha", &Ajustes::doble_ancha}, {"portada", &Ajustes::portada},
    {"panel", &Ajustes::panel}, {"x", &Ajustes::x}, {"y", &Ajustes::y}, {"w", &Ajustes::w}, {"h", &Ajustes::h},
    {"maximizada", &Ajustes::maximizada},
};

static Txt en_datos(const wchar_t *nombre) { return forma(L"%ls%ls", static_cast<const wchar_t *>(carpeta_datos()), nombre); }

void ajustes_leer() {
    Vec<uint8_t> v;
    if (!fichero_leer(en_datos(L"ajustes.txt"), v, 1 << 16)) return;
    v.poner(0);
    for (char *p = reinterpret_cast<char *>(v.v); *p;) {
        size_t n = strcspn(p, "\r\n");
        for (auto &c : CLAVES) {
            size_t k = strlen(c.nombre);
            if (!strncmp(p, c.nombre, k) && p[k] == '=') ajustes.*c.donde = int(strtol(p + k + 1, nullptr, 10));
        }
        p += n;
        while (*p == '\r' || *p == '\n') p++;
    }
    ajustes.aspecto = entre(0, ajustes.aspecto, 2);
    ajustes.pestana = entre(0, ajustes.pestana, 2);
    ajustes.modo = entre(0, ajustes.modo, 2);
    if (ajustes.color_pagina < 0 || (ajustes.color_pagina > KV_INVERTIR && ajustes.color_pagina < KV_FONDO_PROPIO)) ajustes.color_pagina = 0;
}

void ajustes_escribir() {
    char s[1024];
    int n = 0;
    for (auto &c : CLAVES) n += snprintf(s + n, sizeof(s) - size_t(n), "%s=%d\n", c.nombre, ajustes.*c.donde);
    Cerrojo q;
    fichero_poner(en_datos(L"ajustes.txt"), s, size_t(n));
}

/* ==================== Recientes ==================== */

enum { TOPE = 100, TOPE_MARCADOS = 1000 };

void reciente_copiar(Reciente &a, const Reciente &de) {
    if (&a == &de) return;
    int *m = nullptr;
    if (de.n_marcas) {
        m = static_cast<int *>(pedir(size_t(de.n_marcas) * sizeof(int)));
        memcpy(m, de.marcas, size_t(de.n_marcas) * sizeof(int));
    }
    free(a.marcas);
    a.ruta = de.ruta;
    a.nombre = de.nombre;
    a.tam = de.tam;
    a.fecha = de.fecha;
    a.paginas = de.paginas;
    a.pagina = de.pagina;
    a.y = de.y;
    a.zoom = de.zoom;
    a.giro = de.giro;
    a.modo = de.modo;
    a.visible = de.visible;
    a.marcas = m;
    a.n_marcas = de.n_marcas;
}

void reciente_soltar(Reciente &r) {
    r.ruta = L"";
    r.nombre = L"";
    free(r.marcas);
    r.marcas = nullptr;
    r.n_marcas = 0;
}

void recientes_soltar(Vec<Reciente> &v) {
    for (Reciente &r : v) reciente_soltar(r);
    v.vaciar();
}

/* Un documento por renglón, con tabuladores: ninguna ruta de Windows puede llevarlos */
void recientes_leer(Vec<Reciente> &v) {
    recientes_soltar(v);
    Vec<uint8_t> f;
    if (!fichero_leer(en_datos(L"recientes.txt"), f, 16 << 20)) return;
    f.poner(0);
    char *p = reinterpret_cast<char *>(f.v);
    if (strncmp(p, "KVR1\n", 5)) return;
    p += 5;
    while (*p && v.n < TOPE_MARCADOS) {
        char *fin = p + strcspn(p, "\n");
        bool ultimo = !*fin;
        *fin = 0;
        char *campos[12];
        int n = 0;
        for (char *q = p; n < 12;) {
            campos[n++] = q;
            q = strchr(q, '\t');
            if (!q) break;
            *q++ = 0;
        }
        if (n == 12 && *campos[0]) {
            Reciente &r = v.mas();
            r.ruta = a16(campos[0]);
            r.nombre = a16(campos[1]);
            r.tam = strtoll(campos[2], nullptr, 10);
            r.fecha = strtoull(campos[3], nullptr, 10);
            r.paginas = atoi(campos[4]);
            r.pagina = atoi(campos[5]);
            r.y = strtof(campos[6], nullptr);
            r.zoom = strtof(campos[7], nullptr);
            r.giro = atoi(campos[8]);
            r.modo = atoi(campos[9]);
            r.visible = atoi(campos[10]);
            Vec<int> m;
            for (char *q = campos[11]; *q;) {
                char *s;
                m.poner(int(strtol(q, &s, 10)));
                if (s == q) break;
                q = *s == ',' ? s + 1 : s;
            }
            r.n_marcas = m.n;
            r.marcas = m.v;
            m.v = nullptr;
        }
        if (ultimo) break;
        p = fin + 1;
    }
}

static void escribir(Vec<Reciente> &v) {
    Vec<char> s;
    auto mete = [&](const char *q) { while (*q) s.poner(*q++); };
    mete("KVR1\n");
    for (Reciente &r : v) {
        char *a = a8(r.ruta), *b = a8(r.nombre), n[256];
        mete(a);
        mete("\t");
        mete(b);
        snprintf(n, sizeof(n), "\t%lld\t%llu\t%d\t%d\t%.2f\t%.5f\t%d\t%d\t%d\t", static_cast<long long>(r.tam), static_cast<unsigned long long>(r.fecha),
                 r.paginas, r.pagina, double(r.y), double(r.zoom), r.giro, r.modo, int(r.visible));
        mete(n);
        for (int i = 0; i < r.n_marcas; i++) {
            snprintf(n, sizeof(n), i ? ",%d" : "%d", r.marcas[i]);
            mete(n);
        }
        mete("\n");
        free(a);
        free(b);
    }
    fichero_poner(en_datos(L"recientes.txt"), s.v, size_t(s.n));
}

static bool misma(const wchar_t *a, const wchar_t *b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL; }

bool reciente_buscar(const wchar_t *ruta, int64_t tam, Reciente *r) {
    Cerrojo q;
    Vec<Reciente> v;
    recientes_leer(v);
    int cual = -1;
    for (int i = 0; i < v.n && cual < 0; i++) if (misma(v[i].ruta, ruta)) cual = i;
    for (int i = 0; i < v.n && cual < 0; i++) {
        /* ha cambiado de sitio: solo si donde estaba ya no hay nada; si no, es una copia */
        if (tam > 0 && v[i].tam == tam && misma(v[i].nombre, nombre_de(ruta)) && !fichero_tam(v[i].ruta, nullptr)) cual = i;
    }
    if (cual >= 0) reciente_copiar(*r, v[cual]);
    recientes_soltar(v);
    return cual >= 0;
}

static void retirar(Vec<Reciente> &v, int i) {
    DeleteFileW(portada_ruta(v[i].ruta));
    if (v[i].n_marcas && i < TOPE_MARCADOS) {
        v[i].visible = false;
        return;
    }
    reciente_soltar(v[i]);
    v.quitar(i);
}

void reciente_apuntar(const Reciente &r) {
    Cerrojo q;
    Vec<Reciente> v;
    recientes_leer(v);
    for (int i = v.n - 1; i >= 0; i--) {
        bool movido = !misma(v[i].ruta, r.ruta) && r.tam > 0 && v[i].tam == r.tam && misma(v[i].nombre, r.nombre) && !fichero_tam(v[i].ruta, nullptr);
        if (!movido && !misma(v[i].ruta, r.ruta)) continue;
        if (movido) DeleteFileW(portada_ruta(v[i].ruta));
        reciente_soltar(v[i]);
        v.quitar(i);
    }
    v.mas();
    memmove(static_cast<void *>(v.v + 1), static_cast<void *>(v.v), size_t(v.n - 1) * sizeof(Reciente));
    memset(static_cast<void *>(v.v), 0, sizeof(Reciente));
    reciente_copiar(v[0], r);
    int vistos = 0;
    for (int i = 0; i < v.n; i++) vistos += v[i].visible;
    for (int i = v.n - 1; i >= 0 && vistos > TOPE; i--) {
        if (!v[i].visible) continue;
        vistos--;
        retirar(v, i);
    }
    while (v.n > TOPE_MARCADOS) {
        reciente_soltar(v[v.n - 1]);
        v.n--;
    }
    escribir(v);
    recientes_soltar(v);
}

void reciente_quitar(const wchar_t *ruta) {
    Cerrojo q;
    Vec<Reciente> v;
    recientes_leer(v);
    for (int i = v.n - 1; i >= 0; i--) if (misma(v[i].ruta, ruta)) retirar(v, i);
    escribir(v);
    recientes_soltar(v);
}

/* ==================== Portadas ==================== */

Txt portada_ruta(const wchar_t *ruta) {
    uint64_t h = 14695981039346656037ull;
    for (; *ruta; ruta++) h = (h ^ uint64_t(towlower(*ruta))) * 1099511628211ull;
    return forma(L"%lsportadas\\%016llx.jpg", static_cast<const wchar_t *>(carpeta_datos()), static_cast<unsigned long long>(h));
}

bool portada_hacer(kv_doc *d, const wchar_t *ruta, bool otra) {
    Txt f = portada_ruta(ruta);
    if (!otra && fichero_tam(f, nullptr)) return true;
    float a, b;
    kv_doc_tam(d, 0, &a, &b);
    kv_pintar p = {};
    p.ancho = p.w = 240;
    p.alto = p.h = entre(80, int(240 * b / a + 0.5f), 480);
    p.pixel = KV_BGRA;
    p.hilos = 2;
    p.prisa=KV_PORTADA;
    uint8_t *px = static_cast<uint8_t *>(pedir(size_t(p.ancho) * size_t(p.alto) * 4));
    bool bien = kv_doc_pintar(d, &p, px, size_t(p.ancho) * 4) == 0;
    if (bien) {
        CreateDirectoryW(en_datos(L"portadas"), nullptr);
        bien = imagen_escribir(f, px, p.ancho, p.alto, true);
    }
    free(px);
    return bien;
}
