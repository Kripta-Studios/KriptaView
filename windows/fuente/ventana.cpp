/* SPDX-License-Identifier: AGPL-3.0-only */
/* La ventana: montar, dibujar y repartir la entrada. */
#include "ventana.h"
#include "ajustes.h"
#include "aplicacion.h"

#include <imm.h>
#include <shellapi.h>

Ventana vt;
Pantalla pantalla = V_INICIO;

void lienzo_cambia();
bool dibujo_empezar();
bool dibujo_acabar();

/* ==================== Montar ==================== */

static int capa_ahora, zona_ahora = -1;
static float zona_baja;

/* Los textos de un montaje, en bloques que se vacían a la vez */
static Vec<wchar_t *> bloques;
static int bloque, usado;
enum { BLOQUE = 32768 };

const wchar_t *dura(const wchar_t *s) {
    int n = int(wcslen(s)) + 1;
    if (n > BLOQUE) n = BLOQUE;
    if (!bloques.n || usado + n > BLOQUE) {
        if (bloques.n) bloque++;
        usado = 0;
        if (bloque >= bloques.n) bloques.poner(static_cast<wchar_t *>(pedir(BLOQUE * sizeof(wchar_t))));
    }
    wchar_t *p = bloques[bloque] + usado;
    usado += n;
    memcpy(p, s, size_t(n - 1) * sizeof(wchar_t));
    p[n - 1] = 0;
    return p;
}

D2D1_RECT_F caja(float x, float y, float w, float h) { return D2D1::RectF(x, y, x + w, y + h); }

void capa(int k) { capa_ahora = k; }

Pieza &pieza(unsigned id, int rol, D2D1_RECT_F c) {
    Pieza &p = vt.piezas.mas();
    p.id = id;
    p.rol = uint8_t(rol);
    p.capa = uint8_t(capa_ahora);
    p.texto = p.nombre = L"";
    p.color = C_TEXTO;
    p.fondo = C_NADA;
    p.tam = 15;
    p.alfa = 1;
    p.zona = zona_ahora;
    if (zona_ahora >= 0) {
        c.top -= zona_baja;
        c.bottom -= zona_baja;
        p.recortada = true;
        p.ventanilla = vt.zonas[zona_ahora].c;
    }
    p.c = c;
    return p;
}

Pieza &p_texto(D2D1_RECT_F c, const wchar_t *s, float tam, int col, int marcas) {
    Pieza &p = pieza(0, R_TEXTO, c);
    p.texto = dura(s);
    p.tam = tam;
    p.color = col;
    p.marcas = marcas;
    return p;
}

Pieza &p_icono(unsigned id, float x, float y, int icono, const wchar_t *nombre, int orden, intptr_t dato, float lado) {
    Pieza &p = pieza(id, R_BOTON, caja(x, y, lado, lado));
    p.icono = icono;
    p.nombre = dura(nombre);
    p.orden = orden;
    p.dato = dato;
    p.radio = lado / 2;
    return p;
}

Pieza &p_boton(unsigned id, D2D1_RECT_F c, const wchar_t *s, int orden, intptr_t dato, bool lleno) {
    Pieza &p = pieza(id, R_BOTON, c);
    p.texto = dura(s);
    p.orden = orden;
    p.dato = dato;
    p.marcas = P_MEDIO | P_CENTRO;
    p.radio = (c.bottom - c.top) / 2;
    p.color = lleno ? C_SOBRE_ACENTO : C_ACENTO;
    p.fondo = lleno ? C_ACENTO : C_NADA;
    return p;
}

/* Por dónde va cada lista: el sitio al que va y el que se ve, que lo alcanza en un momento */
struct Avance { unsigned id; float y, meta, tope, v; };
static Vec<Avance> pasos;

static Avance &paso_de(unsigned id) {
    for (Avance &p : pasos) if (p.id == id) return p;
    Avance &p = pasos.mas();
    p.id = id;
    return p;
}

float zona_y(unsigned id) { return paso_de(id).y; }
void zona_poner(unsigned id, float y) {
    Avance &p = paso_de(id);
    p.y = p.meta = mayor(0.f, y);
    p.tope = mayor(p.tope, p.y); /* el de verdad, al montarla */
    p.v = 0;
    repintar();
}

float zona_abrir(unsigned id, D2D1_RECT_F c, float alto) {
    Avance &p = paso_de(id);
    p.tope = mayor(0.f, alto - (c.bottom - c.top));
    p.meta = entre(0.f, p.meta, p.tope);
    p.y = entre(0.f, p.y, p.tope);
    Zona &z = vt.zonas.mas();
    z.id = id;
    z.capa = uint8_t(capa_ahora);
    z.c = c;
    z.alto = alto;
    zona_ahora = vt.zonas.n - 1;
    zona_baja = floorf(p.y * vt.escala + 0.5f) / vt.escala;
    return zona_baja;
}

void zona_cerrar() {
    zona_ahora = -1;
    zona_baja = 0;
}

static void montar() {
    vt.piezas.vaciar();
    vt.zonas.vaciar();
    bloque = usado = 0;
    zona_cerrar();
    capa(K_BASE);
    if (pantalla == V_INICIO) montar_inicio();
    else if (pantalla == V_LECTOR) montar_lector();
    else montar_acerca();
    montar_encima();
}

Pieza *pieza_de(unsigned id) {
    if (id) for (Pieza &p : vt.piezas) if (p.id == id) return &p;
    return nullptr;
}

int capa_de_arriba() {
    for (int i = vt.piezas.n - 1; i >= 0; i--) if (vt.piezas[i].marcas & P_VELO) return vt.piezas[i].capa;
    return K_BASE;
}

static bool dentro(const D2D1_RECT_F &c, float x, float y) { return x >= c.left && x < c.right && y >= c.top && y < c.bottom; }

static Pieza *pieza_en(float x, float y) {
    int k = capa_de_arriba();
    for (int i = vt.piezas.n - 1; i >= 0; i--) {
        Pieza &p = vt.piezas[i];
        if (p.capa < k) return nullptr;
        if (!p.id && !(p.marcas & (P_COGIBLE | P_VELO))) continue;
        if (dentro(p.c, x, y) && (!p.recortada || dentro(p.ventanilla, x, y))) return &p;
    }
    return nullptr;
}

static Zona *zona_en(float x, float y) {
    int k = capa_de_arriba();
    for (int i = vt.zonas.n - 1; i >= 0; i--) {
        Zona &z = vt.zonas[i];
        if (z.capa >= k && dentro(z.c, x, y)) return &z;
    }
    return nullptr;
}

/* ==================== Dibujar ==================== */

static bool otra_vez;
void animar() { otra_vez = true; }
void repintar() { if (vt.h) InvalidateRect(vt.h, nullptr, FALSE); }

static double sobre_desde; /* desde cuándo está el puntero quieto sobre la misma pieza */
static struct { Txt s; double hasta; } aviso;

void avisar(const wchar_t *s, bool largo) {
    aviso.s = s;
    aviso.hasta = reloj() + (largo ? 6 : 2.5);
    anunciar(s);
    repintar();
}

static void dibujar(const Pieza &p) {
    if (p.c.right <= p.c.left || p.c.bottom < 0 || p.c.top > vt.h_) return;
    if (p.recortada && (p.c.bottom < p.ventanilla.top || p.c.top > p.ventanilla.bottom)) return;
    ID2D1DeviceContext *d = vt.d;
    if (p.recortada) d->PushAxisAlignedClip(p.ventanilla, D2D1_ANTIALIAS_MODE_ALIASED);
    D2D1_ROUNDED_RECT r = D2D1::RoundedRect(p.c, p.radio, p.radio);
    if (p.marcas & P_SOMBRA) {
        for (int i = 4; i > 0; i--) {
            D2D1_RECT_F q = D2D1::RectF(p.c.left - i, p.c.top - i + 1, p.c.right + i, p.c.bottom + i + 1);
            d->FillRoundedRectangle(D2D1::RoundedRect(q, p.radio + i, p.radio + i), pincel(D2D1::ColorF(0, (oscuro() ? 0.10f : 0.045f) * p.alfa)));
        }
    }
    auto llena = [&](D2D1_COLOR_F c) {
        if (p.radio > 0) d->FillRoundedRectangle(r, pincel(c));
        else d->FillRectangle(p.c, pincel(c));
    };
    if (p.fondo != C_NADA) llena(color(p.fondo, p.alfa));
    bool viva = p.orden && !(p.marcas & P_APAGADA);
    if (viva && p.id == vt.encima && !vt.tactil) llena(color(p.color == C_NADA ? C_TEXTO : p.color, vt.pulsada == p.id ? 0.16f : 0.08f));
    if ((p.marcas & P_BORDE) || (vt.contraste && p.fondo != C_NADA && p.capa > K_BASE && p.id)) d->DrawRoundedRectangle(r, pincel(color(C_CONTORNO, p.alfa)), 1);
    if (p.pinta) p.pinta(p);
    float a = p.alfa * (p.marcas & P_APAGADA ? 0.38f : 1);
    D2D1_COLOR_F col = p.color == C_NADA ? D2D1::ColorF(0, 0) : color(p.color, a);
    if (p.icono) {
        bool solo = !*p.texto;
        float x = solo ? (p.c.left + p.c.right) / 2 - 12 : p.c.left + mayor(p.margen, 12.f), y = (p.c.top + p.c.bottom) / 2 - 12;
        if (p.marcas & P_ICONO_ARRIBA) {
            x = (p.c.left + p.c.right) / 2 - 12;
            y = p.c.top + 7;
        }
        x = floorf(x * vt.escala + 0.5f) / vt.escala;
        y = floorf(y * vt.escala + 0.5f) / vt.escala;
        pinta_icono(p.icono, x, y, 24, col, p.rol == R_BOTON && p.icono == I_expandir ? p.valor : 0);
    }
    if (*p.texto && p.rol != R_CAMPO) {
        D2D1_RECT_F c = p.c;
        c.left += p.margen;
        c.right -= p.margen;
        if (p.icono && !(p.marcas & P_ICONO_ARRIBA)) c.left = p.c.left + mayor(p.margen, 12.f) + 34;
        if (p.marcas & P_ICONO_ARRIBA) c.top += 28;
        pinta_texto(p.texto, -1, c, p.tam, col, p.marcas);
    }
    if (p.rol == R_CAMPO) campo_pintar(p);
    if (p.id && p.id == vt.foco && vt.foco_visible && p.rol != R_DOCUMENTO && p.rol != R_CAMPO) {
        D2D1_ROUNDED_RECT q = D2D1::RoundedRect(D2D1::RectF(p.c.left + 1, p.c.top + 1, p.c.right - 1, p.c.bottom - 1), p.radio, p.radio);
        d->DrawRoundedRectangle(q, pincel(color(C_ACENTO)), 2);
    }
    if (p.recortada) d->PopAxisAlignedClip();
}

/* El nombre de un botón que solo tiene icono, al pararse encima */
static void dibujar_nombre() {
    Pieza *p = pieza_de(vt.encima);
    if (!p || vt.tactil || vt.pulsada || *p->texto || !*p->nombre || !p->orden) return;
    double k = reloj() - sobre_desde;
    if (k < 0.5) {
        SetTimer(vt.h, 1, UINT((0.5 - k) * 1000) + 10, nullptr);
        return;
    }
    D2D1_SIZE_F m = medir(p->nombre, 12, false, 0);
    float w = m.width + 16, h = m.height + 8, x = entre(4.f, (p->c.left + p->c.right - w) / 2, mayor(4.f, vt.w - w - 4)), y = p->c.bottom + 6;
    if (y + h > vt.h_ - 4) y = p->c.top - h - 6;
    vt.d->FillRoundedRectangle(D2D1::RoundedRect(caja(x, y, w, h), 6, 6), pincel(color(C_TEXTO)));
    pinta_texto(p->nombre, -1, caja(x, y, w, h), 12, color(C_SUPERFICIE), P_CENTRO);
}

static void dibujar_aviso() {
    if (aviso.s.vacio()) return;
    double queda = aviso.hasta - reloj();
    if (queda <= 0) {
        aviso.s = L"";
        return;
    }
    bool hay_volver = false; /* que no tape «Volver a la página…» */
    for (Pieza &p : vt.piezas) hay_volver |= p.orden == O_VOLVER;
    float ancho = menor(480.f, vt.w - 32);
    D2D1_SIZE_F m = medir(aviso.s, 14, false, ancho - 40);
    float w = m.width + 40, h = m.height + 24, x = (vt.w - w) / 2, y = vt.h_ - h - 88 - (hay_volver ? 56.f : 0.f), a = vt.animaciones ? float(entre(0., queda * 5, 1.)) : 1;
    vt.d->FillRoundedRectangle(D2D1::RoundedRect(caja(x, y, w, h), menor(h / 2, 22.f), menor(h / 2, 22.f)), pincel(color(C_TEXTO, a)));
    pinta_texto(aviso.s, -1, caja(x + 20, y, w - 40, h), 14, color(C_SUPERFICIE, a), P_CENTRO | P_LINEAS);
    if (a < 1) animar();
    else SetTimer(vt.h, 2, UINT(mayor(queda - 0.2, 0.) * 1000) + 10, nullptr);
}

static void mover_listas() {
    static double antes;
    double ahora = reloj();
    float dt = float(entre(0., ahora - antes, 0.05));
    antes = ahora;
    for (Avance &p : pasos) {
        if (p.v != 0) { /* con el dedo y soltada en marcha */
            p.meta = p.y = entre(0.f, p.y + p.v * dt, p.tope);
            p.v *= expf(-dt * 3.2f);
            if (fabsf(p.v) < 20 || p.y <= 0 || p.y >= p.tope) p.v = 0;
            animar();
        } else if (p.y != p.meta) {
            p.y = vt.animaciones && fabsf(p.meta - p.y) > 0.5f ? p.meta + (p.y - p.meta) * expf(-mayor(dt, 0.008f) * 18) : p.meta;
            animar();
        }
    }
}

static void sobre_que();

static void pintar() {
    PAINTSTRUCT ps;
    BeginPaint(vt.h, &ps);
    EndPaint(vt.h, &ps);
    if (vt.encogida || vt.pw < 1 || vt.ph < 1 || !dibujo_empezar()) return;
    otra_vez = false;
    mover_listas();
    if (pantalla == V_LECTOR) lector_fotograma();
    montar();
    sobre_que();
    vt.d->Clear(color(pantalla == V_LECTOR ? C_MESA : C_SUPERFICIE));
    for (Pieza &p : vt.piezas) dibujar(p);
    dibujar_nombre();
    dibujar_aviso();
    accesible_cambio();
    bool a_la_vista = dibujo_acabar();
    if (otra_vez && a_la_vista) repintar();
    else if (otra_vez) SetTimer(vt.h, 2, 100, nullptr);
}

/* ==================== Foco ==================== */

void enfocar(unsigned id, bool visible) {
    if (visible) vt.foco_visible = true;
    if (vt.foco == id) return;
    vt.foco = id;
    Pieza *p = pieza_de(id);
    if (p && p->zona >= 0) { /* que se vea */
        Zona &z = vt.zonas[p->zona];
        Avance &q = paso_de(z.id);
        if (p->c.top < z.c.top) q.meta = mayor(0.f, q.meta - (z.c.top - p->c.top) - 8);
        else if (p->c.bottom > z.c.bottom) q.meta = menor(q.tope, q.meta + p->c.bottom - z.c.bottom + 8);
    }
    accesible_foco();
    repintar();
}

static bool enfocable(const Pieza &p, int k) { return p.id && p.rol != R_NADA && p.rol != R_TEXTO && p.capa >= k && !(p.marcas & P_APAGADA) && (p.orden || p.rol >= R_CAMPO); }

static void siguiente_foco(int paso) {
    int k = capa_de_arriba(), n = vt.piezas.n, i = 0;
    for (i = 0; i < n && !(vt.piezas[i].id == vt.foco && vt.foco); i++) { }
    if (i == n) i = paso > 0 ? n - 1 : 0;
    for (int j = 0; j < n; j++) {
        i = (i + paso + n) % n;
        if (enfocable(vt.piezas[i], k)) {
            enfocar(vt.piezas[i].id, true);
            Pieza &p = vt.piezas[i];
            if (p.rol == R_CAMPO) campo_poner(p.id, campo(p.id).s, true);
            return;
        }
    }
}

/* Las flechas, a la pieza de la misma clase más cercana en esa dirección */
static bool foco_flecha(int dx, int dy) {
    Pieza *p = pieza_de(vt.foco), *mejor = nullptr;
    if (!p || (p->rol != R_FILA && p->rol != R_OPCION && p->rol != R_CASILLA && p->rol != R_BOTON)) return false;
    float x = (p->c.left + p->c.right) / 2, y = (p->c.top + p->c.bottom) / 2, d = 1e9f;
    int k = capa_de_arriba();
    for (Pieza &q : vt.piezas) {
        if (&q == p || q.capa != p->capa || !enfocable(q, k) || (p->rol != R_BOTON && q.rol != p->rol)) continue;
        float a = (q.c.left + q.c.right) / 2 - x, b = (q.c.top + q.c.bottom) / 2 - y;
        float por = a * dx + b * dy, lado = fabsf(a * dy) + fabsf(b * dx);
        if (por < 4) continue;
        if (por + lado * 3 < d) {
            d = por + lado * 3;
            mejor = &q;
        }
    }
    if (mejor) enfocar(mejor->id, true);
    else if (p->zona >= 0 && dy) { /* no hay más montadas: se desplaza la lista */
        Avance &q = paso_de(vt.zonas[p->zona].id);
        q.meta = entre(0.f, q.meta + dy * 80.f, q.tope);
        repintar();
    }
    return mejor || (p->zona >= 0 && dy);
}

static void usar(const Pieza &p) {
    if (p.marcas & P_APAGADA) return;
    if (p.orden) mandar(p.orden, p.dato);
}

static void deslizar(const Pieza &p, float v, bool fin) {
    lector_deslizador(p.id, entre(0.f, v, p.tope), fin);
    repintar();
}

/* ==================== Teclado ==================== */

static bool tecla(WPARAM k, bool repetida) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, mayus = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    vt.tactil = false;
    if (menu_abierto() && ((ctrl && k != VK_CONTROL) || (k >= VK_F1 && k <= VK_F24))) { /* los atajos valen con un menú abierto */
        mandar(O_CERRAR_MENU);
        montar();
    }
    if (!alt && tecla_encima(k, mayus)) return true;
    Pieza *p = pieza_de(vt.foco);
    if (p && p->rol == R_CAMPO && !alt && campo_tecla(campo(p->id), k, ctrl, mayus)) return true;
    if (k == VK_TAB && !ctrl && !alt) {
        siguiente_foco(mayus ? -1 : 1);
        return true;
    }
    if (p && p->rol != R_CAMPO && p->rol != R_DOCUMENTO && !ctrl && !alt) {
        if (k == VK_RETURN || k == VK_SPACE) {
            if (!repetida) usar(Pieza(*p));
            return true;
        }
        if (p->rol == R_DESLIZADOR && (k == VK_LEFT || k == VK_RIGHT || k == VK_HOME || k == VK_END)) {
            float paso = p->tope / 50;
            deslizar(*p, k == VK_HOME ? 0 : k == VK_END ? p->tope : p->valor + (k == VK_LEFT ? -paso : paso), true);
            return true;
        }
        if (k == VK_LEFT && foco_flecha(-1, 0)) return true;
        if (k == VK_RIGHT && foco_flecha(1, 0)) return true;
        if (k == VK_UP && foco_flecha(0, -1)) return true;
        if (k == VK_DOWN && foco_flecha(0, 1)) return true;
        if (k == VK_APPS) {
            if (p->orden == O_ABRIR_RECIENTE) {
                mandar(O_MENU_RECIENTE, p->dato);
                return true;
            }
        }
    }
    if (capa_de_arriba() > K_BASE) return k == VK_ESCAPE;
    if (pantalla == V_LECTOR) return lector_tecla(k, ctrl, mayus, alt);
    if (ctrl && !alt && k == 'O') mandar(O_ABRIR);
    else if (ctrl && !alt && k == 'W') mandar(O_CERRAR_VENTANA);
    else if (k == VK_ESCAPE && pantalla == V_ACERCA) mandar(O_ATRAS);
    else if ((k == VK_DOWN || k == VK_UP) && !pieza_de(vt.foco)) siguiente_foco(1);
    else return false;
    return true;
}

/* ==================== Ratón ==================== */

static int clics;
static bool arrastra_doc;

static void sobre_que() {
    Pieza *p = vt.mx < 0 ? nullptr : pieza_en(vt.mx, vt.my);
    unsigned id = p ? p->id : 0;
    if (id == vt.encima) return;
    vt.encima = id;
    sobre_desde = reloj();
    animar();
}

static void raton_baja(float x, float y, bool mayus) {
    static float ax, ay;
    static DWORD at;
    DWORD ya = GetMessageTime();
    clics = ya - at < GetDoubleClickTime() && fabsf(x - ax) < 4 && fabsf(y - ay) < 4 ? clics % 3 + 1 : 1;
    ax = x;
    ay = y;
    at = ya;
    vt.foco_visible = false;
    Pieza *p = pieza_en(x, y);
    if (!p) return;
    if (p->marcas & P_VELO) { /* fuera de lo que está abierto */
        if (menu_abierto()) {
            mandar(O_CERRAR_MENU);
            montar();
            Pieza *q = pieza_en(x, y);
            if (q && q->rol == R_DOCUMENTO) raton_baja(x, y, mayus); /* para volver a seleccionar no hacen falta dos clics */
        } else if (dialogo_abierto()) { if (!dialogo().fijo) mandar(O_DIALOGO, -1); }
        else mandar(O_CERRAR_HOJA);
        return;
    }
    if (!p->id) return;
    vt.pulsada = p->id;
    SetCapture(vt.h);
    if (p->rol == R_DOCUMENTO) {
        arrastra_doc = true;
        enfocar(N_DOC);
        lector_raton(0, x, y, clics, mayus);
    } else if (p->rol == R_CAMPO) {
        enfocar(p->id);
        campo_pulsar(campo(p->id), x, y, clics, mayus);
    } else if (p->rol == R_DESLIZADOR) {
        enfocar(p->id);
        deslizar(*p, (x - p->c.left - 10) / (p->c.right - p->c.left - 20) * p->tope, false);
    }
    repintar();
}

static void raton_mueve(float x, float y) {
    if (vt.mx != x || vt.my != y) {
        vt.mx = x;
        vt.my = y;
        vt.tactil = false;
        if (pantalla == V_LECTOR) lector_raton(3, x, y, 0, false);
        repintar();
    }
    Pieza *p = pieza_de(vt.pulsada);
    if (!p) return;
    if (p->rol == R_DOCUMENTO && arrastra_doc) lector_raton(1, x, y, clics, false);
    else if (p->rol == R_CAMPO) campo_arrastrar(campo(p->id), x, y);
    else if (p->rol == R_DESLIZADOR) deslizar(*p, (x - p->c.left - 10) / (p->c.right - p->c.left - 20) * p->tope, false);
}

static void raton_sube(float x, float y) {
    unsigned id = vt.pulsada;
    vt.pulsada = 0;
    if (GetCapture() == vt.h) ReleaseCapture();
    if (!id) return;
    Pieza *p = pieza_de(id);
    if (arrastra_doc) {
        arrastra_doc = false;
        lector_raton(2, x, y, clics, false);
    } else if (p && p->rol == R_DESLIZADOR) {
        deslizar(*p, p->valor, true);
    } else if (p && p->rol != R_CAMPO && pieza_en(x, y) == p) {
        Pieza q = *p; /* la orden puede volver a montarlo todo */
        usar(q);
    }
    repintar();
}

static void boton_derecho(float x, float y) {
    Pieza *p = pieza_en(x, y);
    if (!p || (p->marcas & P_VELO)) return;
    if (p->rol == R_DOCUMENTO) lector_menu(x, y);
    else if (p->orden == O_ABRIR_RECIENTE) {
        vt.mx = x;
        vt.my = y;
        mandar(O_MENU_RECIENTE, p->dato | (intptr_t(1) << 30));
    } else if (p->rol == R_CAMPO) {
        enfocar(p->id);
        Campo &c = campo(p->id);
        bool hay = c.cursor != c.ancla && !c.clave;
        Menu &m = menu_nuevo();
        m.poner(T_cortar, O_ED_CORTAR, 0, L"Ctrl+X").apagada = !hay;
        m.poner(T_copiar, O_ED_COPIAR, 0, L"Ctrl+C").apagada = !hay;
        m.poner(T_pegar, O_ED_PEGAR, 0, L"Ctrl+V").apagada = !IsClipboardFormatAvailable(CF_UNICODETEXT);
        m.poner(T_seleccionar_doc, O_ED_TODO, 0, L"Ctrl+A").raya = true;
        menu_abrir(x, y);
    }
}

static void rueda(float x, float y, float dx, float dy, bool ctrl) {
    if (menu_abierto() && !zona_en(x, y)) {
        menu_cerrar();
        return;
    }
    Zona *z = zona_en(x, y);
    if (z) {
        Avance &p = paso_de(z->id);
        UINT lineas = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lineas, 0);
        float k = lineas == WHEEL_PAGESCROLL ? z->c.bottom - z->c.top : float(lineas) * 36;
        p.meta = entre(0.f, p.meta - dy * k, p.tope);
        p.v = 0;
        repintar();
        return;
    }
    Pieza *p = pieza_en(x, y);
    if (pantalla == V_LECTOR && capa_de_arriba() == K_BASE && (!p || p->capa < K_PANEL)) lector_rueda(x, y, dx, dy, ctrl);
}

/* ==================== Dedos y lápiz ==================== */

struct Dedo { UINT32 id; float x, y, x0, y0; bool lapiz, goma; };
static Vec<Dedo> dedos;
static struct { unsigned zona; float y, v; double t; bool mueve; bool doc; } toque;

static void dedo(UINT m, UINT32 id) {
    POINTER_INFO i;
    if (!GetPointerInfo(id, &i)) return;
    POINT q = i.ptPixelLocation;
    ScreenToClient(vt.h, &q);
    float x = float(q.x) / vt.escala, y = float(q.y) / vt.escala;
    bool lapiz = i.pointerType == PT_PEN, goma = false;
    POINTER_PEN_INFO pi;
    if (lapiz && GetPointerPenInfo(id, &pi)) goma = pi.penFlags & (PEN_FLAG_ERASER | PEN_FLAG_INVERTED);
    if (m == WM_POINTERCAPTURECHANGED) {
        if (toque.doc) lector_dedos(3, x, y, 0, 0, 0, lapiz, goma);
        dedos.vaciar();
        toque.doc = false;
        vt.pulsada = 0;
        return;
    }
    dedo_en(m == WM_POINTERDOWN ? 0 : m == WM_POINTERUP ? 2 : 1, id, x, y, lapiz, goma);
}

/* `que`: 0 baja, 1 se mueve, 2 sube. Aparte del mensaje, para poder probarlo sin pantalla táctil. */
void dedo_en(int que, unsigned id, float x, float y, bool lapiz, bool goma) {
    int cual = -1;
    for (int i = 0; i < dedos.n; i++) if (dedos[i].id == id) cual = i;
    if (que == 0) {
        vt.tactil = true;
        vt.foco_visible = false;
        if (cual < 0) {
            dedos.mas();
            cual = dedos.n - 1;
        }
        Dedo &d = dedos[cual];
        d = {id, x, y, x, y, lapiz, goma};
        if (dedos.n == 1) {
            Pieza *p = pieza_en(x, y);
            Zona *z = zona_en(x, y);
            toque = {};
            toque.zona = z ? z->id : 0;
            toque.y = y;
            toque.t = reloj();
            toque.doc = p && p->rol == R_DOCUMENTO;
            vt.pulsada = p && !toque.doc ? p->id : 0;
            if (z) paso_de(z->id).v = 0;
            if (p && p->rol == R_DESLIZADOR) deslizar(*p, (x - p->c.left - 10) / (p->c.right - p->c.left - 20) * p->tope, false);
        }
    } else if (cual < 0) {
        return;
    }
    Dedo &d = dedos[cual];
    if (toque.doc) {
        d.x = x;
        d.y = y;
        const Dedo &a = dedos[0], &b = dedos[dedos.n > 1 ? 1 : 0];
        if (que == 0 && dedos.n == 1) enfocar(N_DOC);
        lector_dedos(que, a.x, a.y, b.x, b.y, dedos.n, lapiz, goma);
        if (que == 2) {
            dedos.quitar(cual);
            if (!dedos.n) toque.doc = false;
        }
        repintar();
        return;
    }
    Pieza *p = pieza_de(vt.pulsada);
    if (que == 1 && cual == 0) {
        if (p && p->rol == R_DESLIZADOR) deslizar(*p, (x - p->c.left - 10) / (p->c.right - p->c.left - 20) * p->tope, false);
        else if (!toque.mueve && fabsf(y - d.y0) > 8) {
            toque.mueve = true;
            vt.pulsada = 0;
        }
        if (toque.mueve && toque.zona) {
            Avance &q = paso_de(toque.zona);
            double ya = reloj(), dt = mayor(ya - toque.t, 0.001);
            q.y = q.meta = entre(0.f, q.y - (y - toque.y), q.tope);
            toque.v = toque.v * 0.6f + float(-(y - toque.y) / dt) * 0.4f;
            toque.t = ya;
        }
        toque.y = y;
    }
    if (que == 2) {
        dedos.quitar(cual);
        if (toque.mueve && toque.zona && reloj() - toque.t < 0.08) paso_de(toque.zona).v = toque.v;
        else if (!toque.mueve) {
            Pieza *donde = pieza_en(x, y);
            if (donde && (donde->marcas & P_VELO)) {
                raton_baja(x, y, false);
            } else if (p && p->rol == R_CAMPO) {
                enfocar(p->id);
                campo_pulsar(campo(p->id), x, y, 1, false);
            } else if (p && p->rol == R_DESLIZADOR) {
                deslizar(*p, p->valor, true);
            } else if (p && donde == p) {
                vt.pulsada = 0;
                Pieza q = *p;
                usar(q);
            }
        }
        vt.pulsada = 0;
    }
    repintar();
}

/* ==================== Mensajes ==================== */

void titulo_ventana(const wchar_t *s) { SetWindowTextW(vt.h, s && *s ? forma(L"%ls - KriptaView", s) : Txt(L"KriptaView")); }

void ponte_completa(bool si) {
    static WINDOWPLACEMENT antes;
    if (vt.completa == si) return;
    vt.completa = si;
    LONG_PTR e = GetWindowLongPtrW(vt.h, GWL_STYLE);
    if (si) {
        antes.length = sizeof(antes);
        GetWindowPlacement(vt.h, &antes);
        MONITORINFO m = {};
        m.cbSize = sizeof(m);
        GetMonitorInfoW(MonitorFromWindow(vt.h, MONITOR_DEFAULTTONEAREST), &m);
        SetWindowLongPtrW(vt.h, GWL_STYLE, e & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
        SetWindowPos(vt.h, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left, m.rcMonitor.bottom - m.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    } else {
        SetWindowLongPtrW(vt.h, GWL_STYLE, e | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(vt.h, &antes);
        SetWindowPos(vt.h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    }
    lector_completa(si);
    repintar();
}

static void medidas() {
    RECT r;
    GetClientRect(vt.h, &r);
    vt.pw = r.right;
    vt.ph = r.bottom;
    vt.w = float(vt.pw) / vt.escala;
    vt.h_ = float(vt.ph) / vt.escala;
}

static void recordar_sitio() {
    if (vt.completa || !vt.h) return;
    WINDOWPLACEMENT p;
    p.length = sizeof(p);
    if (!GetWindowPlacement(vt.h, &p)) return;
    ajustes.x = p.rcNormalPosition.left;
    ajustes.y = p.rcNormalPosition.top;
    ajustes.w = p.rcNormalPosition.right - p.rcNormalPosition.left;
    ajustes.h = p.rcNormalPosition.bottom - p.rcNormalPosition.top;
    ajustes.maximizada = p.showCmd == SW_SHOWMAXIMIZED;
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    float x = float(GET_X_LPARAM(l)) / vt.escala, y = float(GET_Y_LPARAM(l)) / vt.escala;
    switch (m) {
    case WM_PAINT: pintar(); return 0;
    case WM_PINTA:
        if (w) busqueda_aviso(int(w));
        lector_cambiado();
        repintar();
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        vt.encogida = w == SIZE_MINIMIZED;
        if (vt.encogida) {
            lector_descansar();
            return 0;
        }
        medidas();
        lienzo_cambia();
        repintar();
        return 0;
    case WM_DPICHANGED: {
        vt.escala = float(HIWORD(w)) / 96;
        const RECT *r = reinterpret_cast<RECT *>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        medidas();
        lienzo_cambia();
        repintar();
        return 0;
    }
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO *>(l)->ptMinTrackSize = {LONG(400 * vt.escala), LONG(420 * vt.escala)};
        return 0;
    case WM_ACTIVATE:
        vt.activa = LOWORD(w) != WA_INACTIVE;
        if (!vt.activa && menu_abierto()) menu_cerrar();
        if (vt.activa && pantalla == V_INICIO) inicio_leer(); /* otra ventana puede haber abierto o cerrado algo */
        repintar();
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS: repintar(); return 0;
    case WM_TIMER:
        if (w == 3) return 0;
        KillTimer(h, w);
        if (w == 9) busqueda_aviso(2);
        repintar();
        return 0;
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
    case WM_THEMECHANGED: tema_leer(); return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: raton_baja(x, y, w & MK_SHIFT); return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT q = {sizeof(q), TME_LEAVE, h, 0};
        TrackMouseEvent(&q);
        raton_mueve(x, y);
        return 0;
    }
    case WM_MOUSELEAVE: vt.mx = vt.my = -1; repintar(); return 0;
    case WM_LBUTTONUP: raton_sube(x, y); return 0;
    case WM_RBUTTONUP: boton_derecho(x, y); return 0;
    case WM_XBUTTONUP: mandar(GET_XBUTTON_WPARAM(w) == XBUTTON1 ? O_SALTO_ATRAS : O_SALTO_ADELANTE); return TRUE;
    case WM_CAPTURECHANGED:
        if (HWND(l) != h && vt.pulsada) {
            if (arrastra_doc) lector_raton(2, vt.mx, vt.my, 0, false);
            arrastra_doc = false;
            vt.pulsada = 0;
            repintar();
        }
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(h, &p);
        float k = float(GET_WHEEL_DELTA_WPARAM(w)) / WHEEL_DELTA;
        bool lado = m == WM_MOUSEHWHEEL || (GET_KEYSTATE_WPARAM(w) & MK_SHIFT);
        rueda(float(p.x) / vt.escala, float(p.y) / vt.escala, !lado ? 0 : m == WM_MOUSEHWHEEL ? k : -k, lado ? 0 : k, GET_KEYSTATE_WPARAM(w) & MK_CONTROL);
        return 0;
    }
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERCAPTURECHANGED: {
        POINTER_INPUT_TYPE q;
        if (!GetPointerType(GET_POINTERID_WPARAM(w), &q) || (q != PT_TOUCH && q != PT_PEN)) break;
        if (m == WM_POINTERUPDATE && !IS_POINTER_INCONTACT_WPARAM(w)) break;
        dedo(m, GET_POINTERID_WPARAM(w));
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) != HTCLIENT) break;
        {
            Pieza *p = pieza_en(vt.mx, vt.my);
            LPCWSTR c = !p ? IDC_ARROW : p->rol == R_CAMPO ? IDC_IBEAM : p->rol == R_DOCUMENTO ? lector_cursor() : IDC_ARROW;
            SetCursor(LoadCursorW(nullptr, c));
        }
        return TRUE;
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
        if (tecla(w, l & (1 << 30))) return 0;
        break;
    case WM_SYSCHAR:
        if (w == VK_LEFT || w == VK_RIGHT || w == VK_RETURN) return 0;
        break;
    case WM_CHAR: {
        Pieza *p = pieza_de(vt.foco);
        if (p && p->rol == R_CAMPO && w >= 32 && w != 127) {
            campo_letra(campo(p->id), wchar_t(w));
            repintar();
        }
        return 0;
    }
    case WM_IME_STARTCOMPOSITION: {
        Pieza *p = pieza_de(vt.foco);
        D2D1_RECT_F c;
        HIMC i = ImmGetContext(h);
        if (i && p && campo_cursor(*p, &c)) {
            COMPOSITIONFORM f = {};
            f.dwStyle = CFS_POINT;
            f.ptCurrentPos = {LONG(c.left * vt.escala), LONG(c.top * vt.escala)};
            ImmSetCompositionWindow(i, &f);
        }
        if (i) ImmReleaseContext(h, i);
        break;
    }
    case WM_GETOBJECT:
        if (LONG(l) == -25 /* UiaRootObjectId */) return accesible_mensaje(w, l);
        break;
    case WM_DROPFILES: soltados(HDROP(w)); return 0;
    case WM_QUERYENDSESSION: return lector_puede_cerrar_ya();
    case WM_ENDSESSION:
        if (w) {
            recordar_sitio();
            lector_apuntar(true);
            ajustes_escribir();
        }
        return 0;
    case WM_CLOSE: mandar(O_CERRAR_VENTANA); return 0;
    case WM_DESTROY:
        recordar_sitio();
        ajustes_escribir();
        accesible_fin();
        DragAcceptFiles(h, FALSE);
        PostQuitMessage(0);
        return 0;
    default: break;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK mensajes_proc(HWND h, UINT m, WPARAM w, LPARAM l);

bool ventana_crear(int mostrar) {
    HINSTANCE yo = GetModuleHandleW(nullptr);
    WNDCLASSEXW c = {};
    c.cbSize = sizeof(c);
    c.lpfnWndProc = mensajes_proc;
    c.hInstance = yo;
    c.lpszClassName = L"KriptaViewTareas";
    RegisterClassExW(&c);
    vt.mensajes = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, yo, nullptr);
    c.lpfnWndProc = proc;
    c.style = CS_DBLCLKS;
    c.lpszClassName = L"KriptaView";
    c.hIcon = static_cast<HICON>(LoadImageW(yo, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    c.hIconSm = static_cast<HICON>(LoadImageW(yo, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&c)) return false;
    vt.h = CreateWindowExW(0, c.lpszClassName, L"KriptaView", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, nullptr, nullptr, yo, nullptr);
    if (!vt.h) return false;
    vt.escala = float(GetDpiForWindow(vt.h)) / 96;
    /* Donde se dejó, si sigue habiendo una pantalla ahí; las siguientes, un poco apartadas de la primera */
    RECT r = {ajustes.x, ajustes.y, ajustes.x + ajustes.w, ajustes.y + ajustes.h};
    if (ajustes.w > 200 && ajustes.h > 200 && MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
        WINDOWPLACEMENT p = {};
        p.length = sizeof(p);
        for (HWND o = nullptr; (o = FindWindowExW(nullptr, o, c.lpszClassName, nullptr)) != nullptr;) {
            RECT q;
            if (o != vt.h && GetWindowRect(o, &q) && abs(q.left - r.left) < 8 && abs(q.top - r.top) < 8) OffsetRect(&r, int(28 * vt.escala), int(28 * vt.escala));
        }
        p.rcNormalPosition = r;
        p.showCmd = SW_HIDE;
        SetWindowPlacement(vt.h, &p);
        vt.escala = float(GetDpiForWindow(vt.h)) / 96;
        if (ajustes.maximizada && (mostrar == SW_SHOWNORMAL || mostrar == SW_SHOWDEFAULT)) mostrar = SW_SHOWMAXIMIZED;
    } else {
        MONITORINFO m = {};
        m.cbSize = sizeof(m);
        GetMonitorInfoW(MonitorFromWindow(vt.h, MONITOR_DEFAULTTOPRIMARY), &m);
        int W = m.rcWork.right - m.rcWork.left, H = m.rcWork.bottom - m.rcWork.top;
        int w = menor(int(1000 * vt.escala), W * 9 / 10), a = menor(int(1100 * vt.escala), H * 9 / 10);
        SetWindowPos(vt.h, nullptr, m.rcWork.left + (W - w) / 2, m.rcWork.top + (H - a) / 2, w, a, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    medidas();
    tema_leer();
    DragAcceptFiles(vt.h, TRUE);
    ShowWindow(vt.h, mostrar);
    return true;
}
