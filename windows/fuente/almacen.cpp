/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los ajustes, los documentos recientes y sus portadas, en carpeta_datos(). Cada ventana es un proceso: se escribe con un
 * cerrojo entre todos y siempre partiendo de lo que haya en el disco en ese momento. */
#include "ajustes.h"
#include "imagen.h"

#include <stdio.h>

Ajustes ajustes;

struct Cerrojo {
    HANDLE h;
    bool mio = false; /* a los cinco segundos se sigue sin él */
    Cerrojo() : h(CreateMutexW(nullptr, FALSE, L"Local\\KriptaViewDatos")) {
        const DWORD r = h ? WaitForSingleObject(h, 5000) : WAIT_FAILED;
        mio = r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
    }
    ~Cerrojo() {
        if (!h) return;
        if (mio) ReleaseMutex(h);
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

/* ==================== Originales apartados ==================== */

/* Un renglón por cada uno, con tabuladores: si el nuevo ya se ha comprobado, número de serie del disco, tamaño y resumen del nuevo,
 * los de la copia, y las rutas de la copia y del original. En E: puede haber hoy otra memoria USB: el disco dice si se puede mirar,
 * y el resumen, si los ficheros son ellos. */
struct Fichero { uint64_t tam, resumen; };
static bool igual(const Fichero &a, const Fichero &b) { return a.tam == b.tam && a.resumen == b.resumen; }

/* 1 está, 0 no está, -1 no se sabe: sin la memoria USB puesta o sin red */
static int esta(const wchar_t *ruta) {
    if (GetFileAttributesW(ruta_larga(ruta)) != INVALID_FILE_ATTRIBUTES) return 1;
    return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
}

/* 0 si no se sabe */
static DWORD disco_de(const wchar_t *ruta) {
    wchar_t raiz[MAX_PATH + 1];
    DWORD n = 0;
    return GetVolumePathNameW(ruta, raiz, MAX_PATH) && GetVolumeInformationW(raiz, nullptr, 0, &n, nullptr, nullptr, nullptr, 0) ? n : 0;
}

/* Tamaño y FNV-1a de lo que hay, y todo lo suyo ya en el disco si `volcar` */
static bool resumir(const wchar_t *ruta, bool volcar, Fichero *q) {
    HANDLE h = CreateFileW(ruta_larga(ruta), volcar ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    enum { TROZO = 1 << 20 };
    uint8_t *b = static_cast<uint8_t *>(pedir(TROZO));
    DWORD k = 0;
    bool bien = !volcar || FlushFileBuffers(h);
    *q = {0, 14695981039346656037u};
    while (bien && (bien = ReadFile(h, b, TROZO, &k, nullptr)) && k) {
        for (DWORD i = 0; i < k; i++) q->resumen = (q->resumen ^ b[i]) * 1099511628211u;
        q->tam += k;
    }
    free(b);
    CloseHandle(h);
    return bien && q->tam;
}

/* Quita lo apuntado de esa copia y, si hay `renglon`, lo pone */
static bool apuntar(const char *copia, const char *renglon) {
    Cerrojo q;
    Vec<uint8_t> v, n;
    if (!q.mio) return false;
    if (!fichero_leer(en_datos(L"apartados.txt"), v, 1 << 20)) {
        if (esta(en_datos(L"apartados.txt"))) return false; /* lo hay y no se puede leer: que no se pierda */
        v.vaciar();
    }
    v.poner(0);
    auto anadir = [&n](const char *s, size_t k) {
        for (size_t i = 0; i < k; i++) n.poner(uint8_t(s[i]));
        n.poner('\n');
    };
    for (const char *p = reinterpret_cast<const char *>(v.v); *p;) {
        const size_t k = strcspn(p, "\n");
        const char *c = p;
        for (int i = 0; i < 6 && c; i++) {
            c = static_cast<const char *>(memchr(c, '\t', size_t(p + k - c)));
            if (c) c++;
        }
        const size_t m = strlen(copia);
        if (c && !(size_t(p + k - c) > m && !memcmp(c, copia, m) && c[m] == '\t')) anadir(p, k);
        p += p[k] ? k + 1 : k;
    }
    if (renglon) anadir(renglon, strlen(renglon));
    if (n.n) return fichero_poner(en_datos(L"apartados.txt"), n.v, size_t(n.n));
    return DeleteFileW(en_datos(L"apartados.txt")) || GetLastError() == ERROR_FILE_NOT_FOUND;
}

static bool apuntar(const wchar_t *copia, const wchar_t *original, const Fichero &nuevo, const Fichero &viejo, bool comprobado) {
    char *c = a8(copia);
    char *r = a8(forma(L"%d\t%lx\t%llu\t%llx\t%llu\t%llx\t%ls\t%ls", comprobado ? 1 : 0, disco_de(original), static_cast<unsigned long long>(nuevo.tam),
                       static_cast<unsigned long long>(nuevo.resumen), static_cast<unsigned long long>(viejo.tam),
                       static_cast<unsigned long long>(viejo.resumen), copia, original));
    const bool bien = apuntar(c, r);
    free(c);
    free(r);
    return bien;
}

static void olvidar(const wchar_t *copia) {
    char *c = a8(copia);
    apuntar(c, nullptr);
    free(c);
}

static bool mover(const wchar_t *de, const wchar_t *a) { return MoveFileExW(ruta_larga(de), ruta_larga(a), MOVEFILE_WRITE_THROUGH); }

bool apartado_sustituir(const wchar_t *de, const wchar_t *a, const wchar_t *copia, bool (*poner)(const wchar_t *, const wchar_t *), bool (*cambiado)(void *),
                        void *dato) {
    Fichero nuevo, viejo, puesto;
    if (!resumir(de, false, &nuevo) || !resumir(a, false, &viejo)) return false;
    prueba_punto(7);
    {
        Cerrojo q; /* otra ventana que arranque ahora vería el apunte sin la copia, o que falta el original */
        if (!q.mio || esta(copia) || !apuntar(copia, a, nuevo, viejo, false)) return false; /* la copia puede ser ya de otra ventana */
        prueba_punto(0);
        if (cambiado(dato) || !mover(a, copia)) { /* leerlos puede haber tardado: que no sea ya de otro programa */
            olvidar(copia);
            return false;
        }
        prueba_punto(1);
        for (int i = 0; !poner(de, a); i++) {
            if (mover(copia, a)) {
                olvidar(copia);
                return false;
            }
            if (i == 5) return false; /* sigue apuntado */
            Sleep(100);
        }
    }
    prueba_punto(2);
    if (resumir(a, true, &puesto) && igual(puesto, nuevo)) apuntar(copia, a, nuevo, viejo, true);
    prueba_punto(3);
    return true;
}

/* Solo si nadie la tiene abierta: la puede estar leyendo un dibujo de otra ventana */
static bool borrar_suelta(const wchar_t *ruta) {
    const Txt r = ruta_larga(ruta);
    for (int i = 0; i < 5; i++) {
        HANDLE h = CreateFileW(r, DELETE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            FILE_DISPOSITION_INFO q = {TRUE};
            const bool bien = SetFileInformationByHandle(h, FileDispositionInfo, &q, sizeof(q));
            CloseHandle(h);
            return bien;
        }
        if (GetLastError() != ERROR_SHARING_VIOLATION) return false;
        Sleep(100); /* un antivirus la suelta enseguida */
    }
    return false;
}

/* Lo que no se pueda saber hoy se deja apuntado. Solo se borra la copia si es la nuestra y el nuevo está entero en su sitio. */
static void resolver(bool comprobado, DWORD disco, const Fichero &nuevo, const Fichero &viejo, const wchar_t *copia, const wchar_t *original) {
    if (disco_de(original) != disco) return;
    /* sin el cerrojo, que leerlos puede tardar */
    Fichero c = {}, o = {};
    const bool leida = esta(copia) == 1, hay_original = esta(original) == 1;
    if ((leida && !resumir(copia, false, &c)) || (leida && hay_original && !comprobado && !resumir(original, true, &o))) return;
    Cerrojo q;
    const int hay_copia = esta(copia), hay = esta(original);
    if (!q.mio || disco_de(original) != disco || (!disco && !hay_copia && !hay)) return;
    if (hay_copia < 0 || hay < 0 || (hay_copia == 1) != leida || (hay == 1) != hay_original) return; /* o ha cambiado ahora mismo */
    if (hay_copia && igual(c, viejo)) {
        if (!hay && !comprobado) {
            if (!mover(copia, original)) return;
            prueba_punto(6);
        } else if (hay && (comprobado || igual(o, nuevo))) {
            prueba_punto(4);
            if (!borrar_suelta(copia)) return; /* se está leyendo aún */
            prueba_punto(5);
        }
        /* Si no, se queda a la vista: o el usuario se ha llevado el nuevo a otra parte, o no se sabe cuál de los dos es el bueno. */
    }
    olvidar(copia);
}

void apartados_revisar() {
    Vec<uint8_t> v;
    {
        Cerrojo q;
        if (!fichero_leer(en_datos(L"apartados.txt"), v, 1 << 20)) return;
    }
    v.poner(0);
    Vec<char *> renglones;
    for (char *p = strtok(reinterpret_cast<char *>(v.v), "\n"); p; p = strtok(nullptr, "\n")) renglones.poner(p);
    /* Del último al primero: si hay dos del mismo original, la copia más nueva es la que vuelve */
    for (int i = renglones.n; i-- > 0;) {
        char *c[8];
        int n = 0;
        for (char *q = renglones[i]; q && n < 8; n++) {
            c[n] = q;
            q = strchr(q, '\t');
            if (q) *q++ = 0;
        }
        if (n < 8) continue;
        const Fichero nuevo = {strtoull(c[2], nullptr, 10), strtoull(c[3], nullptr, 16)}, viejo = {strtoull(c[4], nullptr, 10), strtoull(c[5], nullptr, 16)};
        resolver(*c[0] == '1', strtoul(c[1], nullptr, 16), nuevo, viejo, a16(c[6]), a16(c[7]));
    }
}

void apartados_al_arrancar() {
    if (esta(en_datos(L"apartados.txt")) != 1) return;
    HANDLE h = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!h) return;
    fondo([h] {
        apartados_revisar();
        SetEvent(h);
    }, [h] { CloseHandle(h); }, SAL_ESPERA);
    WaitForSingleObject(h, 3000); /* un equipo de la red que no contesta tarda más */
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
