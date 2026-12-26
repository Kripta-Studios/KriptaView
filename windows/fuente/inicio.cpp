/* SPDX-License-Identifier: AGPL-3.0-only */
/* La ventana sin documento: los que se han abierto antes, y «Acerca de». */
#include "ventana.h"
#include "ajustes.h"
#include "imagen.h"
#include "aplicacion.h"

/* ==================== Recientes ==================== */

struct Fila { Txt ruta, nombre; int paginas, pagina; uint64_t fecha; bool esta; uint8_t *px; int pw, ph; ID2D1Bitmap *b; unsigned de; };
static Vec<Fila> filas;
static bool leidas, leyendo, otra;

static void soltar(Vec<Fila> &v) {
    for (Fila &f : v) {
        f.ruta = L"";
        f.nombre = L"";
        free(f.px);
        soltar_dibujo(f.b, f.de);
    }
    v.vaciar();
}

void inicio_leer() {
    if (leyendo) {
        otra = true;
        return;
    }
    leyendo = true;
    Vec<Fila> *v = new Vec<Fila>();
    fondo([v] {
        Vec<Reciente> r;
        recientes_leer(r);
        for (Reciente &x : r) {
            if (!x.visible) continue;
            Fila &f = v->mas();
            f.ruta = x.ruta;
            f.nombre = x.nombre;
            f.paginas = x.paginas;
            f.pagina = x.pagina;
            f.fecha = x.fecha;
            /* preguntar por un sitio de red apagado tarda muchos segundos: ese se da por bueno hasta que se abra */
            wchar_t raiz[4] = {x.ruta[0], x.ruta[0] ? x.ruta[1] : L'\0', L'\\', 0};
            bool red = !wcsncmp(x.ruta, L"\\\\", 2) || GetDriveTypeW(raiz) == DRIVE_REMOTE;
            f.esta = red || fichero_tam(x.ruta, nullptr);
            f.px = imagen_leer(portada_ruta(x.ruta), &f.pw, &f.ph);
        }
        recientes_soltar(r);
    }, [v] {
        filas.robar(*v);
        soltar(*v);
        delete v;
        leidas = true;
        leyendo = false;
        if (otra) {
            otra = false;
            inicio_leer();
        }
        repintar();
    });
}

static Txt hace(uint64_t fecha) {
    uint64_t ya = ahora_ms();
    int m = ya > fecha ? int((ya - fecha) / 60000) : 0;
    if (m < 1) return t(T_ahora);
    if (m < 60) return m == 1 ? Txt(t(T_hace_un_min)) : forma(t(T_hace_min), m);
    if (m < 24 * 60) return m < 120 ? Txt(t(T_hace_una_hora)) : forma(t(T_hace_horas), m / 60);
    if (m < 48 * 60) return t(T_ayer);
    if (m < 7 * 24 * 60) return forma(t(T_hace_dias), m / (24 * 60));
    ULARGE_INTEGER u;
    u.QuadPart = fecha * 10000 + 116444736000000000ull;
    FILETIME f = {u.LowPart, u.HighPart};
    SYSTEMTIME a, b;
    wchar_t s[80];
    if (!FileTimeToSystemTime(&f, &a) || !SystemTimeToTzSpecificLocalTime(nullptr, &a, &b) ||
        !GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &b, L"d MMM yyyy", s, 80, nullptr)) return Txt();
    return s;
}

static void portada(const Pieza &p) {
    Fila &f = filas[int(p.dato)];
    D2D1_RECT_F c = caja(p.c.left + 12, p.c.top + 13, 56, 74);
    D2D1_ROUNDED_RECT r = D2D1::RoundedRect(c, 8, 8);
    vt.d->FillRoundedRectangle(r, pincel(color(C_MAS_ALTA)));
    if (f.px && (!f.b || f.de != generacion)) {
        soltar_dibujo(f.b, f.de);
        f.b = nullptr;
        f.de = generacion;
        vt.d->CreateBitmap(D2D1::SizeU(UINT32(f.pw), UINT32(f.ph)), f.px, UINT32(f.pw) * 4,
                           D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &f.b);
    }
    if (f.b) { /* llena el hueco, recortada por el centro */
        ID2D1BitmapBrush *b = nullptr;
        float k = mayor(56.f / float(f.pw), 74.f / float(f.ph));
        vt.d->CreateBitmapBrush(f.b, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                D2D1::BrushProperties(f.esta ? 1.f : 0.4f, D2D1::Matrix3x2F::Scale(k, k) *
                                                      D2D1::Matrix3x2F::Translation(c.left + (56 - float(f.pw) * k) / 2, c.top + (74 - float(f.ph) * k) / 2)), &b);
        if (b) {
            vt.d->FillRoundedRectangle(r, b);
            b->Release();
        }
    }
    vt.d->DrawRoundedRectangle(r, pincel(color(C_CONTORNO)), 1);
    float x = p.c.left + 84, w = p.c.right - 52 - x, a = f.esta ? 1 : 0.5f;
    pinta_texto(f.nombre, -1, caja(x, p.c.top + 12, w, 44), 15, color(C_TEXTO, a), P_LINEAS | P_CORTE_MEDIO);
    pinta_texto(p.texto, -1, caja(x, p.c.top + 56, w, 20), 13, color(C_SUAVE, a), 0);
    float parte = f.paginas <= 1 ? 1 : entre(0.f, float(f.pagina) / float(f.paginas - 1), 1.f);
    if (!f.esta) return;
    vt.d->FillRoundedRectangle(D2D1::RoundedRect(caja(x, p.c.top + 82, w, 3), 1.5f, 1.5f), pincel(color(C_MAS_ALTA)));
    if (parte > 0) vt.d->FillRoundedRectangle(D2D1::RoundedRect(caja(x, p.c.top + 82, mayor(3.f, w * parte), 3), 1.5f, 1.5f), pincel(color(C_ACENTO)));
}

static void dibujo_vacio(const Pieza &p) {
    static ID2D1PathGeometry *a, *b;
    if (!a) {
        a = trazado("M356,236H556V324a64,64 0 0,0 64,64H708V748a40,40 0 0,1 -40,40H356a40,40 0 0,1 -40,-40V276a40,40 0 0,1 40,-40zM512,444a76,76 0 0,1 42,139"
                    "l26,109a14,14 0 0,1 -14,17H458a14,14 0 0,1 -14,-17l26,-109a76,76 0 0,1 42,-139z");
        b = trazado("M580,236l128,128H620a40,40 0 0,1 -40,-40z");
    }
    float k = 160 / 552.f; /* el alto de la hoja del icono */
    D2D1_MATRIX_3X2_F antes;
    vt.d->GetTransform(&antes);
    vt.d->SetTransform(D2D1::Matrix3x2F::Translation(-512, -512) * D2D1::Matrix3x2F::Scale(k, k) *
                       D2D1::Matrix3x2F::Translation((p.c.left + p.c.right) / 2, (p.c.top + p.c.bottom) / 2) * *D2D1::Matrix3x2F::ReinterpretBaseType(&antes));
    vt.d->FillGeometry(a, pincel(color(C_CONTORNO)));
    vt.d->FillGeometry(b, pincel(color(C_CONTORNO)));
    vt.d->SetTransform(antes);
}

void montar_inicio() {
    float m = vt.w >= 700 ? 32 : 16;
    Pieza &q = p_texto(caja(m + 4, 20, vt.w - 2 * m - 100, 48), t(T_nombre), 32, C_TEXTO, P_CORTE_MEDIO);
    q.rol = R_TITULO;
    p_icono(10, vt.w - m - 84, 24, I_ajustes, t(T_aspecto), O_ASPECTO);
    p_icono(11, vt.w - m - 40, 24, I_info, t(T_acerca), O_ACERCA);
    float y0 = 84, alto = vt.h_ - y0;
    if (filas.n) {
        int col = mayor(1, int((vt.w - 2 * m + 8) / 328));
        float w = (vt.w - 2 * m - 8 * float(col - 1)) / float(col), h = 100;
        int renglones = (filas.n + col - 1) / col;
        float total = float(renglones) * (h + 4) + 104, baja = zona_abrir(N_RECIENTES + 4000, caja(0, y0, vt.w, alto), total);
        for (int i = 0; i < filas.n; i++) {
            float x = m + float(i % col) * (w + 8), y = y0 + float(i / col) * (h + 4);
            if (y - baja > vt.h_ + 200 || y + h - baja < y0 - 200) continue;
            Fila &f = filas[i];
            Pieza &p = pieza(N_RECIENTES + 1 + unsigned(i), R_FILA, caja(x, y, w, h));
            p.texto = dura(f.esta ? static_cast<const wchar_t *>(forma(L"%ls · %ls", static_cast<const wchar_t *>(forma(t(T_pagina_de), f.pagina + 1, mayor(f.paginas, 1))),
                                                                       static_cast<const wchar_t *>(hace(f.fecha))))
                                  : t(T_no_esta));
            p.nombre = dura(forma(L"%ls, %ls", static_cast<const wchar_t *>(f.nombre), p.texto));
            p.color = C_NADA; /* lo escribe portada() */
            p.radio = 20;
            p.orden = O_ABRIR_RECIENTE;
            p.dato = i;
            p.pinta = portada;
            Pieza &b = p_icono(N_RECIENTES + 5000 + unsigned(i), x + w - 44, y + 30, I_mas, t(T_mas), O_MENU_RECIENTE, i);
            b.nombre = dura(forma(L"%ls: %ls", t(T_mas), static_cast<const wchar_t *>(f.nombre)));
        }
        zona_cerrar();
    } else if (leidas) {
        float cy = y0 + (alto - 80) / 2, w = menor(vt.w - 48, 360.f), x = (vt.w - w) / 2;
        Pieza &d = pieza(0, R_NADA, caja(x, cy - 170, w, 160));
        d.pinta = dibujo_vacio;
        p_texto(caja(x, cy + 6, w, 28), t(T_vacio_titulo), 20, C_TEXTO, P_CENTRO | P_MEDIO);
        p_texto(caja(x, cy + 42, w, 66), t(T_vacio_texto), 15, C_SUAVE, P_CENTRO | P_LINEAS | P_ARRIBA);
    }
    capa(K_BARRA);
    float bw = medir(t(T_abrir), 15, true, 0).width + 76;
    Pieza &a = pieza(12, R_BOTON, caja(vt.w - m - bw, vt.h_ - 24 - 56, bw, 56));
    a.texto = a.nombre = t(T_abrir);
    a.icono = I_abrir;
    a.marcas = P_MEDIO | P_SOMBRA;
    a.margen = 18;
    a.radio = 16;
    a.color = C_SOBRE_ACENTO_SUAVE;
    a.fondo = C_ACENTO_SUAVE;
    a.orden = O_ABRIR;
    if (!pieza_de(vt.foco) && capa_de_arriba() == K_BASE && !vt.foco_visible) vt.foco = 0;
}

const wchar_t *reciente_ruta(int i) { return i >= 0 && i < filas.n ? static_cast<const wchar_t *>(filas[i].ruta) : L""; }

void reciente_menu(int i, bool en_puntero) {
    if (i < 0 || i >= filas.n) return;
    Menu &m = menu_nuevo();
    m.poner(T_compartir, O_COMPARTIR_RECIENTE, i).apagada = !filas[i].esta;
    m.poner(T_mostrar_carpeta, O_CARPETA_RECIENTE, i).apagada = !filas[i].esta;
    m.poner(T_quitar_recientes, O_QUITAR_RECIENTE, i);
    Pieza *p = pieza_de(N_RECIENTES + 5000 + unsigned(i));
    if (en_puntero || !p) menu_abrir(vt.mx, vt.my);
    else menu_abrir(p->c.right, p->c.bottom, true);
}

void reciente_fuera(int i) {
    if (i < 0 || i >= filas.n) return;
    Txt *r = new Txt(filas[i].ruta);
    fondo([r] { reciente_quitar(*r); }, [r] {
        delete r;
        inicio_leer();
        avisar(t(T_quitado));
    });
}

/* ==================== Acerca de ==================== */

/* Van dentro del programa (avisos.cmake) */
static const struct { const wchar_t *nombre; int recurso; } AVISOS[] = {
#define AVISO(nombre, fichero, recurso) {nombre, recurso},
#include "avisos.inc"
#undef AVISO
};
static int aviso;
static Txt aviso_texto;
static Pantalla de_donde;

/* Un texto cortado a mano a 72 letras: se unen los renglones de cada párrafo, que aquí se vuelven a partir */
static Txt reunir(const char *p, int n) {
    Vec<char> r;
    int antes = 0;
    while (n > 0) {
        const char *z = static_cast<const char *>(memchr(p, '\n', size_t(n)));
        int k = z ? int(z - p) : n, a = 0, b = k;
        while (a < b && (p[a] == ' ' || p[a] == '\t')) a++;
        while (b > a && (p[b - 1] == ' ' || p[b - 1] == '\r' || p[b - 1] == '\t')) b--;
        bool lista = b - a > 1 && ((p[a] == '-' && p[a + 1] == ' ') || (p[a] == '*' && p[a + 1] == ' ') || (p[a] >= '0' && p[a] <= '9') || p[a] == '(' || p[a + 1] == ')');
        bool sigue = antes >= 55 && b > a && !lista;
        if (r.n) r.poner(sigue ? ' ' : '\n');
        for (int i = sigue ? a : 0; i < b; i++) r.poner(p[i]);
        antes = b - a;
        p += k + (z ? 1 : 0);
        n -= k + (z ? 1 : 0);
    }
    r.poner(0);
    return a16(r.v);
}

void acerca_abrir(int cual) {
    if (pantalla != V_ACERCA) de_donde = pantalla;
    aviso = cual;
    aviso_texto = L"";
    if (cual) {
        HRSRC h = FindResourceW(nullptr, MAKEINTRESOURCEW(AVISOS[cual - 1].recurso), RT_RCDATA);
        HGLOBAL g = h ? LoadResource(nullptr, h) : nullptr;
        if (g) aviso_texto = reunir(static_cast<const char *>(LockResource(g)), int(SizeofResource(nullptr, h)));
    }
    zona_poner(4000, 0);
    ir_a(V_ACERCA);
}

bool acerca_atras() {
    if (aviso) acerca_abrir(0);
    else ir_a(de_donde);
    return true;
}

void montar_acerca() {
    p_icono(20, 8, 8, I_atras, t(T_atras), O_ATRAS);
    Pieza &q = p_texto(caja(60, 8, vt.w - 76, 40), aviso ? AVISOS[aviso - 1].nombre : t(T_acerca), 20, C_TEXTO, P_CORTE_MEDIO);
    q.rol = R_TITULO;
    float w = menor(vt.w - 48, 720.f), x = floorf((vt.w - w) / 2), y0 = 56, y = y0;
    static float alto = 400;
    zona_abrir(4000, caja(0, y0, vt.w, vt.h_ - y0), alto);
    auto parrafo = [&](const wchar_t *s, float tam, int col) {
        float h = medir(s, tam, false, w).height;
        p_texto(caja(x, y + 8, w, h), s, tam, col, P_LINEAS | P_ARRIBA);
        y += h + 8;
    };
    if (aviso) {
        /* una licencia entera son miles de renglones: por párrafos, y solo los que se ven */
        static Txt medido;
        static float medido_w;
        static Vec<int> corte;
        static Vec<float> donde;
        const wchar_t *s = aviso_texto;
        if (medido_w != w || wcscmp(medido, s)) {
            medido = aviso_texto;
            medido_w = w;
            corte.vaciar();
            donde.vaciar();
            float a = 8;
            for (int i = 0; s[i];) {
                int j = i;
                while (s[j] && s[j] != L'\n') j++;
                Txt u;
                u.poner(s + i, j - i);
                corte.poner(i);
                donde.poner(a);
                a += j > i ? medir(u, 13, false, w).height : 13;
                i = s[j] ? j + 1 : j;
            }
            corte.poner(aviso_texto.largo() + 1);
            donde.poner(a);
        }
        float baja = zona_y(4000);
        for (int i = 0; i + 1 < donde.n; i++) {
            if (donde[i + 1] < baja - 50 || donde[i] > baja + vt.h_ || corte[i + 1] - 1 <= corte[i]) continue;
            Txt u;
            u.poner(s + corte[i], corte[i + 1] - 1 - corte[i]);
            p_texto(caja(x, y0 + donde[i], w, donde[i + 1] - donde[i]), u, 13, C_TEXTO, P_LINEAS | P_ARRIBA);
        }
        y = y0 + donde[donde.n - 1];
    } else {
        parrafo(t(T_nombre), 24, C_TEXTO);
        parrafo(forma(t(T_version_n), static_cast<const wchar_t *>(a16(KV_VERSION))), 15, C_SUAVE);
        parrafo(t(T_licencia_texto), 15, C_TEXTO);
        parrafo(t(T_nombres_texto), 13, C_SUAVE);
        y += 8;
        float bw = medir(t(T_codigo_fuente), 15, true, 0).width + 32;
        p_boton(21, caja(x - 16, y, bw, 40), t(T_codigo_fuente), O_CODIGO);
        y += 44;
        parrafo(t(T_avisos), 13, C_SUAVE);
        y += 4;
        for (int i = 0; i < int(sizeof(AVISOS) / sizeof(*AVISOS)); i++) {
            Pieza &p = pieza(22 + unsigned(i), R_FILA, caja(x - 12, y, w + 24, 48));
            p.texto = p.nombre = AVISOS[i].nombre;
            p.tam = 16;
            p.margen = 12;
            p.radio = 16;
            p.orden = O_AVISO;
            p.dato = i + 1;
            y += 48;
        }
    }
    zona_cerrar();
    alto = y - y0 + 24;
}
