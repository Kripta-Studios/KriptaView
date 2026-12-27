/* SPDX-License-Identifier: AGPL-3.0-only */
/* KriptaView para Windows: lo que comparten todos los ficheros.
 *
 * Un proceso, una ventana, un documento: un PDF que hiciera caer al lector no se lleva los demás. Por eso el estado es
 * global. C++ sin excepciones ni biblioteca estándar; todo es del hilo de interfaz salvo lo que diga lo contrario.
 * Coordenadas: la interfaz, en píxeles lógicos (1/96 de pulgada); la página en pantalla, en píxeles de verdad, como kv.h. */
#ifndef COMUN_H
#define COMUN_H

#include <windows.h>
#include <windowsx.h>
#include <d2d1_3.h>
#include <dwrite_3.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <new>
#include <utility>

#include "kv.h"

/* no está en las cabeceras de mingw; es de Windows 8 */
#define MEZCLA_MAX static_cast<D2D1_PRIMITIVE_BLEND>(4)

/* ==================== Memoria, listas y textos (base.cpp) ==================== */

void *pedir(size_t n);                    /* a cero; si no hay, avisa y acaba */
void *repedir(void *p, size_t n);

/* Lista que crece. Los elementos se mueven con memmove y no se destruyen: quien guarde algo que soltar, lo suelta. */
template <class T> struct Vec {
    T *v = nullptr;
    int n = 0, cap = 0;
    Vec() = default;
    Vec(const Vec &) = delete;
    Vec &operator=(const Vec &) = delete;
    ~Vec() { free(v); }
    T &operator[](int i) { return v[i]; }
    const T &operator[](int i) const { return v[i]; }
    T *begin() { return v; }
    T *end() { return v + n; }
    void sitio(int k) {
        if (k <= cap) return;
        cap = k > cap * 2 ? k : cap * 2;
        v = static_cast<T *>(repedir(static_cast<void *>(v), size_t(cap) * sizeof(T)));
    }
    T &mas() { /* uno nuevo al final, a cero */
        sitio(n + 1);
        memset(static_cast<void *>(v + n), 0, sizeof(T));
        return v[n++];
    }
    void poner(const T &x) { T y = x; mas() = y; }
    void meter(int i, const T &x) {
        T y = x;
        mas();
        memmove(static_cast<void *>(v + i + 1), static_cast<void *>(v + i), size_t(n - 1 - i) * sizeof(T));
        v[i] = y;
    }
    void quitar(int i) {
        memmove(static_cast<void *>(v + i), static_cast<void *>(v + i + 1), size_t(n - 1 - i) * sizeof(T));
        n--;
    }
    void vaciar() { n = 0; }
    void robar(Vec &o) { std::swap(v, o.v); std::swap(n, o.n); std::swap(cap, o.cap); }
};

/* Texto propio, UTF-16. */
struct Txt {
    wchar_t *s = nullptr;
    Txt() = default;
    Txt(const wchar_t *o) { poner(o); }
    Txt(const Txt &o) { poner(o.s); }
    Txt(Txt &&o) : s(o.s) { o.s = nullptr; }
    ~Txt() { free(s); }
    Txt &operator=(const Txt &o) { if (this != &o) poner(o.s); return *this; }
    Txt &operator=(Txt &&o) { std::swap(s, o.s); return *this; }
    Txt &operator=(const wchar_t *o) { poner(o); return *this; }
    operator const wchar_t *() const { return s ? s : L""; }
    bool vacio() const { return !s || !*s; }
    int largo() const { return s ? int(wcslen(s)) : 0; }
    void poner(const wchar_t *o);
    void poner(const wchar_t *o, int n);
};
Txt forma(const wchar_t *f, ...);                     /* como printf; un texto es %ls */
char *a8(const wchar_t *s, int n = -1);               /* UTF-8; free() */
Txt a16(const char *s);
Txt recortado(const wchar_t *s);                      /* sin blancos a los lados */

/* Punteros de COM */
template <class T> struct Com {
    T *p = nullptr;
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    ~Com() { soltar(); }
    T *operator->() const { return p; }
    operator T *() const { return p; }
    T **sale() { soltar(); return &p; }
    void **vacio() { return reinterpret_cast<void **>(sale()); }
    void soltar() { T *q = p; p = nullptr; if (q) q->Release(); }
};

template <class T> T menor(T a, T b) { return a < b ? a : b; }
template <class T> T mayor(T a, T b) { return a > b ? a : b; }
template <class T> T entre(T a, T x, T b) { return x < a ? a : x > b ? b : x; }

/* ==================== Textos e iconos ==================== */

enum Id {
    T_NADA,
#define T(id, es, en) T_##id,
#include "letreros.inc"
#undef T
    T_TOPE
};
const wchar_t *t(Id id);
extern bool en_ingles;
void idioma_del_sistema();

enum Icono {
    I_NADA,
#define I(id, trazado) I_##id,
#include "iconos.inc"
#undef I
    I_TOPE
};

/* ==================== Trabajos en otro hilo (base.cpp) ==================== */

/* Qué se hace con cada uno al salir del programa (acabar_tareas): esperarlo un rato; hasta que acabe, porque escribe o borra ficheros del
 * usuario; o casi nada, como a los dibujos, que pueden no acabar nunca, y a lo que tiene que esperarlos */
enum Al_salir { SAL_PLAZO, SAL_ESPERA, SAL_DEJA, SAL_CLASES };

struct Tarea {
    Al_salir al_salir = SAL_PLAZO;
    virtual ~Tarea() {}
    virtual void hacer() = 0;     /* en otro hilo */
    virtual void despues() = 0;   /* de vuelta en el de interfaz */
};
void tarea_lanzar(Tarea *t);
void tarea_interfaz(Tarea *t);    /* solo despues(); desde cualquier hilo */
int tareas_en_marcha();
int tareas_en_marcha(Al_salir cuales);

template <class F, class G> void fondo(F f, G g, Al_salir al_salir = SAL_PLAZO) {
    struct X : Tarea {
        F f;
        G g;
        X(F &&a, G &&b) : f(std::move(a)), g(std::move(b)) {}
        void hacer() override { f(); }
        void despues() override { g(); }
    };
    X *x = new X(std::move(f), std::move(g));
    x->al_salir = al_salir;
    tarea_lanzar(x);
}
template <class G> void en_interfaz(G g) {
    struct X : Tarea {
        G g;
        X(G &&b) : g(std::move(b)) {}
        void hacer() override {}
        void despues() override { g(); }
    };
    tarea_interfaz(new X(std::move(g)));
}

/* ==================== Ficheros (base.cpp) ==================== */

bool fichero_leer(const wchar_t *ruta, Vec<uint8_t> &v, int64_t tope); /* bloquea */
bool fichero_poner(const wchar_t *ruta, const void *p, size_t n);      /* se escribe aparte y se sustituye de golpe */
bool fichero_tam(const wchar_t *ruta, int64_t *tam);
const wchar_t *nombre_de(const wchar_t *ruta);
Txt carpeta_de(const wchar_t *ruta);
Txt carpeta_datos();          /* %LOCALAPPDATA%\KriptaView; en el portátil, «datos» al lado del programa */
Txt carpeta_programa();
Txt ruta_entera(const wchar_t *ruta);
Txt ruta_larga(const wchar_t *ruta);   /* con \\\\?\\ delante si hace falta, para las funciones de Windows */
Txt tam_dicho(int64_t bytes);
#ifdef KV_PRUEBAS_UI
/* En las pruebas, lo que saldría de la ventana se apunta en vez de hacerse: ni cuadros, ni portapapeles, ni otros programas */
extern Txt prueba_elige, prueba_copiado, prueba_fuera;
#endif
uint64_t ahora_ms();          /* desde 1970 */
double reloj();               /* segundos; para medir y animar */

#endif
