/* SPDX-License-Identifier: AGPL-3.0-only */
/* El documento abierto: leerlo, enseñarlo y cambiarlo. */
#ifndef LECTOR_H
#define LECTOR_H

#include "ajustes.h"
#include "ventana.h"

/* ==================== Documento (documento.cpp) ==================== */

/* De qué fichero viene y cómo estaba, para no escribir encima de lo que haya hecho otro */
struct Huella { uint64_t disco, fichero, tam, fecha; };
bool fichero_huella(const wchar_t *ruta, Huella *h);

struct Doc {
    Huella huella;
    kv_doc *d;
    kv_teselas *teselas;
    volatile LONG usos;        /* trabajos que lo están leyendo */
    int paginas;
    bool guardable;            /* se le pueden guardar cambios */
    bool protegido;            /* se ha abierto con contraseña: de lo que contiene no se guarda nada */
    bool capas;
    char **etiquetas;          /* NULL si ninguna página tiene */
    kv_adjunto *adjuntos; int n_adjuntos; /* los del documento */
    int firmas;                /* cuántas; -1: aún no se sabe */
    unsigned graficos;         /* la `perdida` en que se hicieron las teselas */
    bool cambio_dicho;
};
/* Lo abre. Con `de`, un fichero que viene de ese, sin volver a pedir la contraseña. Bloquea. */
Doc *doc_abrir(const wchar_t *ruta, const char *clave, const Doc *de, kv_err *e);
/* Cuando nadie lo use, en otro hilo; `cerrado`, si lo hay, se activa en cuanto está, antes que `despues` */
void doc_cerrar(Doc *d, void (*despues)(void *) = nullptr, void *ctx = nullptr, HANDLE cerrado = nullptr);
void doc_teselas(Doc *d);                 /* las crea, o las vuelve a crear si se ha perdido la tarjeta gráfica */
Txt etiqueta(const Doc *d, int pagina);   /* «iv», o su número */
inline void doc_tomar(Doc *d) { InterlockedIncrement(&d->usos); }
inline void doc_dejar(Doc *d) { InterlockedDecrement(&d->usos); }

/* Textura de una tesela. La memoria la llena un hilo de dibujo; pasa a la tarjeta la primera vez que se enseña. */
struct Textura { int w, h; uint8_t *px; ID2D1Bitmap *b; unsigned de; };
ID2D1Bitmap *textura(Textura *t);

/* Lo que se lee de una página para usarla: texto, enlaces, campos, notas y adjuntos */
struct Pag {
    int pagina;
    unsigned usada;
    const kv_texto *texto;
    kv_enlace *enlaces; int n_enlaces;
    kv_enlace *escritos; int n_escritos;  /* las direcciones que solo son texto */
    kv_campo *campos; int n_campos;
    kv_nota *notas; int n_notas;
    kv_adjunto *adjuntos; int n_adjuntos;
};
Pag *pag(int pagina);                     /* NULL si aún no está */
void pags_pedir(const int *paginas, int n); /* las que se ven: se leen las que falten */
void pags_vaciar();

/* ==================== Notas (notas.cpp) ==================== */

/* Una anotación, del documento o nueva. No cambia nunca: al editarla se hace otra. */
struct Nota {
    int pagina, clase, id, color;
    float opacidad, grosor;
    kv_rect caja;
    Txt autor, texto, fecha;
    kv_cuad *cuadros; int n_cuadros;
    kv_punto *puntos; int n_puntos;
    int *tramos; int n_tramos;
    bool recolorea;
};
/* Una anotación de principio a fin: cómo está en el documento abierto y cómo se quiere */
struct Ficha { Nota *antes, *ahora, *guardandose; int id; bool en_marcha; };

/* Un campo cambiado. Un campo es su nombre: puede estar en varias páginas o ser un grupo del que se marca uno. */
struct Cambio { Txt clave, valor; int id; bool marcable, marca, original; };

/* Lo que se escribe al guardar, copiado, para poder seguir cambiando cosas mientras tanto */
struct Edicion {
    Vec<kv_cambio> campos;
    Vec<kv_nota_nueva> nuevas;
    Vec<kv_nota_cambio> notas;
    int *ids;
    ~Edicion();
};
Edicion *edicion_hacer();                 /* después, edicion_hecha() o edicion_no() */
Edicion *edicion_foto();                  /* para imprimir: no hay nada que hacer después */
void edicion_hecha(const int *ids);
void edicion_no();
bool edicion_hay();                       /* cambios que no están en el documento abierto */
void edicion_olvidar();
bool edicion_puede(bool rehacer);

Nota *nota_ahora(const kv_nota &n, int pagina, Ficha **f); /* cómo ha quedado una del documento; NULL si no se ha tocado */
Ficha *ficha_de(const kv_nota &n, int pagina);
Ficha *nota_en(int pagina, float x, float y, float margen);
void notas_dibujar(int pagina, const D2D1_MATRIX_3X2_F &m, float zoom);
void nota_marcar(int clase, int color);   /* lo seleccionado */
void nota_comentar();
void nota_a_medias();                     /* si se está escribiendo una, la da por hecha */
void nota_poner(int pagina, float x, float y);
void nota_ver(Ficha *f);
void nota_orden(int orden, intptr_t dato);
void trazo_empezar(int pagina, float x, float y);
void trazo_seguir(float x, float y);
void trazo_acabar(bool vale);
void trazo_otro();                        /* el siguiente será otra anotación */
bool trazo_en_marcha();
bool borrar_en(int pagina, float x, float y, float margen); /* la goma: quita el trazo entero */
void deshacer(bool rehacer);
Txt nota_nombre(int clase, const wchar_t *autor);

/* Formularios (formulario.cpp) */
bool campo_rellenable(const kv_campo &c);
Txt campo_etiqueta(const kv_campo &c);
Txt campo_valor(const kv_campo &c);
bool campo_marcado(const kv_campo &c);
void campos_dibujar(int pagina);
bool campo_usar(int pagina, int id);      /* pulsarlo */
void campo_montar(float x, float y, float w);
void campo_seguir(int paso);
void campo_acabar();
bool campo_abierto();
void campo_opcion(int i);
const Vec<Cambio> &campos_cambiados();
void campos_guardados(bool bien);
void campos_foto(Edicion &e, bool se_guarda);
void campos_olvidar();
void campos_otro_doc();                   /* el documento es el recién guardado */

/* ==================== Guardar (guardar.cpp) ==================== */

void guardar();                           /* en su sitio, o una copia si no se puede */
void guardar_copia();
bool guardando();
void con_cambios(Id seguir_sin, void (*seguir)()); /* si hay cambios, pregunta antes */
bool guardar_a_medias();                  /* lo que se ve está en un temporal que no se ha podido llevar a su sitio */
void guardar_olvidar();

/* ==================== El lector (lector.cpp, vista.cpp) ==================== */

enum { M_LEER, M_LAPIZ, M_NOTA };
struct Lector {
    Txt ruta, nombre;
    int64_t tam;
    Doc *doc;                  /* NULL mientras se abre o si no se ha podido */
    Doc *viejo;                /* el de antes de guardar, debajo hasta que el nuevo esté dibujado */
    double viejo_hasta;
    kv_vista *vista;
    Reciente ficha;            /* lo que se recuerda de él */
    kv_err error;
    double abriendo;           /* desde cuándo; 0: ya no */
    D2D1_RECT_F sitio;         /* dónde va el documento, en lógicos */
    int px, py, pw, ph;        /* lo mismo en píxeles */
    kv_hoja hojas[64];
    int n_hojas, visibles;
    /* moverse */
    double pendiente_x, pendiente_y, vx, vy;
    double zoom_meta, zoom_x, zoom_y;
    bool gesto;
    int volver_a;              /* página del botón «Volver a»; -1 */
    double volver_hasta;
    double quieto_desde;       /* para esconder la barra al desplazarse */
    bool barra_fuera;
    /* selección, entre dos sitios: ancla y cursor */
    int sa_p, sa_i, sc_p, sc_i;
    bool sel;
    int mano, lapiz;
    bool presenta;
};
extern Lector lec;

void lector_abrir(const wchar_t *ruta, const char *clave = nullptr);
void otra_ventana(const wchar_t *ruta);   /* en otro proceso */
void abrir_ruta(const wchar_t *ruta);     /* en esta ventana si está libre; si no, en otra */
void lector_cerrar();                     /* vuelve al inicio */
void lector_apuntar(bool ya);             /* recuerda por dónde va */
bool lector_puede_cerrar_ya();
void lector_fotograma();
void lector_cambiado();                   /* si otro programa ha cambiado el fichero, lo dice una vez */
void lector_descansar();
void lector_completa(bool si);
bool lector_tecla(WPARAM k, bool ctrl, bool mayus, bool alt);
void lector_deslizador(unsigned id, float v, bool fin);
void lector_relevar(Doc *nuevo);
void lector_portada();                    /* rehace la de la lista de recientes */
void lector_cambian_las_notas();
void lector_cambian_las_capas();

/* vista.cpp */
void vista_empezar();
void vista_modo();                        /* pone la disposición y el giro elegidos */
void vista_medidas(D2D1_RECT_F sitio);
void vista_dibujar(const Pieza &p);
void vista_ir_pagina(int p, bool salto);
void vista_ir(const kv_destino &d);
void vista_mostrar(int pagina, kv_rect caja);
void vista_zoom(double factor, bool suave = true);
void vista_ajustar(kv_ajuste a);
void vista_ajuste_base();
void vista_quieta();
void vista_apuntar(Reciente &r);
void vista_recordar(const Reciente &r);
void lector_raton(int que, float x, float y, int clics, bool mayus);
void lector_menu(float x, float y);
void lector_rueda(float x, float y, float dx, float dy, bool ctrl);
void lector_dedos(int que, float ax, float ay, float bx, float by, int n, bool lapiz, bool goma);
LPCWSTR lector_cursor();
bool a_pagina(float x, float y, int *pagina, float *px, float *py); /* de la ventana, en lógicos */
D2D1_RECT_F caja_en_ventana(int pagina, kv_rect c);                 /* en lógicos */
void seleccion_quitar();
bool seleccion_en(int pagina, int *desde, int *hasta);
struct Tramo { int p0, i0, p1, i1; };     /* de una página y un carácter a otros */
Tramo seleccion_tramo();
void seleccion_todo(bool solo_pagina);
Txt seleccion_texto(int tope);            /* bloquea si hay páginas sin leer; tope 0: sin tope */
void seleccion_copiar();
void seleccion_menu(float x, float y);
void pulsar_enlace(const kv_enlace &e);
void enlace_preguntar(const char *uri);
void pantalla_despierta();

/* Búsqueda (busqueda.cpp) */
void busqueda_abrir(const wchar_t *s);
void busqueda_cerrar();
bool busqueda_abierta();
void busqueda_otra_vez();                 /* ha cambiado el documento o las capas */
void busqueda_paso(int sentido);
void busqueda_aviso(int que);
void busqueda_montar(float x, float y, float w);
void busqueda_dibujar(int pagina, void (*cuadro)(const kv_cuad &q, D2D1_COLOR_F c));
void busqueda_opcion(int cual);
void busqueda_menu(float x, float y);

/* Panel lateral y hojas (panel.cpp) */
void panel_montar(D2D1_RECT_F c);
void panel_soltar();
void panel_a_la_vista();
bool panel_orden(int orden, intptr_t dato);
void hoja_ajustes();
void hoja_capas();
void hoja_adjuntos();
void hoja_propiedades();
void hoja_firmas();                       /* firmas.cpp */
void firma_ver(int i);
void hoja_atajos();
bool hoja_orden(int orden, intptr_t dato);
Txt fecha_dicha(const wchar_t *iso);      /* como las escribe Windows */
void adjunto_guardar(int id, const wchar_t *nombre);

/* Imprimir (imprimir.cpp) */
void imprimir();
void imprimir_en(HDC dc, int una, const struct tagPRINTPAGERANGE *v, int n);
bool imprimiendo();
void imprimir_cancelar();

/* Inicio y acerca de */
const wchar_t *reciente_ruta(int i);
void reciente_menu(int i, bool en_puntero);
void reciente_fuera(int i);
bool acerca_atras();

void dedo_en(int que, unsigned id, float x, float y, bool lapiz, bool goma);

#endif
