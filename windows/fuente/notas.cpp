/* SPDX-License-Identifier: AGPL-3.0-only */
/* Anotaciones: crear, cambiar, borrar, deshacer y enseñarlas antes de guardar.
 *
 * Cada anotación tocada es una Ficha con lo que hay en el documento y lo que se quiere: lo pendiente es la diferencia, así
 * que da igual en qué orden se cambie, se deshaga o se guarde. Las Nota no se modifican ni se sueltan hasta cerrar. */
#include "aplicacion.h"

enum { TOPE_PASOS = 200 };
struct Paso { Ficha *f; Nota *de, *a; };
static Vec<Ficha *> fichas;
static Vec<Nota *> notas;      /* todas las que se han hecho */
static Vec<Paso> pasos;
static int hechos;
static Ficha *dibujo;          /* la del último trazo, mientras se sigue dibujando */

/* ==================== Notas ==================== */

template <class T> static T *copia(const T *v, int n) {
    if (!v || n <= 0) return nullptr;
    T *r = static_cast<T *>(pedir(size_t(n) * sizeof(T)));
    memcpy(r, v, size_t(n) * sizeof(T));
    return r;
}

static Nota *otra(const Nota *de) {
    Nota *n = new Nota();
    if (de) {
        *n = *de;
        n->cuadros = copia(de->cuadros, de->n_cuadros);
        n->puntos = copia(de->puntos, de->n_puntos);
        n->tramos = copia(de->tramos, de->n_tramos);
    }
    notas.poner(n);
    return n;
}

static Nota *del_documento(const kv_nota &k, int pagina) {
    Nota *n = otra(nullptr);
    n->pagina = pagina;
    n->clase = k.clase;
    n->id = k.id;
    n->color = k.color;
    n->opacidad = k.opacidad;
    n->grosor = k.grosor;
    n->caja = k.caja;
    n->autor = a16(k.autor);
    n->texto = a16(k.texto);
    n->fecha = a16(k.fecha);
    n->cuadros = copia(k.cuadros, k.n_cuadros);
    n->n_cuadros = n->cuadros ? k.n_cuadros : 0;
    n->puntos = copia(k.puntos, k.n_puntos);
    n->n_puntos = n->puntos ? k.n_puntos : 0;
    n->tramos = copia(k.tramos, k.n_tramos);
    n->n_tramos = n->tramos ? k.n_tramos : 0;
    n->recolorea = k.recolorea;
    return n;
}

static void medir_caja(Nota *n, float m) {
    kv_rect c = {1e9f, 1e9f, -1e9f, -1e9f};
    auto mete = [&](float x, float y) {
        c = {menor(c.x0, x - m), menor(c.y0, y - m), mayor(c.x1, x + m), mayor(c.y1, y + m)};
    };
    for (int i = 0; i < n->n_cuadros; i++) for (int k = 0; k < 4; k++) mete(n->cuadros[i].x[k], n->cuadros[i].y[k]);
    for (int i = 0; i < n->n_puntos; i++) mete(n->puntos[i].x, n->puntos[i].y);
    n->caja = c;
}

static bool mismo_dibujo(const Nota *a, const Nota *b) {
    return a->n_puntos == b->n_puntos && a->n_cuadros == b->n_cuadros && (!a->n_puntos || !memcmp(a->puntos, b->puntos, size_t(a->n_puntos) * sizeof(kv_punto)));
}

static bool igual(const Nota *a, const Nota *b) {
    return a == b || (a && b && a->color == b->color && mismo_dibujo(a, b) && !wcscmp(a->texto, b->texto));
}
static bool pendiente(const Ficha *f) { return !igual(f->antes, f->ahora); }
static bool completa(const Nota *n) { return n->clase == KV_NOTA_ICONO || n->n_cuadros || n->n_puntos; }
/* Una que solo estaba en el fichero y no se sabe volver a crear no puede «desborrarse» una vez guardada */
static bool posible(const Ficha *f, const Nota *n) { return !n || f->antes || completa(n); }

/* ==================== Fichas ==================== */

static Ficha *conocida(const kv_nota &n, int pagina) {
    for (Ficha *f : fichas) if (f->antes && f->id == n.id && n.id > 0 && f->antes->pagina == pagina) return f;
    return nullptr;
}

Nota *nota_ahora(const kv_nota &n, int pagina, Ficha **f) {
    Ficha *q = conocida(n, pagina);
    if (f) *f = q;
    return q ? q->ahora : nullptr;
}

Ficha *ficha_de(const kv_nota &n, int pagina) {
    Ficha *f = conocida(n, pagina);
    if (f) return f;
    if (n.id <= 0) { /* solo se lee: no hace falta recordarla */
        static Ficha suelta;
        suelta = {};
        suelta.antes = suelta.ahora = del_documento(n, pagina);
        return &suelta;
    }
    f = new Ficha();
    f->antes = f->ahora = del_documento(n, pagina);
    f->id = n.id;
    fichas.poner(f);
    return f;
}

static void poner(Ficha *f, Nota *n) {
    pasos.n = menor(pasos.n, hechos);
    Paso p = {f, f->ahora, n};
    pasos.poner(p);
    if (pasos.n > TOPE_PASOS) pasos.quitar(0);
    hechos = pasos.n;
    f->ahora = n;
    lector_cambian_las_notas();
}

static Ficha *anadir(Nota *n) {
    dibujo = nullptr;
    Ficha *f = new Ficha();
    fichas.poner(f);
    poner(f, n);
    return f;
}

static float distancia(const kv_rect &c, float x, float y) {
    return hypotf(mayor(0.f, mayor(c.x0 - x, x - c.x1)), mayor(0.f, mayor(c.y0 - y, y - c.y1)));
}

static float distancia(const Nota *n, float x, float y) {
    float r = 1e9f;
    if (n->n_cuadros) {
        for (int i = 0; i < n->n_cuadros; i++) {
            const kv_cuad &q = n->cuadros[i];
            kv_rect c = {menor(menor(q.x[0], q.x[1]), menor(q.x[2], q.x[3])), menor(menor(q.y[0], q.y[1]), menor(q.y[2], q.y[3])),
                         mayor(mayor(q.x[0], q.x[1]), mayor(q.x[2], q.x[3])), mayor(mayor(q.y[0], q.y[1]), mayor(q.y[2], q.y[3]))};
            r = menor(r, distancia(c, x, y));
        }
        return r;
    }
    if (n->n_puntos) {
        for (int t = 0, i = 0; t < mayor(1, n->n_tramos); t++) {
            int k = n->n_tramos ? n->tramos[t] : n->n_puntos;
            for (int j = i; j < i + k; j++) {
                kv_punto a = n->puntos[j], b = n->puntos[menor(j + 1, i + k - 1)];
                float vx = b.x - a.x, vy = b.y - a.y, l = vx * vx + vy * vy, u = l == 0 ? 0 : entre(0.f, ((x - a.x) * vx + (y - a.y) * vy) / l, 1.f);
                r = menor(r, hypotf(a.x + u * vx - x, a.y + u * vy - y));
            }
            i += k;
        }
        return mayor(0.f, r - n->grosor / 2);
    }
    return distancia(n->caja, x, y);
}

/* La que hay bajo el punto; la de encima, si son varias */
Ficha *nota_en(int pagina, float x, float y, float margen) {
    for (int i = fichas.n - 1; i >= 0; i--) {
        Ficha *f = fichas[i];
        if (!f->antes && f->ahora && f->ahora->pagina == pagina && distancia(f->ahora, x, y) <= margen) return f;
    }
    Pag *p = pag(pagina);
    for (int i = p ? p->n_notas - 1 : -1; i >= 0; i--) {
        const kv_nota &k = p->notas[i];
        if (k.caja.x1 <= k.caja.x0 || distancia(k.caja, x, y) > margen) continue;
        if (!(k.texto && *k.texto) && !(lec.doc->guardable && k.id > 0)) continue;
        Ficha *f = conocida(k, pagina);
        if (f && !f->ahora) continue;
        f = ficha_de(k, pagina);
        if (distancia(f->ahora, x, y) <= margen) return f;
    }
    return nullptr;
}

/* ==================== Deshacer ==================== */

bool edicion_puede(bool rehacer) { return rehacer ? hechos < pasos.n : hechos > 0; }

void deshacer(bool rehacer) {
    dibujo = nullptr;
    int pagina = -1;
    while (pagina < 0 && edicion_puede(rehacer)) {
        Paso &p = pasos[rehacer ? hechos++ : --hechos];
        Nota *n = rehacer ? p.a : p.de, *q = rehacer ? p.de : p.a;
        if (!posible(p.f, n)) continue;
        p.f->ahora = n;
        pagina = (n ? n : q)->pagina;
    }
    if (pagina < 0) return;
    bool se_ve = false;
    for (int i = 0; i < lec.visibles; i++) se_ve |= lec.hojas[i].pagina == pagina;
    if (!se_ve) vista_ir_pagina(pagina, false); /* que se vea qué ha cambiado */
    lector_cambian_las_notas();
}

/* ==================== Lo seleccionado ==================== */

static bool se_puede() {
    if (!lec.doc->guardable) avisar(t(T_no_rellenable), true);
    return lec.doc->guardable;
}

/* Las que no se han visto se leen al marcar, sin otro hilo: con muchas, se haría esperar */
static bool caben(const Tramo &s) {
    if (s.p1 - s.p0 < 50) return true;
    avisar(t(T_demasiada_seleccion), true);
    return false;
}

/* Una por página */
static void marcar(const Tramo &s, int clase, int color, const wchar_t *texto) {
    for (int p = s.p0; p <= s.p1; p++) {
        const kv_texto *q = kv_doc_texto(lec.doc->d, p);
        if (!q) continue;
        const int m = kv_texto_n(q), a = p == s.p0 ? menor(s.i0, m) : 0, b = p == s.p1 ? menor(s.i1, m) : m;
        const int k = b > a ? kv_texto_cajas(q, a, b, nullptr, 0) : 0;
        if (k <= 0) {
            kv_texto_soltar(q);
            continue;
        }
        Nota *n = otra(nullptr);
        n->pagina = p;
        n->clase = clase;
        n->color = color;
        n->opacidad = clase == KV_NOTA_RESALTADO ? 0.45f : 1;
        n->cuadros = static_cast<kv_cuad *>(pedir(size_t(k) * sizeof(kv_cuad)));
        n->n_cuadros = kv_texto_cajas(q, a, b, n->cuadros, k);
        kv_texto_soltar(q);
        n->texto = texto;
        n->recolorea = true;
        medir_caja(n, 0);
        anadir(n);
        texto = nullptr;
    }
}

void nota_marcar(int clase, int color) {
    if (!lec.sel || !se_puede() || !caben(seleccion_tramo())) return;
    marcar(seleccion_tramo(), clase, color, nullptr);
    seleccion_quitar();
}

/* ==================== Escribir una ==================== */

static struct { int que, pagina; float x, y; Ficha *f; Tramo sel; } esc; /* que: 0 comentar lo seleccionado, 1 suelta, 2 cambiar */

static void escrito(int k) {
    Txt s = recortado(campo(N_CAMPO_TEXTO).s);
    if (k) {
        seleccion_quitar();
        return;
    }
    if (esc.que == 0) {
        if (!s.vacio()) marcar(esc.sel, KV_NOTA_RESALTADO, 0xffdc38, s);
        seleccion_quitar();
    } else if (esc.que == 1) {
        if (s.vacio()) return;
        Nota *n = otra(nullptr);
        float w, h;
        kv_doc_tam(lec.doc->d, esc.pagina, &w, &h);
        float x = mayor(0.f, menor(esc.x - 6, w - 24)), y = mayor(0.f, menor(esc.y - 24, h - 24));
        n->pagina = esc.pagina;
        n->clase = KV_NOTA_ICONO;
        n->color = 0xffd85c;
        n->opacidad = 1;
        n->caja = {x, y, x + 24, y + 24};
        n->texto = s;
        n->recolorea = true;
        anadir(n);
    } else if (esc.f && esc.f->ahora) {
        Ficha *f = esc.f;
        dibujo = nullptr;
        if (s.vacio() && f->ahora->clase == KV_NOTA_TEXTO) poner(f, nullptr); /* no queda nada que ver */
        else if (wcscmp(s, f->ahora->texto)) {
            Nota *n = otra(f->ahora);
            n->texto = s;
            poner(f, n);
        }
    }
}

static void escribir(Id titulo, const wchar_t *texto) {
    Dialogo &d = dialogo_nuevo(titulo, L"", T_hecho, T_cancelar, escrito);
    d.campo = N_CAMPO_TEXTO;
    d.alto_campo = 120;
    d.fijo = true; /* un clic de más no tira lo escrito */
    Campo &c = campo(N_CAMPO_TEXTO);
    c.pista = T_escribe_aqui;
    campo_poner(N_CAMPO_TEXTO, texto, false);
    dialogo_abrir();
}

void nota_a_medias() {
    if (dialogo_abierto() && dialogo().al == escrito) dialogo_cerrar(0);
}

void nota_comentar() {
    if (!se_puede()) return;
    if (lec.sel) {
        esc.sel = seleccion_tramo();
        if (!caben(esc.sel)) return;
        esc.que = 0;
        escribir(T_comentario, L"");
        return;
    }
    busqueda_cerrar();
    campo_acabar();
    lec.mano = M_NOTA;
    anunciar(t(T_toca_nota));
    enfocar(N_DOC);
}

void nota_poner(int pagina, float x, float y) {
    lec.mano = M_LEER;
    esc.que = 1;
    esc.pagina = pagina;
    esc.x = x;
    esc.y = y;
    escribir(T_n_icono, L"");
}

/* ==================== La hoja de una ==================== */

static Ficha *vista;

Txt nota_nombre(int clase, const wchar_t *autor) {
    static const Id N[] = {T_anotacion, T_n_resaltado, T_n_subrayado, T_n_tachado, T_n_icono, T_n_texto, T_n_trazo, T_anotacion};
    const wchar_t *s = t(N[entre(0, clase, 7)]);
    return autor && *autor ? forma(t(T_nota_de), s, autor) : Txt(s);
}

static Txt fecha_corta(const wchar_t *iso) {
    SYSTEMTIME s = {};
    wchar_t r[80];
    int a = 0, m = 0, d = 0;
    if (swscanf(iso, L"%4d-%2d-%2d", &a, &m, &d) != 3) return Txt();
    s.wYear = WORD(a);
    s.wMonth = WORD(m);
    s.wDay = WORD(d);
    return GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &s, nullptr, r, 80, nullptr) ? Txt(r) : Txt();
}

/* Los que se ofrecen; el primero, el de su clase */
static int colores(int clase, int *v) {
    static const int CLAROS[] = {0xffdc38, 0x7ed87e, 0x7cc0ff, 0xff8fbc}, VIVOS[] = {0x245fbb, 0xc43830, 0x2a8a4a, 0x202020};
    memcpy(v, clase == KV_NOTA_RESALTADO || clase == KV_NOTA_ICONO ? CLAROS : VIVOS, 4 * sizeof(int));
    if (clase == KV_NOTA_ICONO) v[0] = 0xffd85c;
    if (clase == KV_NOTA_SUBRAYADO || clase == KV_NOTA_TACHADO) v[0] = 0x2866cd;
    return 4;
}

static float montar_ficha(float x, float y0, float w) {
    if (!vista || !vista->ahora) return 60;
    const Nota *n = vista->ahora;
    float y = y0 + 4, m = 24, a = w - 2 * m;
    Txt s = nota_nombre(n->clase, n->autor);
    float h = medir(s, 18, true, a).height;
    Pieza &q = p_texto(caja(x + m, y, a, h), s, 18, C_TEXTO, P_MEDIO | P_LINEAS);
    q.rol = R_TITULO;
    y += h;
    Txt f = fecha_corta(n->fecha);
    if (!f.vacio()) {
        p_texto(caja(x + m, y + 2, a, 20), f, 13, C_SUAVE);
        y += 22;
    }
    if (!n->texto.vacio()) {
        h = medir(n->texto, 16, false, a).height;
        p_texto(caja(x + m, y + 12, a, h), n->texto, 16, C_TEXTO, P_LINEAS | P_ARRIBA);
        y += h + 12;
    }
    bool cambiable = lec.doc && lec.doc->guardable && (vista->id > 0 || (n->clase != KV_NOTA_OTRA && completa(n) && !vista->antes));
    if (cambiable) {
        if (n->recolorea) {
            static const Id N1[] = {T_amarillo, T_verde, T_azul, T_rosa}, N2[] = {T_azul, T_rojo, T_verde, T_negro};
            int v[4], k = colores(n->clase, v);
            y += 12;
            for (int i = 0; i < k; i++) {
                Pieza &p = pieza(N_HOJA + 10 + unsigned(i), R_OPCION, caja(x + m - 8 + float(i) * 48, y, 48, 48));
                p.nombre = t(n->clase == KV_NOTA_RESALTADO || n->clase == KV_NOTA_ICONO ? N1[i] : N2[i]);
                p.radio = 24;
                p.orden = O_NOTA_COLOR;
                p.dato = v[i];
                p.valor = float(v[i]);
                p.marcas = v[i] == n->color ? P_PUESTA : 0;
                p.pinta = [](const Pieza &z) {
                    D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F((z.c.left + z.c.right) / 2, (z.c.top + z.c.bottom) / 2), 13, 13);
                    vt.d->FillEllipse(e, pincel(rgb(uint32_t(z.valor))));
                    vt.d->DrawEllipse(e, pincel(color(z.marcas & P_PUESTA ? C_TEXTO : C_CONTORNO)), z.marcas & P_PUESTA ? 3.f : 1.f);
                };
            }
            y += 48;
        }
        y += 8;
        const wchar_t *b1 = t(T_borrar), *b2 = t(n->texto.vacio() ? T_comentar : T_editar);
        float w1 = medir(b1, 15, true, 0).width + 40, w2 = medir(b2, 15, true, 0).width + 40;
        p_boton(N_HOJA + 20, caja(x + w - m - w2 - w1, y, w1, 44), b1, O_NOTA_BORRAR);
        p_boton(N_HOJA + 21, caja(x + w - m - w2, y, w2, 44), b2, O_NOTA_EDITAR);
        y += 44;
    }
    return y - y0 + 12;
}

void nota_ver(Ficha *f) {
    vista = f;
    hoja_abrir(T_anotacion, montar_ficha);
}

void nota_orden(int orden, intptr_t dato) {
    Ficha *f = vista;
    if (!f || !f->ahora) return;
    hoja_cerrar();
    dibujo = nullptr;
    if (orden == O_NOTA_BORRAR) poner(f, nullptr);
    if (orden == O_NOTA_COLOR && int(dato) != f->ahora->color) {
        Nota *n = otra(f->ahora);
        n->color = int(dato);
        poner(f, n);
    }
    if (orden == O_NOTA_EDITAR) {
        esc.que = 2;
        esc.f = f;
        escribir(f->ahora->clase == KV_NOTA_TEXTO ? T_n_texto : T_comentario, f->ahora->texto);
    }
}

/* ==================== A mano ==================== */

static struct { bool hay; int pagina; Vec<kv_punto> v; } tz;

bool trazo_en_marcha() { return tz.hay; }

void trazo_empezar(int pagina, float x, float y) {
    tz.hay = true;
    tz.pagina = pagina;
    tz.v.vaciar();
    kv_punto p = {x, y};
    tz.v.poner(p);
    repintar();
}

void trazo_seguir(float x, float y) {
    if (!tz.hay) return;
    kv_punto p = {x, y}, u = tz.v[tz.v.n - 1];
    float z = kv_vista_zoom_actual(lec.vista);
    if (hypotf(p.x - u.x, p.y - u.y) * z < 1 || tz.v.n > 20000) return;
    tz.v.poner(p);
    repintar();
}

void trazo_acabar(bool vale) {
    if (!tz.hay) return;
    tz.hay = false;
    repintar();
    if (!vale || !tz.v.n) return;
    /* los que se hacen seguidos, con el mismo color y en la misma página, son una sola anotación */
    Ficha *f = dibujo;
    Nota *de = f && !f->antes && !f->en_marcha ? f->ahora : nullptr;
    if (de && (de->pagina != tz.pagina || de->color != lec.lapiz)) de = nullptr;
    Nota *n = otra(de);
    int k = de ? de->n_puntos : 0, j = de ? de->n_tramos : 0;
    n->puntos = static_cast<kv_punto *>(repedir(n->puntos, size_t(k + tz.v.n) * sizeof(kv_punto)));
    memcpy(n->puntos + k, tz.v.v, size_t(tz.v.n) * sizeof(kv_punto));
    n->tramos = static_cast<int *>(repedir(n->tramos, size_t(j + 1) * sizeof(int)));
    n->tramos[j] = tz.v.n;
    n->n_puntos = k + tz.v.n;
    n->n_tramos = j + 1;
    n->pagina = tz.pagina;
    n->clase = KV_NOTA_TRAZO;
    n->color = lec.lapiz;
    n->opacidad = 1;
    n->grosor = 2;
    n->recolorea = true;
    medir_caja(n, 1);
    if (de) poner(f, n);
    else {
        f = anadir(n);
        dibujo = f;
    }
}

void trazo_otro() { dibujo = nullptr; }

bool borrar_en(int pagina, float x, float y, float margen) {
    Ficha *f = nota_en(pagina, x, y, margen / kv_vista_zoom_actual(lec.vista));
    if (!f || !f->ahora || f->ahora->clase != KV_NOTA_TRAZO || (f->antes && !f->id)) return false;
    dibujo = nullptr;
    poner(f, nullptr);
    return true;
}

/* ==================== Dibujar lo pendiente ==================== */

static kv_tema tema;
static uint32_t papel;
static bool noche;
static D2D1_COLOR_F tono(uint32_t c) { return rgb(kv_tema_color(tema, c)); }

/* Suave y pasando por todos los puntos (Catmull-Rom) */
static void curva(ID2D1GeometrySink *s, const kv_punto *v, int n) {
    if (n < 1) return;
    s->BeginFigure(D2D1::Point2F(v[0].x, v[0].y), D2D1_FIGURE_BEGIN_HOLLOW);
    if (n == 1) s->AddLine(D2D1::Point2F(v[0].x + 0.01f, v[0].y));
    for (int i = 0; i + 1 < n; i++) {
        kv_punto o = v[mayor(0, i - 1)], p = v[i], q = v[i + 1], u = v[menor(n - 1, i + 2)];
        s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(p.x + (q.x - o.x) / 6, p.y + (q.y - o.y) / 6),
                                         D2D1::Point2F(q.x - (u.x - p.x) / 6, q.y - (u.y - p.y) / 6), D2D1::Point2F(q.x, q.y)));
    }
    s->EndFigure(D2D1_FIGURE_END_OPEN);
}

template <class F> static ID2D1PathGeometry *geometria(F f) {
    ID2D1PathGeometry *g = nullptr;
    ID2D1GeometrySink *s = nullptr;
    if (FAILED(fabrica()->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return g;
    s->SetFillMode(D2D1_FILL_MODE_WINDING);
    f(s);
    s->Close();
    s->Release();
    return g;
}

static ID2D1StrokeStyle *trazo_redondo() {
    static ID2D1StrokeStyle *r;
    if (!r) fabrica()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &r);
    return r;
}

static void trazar(const kv_punto *v, const int *tramos, int n_tramos, int n, D2D1_COLOR_F c, float grosor) {
    ID2D1PathGeometry *g = geometria([&](ID2D1GeometrySink *s) {
        if (!n_tramos) curva(s, v, n);
        for (int t = 0, i = 0; t < n_tramos; i += tramos[t++]) curva(s, v + i, tramos[t]);
    });
    if (!g) return;
    vt.d->DrawGeometry(g, pincel(c), grosor, trazo_redondo());
    g->Release();
}

static uint32_t mezcla(const Nota *n) {
    uint32_t r = 0;
    for (int i = 16; i >= 0; i -= 8) r |= uint32_t(255 * (1 - n->opacidad) + float(n->color >> i & 255) * n->opacidad + 0.5f) << i;
    return r;
}

/* Un resaltado tiñe el papel y deja el texto: el color más oscuro de los dos, o el más claro con la página en negro */
static void resaltar(const Nota *n) {
    ID2D1PathGeometry *g = geometria([&](ID2D1GeometrySink *s) { /* de una vez: donde se tocan no se tiñe dos veces */
        for (int i = 0; i < n->n_cuadros; i++) {
            const kv_cuad &q = n->cuadros[i];
            s->BeginFigure(D2D1::Point2F(q.x[0], q.y[0]), D2D1_FIGURE_BEGIN_FILLED);
            for (int k = 1; k < 4; k++) s->AddLine(D2D1::Point2F(q.x[k], q.y[k]));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
        }
    });
    if (!g) return;
    vt.d->SetPrimitiveBlend(noche ? MEZCLA_MAX : D2D1_PRIMITIVE_BLEND_MIN);
    vt.d->FillGeometry(g, pincel(tono(mezcla(n))));
    vt.d->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    g->Release();
}

static void icono(const Nota *n, D2D1_COLOR_F c, uint32_t base) {
    static ID2D1PathGeometry *bocadillo, *lineas;
    if (!bocadillo) {
        bocadillo = trazado("M4,1L16,1C17.7,1 19,2.3 19,4L19,11C19,12.7 17.7,14 16,14L10,14L5,19L5,14L4,14C2.3,14 1,12.7 1,11L1,4C1,2.3 2.3,1 4,1z");
        lineas = trazado("M5,4.7L15,4.7M5,7.5L15,7.5M5,10.3L11,10.3");
    }
    D2D1_MATRIX_3X2_F m;
    vt.d->GetTransform(&m);
    vt.d->SetTransform(D2D1::Matrix3x2F::Scale((n->caja.x1 - n->caja.x0) / 20, (n->caja.y1 - n->caja.y0) / 20) *
                       D2D1::Matrix3x2F::Translation(n->caja.x0, n->caja.y0) * *D2D1::Matrix3x2F::ReinterpretBaseType(&m));
    uint32_t b = 0;
    for (int i = 16; i >= 0; i -= 8) b |= uint32_t(float(base >> i & 255) * 0.45f) << i;
    vt.d->FillGeometry(bocadillo, pincel(c));
    vt.d->DrawGeometry(bocadillo, pincel(tono(b)), 1, trazo_redondo());
    vt.d->DrawGeometry(lineas, pincel(tono(b)), 1, trazo_redondo());
    vt.d->SetTransform(m);
}

/* `rgb_` -1: del color del papel, para taparla. `encima`: hay otra igual debajo, y no debe asomar su borde. */
static void dibujar(const Nota *n, int rgb_, float zoom, bool encima) {
    D2D1_COLOR_F c = rgb_ < 0 ? rgb(papel) : tono(uint32_t(rgb_));
    float mas = encima ? 1 / zoom : 0;
    if (n->clase == KV_NOTA_RESALTADO) resaltar(n);
    else if (n->clase == KV_NOTA_ICONO) icono(n, c, uint32_t(mayor(rgb_, 0)));
    else if (n->clase == KV_NOTA_TRAZO) trazar(n->puntos, n->tramos, n->n_tramos, n->n_puntos, c, n->grosor + mas);
    else {
        float u = n->clase == KV_NOTA_SUBRAYADO ? 0.08f : 0.42f;
        for (int i = 0; i < n->n_cuadros; i++) {
            const kv_cuad &q = n->cuadros[i];
            float alto = hypotf(q.x[0] - q.x[3], q.y[0] - q.y[3]);
            vt.d->DrawLine(D2D1::Point2F(q.x[3] + u * (q.x[0] - q.x[3]), q.y[3] + u * (q.y[0] - q.y[3])),
                           D2D1::Point2F(q.x[2] + u * (q.x[1] - q.x[2]), q.y[2] + u * (q.y[1] - q.y[2])), pincel(c), mayor(alto * 0.06f, 0.5f) + mas);
        }
    }
}

/* Una del documento forma parte del dibujo de la página: quitarla o cambiarla es taparla hasta que se guarde */
static void cambiada(const Nota *n, const Nota *ahora, float zoom) {
    if (ahora && ahora->color == n->color) return;
    bool tapable = completa(n) && n->clase != KV_NOTA_RESALTADO && n->clase != KV_NOTA_ICONO;
    if (tapable) {
        dibujar(n, ahora ? ahora->color : -1, zoom, true);
        return;
    }
    if (n->clase == KV_NOTA_ICONO && ahora) {
        dibujar(ahora, ahora->color, zoom, true);
        return;
    }
    D2D1_RECT_F c = D2D1::RectF(n->caja.x0, n->caja.y0, n->caja.x1, n->caja.y1);
    if (!ahora) vt.d->FillRectangle(c, pincel(rgb(papel, 0.75f)));
    static ID2D1StrokeStyle *rayas;
    if (!rayas) {
        const float r[] = {4, 3};
        fabrica()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10, D2D1_DASH_STYLE_CUSTOM), r, 2, &rayas);
    }
    if (ahora && n->clase == KV_NOTA_RESALTADO) {
        /* debajo está el color viejo y no se puede quitar: el nuevo se enseña como un marco alrededor de cada renglón */
        for (int i = 0; i < n->n_cuadros; i++) {
            const kv_cuad &q = n->cuadros[i];
            vt.d->DrawRectangle(D2D1::RectF(q.x[0], q.y[0], q.x[2], q.y[2]), pincel(tono(uint32_t(ahora->color))), 3 / zoom);
        }
        return;
    }
    vt.d->DrawRectangle(c, pincel(tono(ahora ? uint32_t(ahora->color) : 0x808080)), (ahora ? 4 : 1.5f) / zoom, ahora ? nullptr : rayas);
}

void notas_dibujar(int pagina, const D2D1_MATRIX_3X2_F &, float zoom) {
    tema = kv_tema(ajustes.color_pagina);
    noche = kv_tema_es_oscuro(tema);
    papel = kv_tema_color(tema, 0xffffff);
    for (Ficha *f : fichas) {
        if (!pendiente(f) || (f->ahora ? f->ahora : f->antes)->pagina != pagina) continue;
        if (f->antes) cambiada(f->antes, f->ahora, zoom);
        else dibujar(f->ahora, f->ahora->color, zoom, false);
    }
    if (tz.hay && tz.pagina == pagina) trazar(tz.v.v, nullptr, 0, tz.v.n, tono(uint32_t(lec.lapiz)), 2);
}

/* ==================== Para guardar ==================== */

Edicion::~Edicion() {
    for (kv_cambio &c : campos) free(const_cast<char *>(c.valor));
    for (kv_nota_nueva &n : nuevas) {
        free(const_cast<char *>(n.texto));
        free(const_cast<kv_cuad *>(n.cuadros));
        free(const_cast<kv_punto *>(n.puntos));
        free(const_cast<int *>(n.tramos));
    }
    for (kv_nota_cambio &n : notas) free(const_cast<char *>(n.texto));
    free(ids);
}

bool edicion_hay() {
    for (Ficha *f : fichas) if (pendiente(f)) return true;
    return campos_cambiados().n > 0;
}

static Edicion *llenar() {
    Edicion *e = new Edicion();
    for (Ficha *f : fichas) {
        if (!pendiente(f)) continue;
        Nota *a = f->antes, *n = f->ahora;
        bool rehace = a && n && !mismo_dibujo(a, n);
        if (n && (!a || rehace)) {
            kv_nota_nueva &q = e->nuevas.mas();
            q.pagina = n->pagina;
            q.clase = kv_nota_clase(n->clase);
            q.color = n->color;
            q.opacidad = n->opacidad;
            q.texto = n->texto.vacio() ? nullptr : a8(n->texto);
            q.cuadros = copia(n->cuadros, n->n_cuadros);
            q.n_cuadros = n->n_cuadros;
            q.caja = n->caja;
            q.puntos = copia(n->puntos, n->n_puntos);
            q.n_puntos = n->n_puntos;
            q.tramos = copia(n->tramos, n->n_tramos);
            q.n_tramos = n->n_tramos;
            q.grosor = n->grosor;
        }
        if (!a) continue;
        kv_nota_cambio &c = e->notas.mas();
        c.pagina = a->pagina;
        c.id = f->id;
        c.color = -1;
        c.borrar = !n || rehace;
        if (c.borrar) continue;
        if (n->color != a->color) c.color = n->color;
        if (wcscmp(n->texto, a->texto)) c.texto = a8(n->texto);
    }
    e->ids = static_cast<int *>(pedir(size_t(e->nuevas.n + 1) * sizeof(int)));
    return e;
}

/* Lo mismo, solo para mirarlo: imprimir con los cambios */
Edicion *edicion_foto() {
    Edicion *e = llenar();
    campos_foto(*e, false);
    return e;
}

Edicion *edicion_hacer() {
    Edicion *e = llenar();
    campos_foto(*e, true);
    dibujo = nullptr;
    for (Ficha *f : fichas) {
        f->en_marcha = pendiente(f);
        f->guardandose = f->ahora;
    }
    return e;
}

/* El documento abierto ya las tiene. `ids`, en el orden de `nuevas`. */
void edicion_hecha(const int *ids) {
    int k = 0;
    for (Ficha *f : fichas) {
        if (!f->en_marcha) continue;
        Nota *n = f->guardandose;
        if (!n) f->id = 0;
        else if (!f->antes || !mismo_dibujo(f->antes, n)) f->id = ids[k++];
        f->antes = n;
    }
    campos_guardados(true);
    for (Ficha *f : fichas) f->en_marcha = false;
}

void edicion_no() {
    for (Ficha *f : fichas) f->en_marcha = false;
    campos_guardados(false);
}

void edicion_olvidar() {
    for (Ficha *f : fichas) delete f;
    fichas.vaciar();
    for (Nota *n : notas) {
        free(n->cuadros);
        free(n->puntos);
        free(n->tramos);
        delete n;
    }
    notas.vaciar();
    pasos.vaciar();
    hechos = 0;
    dibujo = vista = nullptr;
    esc.f = nullptr;
    tz.hay = false;
    campos_olvidar();
}
