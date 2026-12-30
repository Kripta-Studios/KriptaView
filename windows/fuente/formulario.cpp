/* SPDX-License-Identifier: AGPL-3.0-only */
/* Rellenar formularios: lo cambiado y aún sin guardar, cómo se ve en la página y la barra donde se escribe.
 * Los campos con el mismo nombre son uno repetido, o un grupo del que se marca uno: hay como mucho un cambio por nombre. */
#include "aplicacion.h"

static Vec<Cambio> cambios, guardandose;
struct Total { Txt nombre, valor; };
static Vec<Total> totales;
static bool calculando, otra_vez;
static unsigned vez;           /* cambia al olvidar: lo que venga de otro documento no cuenta */

static void soltar(Vec<Cambio> &v) {
    for (Cambio &c : v) c.clave = c.valor = L"";
    v.vaciar();
}
static void soltar(Vec<Total> &v) {
    for (Total &c : v) c.nombre = c.valor = L"";
    v.vaciar();
}

bool campo_rellenable(const kv_campo &c) {
    return c.id > 0 && c.tipo <= KV_CAMPO_LISTA && !(c.marcas & (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_CONTRASENA)) && lec.doc && lec.doc->guardable;
}
static bool marcable(const kv_campo &c) { return c.tipo == KV_CAMPO_CASILLA || c.tipo == KV_CAMPO_RADIO; }
static Txt clave(const kv_campo &c) { return *c.nombre ? a16(c.nombre) : forma(L"#%d", c.id); }

static Cambio *cambio(const kv_campo &c, Vec<Cambio> &v = cambios) {
    if (!v.n) return nullptr;
    Txt k = clave(c);
    for (Cambio &x : v) if (!wcscmp(x.clave, k)) return &x;
    return nullptr;
}

static const wchar_t *total(const kv_campo &c) {
    if (!totales.n || !(c.marcas & KV_CAMPO_CALCULADO)) return nullptr;
    Txt k = a16(c.nombre);
    for (Total &x : totales) if (!wcscmp(x.nombre, k)) return x.valor;
    return nullptr;
}

/* Cómo llamarlo ante quien lo rellena */
Txt campo_etiqueta(const kv_campo &c) {
    Txt r = c.rotulo ? recortado(a16(c.rotulo)) : Txt();
    if (r.vacio()) {
        const char *p = strrchr(c.nombre, '.');
        r = a16(p ? p + 1 : c.nombre);
    }
    return c.marcas & KV_CAMPO_OBLIGATORIO && !r.vacio() ? forma(t(T_obligatorio), static_cast<const wchar_t *>(r)) : r;
}

Txt campo_valor(const kv_campo &c) {
    Cambio *x = cambio(c);
    if (x) return x->valor;
    const wchar_t *s = total(c);
    return s ? Txt(s) : c.valor ? a16(c.valor) : Txt();
}

bool campo_marcado(const kv_campo &c) {
    Cambio *x = cambio(c);
    if (!x) return c.marcado;
    return x->marca && (x->id == c.id || (c.tipo == KV_CAMPO_CASILLA && !x->valor.vacio() && c.valor && !wcscmp(x->valor, a16(c.valor))));
}

/* ==================== Cálculos ==================== */

/* Los totales son una vista de los cambios: al guardar los vuelve a hacer el núcleo */
static void calcular() {
    if (calculando) {
        otra_vez = true;
        return;
    }
    soltar(totales);
    if (!cambios.n || !lec.doc) return;
    calculando = true;
    otra_vez = false;
    struct C { Vec<kv_cambio> v; kv_calculado *r; int n; } *c = new C();
    for (Cambio &x : cambios) {
        kv_cambio &k = c->v.mas();
        k.id = x.id;
        k.valor = !x.marcable ? a8(x.valor) : _strdup(x.marca ? "1" : "");
    }
    Doc *d = lec.doc;
    doc_tomar(d);
    unsigned yo = vez;
    fondo([d, c] {
        c->n = kv_doc_calcular(d->d, c->v.v, c->v.n, &c->r);
        doc_dejar(d);
    }, [c, yo] {
        calculando = false;
        if (yo == vez && !otra_vez) {
            for (int i = 0; i < c->n; i++) {
                Total &x = totales.mas();
                x.nombre = a16(c->r[i].nombre);
                x.valor = a16(c->r[i].valor);
            }
        }
        for (kv_cambio &k : c->v) free(const_cast<char *>(k.valor));
        kv_calculados_liberar(c->r, c->n);
        delete c;
        if (otra_vez) calcular();
        repintar();
    });
}

/* `original`: vuelve a estar como en el documento, y no hay nada que guardar... salvo que se esté guardando otra cosa. */
static void poner(const kv_campo &c, const wchar_t *valor, bool marca, bool original) {
    Cambio *x = cambio(c);
    /* un total corregido a mano vale aunque sea lo que ponía: lo que saldría solo es otra cosa */
    if (original && c.marcas & KV_CAMPO_CALCULADO && cambios.n > (x ? 1 : 0)) original = false;
    if (original && !cambio(c, guardandose)) {
        if (x) {
            x->clave = x->valor = L"";
            cambios.quitar(int(x - cambios.v));
        }
    } else {
        if (!x) {
            Txt k = clave(c);
            x = &cambios.mas();
            x->clave = std::move(k);
        }
        x->valor = valor;
        x->id = c.id;
        x->marcable = marcable(c);
        x->marca = marca;
        x->original = original;
    }
    calcular();
    repintar();
}

/* ==================== La barra ==================== */

/* Un campo copiado, que la página puede salir de la caché mientras se escribe en él */
struct Copia {
    kv_campo c;
    int pagina;
    bool viejo; /* su valor es de antes de guardar */
};

static void soltar(Copia &k) {
    free(k.c.nombre);
    free(k.c.rotulo);
    free(k.c.valor);
    for (int i = 0; i < k.c.n_opciones; i++) free(k.c.opciones[i]);
    free(k.c.opciones);
    k = {};
}

static void copiar(Copia &k, int pagina, const kv_campo &c) {
    Copia n = {};
    n.c = c;
    n.pagina = pagina;
    n.c.nombre = _strdup(c.nombre);
    n.c.rotulo = c.rotulo ? _strdup(c.rotulo) : nullptr;
    n.c.valor = c.valor ? _strdup(c.valor) : nullptr;
    n.c.formato = nullptr;
    n.c.opciones = nullptr;
    n.c.n_opciones = c.opciones ? c.n_opciones : 0;
    if (n.c.n_opciones) n.c.opciones = static_cast<char **>(pedir(size_t(c.n_opciones) * sizeof(char *)));
    for (int i = 0; i < n.c.n_opciones; i++) n.c.opciones[i] = _strdup(c.opciones[i] ? c.opciones[i] : "");
    soltar(k);
    k = n;
}

static void escribir(const Copia &k, const wchar_t *s) {
    if (wcscmp(s, campo_valor(k.c))) poner(k.c, s, false, !k.viejo && !wcscmp(s, k.c.valor ? a16(k.c.valor) : Txt()));
}

/* El campo en que se está escribiendo. `salto`: se busca el siguiente en otra página, y lo que se teclee es ya para ese */
static struct { bool hay; unsigned salto; Copia k; Txt rotulo; bool lineas; } ed;
static unsigned saltos;

static const kv_campo *buscar(int pagina, int id) {
    Pag *p = pag(pagina);
    for (int i = 0; p && i < p->n_campos; i++) if (p->campos[i].id == id) return &p->campos[i];
    return nullptr;
}

bool campo_abierto() { return ed.hay; }

void campo_acabar() {
    if (!ed.hay) return;
    ed.hay = false;
    ed.salto = 0;
    if (vt.foco == N_CAMPO_FORM) enfocar(N_DOC);
    repintar();
}

static void escribir_en(int pagina, const kv_campo &c) {
    busqueda_cerrar();
    seleccion_quitar();
    copiar(ed.k, pagina, c);
    ed.hay = true;
    ed.salto = 0;
    ed.rotulo = campo_etiqueta(c);
    ed.lineas = c.tipo == KV_CAMPO_TEXTO && c.marcas & KV_CAMPO_VARIAS_LINEAS;
    Campo &k = campo(N_CAMPO_FORM);
    k.lineas = ed.lineas;
    k.tope = c.tipo == KV_CAMPO_TEXTO ? c.largo : 0;
    k.pista = T_escribe_aqui;
    k.al_cambiar = [](Campo &q) {
        if (ed.hay && !ed.salto) escribir(ed.k, q.s);
    };
    k.al_intro = [](Campo &, bool mayus) { campo_seguir(mayus ? -1 : 1); };
    void (*al)(Campo &) = k.al_cambiar;
    k.al_cambiar = nullptr;
    campo_poner(N_CAMPO_FORM, campo_valor(c), true);
    k.al_cambiar = al;
    vt.foco = N_CAMPO_FORM;
    vista_mostrar(pagina, c.caja);
    accesible_foco();
    repintar();
}

/* Por dónde queda la barra: abajo, del ancho de una hoja */
void campo_montar(float x, float y, float w) {
    if (!ed.hay) return;
    capa(K_BARRA);
    float a = menor(w - 32, 640.f), alto = (ed.lineas ? 104.f : 44.f), h = 16 + 20 + alto + 8, bx = floorf(x + (w - a) / 2), by = y - 16 - h;
    Pieza &f = pieza(0, R_NADA, caja(bx, by, a, h));
    f.fondo = C_ALTA;
    f.radio = 20;
    f.marcas = P_SOMBRA | P_COGIBLE;
    p_texto(caja(bx + 20, by + 8, a - 40, 20), ed.rotulo.vacio() ? t(T_escribe_aqui) : dura(ed.rotulo), 12, C_SUAVE, P_MEDIO);
    Pieza &c = pieza(N_CAMPO_FORM, R_CAMPO, caja(bx + 12, by + 32, a - 24 - 3 * 40, alto));
    c.fondo = C_MAS_ALTA;
    c.radio = 10;
    c.margen = 10;
    c.tam = 16;
    c.nombre = ed.rotulo.vacio() ? t(T_escribe_aqui) : dura(ed.rotulo);
    float ix = bx + a - 12 - 3 * 40 + 4, iy = by + 32 + (alto - 40) / 2;
    p_icono(N_BARRA + 61, ix, iy, I_subir, t(T_campo_anterior), O_CAMPO_ANT);
    p_icono(N_BARRA + 62, ix + 40, iy, I_bajar, t(T_campo_siguiente), O_CAMPO_SIG);
    p_icono(N_BARRA + 63, ix + 80, iy, I_hecho, t(T_hecho), O_CAMPO_HECHO);
}

/* El campo de texto que sigue: en esta página o, leyéndolas aparte, en las demás */
void campo_seguir(int paso) {
    if (!ed.hay || ed.salto) return;
    const int pagina = ed.k.pagina;
    Pag *p = pag(pagina);
    int i = -1;
    for (int k = 0; p && k < p->n_campos; k++) if (p->campos[k].id == ed.k.c.id) i = k;
    if (i >= 0) {
        for (i += paso; i >= 0 && i < p->n_campos; i += paso) {
            if (p->campos[i].tipo == KV_CAMPO_TEXTO && campo_rellenable(p->campos[i])) {
                escribir_en(pagina, p->campos[i]);
                return;
            }
        }
    }
    struct B { int de, paso; bool esta, hay; Copia k; } *b = new B();
    b->de = ed.k.c.id;
    b->paso = paso;
    b->esta = !p; /* si la página ya no está leída, también se mira lo que quedaba en ella */
    Doc *d = lec.doc;
    doc_tomar(d);
    unsigned yo = ed.salto = ++saltos;
    campo_poner(N_CAMPO_FORM, L"", false);
    fondo([d, b, pagina] {
        for (int q = b->esta ? pagina : pagina + b->paso, k = 0; q >= 0 && q < d->paginas && !b->hay && k < 200; q += b->paso, k++) {
            kv_campo *v = nullptr;
            int n = kv_doc_campos(d->d, q, &v), j = b->paso > 0 ? 0 : n - 1;
            if (q == pagina) {
                while (j >= 0 && j < n && v[j].id != b->de) j += b->paso;
                j += b->paso;
            }
            for (; j >= 0 && j < n && !b->hay; j += b->paso) {
                if (v[j].tipo == KV_CAMPO_TEXTO && v[j].id > 0 && !(v[j].marcas & (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_CONTRASENA))) {
                    b->hay = true;
                    copiar(b->k, q, v[j]);
                }
            }
            kv_campos_liberar(v, n);
        }
        doc_dejar(d);
    }, [b, yo] {
        if (ed.hay && ed.salto == yo) {
            if (!b->hay) campo_acabar();
            else {
                Txt ya = campo(N_CAMPO_FORM).s;
                vista_ir_pagina(b->k.pagina, false);
                escribir_en(b->k.pagina, b->k.c);
                if (!ya.vacio()) campo_insertar(campo(N_CAMPO_FORM), ya);
            }
        }
        soltar(b->k);
        delete b;
    });
}

/* ==================== Elegir de una lista ==================== */

static Copia el;

void campo_opcion(int i) {
    if (!el.c.nombre) return;
    if (i < 0) escribir_en(el.pagina, el.c);
    else if (i < el.c.n_opciones) escribir(el, a16(el.c.opciones[i]));
}

static void elegir(int pagina, const kv_campo &c) {
    copiar(el, pagina, c);
    Menu &m = menu_nuevo();
    Txt ahora = campo_valor(c);
    for (int i = 0; i < c.n_opciones && i < 2000; i++) {
        Opcion &o = m.poner(T_NADA, O_CAMPO_OPCION, i);
        o.texto = a16(c.opciones[i]);
        o.puesta = !wcscmp(o.texto, ahora);
    }
    if (c.marcas & KV_CAMPO_EDITABLE) m.poner(T_escribir_otro, O_CAMPO_OPCION, -1).raya = c.n_opciones > 0;
    D2D1_RECT_F r = caja_en_ventana(pagina, c.caja);
    menu_abrir(r.left, r.bottom + 2);
}

/* Pulsarlo, con el ratón o desde el teclado */
bool campo_usar(int pagina, int id) {
    const kv_campo *c = buscar(pagina, id);
    if (!c || !campo_rellenable(*c)) return false;
    if (marcable(*c)) {
        campo_acabar();
        bool si = !campo_marcado(*c);
        if (!si && c->tipo == KV_CAMPO_RADIO) return true; /* de un grupo de radios siempre queda uno */
        bool habia = false;
        Pag *p = pag(pagina);
        for (int i = 0; i < p->n_campos; i++) habia |= p->campos[i].marcado && !strcmp(p->campos[i].nombre, c->nombre) && (*c->nombre || p->campos[i].id == c->id);
        poner(*c, c->valor ? a16(c->valor) : Txt(), si, si ? c->marcado : !habia && !c->marcado);
    } else if (c->tipo == KV_CAMPO_TEXTO) escribir_en(pagina, *c);
    else elegir(pagina, *c);
    return true;
}

/* ==================== Cómo se ven ==================== */

/* Colocado como lo dejará el núcleo al guardar: los mismos renglones en el mismo sitio y con los anchos de Helvetica o de
 * Courier, aunque en pantalla se dibuje con Arial o Courier New. */
static float ancho(const wchar_t *s, int n, bool fija) {
    int w = 0;
    for (int i = 0; i < n; i++) if (!IS_LOW_SURROGATE(s[i])) w += kv_letra_ancho(uint32_t(s[i]), fija);
    return float(w) / 1000;
}

static struct { ID2D1SolidColorBrush *tinta; IDWriteTextFormat *f; bool fija; float z; } plumilla;

static void renglon(const wchar_t *s, int n, float x, float base, float w) {
    if (n <= 0 || w <= 0) return;
    IDWriteTextLayout *l = nullptr;
    if (FAILED(letras()->CreateTextLayout(s, UINT32(n), plumilla.f, 1e5f, 1e4f, &l))) return;
    l->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    DWRITE_TEXT_METRICS m;
    DWRITE_LINE_METRICS k[4];
    UINT32 cuantos = 0;
    if (SUCCEEDED(l->GetMetrics(&m)) && SUCCEEDED(l->GetLineMetrics(k, 4, &cuantos)) && m.width > 0) {
        D2D1_MATRIX_3X2_F antes;
        vt.d->GetTransform(&antes);
        vt.d->SetTransform(D2D1::Matrix3x2F::Scale(w / m.widthIncludingTrailingWhitespace, 1) * D2D1::Matrix3x2F::Translation(x, base - k[0].baseline) *
                           *D2D1::Matrix3x2F::ReinterpretBaseType(&antes));
        vt.d->DrawTextLayout(D2D1::Point2F(0, 0), l, plumilla.tinta);
        vt.d->SetTransform(antes);
    }
    l->Release();
}

static void texto(const kv_campo &c, float w, float h, kv_tema tema) {
    Txt v = campo_valor(c);
    bool rojo = false;
    char *crudo = a8(v), *visto = c.formato ? kv_campo_visto(&c, crudo, &rojo) : nullptr;
    float z = kv_campo_cuerpo(&c, visto ? visto : crudo), u = c.unidad > 0 ? c.unidad : 1, margen = mayor(2 * u, 2 * c.borde);
    if (visto) v = a16(visto);
    free(crudo);
    free(visto);
    if (!(z > 0.1f)) return;
    plumilla.f = nullptr;
    letras()->CreateTextFormat(c.fija ? L"Courier New" : L"Arial", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, z, L"", &plumilla.f);
    if (!plumilla.f) return;
    plumilla.tinta = pincel(rgb(kv_tema_color(tema, rojo ? 0xcc0000 : uint32_t(c.color))));
    auto pon = [&](const wchar_t *s, int n, float base) {
        float a = ancho(s, n, c.fija) * z, sobra = w - 2 * margen - a;
        renglon(s, n, margen + (c.alineacion == 0 || sobra < 0 ? 0 : c.alineacion == 1 ? sobra / 2 : sobra), base, a);
    };
    const wchar_t *s = v;
    int n = v.largo();
    float paso = z * 1.15f;
    if (c.tipo == KV_CAMPO_LISTA) {
        int e = -1, caben = int(mayor((h - 2 * c.borde) / paso, 1.f));
        for (int i = 0; i < c.n_opciones && e < 0; i++) if (!wcscmp(a16(c.opciones[i]), v)) e = i;
        int de = e >= caben ? e - caben + 1 : 0;
        if (e >= 0) vt.d->FillRectangle(caja(c.borde, c.borde + paso * float(e - de), w - 2 * c.borde, paso), pincel(rgb(kv_tema_color(tema, 0x99c1da))));
        plumilla.tinta = pincel(rgb(kv_tema_color(tema, uint32_t(c.color))));
        for (int i = de; i < c.n_opciones && i <= de + caben; i++) {
            Txt o = a16(c.opciones[i]);
            pon(o, o.largo(), c.borde + paso * float(i - de) + z * 0.9f);
        }
    } else if (c.tipo == KV_CAMPO_TEXTO && c.marcas & KV_CAMPO_VARIAS_LINEAS) {
        float y = margen + z * 0.8f, tope = mayor(w - 2 * margen, u) / z;
        for (int i = 0; i <= n && y < h + z; y += paso) {
            int j = i, corte = 0;
            float a = 0;
            while (j < n && s[j] != L'\n') {
                a += ancho(s + j, 1, c.fija);
                if (a > tope && j > i) break;
                if (s[j] == L' ') corte = j + 1;
                j++;
            }
            int fin = j;
            if (j < n && s[j] != L'\n' && corte > i) fin = j = corte;
            while (fin > i && s[fin - 1] == L' ') fin--;
            pon(s + i, fin - i, y);
            if (j >= n) break;
            i = s[j] == L'\n' ? j + 1 : j;
        }
    } else {
        float y = (h + z * 0.7f) / 2;
        if (!(c.marcas & KV_CAMPO_CASILLAS) || c.largo <= 0) pon(s, n, y);
        else {
            float celda = w / float(c.largo);
            for (int i = 0, k = 0; i < n && k < c.largo; k++) {
                int m = IS_HIGH_SURROGATE(s[i]) && i + 1 < n ? 2 : 1;
                float a = ancho(s + i, m, c.fija) * z;
                renglon(s + i, m, (float(k) + 0.5f) * celda - a / 2, y, a);
                i += m;
            }
        }
    }
    plumilla.f->Release();
}

/* `tapar`: lo de debajo ya no vale; si no, el fondo y el borde los ha dibujado el motor */
static void marca(const kv_campo &c, float w, float h, bool tapar, D2D1_COLOR_F papel, D2D1_COLOR_F tinta) {
    float l = menor(w, h) * 0.72f, x = (w - l) / 2, y = (h - l) / 2;
    bool si = campo_marcado(c);
    if (c.tipo == KV_CAMPO_RADIO) {
        D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(w / 2, h / 2), l / 2, l / 2);
        if (tapar) vt.d->FillEllipse(e, pincel(papel));
        e.radiusX = e.radiusY = l * 0.32f;
        if (si) vt.d->FillEllipse(e, pincel(tinta));
        return;
    }
    if (tapar) vt.d->FillRectangle(caja(x, y, l, l), pincel(papel));
    if (!si) return;
    ID2D1SolidColorBrush *b = pincel(tinta);
    vt.d->DrawLine(D2D1::Point2F(x + l * 0.12f, y + l * 0.55f), D2D1::Point2F(x + l * 0.42f, y + l * 0.85f), b, l * 0.14f);
    vt.d->DrawLine(D2D1::Point2F(x + l * 0.36f, y + l * 0.85f), D2D1::Point2F(x + l * 0.88f, y + l * 0.2f), b, l * 0.14f);
}

void campos_dibujar(int pagina) {
    Pag *p = pag(pagina);
    if (!p) return;
    if (ed.hay && ed.k.viejo && ed.k.pagina == pagina) { /* leída ya del documento guardado */
        const kv_campo *c = buscar(pagina, ed.k.c.id);
        if (c) copiar(ed.k, pagina, *c);
    }
    for (int i = 0; i < p->n_adjuntos && !lec.presenta; i++) { /* puede no traer dibujo: se señala, que también se pulsa */
        const kv_rect &c = p->adjuntos[i].caja;
        if (c.x1 > c.x0) vt.d->FillRectangle(D2D1::RectF(c.x0, c.y0, c.x1, c.y1), pincel(color(C_ACENTO, 0.1f)));
    }
    kv_tema tema = kv_tema(ajustes.color_pagina);
    D2D1_COLOR_F papel = rgb(kv_tema_color(tema, 0xffffff));
    D2D1_MATRIX_3X2_F base;
    vt.d->GetTransform(&base);
    for (int i = 0; i < p->n_campos; i++) {
        const kv_campo &c = p->campos[i];
        if (c.tipo > KV_CAMPO_LISTA || c.marcas & KV_CAMPO_CONTRASENA) continue;
        bool mio = campo_rellenable(c);
        float w = c.caja.x1 - c.caja.x0, h = c.caja.y1 - c.caja.y0;
        if (w <= 0 || h <= 0) continue;
        bool distinto = marcable(c) ? cambios.n && campo_marcado(c) != c.marcado : cambio(c) || total(c);
        bool sin = !distinto && c.marcas & KV_CAMPO_SIN_ASPECTO && (marcable(c) ? c.marcado : c.valor && *c.valor);
        D2D1_RECT_F r = D2D1::RectF(c.caja.x0, c.caja.y0, c.caja.x1, c.caja.y1);
        if (distinto || sin) {
            float m = marcable(c) ? 0 : mayor(c.borde, 0.f);
            if (distinto && !marcable(c)) vt.d->FillRectangle(D2D1::RectF(r.left + m, r.top + m, r.right - m, r.bottom - m), pincel(papel));
            /* el texto derecho, desde su esquina */
            float a = c.giro % 180 ? h : w, b = c.giro % 180 ? w : h;
            vt.d->SetTransform(D2D1::Matrix3x2F::Translation(-a / 2, -b / 2) * D2D1::Matrix3x2F::Rotation(float(c.giro)) *
                               D2D1::Matrix3x2F::Translation((r.left + r.right) / 2, (r.top + r.bottom) / 2) * *D2D1::Matrix3x2F::ReinterpretBaseType(&base));
            vt.d->PushAxisAlignedClip(D2D1::RectF(0, 0, a, b), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (marcable(c)) marca(c, a, b, distinto, papel, rgb(kv_tema_color(tema, uint32_t(c.color))));
            else texto(c, a, b, tema);
            vt.d->PopAxisAlignedClip();
            vt.d->SetTransform(base);
        }
        if (!mio || lec.presenta) continue;
        if (ed.hay && !ed.salto && ed.k.pagina == pagina && ed.k.c.id == c.id) {
            float g = 2 * vt.escala / sqrtf(fabsf(base._11 * base._22 - base._12 * base._21));
            vt.d->DrawRectangle(r, pincel(color(C_ACENTO)), g);
        } else vt.d->FillRectangle(r, pincel(color(C_ACENTO, 0.1f)));
    }
}

/* ==================== Para guardar ==================== */

const Vec<Cambio> &campos_cambiados() { return cambios; }

/* `se_guarda`: después, campos_guardados() */
void campos_foto(Edicion &e, bool se_guarda) {
    if (se_guarda) soltar(guardandose);
    for (Cambio &x : cambios) {
        if (se_guarda) {
            Cambio &y = guardandose.mas();
            y.clave = x.clave;
            y.valor = x.valor;
            y.id = x.id;
            y.marcable = x.marcable;
            y.marca = x.marca;
        }
        kv_cambio &k = e.campos.mas();
        k.id = x.id;
        k.valor = !x.marcable ? a8(x.valor) : _strdup(x.marca ? "1" : "");
    }
}

/* Bien: lo de la última foto ya está en el documento, y lo que se haya cambiado mientras se guardaba sigue pendiente. */
void campos_guardados(bool bien) {
    for (int i = cambios.n - 1; i >= 0; i--) {
        Cambio &x = cambios[i];
        bool fuera = !bien && x.original;
        for (Cambio &y : guardandose)
            if (bien && !wcscmp(y.clave, x.clave)) fuera = x.id == y.id && x.marcable == y.marcable && x.marca == y.marca && !wcscmp(x.valor, y.valor);
        x.original = false;
        if (fuera) {
            x.clave = x.valor = L"";
            cambios.quitar(i);
        }
    }
    soltar(guardandose);
    calcular();
}

/* Los mismos campos, con otros valores: se puede seguir escribiendo en el que se estaba */
void campos_otro_doc() { ed.k.viejo = el.viejo = true; }

void campos_olvidar() {
    vez++;
    ed.hay = false;
    ed.salto = 0;
    soltar(ed.k);
    soltar(el);
    soltar(cambios);
    soltar(guardandose);
    soltar(totales);
}
