/* SPDX-License-Identifier: AGPL-3.0-only */
/* Buscar en el documento. */
#include "aplicacion.h"

static bool abierta;
static unsigned opciones;
static kv_busqueda *b;
static Doc *de;
static kv_hallazgo ahora;
static bool hay_ahora;
static int numero, total;
static bool terminada, sin_ir;

bool busqueda_abierta() { return abierta; }

/* Cerrarla espera a su hilo: aparte */
static void cortar() {
    if (!b) return;
    kv_busqueda *vieja = b;
    Doc *d = de;
    b = nullptr;
    de = nullptr;
    fondo([vieja, d] {
        kv_busqueda_cerrar(vieja);
        doc_dejar(d);
    }, [] {});
}

static void ir_a(const kv_hallazgo &h) {
    ahora = h;
    hay_ahora = true;
    sin_ir = false;
    struct C { kv_rect c; bool bien; } *c = new C();
    Doc *d = de;
    doc_tomar(d);
    fondo([d, h, c] {
        const kv_texto *x = kv_doc_texto(d->d, h.pagina);
        kv_cuad q[16];
        int n = x ? menor(kv_texto_cajas(x, h.desde, h.hasta, q, 16), 16) : 0;
        c->c = {1e9f, 1e9f, -1e9f, -1e9f};
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < 4; k++) c->c = {menor(c->c.x0, q[i].x[k]), menor(c->c.y0, q[i].y[k]), mayor(c->c.x1, q[i].x[k]), mayor(c->c.y1, q[i].y[k])};
        }
        c->bien = n > 0;
        if (x) kv_texto_soltar(x);
        doc_dejar(d);
    }, [h, c] {
        if (hay_ahora && !memcmp(&ahora, &h, sizeof(h))) {
            if (c->bien) vista_mostrar(h.pagina, c->c);
            else vista_ir_pagina(h.pagina, false);
        }
        delete c;
        repintar();
    });
}

static const wchar_t *nada() { return t(kv_busqueda_sin_leer(b) ? T_busqueda_incompleta : T_sin_resultados); }

/* Ha llegado algo nuevo */
static void mirar() {
    if (!b) return;
    int vistas;
    bool antes = terminada;
    kv_busqueda_estado(b, &total, &vistas, &terminada);
    if (sin_ir) {
        kv_hallazgo h;
        kv_cerca c = kv_busqueda_cercano(b, kv_vista_pagina(lec.vista), 0, 0, &h, &numero, &total);
        if (c == KV_CERCA_SEGURO || (c == KV_CERCA_SIN_SABER && terminada && h.pagina >= 0)) ir_a(h);
    } else if (hay_ahora) {
        kv_hallazgo h;
        kv_busqueda_cercano(b, ahora.pagina, ahora.desde, 0, &h, &numero, &total);
    }
    if (terminada && !antes && (!total || kv_busqueda_sin_leer(b))) anunciar(nada());
    repintar();
}

static void empezar(bool ir) {
    cortar();
    hay_ahora = hay_ahora && !ir;
    numero = total = 0;
    terminada = false;
    Campo &c = campo(N_CAMPO_BUSCAR);
    if (c.s.vacio() || !lec.doc) {
        hay_ahora = false;
        repintar();
        return;
    }
    char *s = a8(c.s);
    de = lec.doc;
    doc_tomar(de);
    sin_ir = ir;
    b = kv_busqueda_nueva(de->d, s, opciones, kv_vista_pagina(lec.vista), [](void *) { PostMessageW(vt.h, WM_PINTA, 1, 0); }, nullptr);
    if (!b) {
        doc_dejar(de);
        de = nullptr;
    }
    free(s);
    mirar(); /* si no ha podido empezar, ya ha acabado y no avisa */
    repintar();
}

void busqueda_abrir(const wchar_t *s) {
    if (!lec.doc || lec.presenta) return;
    campo_acabar();
    abierta = true;
    Campo &c = campo(N_CAMPO_BUSCAR);
    c.pista = T_buscar_en;
    c.al_cambiar = [](Campo &) { SetTimer(vt.h, 9, 180, nullptr); }; /* a cada letra, no: al parar un momento */
    c.al_intro = [](Campo &, bool mayus) { busqueda_paso(mayus ? -1 : 1); };
    if (s && *s) {
        Txt q(s);
        for (int i = 0; i < q.largo(); i++) if (q.s[i] == L'\n' || q.s[i] == L'\r') q.s[i] = L' ';
        campo_poner(N_CAMPO_BUSCAR, recortado(q), true);
        empezar(true);
    } else {
        campo_poner(N_CAMPO_BUSCAR, c.s, true);
        if (!c.s.vacio() && !b) empezar(true);
    }
    vt.foco = N_CAMPO_BUSCAR;
    accesible_foco();
    repintar();
}

void busqueda_cerrar() {
    if (!abierta) return;
    abierta = false;
    hay_ahora = false;
    cortar();
    KillTimer(vt.h, 9);
    if (vt.foco == N_CAMPO_BUSCAR || (vt.foco >= N_BARRA + 70 && vt.foco < N_BARRA + 80)) enfocar(N_DOC);
    repintar();
}

void busqueda_otra_vez() { if (abierta) empezar(false); }

/* Mensajes de la ventana: `que` 1, hay hallazgos; 2, se ha parado de escribir */
void busqueda_aviso(int que) {
    if (!abierta) return;
    if (que == 1) mirar();
    if (que == 2) {
        KillTimer(vt.h, 9);
        empezar(true);
    }
}

void busqueda_paso(int sentido) {
    if (!lec.doc) return;
    if (!abierta) {
        busqueda_abrir(nullptr);
        return;
    }
    if (!b) return;
    if (terminada && !total && kv_busqueda_sin_leer(b)) { /* puede que ahora sí haya memoria */
        empezar(true);
        return;
    }
    kv_hallazgo h;
    int p = hay_ahora ? ahora.pagina : kv_vista_pagina(lec.vista), i = hay_ahora ? ahora.desde + (sentido > 0) : 0;
    kv_cerca c = kv_busqueda_cercano(b, p, i, sentido > 0 ? 0 : -1, &h, &numero, &total);
    if (c != KV_CERCA_NO_HAY && h.pagina >= 0) ir_a(h);
    repintar();
}

void busqueda_opcion(int cual) {
    opciones ^= unsigned(cual);
    empezar(true);
}

void busqueda_menu(float x, float y) {
    Menu &m = menu_nuevo();
    m.poner(T_mayusculas, O_BUSCAR_OPCION, KV_BUSCAR_MAYUSCULAS).puesta = opciones & KV_BUSCAR_MAYUSCULAS;
    m.poner(T_acentos, O_BUSCAR_OPCION, KV_BUSCAR_ACENTOS).puesta = opciones & KV_BUSCAR_ACENTOS;
    m.poner(T_palabra, O_BUSCAR_OPCION, KV_BUSCAR_PALABRA).puesta = opciones & KV_BUSCAR_PALABRA;
    menu_abrir(x, y, true);
}

void busqueda_montar(float x, float y, float w) {
    Pieza &f = pieza(0, R_NADA, caja(x, y, w, 52));
    f.fondo = C_ALTA;
    f.marcas = P_COGIBLE;
    float r = x + w - 8;
    p_icono(N_BARRA + 75, r -= 40, y + 6, I_cerrar, t(T_cerrar), O_BUSCAR_CERRAR);
    Pieza &o = p_icono(N_BARRA + 74, r -= 40, y + 6, I_mas, t(T_mas), O_BUSCAR_OPCIONES);
    if (opciones) o.color = C_ACENTO;
    Pieza &s = p_icono(N_BARRA + 73, r -= 40, y + 6, I_bajar, t(T_siguiente), O_BUSCAR_SIG);
    Pieza &a = p_icono(N_BARRA + 72, r -= 40, y + 6, I_subir, t(T_anterior), O_BUSCAR_ANT);
    if (!total) {
        s.marcas |= P_APAGADA;
        a.marcas |= P_APAGADA;
    }
    Txt c;
    if (b) {
        if (terminada && !total) c = nada();
        else if (hay_ahora) c = forma(t(T_cuenta), numero + 1, total);
        else if (!terminada) c = forma(t(T_cuenta_buscando), total);
        else c = forma(t(total == 1 ? T_n_resultados_1 : T_n_resultados), total);
        if (terminada && total && kv_busqueda_sin_leer(b)) c = forma(L"%ls+", static_cast<const wchar_t *>(c));
    }
    float wc = c.vacio() ? 0 : medir(c, 13, false, 0).width + 20;
    if (wc > 0 && r - wc - x > 120) {
        Pieza &e = p_texto(caja(r - wc, y, wc, 52), c, 13, C_SUAVE, P_CENTRO);
        e.rol = R_ESTADO;
        r -= wc;
    }
    Pieza &k = pieza(N_CAMPO_BUSCAR, R_CAMPO, caja(x + 12, y + 7, mayor(60.f, menor(r - x - 16, 640.f)), 38));
    k.fondo = C_MAS_ALTA;
    k.radio = 19;
    k.margen = 16;
    k.tam = 15;
    k.nombre = t(T_buscar_en);
}

void busqueda_dibujar(int pagina, void (*cuadro)(const kv_cuad &q, D2D1_COLOR_F c)) {
    Pag *p;
    if (!b || !(p = pag(pagina)) || !p->texto) return;
    static kv_hallazgo h[1024];
    int n = kv_busqueda_pagina(b, pagina, h, 1024);
    bool noche = kv_tema_es_oscuro(kv_tema(ajustes.color_pagina));
    vt.d->SetPrimitiveBlend(noche ? MEZCLA_MAX : D2D1_PRIMITIVE_BLEND_MIN); /* tiñe el papel y deja el texto */
    for (int i = 0; i < n; i++) {
        bool es = hay_ahora && ahora.pagina == pagina && h[i].desde == ahora.desde;
        kv_cuad q[8];
        int k = menor(kv_texto_cajas(p->texto, h[i].desde, h[i].hasta, q, 8), 8);
        uint32_t claro = es ? 0xffb74a : 0xffe98a, negro = es ? 0x8a4b00 : 0x4f4a10;
        for (int j = 0; j < k; j++) cuadro(q[j], rgb(noche ? negro : claro));
    }
    vt.d->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
}
