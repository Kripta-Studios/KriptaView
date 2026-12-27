/* SPDX-License-Identifier: AGPL-3.0-only */
/* El panel lateral (páginas, índice y marcadores) y las hojas del documento: ajustes, capas, adjuntos, propiedades, atajos. */
#include "aplicacion.h"

#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>

/* Elegir una entre varias, en una fila */
static void selector(unsigned id, float x, float y, float w, const Id *n, const int *iconos, int cuantos, int puesta, int orden) {
    Pieza &f = pieza(0, R_NADA, caja(x, y, w, 40));
    f.fondo = C_MAS_ALTA;
    f.radio = 20;
    float a = w / float(cuantos);
    for (int i = 0; i < cuantos; i++) {
        Pieza &p = pieza(id + unsigned(i), R_OPCION, caja(x + a * float(i) + 2, y + 2, a - 4, 36));
        p.nombre = t(n[i]);
        p.radio = 18;
        p.tam = 13;
        p.orden = orden;
        p.dato = i;
        p.marcas = P_CENTRO | P_MEDIO;
        p.margen = 6;
        if (i == puesta) {
            p.marcas |= P_PUESTA;
            p.fondo = C_ACENTO_SUAVE;
            p.color = C_SOBRE_ACENTO_SUAVE;
        }
        float sobra = a - medir(t(n[i]), 13, true, 0).width;
        if (sobra < 16) p.margen = 0;
        p.icono = iconos && sobra > 44 ? iconos[i] : I_NADA;
        p.texto = t(n[i]);
    }
}

/* ==================== Panel lateral ==================== */

static kv_entrada *indice;
static int n_indice = -1;      /* -1: sin leer */
static bool leyendo_indice, *plegada;
static Vec<int> filas;
static bool a_la_vista;

void panel_soltar() {
    if (n_indice >= 0) kv_indice_liberar(indice, n_indice);
    free(plegada);
    indice = nullptr;
    plegada = nullptr;
    n_indice = -1;
    filas.vaciar();
    a_la_vista = true;
}

void panel_a_la_vista() { a_la_vista = true; }

static bool con_hijos(int i) { return i + 1 < n_indice && indice[i + 1].nivel > indice[i].nivel; }

static void rehacer_filas() {
    filas.vaciar();
    for (int i = 0; i < n_indice; i++) {
        filas.poner(i);
        if (!plegada[i]) continue;
        int nivel = indice[i].nivel;
        while (i + 1 < n_indice && indice[i + 1].nivel > nivel) i++;
    }
}

static void leer_indice() {
    if (leyendo_indice || n_indice >= 0) return;
    leyendo_indice = true;
    struct R { kv_entrada *v; int n; } *r = new R();
    Doc *d = lec.doc;
    doc_tomar(d);
    fondo([d, r] { r->n = kv_doc_indice(d->d, &r->v); doc_dejar(d); }, [d, r] {
        leyendo_indice = false;
        if (d == lec.doc && n_indice < 0) {
            indice = r->v;
            n_indice = mayor(0, r->n);
            plegada = static_cast<bool *>(pedir(size_t(n_indice + 1)));
            for (int i = 0; i < n_indice; i++) plegada[i] = con_hijos(i) && !indice[i].abierta;
            rehacer_filas();
            a_la_vista = true;
        } else kv_indice_liberar(r->v, r->n);
        delete r;
        repintar();
    });
}

/* La entrada en la que se está: la última que empieza en esta página o antes */
static int entrada_actual() {
    int p = kv_vista_pagina(lec.vista), r = -1;
    for (int f : filas) if (indice[f].destino.pagina >= 0 && indice[f].destino.pagina <= p && (r < 0 || indice[f].destino.pagina >= indice[r].destino.pagina)) r = f;
    return r;
}

/* Que la fila elegida se vea, sin moverla si ya se ve */
static void asomar(unsigned zona, float y, float alto, float ventanilla, bool centrada) {
    float s = zona_y(zona);
    if (y >= s && y + alto <= s + ventanilla) return;
    zona_poner(zona, mayor(0.f, centrada ? y - (ventanilla - alto) / 2 : y < s ? y - 8 : y + alto - ventanilla + 8));
}

static void mini(const Pieza &p) {
    int pagina = int(p.dato);
    float w, h;
    kv_doc_tam(lec.doc->d, pagina, &w, &h);
    int giro = kv_vista_giro_actual(lec.vista);
    if (giro % 180) std::swap(w, h);
    float ancho = p.c.right - p.c.left - 16, alto = p.c.bottom - p.c.top - 36, z = menor(ancho / w, alto / h);
    D2D1_RECT_F r = caja(p.c.left + 8 + (ancho - w * z) / 2, p.c.top + 8 + (alto - h * z) / 2, w * z, h * z);
    kv_tema tema = kv_tema(ajustes.color_pagina);
    vt.d->FillRectangle(r, pincel(rgb(kv_tema_color(tema, 0xffffff))));
    if (lec.doc->teselas && lec.doc->graficos == perdida) {
        int tw, th;
        float real = (giro % 180 ? h : w) * z;
        Textura *x = static_cast<Textura *>(kv_teselas_miniatura_tema(lec.doc->teselas, pagina, mayor(16, int(real * vt.escala + 0.5f)), tema, &tw, &th));
        ID2D1Bitmap *b = x ? textura(x) : nullptr;
        if (b) {
            D2D1_MATRIX_3X2_F antes;
            vt.d->GetTransform(&antes);
            float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, a = real / 2, c = (giro % 180 ? w : h) * z / 2;
            vt.d->SetTransform(D2D1::Matrix3x2F::Rotation(float(giro)) * D2D1::Matrix3x2F::Translation(cx, cy) * *D2D1::Matrix3x2F::ReinterpretBaseType(&antes));
            vt.d->DrawBitmap(b, D2D1::RectF(-a, -c, a, c), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0, 0, float(tw), float(th)));
            vt.d->SetTransform(antes);
        }
    }
    bool es = p.marcas & P_PUESTA;
    vt.d->DrawRectangle(r, pincel(color(es ? C_ACENTO : C_CONTORNO)), es ? 3.f : 1.f);
}

static void paginas(D2D1_RECT_F c) {
    int col = 2, n = lec.doc->paginas, ahora = kv_vista_pagina(lec.vista);
    float a = (c.right - c.left - 24) / float(col), alto = 188, total = 12 + alto * float((n + col - 1) / col);
    if (a_la_vista) {
        a_la_vista = false;
        asomar(N_MINIS + 0xfffff, alto * float(ahora / col), alto, c.bottom - c.top, true);
    }
    float s = zona_abrir(N_MINIS + 0xfffff, c, total);
    int de = mayor(0, int(s / alto) - 1), hasta = menor((n + col - 1) / col, int((s + c.bottom - c.top) / alto) + 2);
    for (int i = de * col; i < hasta * col && i < n; i++) {
        Pieza &p = pieza(N_MINIS + unsigned(i), R_FILA, caja(c.left + 12 + a * float(i % col), c.top + alto * float(i / col), a, alto));
        p.orden = O_IR_PAGINA;
        p.dato = i;
        p.radio = 12;
        p.pinta = mini;
        Txt e = etiqueta(lec.doc, i);
        p.nombre = dura(forma(t(T_pagina_n), static_cast<const wchar_t *>(e)));
        if (i == ahora) {
            p.marcas = P_PUESTA;
            p.fondo = C_ACENTO_SUAVE;
        }
        p_texto(caja(p.c.left + 4, p.c.bottom - 26, a - 8, 20), dura(e), 12, i == ahora ? C_SOBRE_ACENTO_SUAVE : C_SUAVE, P_CENTRO);
    }
    zona_cerrar();
}

static void vacio(D2D1_RECT_F c, Id s) {
    p_texto(D2D1::RectF(c.left + 24, c.top + 24, c.right - 24, c.top + 124), t(s), 14, C_SUAVE, P_CENTRO | P_LINEAS | P_ARRIBA);
}

static void entradas(D2D1_RECT_F c) {
    leer_indice();
    if (n_indice < 0) return vacio(c, T_cargando);
    if (!n_indice) return vacio(c, T_sin_indice);
    const float alto = 40;
    int ahora = entrada_actual();
    if (a_la_vista) {
        a_la_vista = false;
        for (int i = 0; i < filas.n; i++) if (filas[i] == ahora) asomar(N_INDICE + 0xfffff, alto * float(i), alto, c.bottom - c.top, true);
    }
    float s = zona_abrir(N_INDICE + 0xfffff, c, alto * float(filas.n) + 16);
    int de = mayor(0, int(s / alto) - 3), hasta = menor(filas.n, int((s + c.bottom - c.top) / alto) + 4);
    for (int k = de; k < hasta; k++) {
        int i = filas[k];
        const kv_entrada &e = indice[i];
        float x = c.left + 8 + 14 * float(menor(e.nivel, 8)), y = c.top + alto * float(k);
        if (con_hijos(i)) {
            Pieza &q = p_icono(N_INDICE + 0x80000 + unsigned(i), x, y + 4, I_NADA, t(plegada[i] ? T_desplegar : T_plegar), O_PLEGAR, i, 32);
            q.valor = plegada[i] ? 0 : 90;
            q.pinta = [](const Pieza &z) { pinta_icono(I_expandir, z.c.left + 7, z.c.top + 7, 18, color(C_SUAVE), z.valor); };
        }
        Pieza &p = pieza(N_INDICE + unsigned(i), R_FILA, D2D1::RectF(x + 32, y, c.right - 8, y + alto));
        Txt titulo = a16(e.titulo);
        p.texto = p.nombre = titulo.vacio() ? L"—" : dura(titulo);
        p.tam = 14;
        p.radio = 10;
        p.margen = 8;
        p.orden = O_IR_ENTRADA;
        p.dato = i;
        if (e.destino.pagina < 0 && !e.uri) p.marcas |= P_APAGADA;
        if (i == ahora) {
            p.marcas |= P_PUESTA | P_MEDIO;
            p.fondo = C_ACENTO_SUAVE;
            p.color = C_SOBRE_ACENTO_SUAVE;
        }
    }
    zona_cerrar();
}

static void marcadores(D2D1_RECT_F c) {
    const Reciente &r = lec.ficha;
    if (!r.n_marcas) return vacio(c, T_sin_marcadores);
    zona_abrir(N_MARCAS + 0xfffff, c, 48 * float(r.n_marcas) + 16);
    for (int i = 0; i < r.n_marcas; i++) {
        float y = c.top + 48 * float(i);
        if (r.marcas[i] >= lec.doc->paginas) continue;
        Pieza &p = pieza(N_MARCAS + unsigned(i) * 2, R_FILA, D2D1::RectF(c.left + 8, y, c.right - 56, y + 44));
        p.texto = p.nombre = dura(forma(t(T_pagina_n), static_cast<const wchar_t *>(etiqueta(lec.doc, r.marcas[i]))));
        p.icono = I_marcado;
        p.tam = 15;
        p.radio = 10;
        p.margen = 10;
        p.orden = O_IR_PAGINA;
        p.dato = r.marcas[i];
        p_icono(N_MARCAS + unsigned(i) * 2 + 1, c.right - 52, y + 2, I_quitar, t(T_desmarcar), O_QUITAR_MARCADOR, r.marcas[i]);
    }
    zona_cerrar();
}

void panel_montar(D2D1_RECT_F c) {
    Pieza &f = pieza(0, R_NADA, c);
    f.fondo = C_SUPERFICIE;
    f.marcas = P_COGIBLE | (vt.w < 760 ? P_SOMBRA : 0);
    Pieza &r = pieza(0, R_NADA, D2D1::RectF(c.right - 1, c.top, c.right, c.bottom));
    r.fondo = C_CONTORNO;
    static const Id N[] = {T_paginas, T_indice, T_marcadores};
    selector(N_PANEL + 1, c.left + 12, c.top + 10, c.right - c.left - 25, N, nullptr, 3, ajustes.pestana, O_PESTANA);
    D2D1_RECT_F q = D2D1::RectF(c.left, c.top + 60, c.right - 1, c.bottom);
    if (ajustes.pestana == 1) entradas(q);
    else if (ajustes.pestana == 2) marcadores(q);
    else paginas(q);
}

static void ido() { /* en una ventana estrecha el panel tapa el documento */
    if (vt.w < 760) ajustes.panel = 0;
}

bool panel_orden(int orden, intptr_t dato) {
    if (orden == O_PANEL) {
        ajustes.panel = !ajustes.panel;
        a_la_vista = true;
        if (!ajustes.panel && vt.foco >= N_MINIS) enfocar(N_DOC);
    } else if (orden == O_PESTANA) {
        ajustes.pestana = int(dato);
        a_la_vista = true;
    } else if (orden == O_PLEGAR) {
        if (dato < 0 || dato >= n_indice) return true;
        plegada[dato] = !plegada[dato];
        rehacer_filas();
        return true;
    } else if (orden == O_IR_ENTRADA) {
        if (dato < 0 || dato >= n_indice) return true;
        const kv_entrada &e = indice[dato];
        if (e.uri) enlace_preguntar(e.uri);
        else {
            ido();
            vista_ir(e.destino);
        }
        return true;
    } else {
        if (orden == O_IR_PAGINA) ido();
        return false;
    }
    ajustes_escribir();
    return true;
}

/* ==================== Ajustes de lectura ==================== */

enum { TONO = N_HOJA + 61, SATURACION, BRILLO };
static float hsv[3];

static uint32_t a_rgb(const float *h) {
    float k = fmodf(h[0], 360) / 60, c = h[2] * h[1], x = c * (1 - fabsf(fmodf(k, 2) - 1)), m = h[2] - c, r = 0, g = 0, b = 0;
    if (k < 1) r = c, g = x;
    else if (k < 2) r = x, g = c;
    else if (k < 3) g = c, b = x;
    else if (k < 4) g = x, b = c;
    else if (k < 5) r = x, b = c;
    else r = c, b = x;
    return uint32_t((r + m) * 255 + 0.5f) << 16 | uint32_t((g + m) * 255 + 0.5f) << 8 | uint32_t((b + m) * 255 + 0.5f);
}

static void a_hsv(uint32_t c, float *h) {
    float r = float(c >> 16 & 255) / 255, g = float(c >> 8 & 255) / 255, b = float(c & 255) / 255, M = mayor(r, mayor(g, b)), m = menor(r, menor(g, b)), d = M - m;
    h[2] = M;
    h[1] = M > 0 ? d / M : 0;
    if (d <= 0) return; /* un gris no dice su tono: se queda el que había */
    h[0] = 60 * (M == r ? fmodf((g - b) / d + 6, 6) : M == g ? (b - r) / d + 2 : (r - g) / d + 4);
}

static float deslizador(unsigned id, float x, float y, float w, Id nombre, float v, float tope) {
    p_texto(caja(x, y, 96, 40), t(nombre), 14, C_TEXTO);
    Pieza &p = pieza(id, R_DESLIZADOR, caja(x + 96, y, w - 96, 40));
    p.nombre = t(nombre);
    p.valor = v;
    p.tope = tope;
    p.pinta = [](const Pieza &q) {
        float a = q.c.left + 10, b = q.c.right - 10, cy = (q.c.top + q.c.bottom) / 2;
        D2D1_GRADIENT_STOP s[7];
        for (int i = 0; i < 7; i++) {
            float k = float(i) / 6, c[3] = {hsv[0], hsv[1], hsv[2]};
            if (q.id == TONO) c[0] = 359.9f * k, c[1] = mayor(c[1], 0.5f), c[2] = mayor(c[2], 0.7f);
            else c[q.id - TONO] = k;
            s[i] = {k, rgb(a_rgb(c))};
        }
        Com<ID2D1GradientStopCollection> g;
        Com<ID2D1LinearGradientBrush> z;
        if (SUCCEEDED(vt.d->CreateGradientStopCollection(s, 7, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, g.sale())) &&
            SUCCEEDED(vt.d->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(a, 0), D2D1::Point2F(b, 0)), g, z.sale())))
            vt.d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(a - 6, cy - 6, b + 6, cy + 6), 6, 6), z);
        D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(a + (b - a) * q.valor / q.tope, cy), 10, 10);
        vt.d->FillEllipse(e, pincel(rgb(a_rgb(hsv))));
        vt.d->DrawEllipse(e, pincel(color(C_SUPERFICIE)), 4);
        vt.d->DrawEllipse(e, pincel(color(C_SUAVE)), 1.5f);
    };
    return y + 40;
}

static float interruptor(unsigned id, float x, float y, float w, Id nombre, bool si, int orden) {
    Pieza &p = pieza(id, R_INTERRUPTOR, caja(x - 8, y, w + 16, 48));
    p.texto = p.nombre = t(nombre);
    p.tam = 15;
    p.radio = 12;
    p.margen = 8;
    p.orden = orden;
    p.marcas = si ? P_PUESTA : 0;
    p.pinta = [](const Pieza &q) {
        bool e = q.marcas & P_PUESTA;
        D2D1_RECT_F r = caja(q.c.right - 60, (q.c.top + q.c.bottom) / 2 - 14, 48, 28);
        vt.d->FillRoundedRectangle(D2D1::RoundedRect(r, 14, 14), pincel(color(e ? C_ACENTO : C_MAS_ALTA)));
        if (!e) vt.d->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left + 1, r.top + 1, r.right - 1, r.bottom - 1), 13, 13), pincel(color(C_SUAVE)), 2);
        vt.d->FillEllipse(D2D1::Ellipse(D2D1::Point2F(e ? r.right - 14 : r.left + 14, r.top + 14), e ? 10.f : 7.f, e ? 10.f : 7.f), pincel(color(e ? C_SOBRE_ACENTO : C_SUAVE)));
    };
    return y + 48;
}

static float rotulo(float x, float y, float w, Id s) {
    Pieza &p = p_texto(caja(x, y, w, 24), t(s), 13, C_SUAVE, P_MEDIO);
    p.rol = R_TITULO;
    return y + 28;
}

static float montar_ajustes(float x, float y0, float w) {
    if (!lec.doc) return 60;
    float m = 24, y = y0 + 4, a = w - 2 * m;
    x += m;
    y = rotulo(x, y, a, T_color_pagina);
    static const Id C[] = {T_color_original, T_color_sepia, T_color_gris, T_color_invertido, T_color_otro};
    int c = ajustes.color_pagina;
    selector(N_HOJA + 30, x, y, a, C, nullptr, 5, c > KV_INVERTIR ? 4 : c, O_COLOR);
    y += 52;
    if (c > KV_INVERTIR) {
        kv_tema k = kv_tema(c);
        Pieza &q = pieza(0, R_TEXTO, caja(x, y, a, 48));
        q.texto = q.nombre = t(T_color_muestra);
        q.tam = 16;
        q.marcas = P_CENTRO;
        q.radio = 12;
        q.pinta = [](const Pieza &z) {
            kv_tema v = kv_tema(ajustes.color_pagina);
            D2D1_ROUNDED_RECT r = D2D1::RoundedRect(z.c, 12, 12);
            vt.d->FillRoundedRectangle(r, pincel(rgb(kv_tema_color(v, 0xffffff))));
            vt.d->DrawRoundedRectangle(r, pincel(color(C_CONTORNO)), 1);
            pinta_texto(z.texto, -1, z.c, 16, rgb(kv_tema_color(v, 0)), P_CENTRO);
        };
        (void)k;
        y += 56;
        y = deslizador(TONO, x, y, a, T_color_tono, hsv[0], 360);
        y = deslizador(SATURACION, x, y, a, T_color_saturacion, hsv[1] * 100, 100);
        y = deslizador(BRILLO, x, y, a, T_color_brillo, hsv[2] * 100, 100);
        y += 8;
    }
    y = rotulo(x, y + 4, a, T_aspecto);
    static const Id A[] = {T_aspecto_sistema, T_aspecto_claro, T_aspecto_oscuro};
    selector(N_HOJA + 40, x, y, a, A, nullptr, 3, ajustes.aspecto, O_PONER_ASPECTO);
    y += 52;
    y = rotulo(x, y + 4, a, T_modo);
    static const Id D[] = {T_continua, T_una_pagina, T_doble};
    static const int DI[] = {I_continua, I_pagina, I_doble};
    selector(N_HOJA + 45, x, y, a, D, DI, 3, lec.ficha.modo >= 0 ? lec.ficha.modo : ajustes.modo, O_DISPOSICION);
    y += 48;
    y = interruptor(N_HOJA + 50, x, y, a, T_doble_girar, ajustes.doble_ancha, O_DOBLE_ANCHA);
    y = interruptor(N_HOJA + 51, x, y, a, T_portada, ajustes.portada, O_PORTADA);
    Pieza &g = pieza(N_HOJA + 52, R_BOTON, caja(x - 8, y, a + 16, 48));
    g.texto = g.nombre = t(T_girar);
    g.icono = I_girar;
    g.tam = 15;
    g.radio = 12;
    g.margen = 8;
    g.orden = O_GIRAR;
    y += 48;
    return y - y0 + 12;
}

void hoja_ajustes() {
    a_hsv(uint32_t(ajustes.color_propio), hsv);
    hoja_abrir(T_vista, montar_ajustes, 480);
}

static void poner_propio() {
    ajustes.color_propio = int(a_rgb(hsv));
    ajustes.color_pagina = kv_tema_fondo_propio(uint32_t(ajustes.color_propio));
}

/* ==================== Capas ==================== */

static kv_capa *capas;
static int n_capas;

static float montar_capas(float x, float y0, float w) {
    if (!lec.doc) return 60;
    float y = y0 + 4;
    Pieza &q = p_texto(caja(x + 24, y, w - 48, 28), t(T_capas), 18, C_TEXTO, P_MEDIO);
    q.rol = R_TITULO;
    y += 40;
    bool distintas = false;
    for (int i = 0; i < n_capas; i++) {
        const kv_capa &c = capas[i];
        float s = 16 * float(menor(c.nivel, 10));
        Txt n = a16(c.nombre);
        const wchar_t *nombre = n.vacio() ? t(T_capa_sin_nombre) : dura(n);
        distintas |= c.id != 0;
        if (!c.id) {
            p_texto(caja(x + 24 + s, y, w - 48 - s, 40), nombre, 14, C_SUAVE, P_MEDIO);
            y += 40;
            continue;
        }
        Pieza &p = pieza(N_FILAS + unsigned(i), R_CASILLA, caja(x + 16 + s, y, w - 32 - s, 44));
        p.texto = p.nombre = nombre;
        p.tam = 15;
        p.radio = 10;
        p.margen = 44;
        p.orden = O_CAPA;
        p.dato = i;
        p.marcas = (c.encendida ? P_PUESTA : 0) | (c.bloqueada ? P_APAGADA : 0);
        p.pinta = [](const Pieza &z) {
            D2D1_RECT_F r = caja(z.c.left + 12, (z.c.top + z.c.bottom) / 2 - 10, 20, 20);
            float al = z.marcas & P_APAGADA ? 0.4f : 1;
            if (z.marcas & P_PUESTA) {
                vt.d->FillRoundedRectangle(D2D1::RoundedRect(r, 4, 4), pincel(color(C_ACENTO, al)));
                pinta_icono(I_hecho, r.left + 2, r.top + 2, 16, color(C_SOBRE_ACENTO));
            } else vt.d->DrawRoundedRectangle(D2D1::RoundedRect(r, 4, 4), pincel(color(C_SUAVE, al)), 2);
        };
        y += 44;
    }
    if (distintas) {
        const wchar_t *s = t(T_capas_reponer);
        float a = medir(s, 15, true, 0).width + 40;
        p_boton(N_HOJA + 70, caja(x + w - 24 - a, y + 8, a, 44), s, O_CAPAS_REPONER);
        y += 52;
    }
    return y - y0 + 12;
}

static void leer_capas() {
    kv_capas_liberar(capas, n_capas);
    capas = nullptr;
    n_capas = mayor(0, kv_doc_capas(lec.doc->d, &capas));
}

void hoja_capas() {
    leer_capas();
    hoja_abrir(T_capas, montar_capas, 480);
}

/* ==================== Adjuntos ==================== */

static float montar_adjuntos(float x, float y0, float w) {
    if (!lec.doc) return 60;
    float y = y0 + 4;
    Pieza &q = p_texto(caja(x + 24, y, w - 48, 28), t(T_adjuntos), 18, C_TEXTO, P_MEDIO);
    q.rol = R_TITULO;
    p_texto(caja(x + 24, y + 28, w - 48, 22), t(T_adjuntos_guardar), 13, C_SUAVE);
    y += 60;
    for (int i = 0; i < lec.doc->n_adjuntos; i++) {
        const kv_adjunto &a = lec.doc->adjuntos[i];
        Txt n = a16(a.nombre), d = a.descripcion ? a16(a.descripcion) : Txt(), t2 = a.tam >= 0 ? tam_dicho(a.tam) : Txt();
        if (!d.vacio() && !t2.vacio()) d = forma(L"%ls · %ls", static_cast<const wchar_t *>(d), static_cast<const wchar_t *>(t2));
        else if (d.vacio()) d = t2;
        Pieza &p = pieza(N_FILAS + unsigned(i), R_FILA, caja(x + 16, y, w - 32, d.vacio() ? 44 : 56));
        p.nombre = dura(n);
        p.radio = 10;
        p.orden = O_ADJUNTO;
        p.dato = i;
        p_texto(caja(x + 24, y + (d.vacio() ? 0 : 6), w - 48, d.vacio() ? 44 : 22), dura(n), 15, C_TEXTO, P_CORTE_MEDIO);
        if (!d.vacio()) p_texto(caja(x + 24, y + 29, w - 48, 20), dura(d), 13, C_SUAVE);
        y += d.vacio() ? 44 : 56;
    }
    return y - y0 + 12;
}

void hoja_adjuntos() { hoja_abrir(T_adjuntos, montar_adjuntos, 480); }

/* Viene de dentro de un documento que puede ser de cualquiera: Windows avisará antes de abrir un programa */
static void de_internet(const wchar_t *ruta) {
    HANDLE h = CreateFileW(ruta_larga(forma(L"%ls:Zone.Identifier", ruta)), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    static const char S[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
    DWORD n;
    WriteFile(h, S, sizeof(S) - 1, &n, nullptr);
    CloseHandle(h);
}

/* Se escribe aparte: si algo falla, lo que hubiera en ese sitio sigue igual */
void adjunto_guardar(int id, const wchar_t *nombre) {
    Txt ruta;
    if (!elegir_sitio(nombre, false, carpeta_de(lec.ruta), &ruta)) return;
    struct R { Txt ruta; kv_err e; bool enorme; } *r = new R();
    r->ruta = ruta;
    Doc *d = lec.doc;
    doc_tomar(d);
    fondo([d, r, id] {
        const int64_t TOPE = int64_t(1) << 30;
        Txt tmp = ruta_larga(forma(L"%ls.%08lx.tmp", static_cast<const wchar_t *>(r->ruta), GetCurrentProcessId() ^ GetTickCount()));
        int fd = -1;
        int64_t n = 0;
        r->e = KV_E_FICHERO;
        if (!_wsopen_s(&fd, tmp, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT, _SH_DENYNO, _S_IREAD | _S_IWRITE)) {
            r->e = kv_doc_adjunto_guardar(d->d, id, fd, TOPE, &n);
            r->enorme = r->e == KV_E_ARGUMENTO && n >= TOPE;
            if (r->e == KV_OK && _commit(fd)) r->e = KV_E_FICHERO;
            if (_close(fd) && r->e == KV_OK) r->e = KV_E_FICHERO;
            if (r->e == KV_OK) {
                de_internet(tmp);
                if (!MoveFileExW(tmp, ruta_larga(r->ruta), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) r->e = KV_E_FICHERO;
            }
            if (r->e != KV_OK) DeleteFileW(tmp);
        }
        doc_dejar(d);
    }, [r] {
        avisar(t(r->e == KV_OK ? T_adjunto_guardado : r->enorme ? T_adjunto_enorme : r->e == KV_E_CAMBIADO ? T_cambiado_texto
                 : r->e == KV_E_FICHERO ? T_adjunto_no : T_adjunto_mal), r->e != KV_OK);
        delete r;
    }, SAL_ESPERA);
}

/* ==================== Propiedades ==================== */

struct Dato { Id id; Txt s; };
static Vec<Dato> datos;

static float montar_propiedades(float x, float y0, float w) {
    float y = y0 + 4, a = w - 48;
    Pieza &q = p_texto(caja(x + 24, y, a, 28), t(T_propiedades), 18, C_TEXTO, P_MEDIO);
    q.rol = R_TITULO;
    y += 40;
    for (int i = 0; i < datos.n; i++) {
        float h = medir(datos[i].s, 15, false, a).height;
        Pieza &p = pieza(N_FILAS + unsigned(i), R_FILA, caja(x + 16, y, w - 32, h + 28));
        p.nombre = dura(forma(L"%ls: %ls", t(datos[i].id), static_cast<const wchar_t *>(datos[i].s)));
        p.radio = 10;
        p.orden = O_COPIAR_ENLACE; /* pulsarlo lo copia */
        p.dato = reinterpret_cast<intptr_t>(static_cast<const wchar_t *>(datos[i].s));
        p_texto(caja(x + 24, y + 4, a, 18), t(datos[i].id), 12, C_SUAVE, P_MEDIO);
        p_texto(caja(x + 24, y + 22, a, h), datos[i].s, 15, C_TEXTO, P_LINEAS | P_ARRIBA);
        y += h + 30;
    }
    return y - y0 + 12;
}

Txt fecha_dicha(const wchar_t *iso) {
    SYSTEMTIME s = {};
    int a, m, d, h = 0, k = 0, n = swscanf(iso, L"%4d-%2d-%2dT%2d:%2d", &a, &m, &d, &h, &k);
    wchar_t f[80], u[40];
    if (n < 3) return Txt(iso);
    s.wYear = WORD(a);
    s.wMonth = WORD(m);
    s.wDay = WORD(d);
    s.wHour = WORD(h);
    s.wMinute = WORD(k);
    if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &s, nullptr, f, 80, nullptr)) return Txt(iso);
    if (n < 5 || !GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &s, nullptr, u, 40)) return Txt(f);
    return forma(L"%ls, %ls", f, u);
}

void hoja_propiedades() {
    static const struct { Id id; const char *clave; bool fecha; } M[] = {
        {T_p_titulo, "Title", false}, {T_p_autor, "Author", false}, {T_p_asunto, "Subject", false}, {T_p_claves, "Keywords", false},
        {T_p_creador, "Creator", false}, {T_p_productor, "Producer", false}, {T_p_creado, "CreationDate", true},
        {T_p_modificado, "ModDate", true}, {T_p_version, "Version", false}};
    struct R { char *v[9]; } *r = new R();
    Doc *d = lec.doc;
    int pagina = kv_vista_pagina(lec.vista);
    doc_tomar(d);
    fondo([d, r] {
        for (int i = 0; i < 9; i++) r->v[i] = kv_doc_meta(d->d, M[i].clave);
        doc_dejar(d);
    }, [d, r, pagina] {
        if (d == lec.doc) {
            for (Dato &x : datos) x.s = L"";
            datos.vaciar();
            auto pon = [](Id id, const Txt &s) {
                if (s.vacio()) return;
                Dato &x = datos.mas();
                x.id = id;
                x.s = s;
            };
            pon(T_p_fichero, lec.nombre);
            pon(T_p_carpeta, carpeta_de(lec.ruta));
            pon(T_p_tamano, tam_dicho(lec.tam));
            pon(T_p_paginas, forma(L"%d", d->paginas));
            float w, h;
            kv_doc_tam(d->d, pagina, &w, &h);
            wchar_t a[40], b[40], x[40];
            auto mm = [&x](float v, wchar_t *s) {
                NUMBERFMTW f = {1, 1, 0, const_cast<wchar_t *>(en_ingles ? L"." : L","), const_cast<wchar_t *>(L""), 1};
                _snwprintf(x, 40, L"%.1f", double(v) * 25.4 / 72);
                if (!GetNumberFormatEx(LOCALE_NAME_USER_DEFAULT, 0, x, &f, s, 40)) wcscpy(s, x);
            };
            mm(w, a);
            mm(h, b);
            pon(T_p_medidas, forma(t(T_medidas), a, b));
            for (int i = 0; i < 9; i++) {
                if (!r->v[i]) continue;
                Txt s = recortado(a16(r->v[i]));
                pon(M[i].id, M[i].fecha ? fecha_dicha(s) : s);
            }
            hoja_abrir(T_propiedades, montar_propiedades, 520);
        }
        for (char *s : r->v) free(s);
        delete r;
    });
}

/* ==================== Atajos ==================== */

static float montar_atajos(float x, float y0, float w) {
    struct A { Id id; const wchar_t *es, *en; };
    static const A V[] = {
        {T_grupo_mover, nullptr, nullptr},
        {T_t_pagina_sig, L"→   N   Ctrl+Av Pág", L"→   N   Ctrl+PgDn"}, {T_t_pagina_ant, L"←   P   Ctrl+Re Pág", L"←   P   Ctrl+PgUp"},
        {T_t_inicio, L"Inicio   G G", L"Home   G G"}, {T_t_fin, L"Fin   Mayús+G", L"End   Shift+G"},
        {T_ir_a_pagina, L"Ctrl+Alt+G", L"Ctrl+Alt+G"}, {T_t_atras, L"Alt+←", L"Alt+←"}, {T_t_adelante, L"Alt+→", L"Alt+→"},
        {T_grupo_ver, nullptr, nullptr},
        {T_t_acercar, L"Ctrl++", L"Ctrl++"}, {T_t_alejar, L"Ctrl+−", L"Ctrl+−"}, {T_tam_real, L"Ctrl+0", L"Ctrl+0"},
        {T_t_ajustar, L"Ctrl+9", L"Ctrl+9"}, {T_ajustar_pagina, L"Ctrl+8", L"Ctrl+8"}, {T_girar, L"R   Mayús+R", L"R   Shift+R"},
        {T_t_continuo, L"C", L"C"}, {T_t_doble, L"D", L"D"}, {T_portada, L"Mayús+D", L"Shift+D"}, {T_color_pagina, L"I", L"I"},
        {T_panel, L"F4", L"F4"}, {T_pantalla_completa, L"F11", L"F11"}, {T_presentacion, L"F5", L"F5"},
        {T_grupo_documento, nullptr, nullptr},
        {T_abrir, L"Ctrl+O", L"Ctrl+O"}, {T_guardar, L"Ctrl+S", L"Ctrl+S"}, {T_guardar_copia, L"Ctrl+Mayús+S", L"Ctrl+Shift+S"},
        {T_buscar, L"Ctrl+F   /", L"Ctrl+F   /"}, {T_t_siguiente, L"F3   Mayús+F3", L"F3   Shift+F3"}, {T_copiar, L"Ctrl+C", L"Ctrl+C"},
        {T_seleccionar_doc, L"Ctrl+A", L"Ctrl+A"}, {T_seleccionar_todo, L"Ctrl+Mayús+A", L"Ctrl+Shift+A"}, {T_imprimir, L"Ctrl+P", L"Ctrl+P"},
        {T_propiedades, L"Ctrl+I", L"Ctrl+I"}, {T_t_marcador, L"Ctrl+D", L"Ctrl+D"}, {T_firmas, L"F12", L"F12"},
        {T_ventana_cerrar, L"Ctrl+W", L"Ctrl+W"},
        {T_grupo_anotar, nullptr, nullptr},
        {T_resaltar, L"Ctrl+Mayús+H", L"Ctrl+Shift+H"}, {T_subrayar, L"Ctrl+U", L"Ctrl+U"}, {T_tachar, L"Ctrl+Mayús+X", L"Ctrl+Shift+X"},
        {T_t_comentar, L"Ctrl+Mayús+M", L"Ctrl+Shift+M"}, {T_dibujar, L"Ctrl+Mayús+P", L"Ctrl+Shift+P"},
        {T_deshacer, L"Ctrl+Z", L"Ctrl+Z"}, {T_rehacer, L"Ctrl+Y", L"Ctrl+Y"}};
    float y = y0 + 4;
    Pieza &q = p_texto(caja(x + 24, y, w - 48, 28), t(T_atajos), 18, C_TEXTO, P_MEDIO);
    q.rol = R_TITULO;
    y += 36;
    for (const A &a : V) {
        if (!a.es) {
            y = rotulo(x + 24, y + 12, w - 48, a.id);
            continue;
        }
        const wchar_t *k = en_ingles ? a.en : a.es;
        float wk = medir(k, 14, true, 0).width + 4;
        p_texto(caja(x + 24, y, w - 60 - wk, 32), t(a.id), 15, C_TEXTO);
        p_texto(caja(x + w - 24 - wk, y, wk, 32), k, 14, C_SUAVE, P_DERECHA | P_MEDIO);
        y += 32;
    }
    return y - y0 + 16;
}

void hoja_atajos() { hoja_abrir(T_atajos, montar_atajos, 520); }

/* ==================== Órdenes ==================== */

bool hoja_orden(int orden, intptr_t dato) {
    switch (orden) {
    case O_COLOR:
        if (dato >> 32) { /* un deslizador */
            unsigned id = unsigned(dato >> 32);
            float v = float((dato & 0xffffffff) >> 1) / 1000;
            if (id < TONO || id > BRILLO) return true;
            hsv[id - TONO] = id == TONO ? menor(v, 359.9f) : v / 100;
            poner_propio();
            if (dato & 1) ajustes_escribir();
        } else {
            if (dato == 4) {
                a_hsv(uint32_t(ajustes.color_propio), hsv);
                poner_propio();
            } else ajustes.color_pagina = int(dato);
            ajustes_escribir();
        }
        return true;
    case O_CAPAS: hoja_capas(); return true;
    case O_CAPA:
        if (dato < 0 || dato >= n_capas) return true;
        kv_doc_capa_poner(lec.doc->d, capas[dato].id, !capas[dato].encendida);
        leer_capas();
        lector_cambian_las_capas();
        return true;
    case O_CAPAS_REPONER:
        kv_doc_capas_reponer(lec.doc->d);
        leer_capas();
        lector_cambian_las_capas();
        return true;
    case O_ADJUNTOS: hoja_adjuntos(); return true;
    case O_PROPIEDADES: hoja_propiedades(); return true;
    case O_FIRMAS: hoja_firmas(); return true;
    case O_FIRMA_VER: firma_ver(int(dato)); return true;
    default: return false;
    }
}
