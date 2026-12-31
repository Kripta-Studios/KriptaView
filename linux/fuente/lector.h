/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef LECTOR_H
#define LECTOR_H

#include <gtk/gtk.h>
#include "kv.h"
#include "sitio.h"

#define KV_ID "com.kriptastudios.KriptaView"
#define KV_ICONO "/com/kriptastudios/KriptaView/icono.svg"
#define MIB (1024u * 1024u)
#define TOPE_TESELAS (96 * MIB)
#define GROSOR_LAPIZ 2.f

typedef struct ventana ventana;
typedef struct documento documento;
typedef struct avisador avisador;
typedef struct capa capa;
typedef struct lectura lectura;
typedef struct foto_edicion foto_edicion;
typedef struct capas_pdf capas_pdf;

/* Los textos se escriben en español. traducir() da el inglés si es el idioma del escritorio. */
const char *traducir(const char *es) __attribute__((format_arg(1)));
#define T(s) traducir(s)

/* Lo que se recuerda de un documento. */
typedef struct reciente {
    char *ruta, *nombre;
    gint64 tam, fecha;           /* bytes; segundos desde 1970 */
    int paginas, pagina;
    float x, y, zoom;            /* punto de la página que quedaba arriba; zoom, solo con KV_LIBRE */
    kv_ajuste ajuste;
    int giro, columnas;          /* columnas 0: aún no se ha abierto con esta versión */
    kv_modo modo;
    bool portada, visible;
} reciente;

/* Qué hacer cuando los cambios ya están a salvo o se han descartado. */
typedef enum tras_guardar { SEGUIR, CERRAR_VENTANA, IR_AL_INICIO, ENSENAR_CARPETA } tras_guardar;

typedef struct panel_capas {
    GtkWidget *panel, *arbol, *reponer;
    GtkTreeIter *filas, niveles[48], otras;
    guint completar;
    int hasta, nivel;
    bool aparte;
} panel_capas;

typedef struct panel_adjuntos {
    GtkWidget *panel, *lista, *estado, *guardar;
    GCancellable *consulta;
    struct lote_adjuntos *lote;
    gint64 proximo_aviso;
    guint completar;
    int siguiente, total;
    bool terminado;
} panel_adjuntos;

typedef struct cursor { int pagina, posicion; } cursor;
typedef struct tactil {
    GtkGesture *larga;
    GtkWidget *acciones;
    guint alternar;
    bool tiradores, moviendo, palabra;
    cursor inicio, fin;
} tactil;

/* Captura inmutable de la imagen insertada. El historial y los trabajos
 * de guardado comparten los bytes. Solo el lienzo usa la vista reducida. */
typedef struct imagen_nota {
    gint refs;
    GBytes *datos;
    kv_imagen original;
    int ancho, alto;
    cairo_surface_t *vista;
} imagen_nota;

typedef struct ubicacion ubicacion;

typedef struct anotador {
    ubicacion *pos;
    GtkWidget *herramientas, *ajuste, *coordenadas, *escalar, *aceptar;
    GtkWidget *alternar, *barra, *indicacion, *color, *muestra, *editor, *insertar;
    GtkWidget *util[KV_NOTA_TRAZO+1], *deshacer, *rehacer, *mover, *cerrar;
    kv_nota_clase activo;
    int colores[KV_NOTA_TRAZO+1];
    bool ajustando, seleccion_tactil, temporal;
    GArray *trazo;
    bool goma;                   /* la del lápiz, apoyada; dónde estaba */
    double goma_x, goma_y;
    int pagina;
    GCancellable *pendiente;
} anotador;

struct capa {
    gint refs;
    int pagina;
    guint64 uso;
    const kv_texto *texto;
    char *etiqueta;
    kv_enlace *enlaces, *automaticos;
    kv_nota *notas;
    GArray *notas_visibles;
    GPtrArray *tinta_movida;
    guint64 revision_notas;
    kv_campo *campos;
    struct rotulo_campo *rotulos;
    kv_adjunto *adjuntos;
    int n_enlaces, n_pdf, n_notas, n_campos, n_adjuntos;
};

struct documento {
    int refs;
    kv_doc *pdf;
    kv_vista *vista;
    kv_teselas *teselas;
    avisador *avisos;
    char *ruta, *ultima_copia;
    int64_t version_firmada; /* bytes cubiertos por la firma, cero en el fichero actual */
    bool consultando_firmas;
    int paginas;
    kv_modo modo;
    int columnas;
    bool portada;
    kv_tema tema;
    GArray *marcas;
    struct marcadores *registro;
    bool indice_pedido;
    bool capas_pedidas;
    capas_pdf *opcionales;
    kv_entrada *indice;
    int n_indice;
    capa *capas[8];
    guint64 usos;
    int en_curso[2];
    kv_busqueda *busqueda;
    GHashTable *cambios, *calculados;
    guint64 revision_campos, version_campos;
    bool calculando, aviso_calculo;
    GPtrArray *apuntes;
    GQueue deshacer, rehacer;
    guint64 revision, secuencia, aspecto, aspecto_visible;
    guint64 guardada, en_sitio; /* la última a salvo, aunque sea en una copia, y la última en su propio fichero */
    int tras;                   /* tras_guardar: lo que se ha pedido mientras se guardaba */
    bool firma_aceptada;        /* ya se sabe que está firmado y se guarda aun así */
    bool marcas_traidas;        /* los marcadores son los de donde estaba antes */
    kv_doc *fondo;
    struct fondo *relevo;
    kv_err guardable;
    int id_apunte;
    bool guardando, preparando_fondo, extrayendo, copia_aparte;
    huella huella;
    char *ruta_antes;    /* donde estaba el mismo documento, si se ha movido */
    reciente *recuerdo;  /* por dónde se iba; se gasta al abrir */
    gint64 abierto_en;
    bool apuntable, protegido, escribible, doble; /* doble: dos páginas elegidas, no por ser ancha la ventana */
    bool con_portada;    /* ya se ha pedido la de esta apertura */
    bool letras_dichas;  /* ya se ha avisado de que faltan letras de Asia */
    bool cambio_dicho;   /* ya se ha avisado de que otro programa lo ha cambiado */
    char **etiquetas;    /* una por página, o NULL si son sus números */
};

struct ventana {
    int refs;
    GtkWidget *marco, *barra, *herramientas, *hoja, *pagina, *total, *zoom, *pasos[2];
    GtkWidget *pila, *inicio, *recientes, *espera, *aviso, *mensaje;
    GtkWidget *horizontal, *vertical, *menu, *abrir_copia, *reabrir, *organizador, *firmas;
    GtkWidget *lateral, *alternar_panel, *pestanas, *paneles, *miniaturas, *indice, *marcas;
    panel_capas opcionales;
    panel_adjuntos adjuntos;
    GtkWidget *sin_indice, *sin_marcas;
    GtkWidget *lupa, *guardar, *boton_firmas, *buscar, *consulta, *resultado, *previo, *proximo, *opciones[3];
    anotador notas;
    lectura *lector;
    guint id_lectura;
    kv_hallazgo actual;
    int origen_busqueda, total_resultados, resultado_elegido, pasos_pendientes;
    bool mostrar_resultado, buscando, falta_memoria;
    guint espera_busqueda;
    cursor ancla, extremo;
    tactil dedo;
    bool seleccionando, seleccion, pulsado, toque_breve, palabra_elegida;
    double toque_x, toque_y;
    double pulsado_x, pulsado_y, puntero_x, puntero_y;
    guint auto_scroll, recuperar_texto;
    GdkCursorType cursor_actual;
    GCancellable *copia_pendiente;
    GtkAdjustment *mini_y;
    guint completar_indice;
    int indice_hasta;
    GtkTreeIter niveles[64];
    int nivel_anterior, apartado, apartado_visible;
    GtkAdjustment *x, *y;
    documento *doc;
    guint abrir_id, ocultar_id, impresiones, inhibicion, ajustar_barras, falta_id;
    int escala, ancho, alto;
    float densidad;
    bool actualizando, completa, presentacion, barra_oculta, mano, arrastre, en_gesto;
    bool completa_antes, panel_antes, dos_g, dormida;
    kv_modo modo_antes;
    kv_ajuste ajuste_antes;
    int columnas_antes, pagina_anterior;
    float zoom_antes, inicio_zoom, zoom_doble;
    double x_gesto, y_gesto, px, py, vx, vy;
    gint64 ultimo, t_pulsado, t_rueda, t_cambio;
    double rueda_acumulada;
    guint inercia, fin_gesto;
    GtkGesture *pinza, *toque, *deslizar;
    gint64 t_apertura;
    bool primera_pintura;
    /* Inicio */
    GtkWidget *rotulo, *boton_aspecto, *acerca, *vacio, *motivo;
    guint relleno;
    char *carpeta;
    /* Barras del documento */
    GtkWidget *salir, *titulo, *marcador, *flotante, *boton_zoom, *volver, *volver_texto, *etiqueta, *burbuja;
    guint apunte_id, volver_id, burbuja_id, espera_id, vigilia;
    bool flotante_oculta;
    double raton_x, raton_y;
    gint64 t_entrada;
    /* Panel que sube desde abajo */
    GtkWidget *velo, *hoja_abajo, *foco_antes;
    guint retirar_hoja;
};

/* Las tareas retienen tanto la ventana como el documento. La finalización
 * se omite si ya se cerró la ventana o se sustituyó el documento. */
typedef void (*trabajo_fn)(documento *, gpointer);
typedef void (*fin_fn)(ventana *, documento *, gpointer);
void tarea(ventana *v, documento *d, gpointer datos, trabajo_fn ejecutar, fin_fn fin, GDestroyNotify limpiar);
/* Solo dibujos que se pueden abandonar cuando sale la aplicación. */
void tarea_previa(ventana *v, documento *d, gpointer datos, trabajo_fn ejecutar, fin_fn fin, GDestroyNotify limpiar);
/* Solo para soltar recursos de dibujo. Una escritura siempre debe usar tarea(). */
void retirar_teselas(documento *d, gpointer datos, trabajo_fn ejecutar);
void dejar_ventana(ventana *v);
GtkApplication *nueva_aplicacion(void);
void letras_del_sistema(void); /* antes de abrir nada */
ventana *crear_ventana(GtkApplication *app, const char *ruta);
typedef enum modo_interfaz { INTERFAZ_SISTEMA, INTERFAZ_CLARA, INTERFAZ_OSCURA } modo_interfaz;
void iniciar_colores(GtkApplication *app);
void cargar_estilo(void);
modo_interfaz aspecto_elegido(ventana *v);
unsigned color_propio(ventana *v);
bool es_propio(kv_tema t);
/* La disposición, el papel y la pestaña valen para toda la aplicación. */
typedef struct preferencias {
    modo_interfaz interfaz;
    kv_tema papel;
    unsigned personalizado;
    kv_modo modo;
    bool doble, portada, doble_ancha;
    int pestana;
    bool modificado;
} preferencias;
preferencias *ajustes_de(ventana *v);
const GdkRGBA *color_kv(ventana *v, const char *papel);
GtkWidget *icono(const char *nombre, int lado);
void cambiar_icono(GtkWidget *w, const char *nombre);
bool pintar_trazo(cairo_t *cr, const char *nombre, double lado);
void pintar_emblema(cairo_t *cr, double lado);
void dar_clase(GtkWidget *w, const char *nombre);
/* Recientes */
void soltar_reciente(gpointer r);
reciente *buscar_reciente(const char *ruta, gint64 tam); /* bloquea la primera vez */
void poner_reciente(reciente *r, const char *antes, bool delante);
void quitar_reciente(const char *ruta);
GPtrArray *recientes_visibles(void);                     /* bloquea la primera vez */
void heredar_recientes(GPtrArray *antiguos);
bool falta_heredar(void);
void heredar_escritorio(void);
void refrescar_portadas(ventana *v);
void olvidar_recientes(void);
char *ruta_portada(const char *ruta);
void apuntar_lectura(ventana *v, bool recien_abierto);
void retomar_lectura(ventana *v, const reciente *r);
void prever_apunte(ventana *v);
void pedir_portada(ventana *v, bool del_fichero);
/* Inicio */
GtkWidget *pantalla_inicio(ventana *v);
GtkWidget *pantalla_error(ventana *v);
void mostrar_error(ventana *v, const char *razon);
void ver_documento(ventana *v);
void ver_inicio(ventana *v);
void mostrar_inicio(ventana *v);
void volver_al_inicio(ventana *v);
void en_los_inicios(const ventana *menos, void (*hacer)(ventana *));
ventana *inicio_libre(GtkApplication *app);
GtkWidget *menu_aspecto(ventana *v);
void ensenar_en_carpeta(ventana *v, const char *ruta);
char *hace_cuanto(gint64 fecha, gint64 ahora);
/* Barra de abajo */
void instalar_flotante(ventana *v, GtkOverlay *encima);
void ver_flotante(ventana *v, bool si);
void encajar_flotante(ventana *v);
void estado_flotante(ventana *v);
void raton_en_hoja(ventana *v, double x, double y);
void avisar_salto(ventana *v, int desde);
void saltar_a(ventana *v, const kv_destino *destino);
void saltar_a_pagina(ventana *v, int pagina);
void mostrar_burbuja(ventana *v);
void quitar_volver(ventana *v);
char *nombre_pagina(const documento *d, int p);
int pagina_pedida(const documento *d, const char *s);
void pedir_etiquetas(ventana *v);
void aplicar_disposicion(ventana *v, bool siempre);
/* Panel que sube desde abajo */
void instalar_hoja(ventana *v, GtkOverlay *encima);
GtkWidget *abrir_hoja(ventana *v, const char *titulo);
void cerrar_hoja(ventana *v);
bool tecla_hoja(ventana *v, guint k, bool may);
void ajustes_lectura(ventana *v);
void acerca_de(ventana *v);
/* Guardar */
void no_guardado(ventana *v, const char *razon, tras_guardar luego);
void guardar_cambios(ventana *v, tras_guardar luego);
void con_cambios(ventana *v, tras_guardar luego);
void terminar_despues(ventana *v, tras_guardar luego);
void renovar_vigilia(ventana *v);
void parar_vigilia(ventana *v);
void tema_ventana(ventana *v, GtkWidget *w);
void tema_parte(ventana *v, GtkWidget *w);
void cambiar_aspecto(ventana *v, modo_interfaz a);
kv_tema papel_inicial(ventana *v);
void cambiar_papel(ventana *v, kv_tema t);
GdkRGBA color_gdk(unsigned rgb);
int color_elegido(GtkWidget *selector);
void instalar_icono(const char *recurso);
bool hay_icono(const char *nombre);
GtkWidget *simbolo(const char *nombre, GtkIconSize tam);
GtkWidget *boton_simbolo(const char *nombre);
void dejar_documento(documento *d);
void desconectar(ventana *v);
void abrir(ventana *v, const char *ruta, const char *clave);
void abrir_copia_aparte(ventana *v);
void ver_version_firmada(ventana *v, int64_t largo, int pagina);
void comparar_firmado(ventana *v, int64_t largo);
char *nombre_del_pdf(const documento *d);
void organizar_paginas(ventana *v);
typedef void (*aceptar_clave_fn)(ventana *, const char *, gpointer);
void pedir_clave(ventana *v, const char *ruta, bool adjunto, bool reintento, aceptar_clave_fn aceptar,
                 gpointer datos, GDestroyNotify limpiar);
void olvidar_clave(char *clave);
GtkWidget *selector_pdf(GtkWindow *padre, const char *ruta, const char *titulo, const char *accion);
void cerrar_selector(GtkDialog *dlg);
void elegir(ventana *v);
void imprimir(ventana *v, const char *salida);
void propiedades(ventana *v);
void ver_firmas(ventana *v, int campo, int pagina);
void fila_de_datos(GtkGrid *g, int i, const char *titulo, const char *texto);
void cargar_recientes(ventana *v);
void preparar_oculto(GtkWidget *w);
void aviso(ventana *v, const char *mensaje);
void aviso_copia(ventana *v);
void aviso_cambiado(ventana *v);
void consultar_rasgos(ventana *v);
void actualizar(ventana *v);
void activar(ventana *v, const char *accion);
void presentar(ventana *v, bool si);
void permitir_reposo(ventana *v);
void ir_a(ventana *v, int pagina);
void paso(ventana *v, int n);
void ajustar(ventana *v, kv_ajuste a);
void desplazar(ventana *v, double dx, double dy, bool pasar);
void velocidad_rueda(ventana *v, double dy);
void configurar_entrada(ventana *v);
void detener_gestos(ventana *v);
void instalar_lienzo(ventana *v);
void color_papel(cairo_t *cr, kv_tema tema);
void unir_visible(cairo_region_t *region, double x, double y, double w, double h, const kv_fotograma *f);
bool cubre_vista(const kv_fotograma *f, const kv_pieza *p, int n);
int piezas_relevo(ventana *v, const kv_fotograma *f, kv_pieza *p, int tope);
void descartar_relevo(documento *d);
void instalar_panel(ventana *v, GtkWidget *contenido);
void ajustar_pestanas(ventana *v);
void instalar_capas_pdf(ventana *v);
void instalar_adjuntos(ventana *v);
void ofrecer_adjuntos(ventana *v);
void cargar_adjuntos(ventana *v);
void abrir_adjuntos(ventana *v);
void limpiar_adjuntos(ventana *v, bool recomenzar);
void proponer_adjunto(ventana *v, const kv_adjunto *a);
void extraer_adjunto(ventana *v, int id, const char *ruta, gint64 tope);
bool mismo_fichero(const char *original, const char *destino);
void solicitar_capas_pdf(ventana *v);
void limpiar_panel_capas(ventana *v);
void soltar_capas_pdf(documento *d);
GArray *tomar_visibilidad(documento *d);
bool aplicar_visibilidad(kv_doc *pdf, const GArray *cambios);
void cambiar_capa_fondo(documento *d, int id, bool encendida);
void actualizar_panel(ventana *v, bool seguir);
void actualizar_indice(ventana *v);
void limpiar_panel(ventana *v);
void alternar_panel(ventana *v);
void marcar_pagina(ventana *v);
void estado_marcador(ventana *v);
void renombrar_paginas(ventana *v);
bool pagina_marcada(documento *d, int p);
void leer_marcas(documento *d);
void conectar_marcas(ventana *v);
void desconectar_marcas(ventana *v);
void abrir_destino(ventana *v, const kv_destino *destino, const char *uri);
void instalar_busqueda(ventana *v, GtkWidget *contenedor);
void iniciar_busqueda(ventana *v);
void cerrar_busqueda(ventana *v);
void reiniciar_busqueda(ventana *v);
void recorrer_busqueda(ventana *v, int paso);
void actualizar_busqueda(ventana *v);
void resaltar_busqueda(ventana *v, cairo_t *cr, const capa *c);
void mostrar_hallazgo(ventana *v, const capa *c);
void solicitar_capas(ventana *v, cairo_t *cr, const kv_hoja *h, int n);
void soltar_capas(documento *d);
void soltar_capa(capa *c);
const kv_enlace *enlace_de(const capa *c, int i);
const char *clase_nota(const kv_nota *n);
bool abrir_elemento(ventana *v, double x, double y);
void extraer_capa(documento *d, capa *c);
void abrir_lectura(ventana *v, bool elementos);
void cerrar_lectura(ventana *v);
void cambiar_foco(ventana *v, bool atras);
void atajos(ventana *v);
typedef struct estado_campo {
    const char *texto;
    bool manual, cambio, editable, casilla, marcado, espera;
} estado_campo;
estado_campo consultar_campo(const documento *d, const kv_campo *k);
void refrescar_campos_lectura(ventana *v);
void recalcular(ventana *v);
void avisar_calculo(ventana *v, const capa *c);
void soltar_rotulos(capa *c);
char *describir_campo(capa *c, int indice, const documento *d);
void pintar_campos(cairo_t *cr, capa *c, const documento *d, bool presentacion);
bool completar_campos_impresos(kv_doc *pdf, const kv_pintar *p, cairo_surface_t *s);
bool pintar_hoja_impresa(kv_doc *pdf, kv_pintar p, cairo_surface_t *s);
bool permite_firma_visible(const documento *d, const kv_campo *k);
void editar_campo(ventana *v, capa *c, const kv_campo *campo);
void cambiar_campo(ventana *v, const kv_campo *campo, const char *valor);
bool hay_cambios(const documento *d);
bool esta_ocupado(const documento *d);
void acabar_salida(ventana *v, documento *d, bool bien);
char *nombre_copia(const char *ruta, const char *sufijo);
GtkWidget *selector_copia(GtkWindow *padre, const char *ruta, const char *titulo, const char *sufijo);
void guardar_copia(ventana *v, tras_guardar luego);
void guardar_en(ventana *v, const char *ruta, tras_guardar luego);
gboolean confirmar_cierre(GtkWidget *w, GdkEvent *ev, ventana *v);
GHashTable *copiar_cambios(documento *d);
kv_cambio *valores_campos(GHashTable *cambios, int *n);
void actualizar_estado(ventana *v);
bool permite_editar(ventana *v);
void antes_de_editar(documento *d);
void terminar_edicion(ventana *v, bool cambia_fondo);
void deshacer_edicion(ventana *v, bool rehacer);
void soltar_edicion(documento *d);
foto_edicion *tomar_foto(documento *d);
void soltar_foto(foto_edicion *f);
kv_err guardar_foto(documento *d, const foto_edicion *f, const char *ruta, int fd);
kv_doc *abrir_foto(documento *d, const foto_edicion *f, kv_err *error);
kv_doc *abrir_original_con_clave(documento *d, const char *clave, kv_err *error);
kv_doc *abrir_firmado(documento *d, int64_t largo, kv_err *error);
int notas_pagina(documento *d, capa *c, const kv_nota **notas);
void agregar_nota(ventana *v, const kv_nota_nueva *nota);
void agregar_notas(ventana *v, const kv_nota_nueva *notas, int n);
void modificar_nota(ventana *v, int pagina, int id, const char *texto, int color, bool borrar);
bool mover_nota(ventana *v, int pagina, int id, kv_rect caja);
void agregar_sello(ventana *v, int pagina, kv_rect caja, imagen_nota *imagen);
imagen_nota *retener_imagen(imagen_nota *im);
void soltar_imagen(imagen_nota *im);
imagen_nota *imagen_de_pixbuf(GdkPixbuf *pixbuf);
void pintar_imagen(cairo_t *cr, imagen_nota *im, kv_rect caja, double alfa);
void situar_imagen(ventana *v, imagen_nota *im, int pagina, const kv_rect *hueco);
void elegir_imagen(ventana *v);
void dibujar_firma(ventana *v, int pagina, kv_rect caja);
void cargar_imagen(ventana *v, GFile *archivo);
GtkWidget *boton_insertar(ventana *v);
bool se_puede_mover(const kv_nota *n);
bool colocando(ventana *v);
bool cancelar_posicion(ventana *v);
void interrumpir_posicion(ventana *v);
bool tecla_posicion(ventana *v, guint k, bool mayusculas);
void situar_nota(ventana *v, int pagina, int id, kv_nota_clase clase, kv_rect caja);
bool coger_nota(ventana *v, int pagina, const kv_nota *n, double x, double y, bool con_dedo);
bool pulsar_posicion(ventana *v, double x, double y);
bool arrastrar_nota(ventana *v, double x, double y, bool fin);
void dibujar_posicion(ventana *v, int pagina, cairo_t *cr, double unidad);
GtkWidget *controles_posicion(ventana *v);
bool matriz_pagina(kv_vista *a, int p, cairo_matrix_t *m);
void dibujar_apuntes(ventana *v, int pagina, cairo_t *cr, double unidad);
void dibujar_sellos(documento *d, int pagina, cairo_t *cr);
const char *disponer_texto(kv_doc *pdf, const kv_nota_nueva *q, bool colocar, kv_nota_renglones **r);
void dibujar_renglones(cairo_t *cr, const kv_nota_renglones *r, float cuerpo);
bool sobre_nota(const kv_nota *n, float x, float y, float margen);
bool limites_seleccion(ventana *v, cursor *a, cursor *b);
void instalar_anotador(ventana *v, GtkWidget *contenedor);
void estado_anotador(ventana *v);
void situar_anotador(ventana *v);
bool preparando_anotacion(ventana *v);
GCancellable *iniciar_anotacion(ventana *v);
void terminar_anotacion(ventana *v);
void cerrar_anotador(ventana *v);
bool salir_anotador(ventana *v);
void elegir_util(ventana *v, kv_nota_clase clase);
kv_nota_clase tecla_anotar(guint tecla, bool mayusculas);
void aplicar_util(ventana *v);
void editar_nota(ventana *v, int pagina, const kv_nota *nota);
void nueva_nota(ventana *v, int pagina, float x, float y, kv_nota_clase clase);
void marcar_seleccion(ventana *v, kv_nota_clase clase, int color, const char *comentario);
void comentar_seleccion(ventana *v);
bool colocar_nota(ventana *v, double x, double y);
bool iniciar_trazo(ventana *v, double x, double y);
void mover_trazo(ventana *v, double x, double y, bool fin);
void cancelar_trazo(ventana *v);
bool iniciar_goma(ventana *v, double x, double y);
void mover_goma(ventana *v, double x, double y, bool fin);
char *titulo_nota(const kv_nota *n);
char *fecha_nota(const kv_nota *n);
void menu_seleccion(ventana *v, const GdkEvent *ev);
GtkWidget *acciones_tactiles(ventana *v);
void ocultar_acciones(ventana *v);
void mostrar_acciones(ventana *v);
void pintar_tiradores(ventana *v, cairo_t *cr);
bool tocar_tirador(ventana *v, double x, double y);
bool tocar_seleccion(ventana *v, double x, double y);
void mantener_pulsado(ventana *v, double x, double y);
void parar_seleccion(ventana *v);
void cerrar_interaccion(ventana *v);
capa *capa_de(documento *d, int pagina);
void instalar_interaccion(ventana *v);
bool clic_texto(ventana *v, GdkEventButton *e);
bool mover_texto(ventana *v, GdkEventMotion *e);
bool soltar_texto(ventana *v, GdkEventButton *e);
bool quitar_seleccion(ventana *v);
void copiar_seleccion(ventana *v);
void buscar_seleccion(ventana *v);
void seleccionar_pagina(ventana *v);
void seleccionar_documento(ventana *v);
bool cancelar_copia(ventana *v);
bool encuadrar_bloque(ventana *v, double x, double y);
void pintar_rango(ventana *v, cairo_t *cr, const capa *c, int desde, int hasta);
void avisar_interfaz(void *ctx);
kv_plataforma plataforma_cairo(avisador *avisos);
GtkWidget *boton(ventana *v, const char *nombre, const char *ayuda, const char *accion);
GtkWidget *boton_icono(ventana *v, const char *nombre, const char *ayuda, const char *accion);
GtkWidget *boton_accion(ventana *v, const char *nombre, const char *rotulo, const char *ayuda, const char *accion);
void asociar_accion(GtkWidget *b, ventana *v, const char *accion);
void nombre_accesible(GtkWidget *w, const char *nombre);
void anunciar(GtkWidget *w, const char *mensaje);
void ayuda_filas(GtkWidget *arbol, int columna);
gint64 inicio_programa(void);
bool medir(void);

#endif
