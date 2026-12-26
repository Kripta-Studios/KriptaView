/* SPDX-License-Identifier: AGPL-3.0-only */
/* La ventana y las piezas con que se monta la interfaz.
 *
 * Cada fotograma se monta de nuevo la lista de piezas a la vista (montar_*), se dibuja, y con esa misma lista se
 * decide qué hay bajo el puntero, por dónde va el foco y qué ve un lector de pantalla. Lo que dura (el texto de un campo,
 * por dónde va una lista) se guarda por el nombre de la pieza, su `id`. */
#ifndef VENTANA_H
#define VENTANA_H

#include "comun.h"

enum { WM_TAREA = WM_APP + 1, WM_PINTA };

/* ==================== Colores ==================== */

enum Color {
    C_ACENTO, C_SOBRE_ACENTO, C_ACENTO_SUAVE, C_SOBRE_ACENTO_SUAVE, C_SUPERFICIE, C_ALTA, C_MAS_ALTA, C_TEXTO, C_SUAVE,
    C_CONTORNO, C_ERROR, C_MESA, C_HALLAZGO, C_HALLAZGO_ACTUAL, C_NADA
};
D2D1_COLOR_F color(int c, float alfa = 1);
D2D1_COLOR_F rgb(uint32_t c, float alfa = 1);
bool oscuro();
void tema_leer();            /* el aspecto elegido y lo que diga Windows */

/* ==================== Órdenes ==================== */

/* Lo que se puede hacer, venga de un botón, un menú, una tecla o un lector de pantalla. Las lleva mandar(). */
enum Orden {
    O_NADA, O_ABRIR, O_ABRIR_RECIENTE, O_MENU_RECIENTE, O_ASPECTO, O_PONER_ASPECTO, O_ACERCA, O_AVISO, O_CODIGO, O_ATAJOS,
    O_COMPARTIR, O_COMPARTIR_RECIENTE, O_CARPETA_RECIENTE, O_QUITAR_RECIENTE, O_MOSTRAR_CARPETA,
    O_ATRAS, O_GUARDAR, O_GUARDAR_COPIA, O_MARCADOR, O_BUSCAR, O_MAS, O_CERRAR_VENTANA,
    O_PANEL, O_PESTANA, O_IR_PAGINA, O_IR_ENTRADA, O_PLEGAR, O_QUITAR_MARCADOR, O_PEDIR_PAGINA, O_AJUSTES,
    O_ACERCAR, O_ALEJAR, O_ZOOM_MENU, O_ZOOM, O_AJUSTAR_ANCHO, O_AJUSTAR_PAGINA, O_TAM_REAL,
    O_SIGUIENTE, O_ANTERIOR, O_INICIO, O_FIN, O_SALTO_ATRAS, O_SALTO_ADELANTE, O_VOLVER,
    O_BUSCAR_SIG, O_BUSCAR_ANT, O_BUSCAR_CERRAR, O_BUSCAR_OPCIONES, O_BUSCAR_OPCION,
    O_COLOR, O_DISPOSICION, O_DOBLE_ANCHA, O_PORTADA, O_GIRAR, O_GIRAR_IZQ, O_COMPLETA,
    O_DIBUJAR, O_NOTA, O_IMPRIMIR, O_CAPAS, O_CAPA, O_CAPAS_REPONER, O_ADJUNTOS, O_ADJUNTO, O_PROPIEDADES, O_FIRMAS, O_FIRMA_VER,
    O_COPIAR, O_COPIAR_ENLACE, O_ABRIR_ENLACE, O_TODO, O_TODA_PAGINA, O_BUSCAR_SELECCION, O_RESALTAR, O_SUBRAYAR, O_TACHAR,
    O_DESHACER, O_REHACER, O_LAPIZ_COLOR, O_LAPIZ_ACABAR,
    O_NOTA_COLOR, O_NOTA_BORRAR, O_NOTA_EDITAR, O_CAMPO_OPCION, O_CAMPO_OTRO, O_CAMPO_ANT, O_CAMPO_SIG, O_CAMPO_HECHO,
    O_DIALOGO, O_CERRAR_HOJA, O_CERRAR_MENU, O_ED_CORTAR, O_ED_COPIAR, O_ED_PEGAR, O_ED_TODO, O_PRESENTAR, O_CLAVE,
    O_CONTINUO_O_PAGINA, O_UNA_O_DOS, O_CAMBIAR_COLORES
};
void mandar(int orden, intptr_t dato = 0);

/* ==================== Piezas ==================== */

enum Capa { K_BASE, K_BARRA, K_PANEL, K_HOJA, K_DIALOGO, K_MENU, K_AVISO };
enum Rol { R_NADA, R_TEXTO, R_TITULO, R_BOTON, R_OPCION, R_INTERRUPTOR, R_CASILLA, R_CAMPO, R_DESLIZADOR, R_FILA, R_DOCUMENTO, R_ESTADO };
enum {
    P_PUESTA = 1,       /* elegida o marcada */
    P_APAGADA = 2,      /* no se puede */
    P_MEDIO = 4,        /* letra seminegrita */
    P_CENTRO = 8, P_DERECHA = 16,
    P_LINEAS = 32,      /* varias líneas; si no, una, cortada */
    P_CORTE_MEDIO = 64, /* cortada por el medio */
    P_SOMBRA = 128, P_BORDE = 256,
    P_ARRIBA = 512,     /* el texto, pegado arriba */
    P_VELO = 1024,      /* se cierra lo de encima al pulsar fuera */
    P_ICONO_ARRIBA = 2048,
    P_COGIBLE = 4096    /* no hace nada al pulsarla, pero no deja pasar el clic a lo de debajo */
};
struct Pieza {
    unsigned id;               /* 0: no se le puede hacer nada */
    uint8_t capa, rol;
    int marcas;
    D2D1_RECT_F c;             /* en la ventana */
    D2D1_RECT_F ventanilla;    /* por dónde se ve, si está dentro de una lista */
    bool recortada;
    int zona;
    const wchar_t *texto;      /* lo que pone */
    const wchar_t *nombre;     /* cómo se llama para quien no la ve, y en el cuadro que sale al pararse encima */
    int icono;
    float tam;                 /* de la letra */
    int color, fondo;
    float radio;
    int orden;
    intptr_t dato;
    float margen;              /* a los lados del texto */
    float valor, tope;         /* deslizador */
    float alfa;
    void (*pinta)(const Pieza &p); /* dibujo propio, después del fondo */
};

struct Zona { /* una lista o un panel que se desplaza */
    unsigned id;
    uint8_t capa;
    D2D1_RECT_F c;
    float alto;                /* de lo que lleva dentro */
};

D2D1_RECT_F caja(float x, float y, float w, float h);
Pieza &pieza(unsigned id, int rol, D2D1_RECT_F c);
Pieza &p_texto(D2D1_RECT_F c, const wchar_t *s, float tam, int color, int marcas = 0);
Pieza &p_icono(unsigned id, float x, float y, int icono, const wchar_t *nombre, int orden, intptr_t dato = 0, float lado = 40);
Pieza &p_boton(unsigned id, D2D1_RECT_F c, const wchar_t *s, int orden, intptr_t dato = 0, bool lleno = false);
const wchar_t *dura(const wchar_t *s); /* una copia que dura lo que el montaje */
void capa(int k);                       /* las siguientes piezas van en esta */
/* Todo lo que se monte hasta zona_cerrar() se desplaza junto; las coordenadas, de la ventana y sin desplazar. */
float zona_abrir(unsigned id, D2D1_RECT_F c, float alto);
void zona_cerrar();
float zona_y(unsigned id);
void zona_poner(unsigned id, float y);
/* Mide un texto: ancho y alto que ocupa */
D2D1_SIZE_F medir(const wchar_t *s, float tam, bool medio, float ancho);

/* Nombres de las piezas que duran. Las de una lista: el de la lista más el número. */
enum {
    N_DOC = 1, N_CAMPO_BUSCAR, N_CAMPO_PAGINA, N_CAMPO_TEXTO, N_CAMPO_CLAVE, N_CAMPO_FORM, N_CAMPO_ZOOM, N_FIJAS = 100,
    N_MENU = 1 << 12, N_HOJA = 2 << 12, N_DIALOGO = 3 << 12, N_BARRA = 4 << 12, N_PANEL = 5 << 12,
    N_RECIENTES = 1 << 20, N_MINIS = 2 << 20, N_INDICE = 3 << 20, N_MARCAS = 4 << 20, N_FILAS = 5 << 20, N_PAGINA = 6 << 20
};

/* ==================== Campos de texto (campo.cpp) ==================== */

struct Campo {
    unsigned id;
    Txt s;
    int cursor, ancla;
    bool lineas, clave;
    int tope;                    /* caracteres; 0: sin tope */
    float dx, dy;                /* lo desplazado, si no cabe */
    Id pista;
    void (*al_cambiar)(Campo &c);
    void (*al_intro)(Campo &c, bool mayus);
    bool error;
};
Campo &campo(unsigned id);
void campo_poner(unsigned id, const wchar_t *s, bool todo);
void campo_pintar(const Pieza &p);
bool campo_tecla(Campo &c, WPARAM k, bool ctrl, bool mayus);
void campo_letra(Campo &c, wchar_t u);
void campo_insertar(Campo &c, const wchar_t *s); /* como si se escribiera */
void campo_pulsar(Campo &c, float x, float y, int clics, bool mayus);
void campo_arrastrar(Campo &c, float x, float y);
void campo_orden(int orden);
bool campo_cursor(const Pieza &p, D2D1_RECT_F *c); /* dónde está el cursor, para la ventana de composición */
bool portapapeles_poner(const wchar_t *s, int n);

/* ==================== La ventana ==================== */

struct Ventana {
    HWND h, mensajes;
    float escala = 1;                /* píxeles por píxel lógico */
    int pw, ph;                      /* en píxeles */
    float w, h_;                     /* en lógicos */
    ID2D1DeviceContext *d;           /* donde se dibuja */
    bool contraste, animaciones = true, encogida, completa, activa;
    unsigned foco, encima, pulsada;
    bool foco_visible, tactil;
    float mx = -1, my = -1;          /* el puntero */
    Vec<Pieza> piezas;
    Vec<Zona> zonas;
};
extern Ventana vt;

bool ventana_crear(int mostrar);
void repintar();                     /* pide otro fotograma */
void animar();                       /* pide otro detrás del que se está dibujando */
void enfocar(unsigned id, bool visible = false);
Pieza *pieza_de(unsigned id);
int capa_de_arriba();                /* la que recibe la entrada */
void ponte_completa(bool si);
void avisar(const wchar_t *s, bool largo = false); /* un aviso que se va solo */
void anunciar(const wchar_t *s);     /* solo para el lector de pantalla */
void titulo_ventana(const wchar_t *s);

/* Dibujo */
ID2D1SolidColorBrush *pincel(D2D1_COLOR_F c);
void pinta_texto(const wchar_t *s, int n, D2D1_RECT_F c, float tam, D2D1_COLOR_F col, int marcas);
void pinta_icono(int icono, float x, float y, float lado, D2D1_COLOR_F c, float giro = 0);
ID2D1PathGeometry *trazado(const char *svg); /* de SVG; Release() */
ID2D1Factory3 *fabrica();
IDWriteFactory3 *letras();
IDWriteTextFormat *formato(float tam, bool medio);
IDWriteTextLayout *componer(const wchar_t *s, int n, float tam, bool medio, float w, float h); /* Release() */
void soltar_dibujo(ID2D1Bitmap *b, unsigned de); /* `de`: la `generacion` en que se subió */
extern unsigned generacion;          /* cambia al cambiar de tarjeta gráfica: lo que hubiera en ella hay que volver a subirlo */
extern unsigned perdida;             /* cambia si se ha perdido: además, hay que volver a dibujar las teselas */
extern bool provisional;             /* se dibuja por software mientras la tarjeta se prepara: las teselas guardan sus píxeles */

/* ==================== Menús, hojas y diálogos (hojas.cpp) ==================== */

struct Opcion { Id id; Txt texto; int orden; intptr_t dato; bool puesta, apagada, raya; int circulo; const wchar_t *tecla; };
struct Menu {
    Vec<Opcion> v;
    Opcion &poner(Id id, int orden, intptr_t dato = 0, const wchar_t *tecla = nullptr);
};
Menu &menu_nuevo();
void menu_abrir(float x, float y, bool derecha = false); /* `derecha`: x es su borde derecho */
void menu_cerrar();
bool menu_abierto();
/* Panel que sube desde abajo. `montar(x, y, w)` monta el contenido y devuelve su alto. */
void hoja_abrir(Id nombre, float (*montar)(float x, float y, float w), float ancho = 640);
void hoja_cerrar();
bool hoja_abierta(float (*montar)(float, float, float) = nullptr);
/* Diálogo con uno, dos o tres botones. `al(cual)`: 0, 1, 2; el último es el que vale por Esc. */
struct Dialogo {
    Txt titulo, texto;
    Id b[3];
    int campo;                   /* N_CAMPO_*: se escribe algo; 0: no */
    float alto_campo;
    Txt error;
    bool fijo;                   /* no se cierra al pulsar fuera */
    void (*al)(int cual);
};
Dialogo &dialogo_nuevo(Id titulo, const wchar_t *texto, Id si, Id no, void (*al)(int));
void dialogo_abrir();
void dialogo_cerrar(int cual);
bool dialogo_abierto();
void dialogo_despues(void (*f)()); /* al cerrarse el que hay; nullptr: ya no */
Dialogo &dialogo();
void encima_fuera(); /* lo quita todo, sin contestar nada */
void montar_encima();
bool tecla_encima(WPARAM k, bool mayus); /* las flechas en un menú... */

/* ==================== Pantallas ==================== */

enum Pantalla { V_INICIO, V_LECTOR, V_ACERCA };
extern Pantalla pantalla;
void ir_a(Pantalla p);
void montar_inicio();
void montar_lector();
void montar_acerca();
void inicio_leer();
void acerca_abrir(int aviso);        /* 0: el resumen */
void soltados(HDROP d);
bool elegir_pdf(Txt *ruta);
bool elegir_sitio(const wchar_t *nombre, bool pdf, const wchar_t *carpeta, Txt *ruta);
void mostrar_en_carpeta(const wchar_t *ruta);
void compartir(const wchar_t *ruta);   /* y si Windows no puede, en su carpeta */

/* UI Automation (accesible.cpp) */
LRESULT accesible_mensaje(WPARAM w, LPARAM l);
void accesible_cambio();             /* se ha vuelto a montar */
void accesible_foco();
void accesible_fin();

#endif
