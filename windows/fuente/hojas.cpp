/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que se abre encima: menús, hojas que suben desde abajo y diálogos. */
#include "ventana.h"

/* Lo que tapa y se cierra al pulsar fuera */
static void velo(int k, float alfa) {
    capa(k);
    Pieza &p = pieza(0, R_NADA, caja(0, 0, vt.w, vt.h_));
    p.marcas = P_VELO;
    if (alfa > 0) {
        p.alfa = alfa;
        p.pinta = [](const Pieza &q) { vt.d->FillRectangle(q.c, pincel(D2D1::ColorF(0, 0.4f * q.alfa))); };
    }
}

/* De dónde venía el foco, para devolverlo al cerrar */
static unsigned foco_menu, foco_hoja, foco_dialogo;

/* ==================== Menú ==================== */

static Menu menu;
static bool hay_menu, enfocar_menu;
static float menu_x, menu_y;
static bool menu_derecha;

Opcion &Menu::poner(Id id, int orden, intptr_t dato, const wchar_t *tecla) {
    Opcion &o = v.mas();
    o.id = id;
    o.orden = orden;
    o.dato = dato;
    o.tecla = tecla;
    o.circulo = -1;
    return o;
}

Menu &menu_nuevo() {
    for (Opcion &o : menu.v) o.texto = L"";
    menu.v.vaciar();
    return menu;
}

void menu_abrir(float x, float y, bool derecha) {
    if (!menu.v.n) return;
    if (!hay_menu) foco_menu = vt.foco;
    hay_menu = true;
    menu_x = x;
    menu_y = y;
    menu_derecha = derecha;
    vt.foco = N_MENU;
    zona_poner(N_MENU + 4000, 0);
    enfocar_menu = true;
    repintar();
}

void menu_cerrar() {
    if (!hay_menu) return;
    hay_menu = false;
    vt.foco = foco_menu;
    accesible_foco();
    repintar();
}

bool menu_abierto() { return hay_menu; }

/* «Ctrl+Mayús+S», o «Ctrl+Shift+S» */
static const wchar_t *tecla_dicha(const wchar_t *s) {
    const wchar_t *p = en_ingles ? wcsstr(s, L"Mayús") : nullptr;
    return p ? dura(forma(L"%.*lsShift%ls", int(p - s), s, p + 5)) : s;
}

static void montar_menu() {
    velo(K_MENU, 0);
    float w = 0, h = 12, alto = 40;
    bool marcas = false, circulos = false;
    for (Opcion &o : menu.v) {
        marcas |= o.puesta;
        circulos |= o.circulo >= 0;
    }
    for (Opcion &o : menu.v) {
        const wchar_t *s = o.id ? t(o.id) : static_cast<const wchar_t *>(o.texto);
        w = mayor(w, medir(s, 14, false, 0).width + (o.tecla ? 32 + medir(tecla_dicha(o.tecla), 13, false, 0).width : 0));
        h += alto + (o.raya ? 9 : 0);
    }
    float izq = marcas || circulos ? 44 : 16;
    w = menor(entre(180.f, w + izq + 24, 420.f), vt.w - 16);
    float ve = menor(h, vt.h_ - 16), x = menu_derecha ? menu_x - w : menu_x, y = menu_y;
    x = entre(8.f, x, mayor(8.f, vt.w - w - 8));
    if (y + ve > vt.h_ - 8) y = mayor(8.f, vt.h_ - 8 - ve);
    Pieza &f = pieza(0, R_NADA, caja(x, y, w, ve));
    f.marcas = P_SOMBRA | P_COGIBLE | P_BORDE;
    f.fondo = C_ALTA;
    f.radio = 12;
    zona_abrir(N_MENU + 4000, caja(x, y, w, ve), h);
    y += 6;
    for (int i = 0; i < menu.v.n; i++) {
        Opcion &o = menu.v[i];
        if (o.raya) {
            Pieza &r = pieza(0, R_NADA, caja(x + 12, y + 4, w - 24, 1));
            r.fondo = C_CONTORNO;
            y += 9;
        }
        Pieza &p = pieza(N_MENU + 1 + unsigned(i), R_OPCION, caja(x + 4, y, w - 8, alto));
        p.texto = p.nombre = o.id ? t(o.id) : dura(o.texto);
        p.tam = 14;
        p.orden = o.orden;
        p.dato = o.dato;
        p.radio = 8;
        p.margen = izq - 4;
        p.marcas = (o.puesta ? P_PUESTA : 0) | (o.apagada ? P_APAGADA : 0) | P_CORTE_MEDIO;
        p.valor = float(o.circulo);
        p.pinta = [](const Pieza &q) {
            float cy = (q.c.top + q.c.bottom) / 2;
            if (q.valor >= 0) {
                D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(q.c.left + 20, cy), 8, 8);
                vt.d->FillEllipse(e, pincel(rgb(uint32_t(q.valor))));
                vt.d->DrawEllipse(e, pincel(color(C_CONTORNO)), 1);
            } else if (q.marcas & P_PUESTA) {
                pinta_icono(I_hecho, q.c.left + 10, cy - 9, 18, color(C_ACENTO));
            }
        };
        if (o.tecla) {
            Pieza &k = p_texto(caja(x + 4, y, w - 20, alto), tecla_dicha(o.tecla), 13, C_SUAVE, P_DERECHA);
            if (o.apagada) k.alfa = 0.38f;
        }
        y += alto;
    }
    zona_cerrar();
    if (enfocar_menu) {
        enfocar_menu = false;
        accesible_foco();
    }
}

/* ==================== Hoja ==================== */

static float (*hoja_montar)(float, float, float);
static Id hoja_nombre;
static float hoja_ancho, hoja_t, hoja_alto;
static bool hoja_sale;

void hoja_abrir(Id nombre, float (*montar)(float, float, float), float ancho) {
    if (!hoja_montar) {
        foco_hoja = vt.foco;
        hoja_t = 0;
    }
    hoja_montar = montar;
    hoja_nombre = nombre;
    hoja_ancho = ancho;
    hoja_sale = false;
    hoja_alto = 0;
    zona_poner(N_HOJA + 4000, 0);
    vt.foco = N_HOJA;
    vt.foco_visible = false;
    accesible_foco();
    repintar();
}

void hoja_cerrar() {
    if (!hoja_montar || hoja_sale) return;
    hoja_sale = true;
    vt.foco = foco_hoja;
    accesible_foco();
    repintar();
}

bool hoja_abierta(float (*m)(float, float, float)) { return hoja_montar && !hoja_sale && (!m || m == hoja_montar); }

static void montar_hoja() {
    static double antes;
    double ya = reloj();
    float dt = float(entre(0.005, ya - antes, 0.05));
    antes = ya;
    if (!vt.animaciones) hoja_t = hoja_sale ? 0 : 1;
    else hoja_t += ((hoja_sale ? 0.f : 1.f) - hoja_t) * (1 - expf(-dt * 16));
    if (hoja_sale && hoja_t < 0.02f) {
        hoja_montar = nullptr;
        animar();
        return;
    }
    if (!hoja_sale && hoja_t > 0.995f) hoja_t = 1;
    if (hoja_t != 1) animar();
    velo(K_HOJA, hoja_t);
    if (hoja_sale) vt.piezas[vt.piezas.n - 1].marcas = 0; /* ya no recibe nada */
    float w = menor(vt.w, hoja_ancho), x = floorf((vt.w - w) / 2), tope = vt.h_ - 56;
    /* el alto lo dice el contenido al montarse; la primera vez se monta fuera de la vista para saberlo */
    float alto = hoja_alto ? menor(hoja_alto + 32, tope) : tope, y = vt.h_ - alto * hoja_t;
    int de = vt.piezas.n;
    Pieza &f = pieza(N_HOJA, R_NADA, caja(x, y, w, alto + 28));
    f.marcas = P_COGIBLE | P_SOMBRA;
    f.fondo = C_SUPERFICIE;
    f.radio = 28;
    f.nombre = t(hoja_nombre);
    Pieza &asa = pieza(0, R_NADA, caja(x + w / 2 - 16, y + 12, 32, 4));
    asa.fondo = C_CONTORNO;
    asa.radio = 2;
    zona_abrir(N_HOJA + 4000, caja(x, y + 28, w, alto - 28), hoja_alto);
    float h = hoja_montar(x, y + 28, w);
    zona_cerrar();
    if (fabsf(h - hoja_alto) > 0.5f) {
        if (!hoja_alto) vt.piezas.n = de; /* con el alto que no era: se ve en el siguiente */
        hoja_alto = h;
        animar();
    }
}

/* ==================== Diálogo ==================== */

static Dialogo dlg;
static bool hay_dialogo;
static void (*despues)();

Dialogo &dialogo() { return dlg; }
bool dialogo_abierto() { return hay_dialogo; }
void dialogo_despues(void (*f)()) { despues = f; }

Dialogo &dialogo_nuevo(Id titulo, const wchar_t *texto, Id si, Id no, void (*al)(int)) {
    dlg.titulo = t(titulo);
    dlg.texto = texto;
    dlg.b[0] = si;
    dlg.b[1] = no;
    dlg.b[2] = T_NADA;
    dlg.campo = 0;
    dlg.alto_campo = 44;
    dlg.error = L"";
    dlg.fijo = false;
    dlg.al = al;
    return dlg;
}

void dialogo_abrir() {
    if (!hay_dialogo) foco_dialogo = vt.foco;
    hay_dialogo = true;
    menu_cerrar();
    zona_poner(N_DIALOGO + 4000, 0);
    vt.foco = dlg.campo ? unsigned(dlg.campo) : N_DIALOGO + 1;
    vt.foco_visible = false;
    if (dlg.campo) {
        Campo &c = campo(unsigned(dlg.campo));
        c.al_intro = [](Campo &, bool) { mandar(O_DIALOGO, 0); };
        c.lineas = dlg.alto_campo > 60;
    }
    accesible_foco();
    repintar();
}

void dialogo_cerrar(int cual) {
    if (!hay_dialogo) return;
    int ultimo = dlg.b[2] ? 2 : dlg.b[1] ? 1 : 0;
    if (cual < 0) cual = ultimo;
    hay_dialogo = false;
    vt.foco = foco_dialogo;
    accesible_foco();
    if (dlg.al) dlg.al(cual); /* puede abrir otro */
    if (!hay_dialogo && despues) {
        void (*f)() = despues;
        despues = nullptr;
        f();
    }
    repintar();
}

static void montar_dialogo() {
    velo(K_DIALOGO, 1);
    float w = menor(vt.w - 32, 440.f), m = 24, ancho = w - 2 * m;
    float ht = medir(dlg.titulo, 20, true, ancho).height, hx = dlg.texto.vacio() ? 0 : medir(dlg.texto, 15, false, ancho).height + 12;
    float hc = dlg.campo ? dlg.alto_campo + 16 : 0, he = dlg.error.vacio() ? 0 : medir(dlg.error, 13, false, ancho).height + 6;
    /* de derecha a izquierda, y los que no caben en una fila, debajo */
    float bw[3] = {}, bx[3] = {}, filas = 1, sitio = w - 16;
    int fila[3] = {};
    for (int i = 0; i < 3; i++) {
        if (!dlg.b[i]) continue;
        bw[i] = mayor(72.f, medir(t(dlg.b[i]), 15, true, 0).width + 32);
        if (sitio < w - 16 && sitio - bw[i] < 8) {
            filas++;
            sitio = w - 16;
        }
        fila[i] = int(filas) - 1;
        bx[i] = sitio - bw[i];
        sitio = bx[i] - 4;
    }
    float alto = m + ht + hx + hc + he + 20 + 44 * filas + 16, x = floorf((vt.w - w) / 2);
    float ve = menor(alto, vt.h_ - 32), y = floorf((vt.h_ - ve) * (dlg.campo ? 0.35f : 0.45f));
    Pieza &f = pieza(N_DIALOGO, R_NADA, caja(x, y, w, ve));
    f.marcas = P_COGIBLE | P_SOMBRA;
    f.fondo = C_ALTA;
    f.radio = 24;
    f.nombre = dura(dlg.titulo);
    zona_abrir(N_DIALOGO + 4000, caja(x, y, w, ve), alto);
    y += m;
    Pieza &q = p_texto(caja(x + m, y, ancho, ht), dlg.titulo, 20, C_TEXTO, P_MEDIO | P_LINEAS);
    q.rol = R_TITULO;
    y += ht;
    if (hx) {
        p_texto(caja(x + m, y + 12, ancho, hx - 12), dlg.texto, 15, C_SUAVE, P_LINEAS);
        y += hx;
    }
    if (dlg.campo) {
        Pieza &c = pieza(unsigned(dlg.campo), R_CAMPO, caja(x + m, y + 16, ancho, dlg.alto_campo));
        c.fondo = C_MAS_ALTA;
        c.radio = 10;
        c.margen = 12;
        c.nombre = campo(unsigned(dlg.campo)).pista ? t(campo(unsigned(dlg.campo)).pista) : dura(dlg.titulo);
        y += hc;
    }
    if (he) {
        p_texto(caja(x + m, y + 6, ancho, he - 6), dlg.error, 13, C_ERROR, P_LINEAS);
        y += he;
    }
    y += 20;
    /* el que se propone, a la derecha; pero en la lista y para el tabulador, el primero */
    for (int i = 0; i < 3; i++)
        if (dlg.b[i]) p_boton(N_DIALOGO + 1 + unsigned(i), caja(x + bx[i], y + 44 * float(fila[i]), bw[i], 40), t(dlg.b[i]), O_DIALOGO, i, false);
    zona_cerrar();
}

/* ==================== Las tres ==================== */

void encima_fuera() {
    if (!hay_menu && !hoja_montar && !hay_dialogo) return;
    hay_menu = hay_dialogo = hoja_sale = false;
    hoja_montar = nullptr;
    vt.foco = N_DOC;
    accesible_foco();
    repintar();
}

void montar_encima() {
    if (hoja_montar) montar_hoja();
    if (hay_dialogo) montar_dialogo();
    if (hay_menu) montar_menu();
}

bool tecla_encima(WPARAM k, bool) {
    if (hay_menu) {
        int n = menu.v.n, i = int(vt.foco) - N_MENU - 1;
        if (k == VK_ESCAPE || k == VK_TAB) mandar(O_CERRAR_MENU);
        else if (k == VK_DOWN || k == VK_UP || k == VK_HOME || k == VK_END) {
            int d = k == VK_UP || k == VK_END ? -1 : 1;
            if (k == VK_HOME) i = -1;
            else if (k == VK_END || (k == VK_UP && i < 0)) i = n;
            for (int j = 0; j < n; j++) {
                i = (i + d + n) % n;
                if (!menu.v[i].apagada) break;
            }
            enfocar(N_MENU + 1 + unsigned(i), true);
        } else if (k == VK_RETURN || k == VK_SPACE) {
            if (i >= 0 && i < n && !menu.v[i].apagada) {
                int o = menu.v[i].orden;
                intptr_t dato = menu.v[i].dato;
                mandar(o, dato);
            }
        }
        return true;
    }
    if (hay_dialogo) {
        if (k != VK_ESCAPE) return false;
        mandar(O_DIALOGO, -1);
        return true;
    }
    if (hoja_abierta() && k == VK_ESCAPE) {
        mandar(O_CERRAR_HOJA);
        return true;
    }
    return false;
}
