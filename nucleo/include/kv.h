/* SPDX-License-Identifier: AGPL-3.0-only */
/* KriptaView: núcleo común del lector (C11, sin más dependencias que el motor KriptaPDF).
 *
 * Reglas de la interfaz
 *  - Coordenadas de página: puntos (1/72"), origen arriba a la izquierda, con el /Rotate y el /UserUnit de la página
 *    ya aplicados. El giro que pide el usuario NO está incluido: lo aplica kv_vista.
 *  - Coordenadas de pantalla: píxeles físicos, origen arriba a la izquierda de la ventana del documento.
 *  - Páginas: índices desde 0.
 *  - kv_doc se puede usar desde varios hilos a la vez. kv_vista es aritmética pura, no llama nunca al motor de
 *    dibujo y es solo del hilo de interfaz. Todo lo marcado «bloquea» puede tardar: nunca desde ese hilo.
 *  - Los textos son UTF-8. Lo que devuelve memoria dice con qué función se libera. */
#ifndef KV_H
#define KV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KV_VERSION "2.3.0"

typedef struct kv_rect { float x0, y0, x1, y1; } kv_rect;
/* Cuadrilátero (el texto puede ir girado): inicio-arriba, fin-arriba, fin-abajo, inicio-abajo. */
typedef struct kv_cuad { float x[4], y[4]; } kv_cuad;

/* Documento (kv_doc.c) */

typedef struct kv_doc kv_doc;

typedef enum kv_err {
    KV_OK = 0,
    KV_E_FICHERO,      /* no existe o no se puede leer */
    KV_E_FORMATO,      /* no es un PDF o está demasiado dañado */
    KV_E_CONTRASENA,   /* cifrado: falta la contraseña o no es esa */
    KV_E_MEMORIA,
    KV_E_ARGUMENTO,
    KV_E_LETRA,        /* texto con caracteres que no se pueden escribir en el documento */
    KV_E_PROTECCION,   /* al abrir: cifrado con un certificado o de una forma que no conocemos; pedir la contraseña no sirve */
    KV_E_CAMBIADO      /* al guardar: otro programa ha cambiado el fichero, y de lo que se abrió no queda copia */
} kv_err;

/* La carpeta con las letras para los PDF que usan Helvetica, Times o Courier sin llevarlas dentro (nucleo/fuentes). Sin ella,
 * donde el sistema no tiene unas equivalentes ese texto no se ve. Una vez, antes de abrir nada. En macOS no hace falta. */
void kv_fuentes(const char *carpeta);

/* De dónde sacar una letra china, japonesa o coreana que el PDF no lleva dentro y que el motor no encuentra en las rutas que conoce.
 * Es para todo el programa, y se pone antes de abrir nada. A la función se la llama desde los hilos que dibujan, desde varios a la vez, y
 * no puede llamar al núcleo. Devuelve 1 y deja en `l` una fuente que tenga el carácter, de una de estas tres maneras; o 0 si no la hay, y ya
 * no se le pregunta más por ella en ese documento. Sin función, como si dijera siempre que no.
 *   ruta          un fichero TrueType u OpenType. Puede ser de una variable con CFF2: se le saca el peso que pide el estilo
 *   datos y n     lo mismo, en memoria; para siempre
 *   trazar        quien no puede dar un fichero dibuja las letras que tenga desde una hasta antes de otra, con kv_pluma_*. `ruta` es entonces
 *                 el nombre de la fuente, para no hacerlas dos veces */
enum { KV_LETRA_JAPONESA = 0, KV_LETRA_CHINA_SIMPLIFICADA = 1, KV_LETRA_CHINA_TRADICIONAL = 2, KV_LETRA_COREANA = 3 };
enum { KV_LETRA_NEGRITA = 1, KV_LETRA_CON_SERIFA = 4 };
typedef struct kv_pluma kv_pluma;
typedef struct kv_letra {
    char ruta[1024];           /* en UTF-8 */
    int cara;                  /* dentro de una colección */
    const uint8_t *datos;
    size_t n;
    void (*trazar)(kv_pluma *p, const struct kv_letra *l, uint32_t desde, uint32_t hasta);
} kv_letra;
typedef int (*kv_dar_letra)(int escritura, int estilo, uint32_t unicode, kv_letra *l);
void kv_fuentes_pedir(kv_dar_letra f);
/* Empieza la letra `unicode`, o, con `vertical`, su forma para escribir en vertical, que va justo detrás. A 1000 por eme, con el origen en
 * la línea de base y la y hacia arriba. Cada contorno empieza con kv_pluma_mover y se cierra solo. */
void kv_pluma_letra(kv_pluma *p, uint32_t unicode, double avance, bool vertical);
void kv_pluma_mover(kv_pluma *p, double x, double y);
void kv_pluma_linea(kv_pluma *p, double x, double y);
void kv_pluma_curva(kv_pluma *p, double x1, double y1, double x2, double y2, double x, double y);
/* De qué escrituras (1 << KV_LETRA_…) se ha quedado alguna letra sin dibujar, en lo dibujado hasta ahora, porque no hay de dónde sacarla. */
unsigned kv_doc_sin_letra(const kv_doc *d);

kv_doc *kv_doc_abrir(const char *ruta, kv_err *err);                          /* bloquea */
/* Desde un descriptor (Android). Se queda con un duplicado: quien llama cierra el suyo. */
kv_doc *kv_doc_abrir_fd(int fd, kv_err *err);                                 /* bloquea */
/* Con la contraseña, de usuario o de propietario, tras un KV_E_CONTRASENA. Si `ruta` es NULL, desde `fd`. */
kv_doc *kv_doc_abrir_clave(const char *ruta, int fd, const char *contrasena, kv_err *err); /* bloquea */
/* Un fichero que viene de `de`, guardado desde él o cambiado en el disco, sin volver a pedir la contraseña: si va cifrado,
 * entra con la clave de `de`, y si no vale, KV_E_CONTRASENA. `ruta` y `fd`, como en kv_doc_abrir_clave. */
kv_doc *kv_doc_abrir_como(const kv_doc *de, const char *ruta, int fd, kv_err *err); /* bloquea */
kv_doc *kv_doc_abrir_memoria(const uint8_t *datos, size_t n, kv_err *err);    /* bloquea; `datos` debe vivir hasta cerrar */
kv_doc *kv_doc_abrir_memoria_clave(const uint8_t *datos, size_t n, const char *contrasena, kv_err *err);
#ifdef BP_TROZOS /* solo la web */
/* Antes de abrir de memoria un PDF que aún se está bajando: `datos` es el sitio de los n bytes, y se llama a `traer` antes de leer los que
 * aún no se hayan pedido; con n = 0, hace falta el fichero entero. Con datos NULL, ya no falta nada. Uno a la vez. */
void kv_trozos(const uint8_t *datos, size_t n, void (*traer)(size_t desde, size_t n));
/* Bytes del contenido de una página como están en el fichero, sin letras ni imágenes: si tardará en dibujarse. */
size_t kv_doc_peso(kv_doc *d, int pagina);
#endif
void kv_doc_cerrar(kv_doc *d);     /* sin nadie usando `d` */
/* Otro programa ha cambiado el fichero mientras se leía de él: hay que volver a abrirlo. Las páginas que ya no están enteras
 * salen en blanco. Solo pasa con los grandes que no se han podido copiar al abrirlos. Se sabe al leer una página; aquí no se
 * lee nada, así que vale en el hilo de la interfaz. */
bool kv_doc_cambiado(const kv_doc *d);
/* Cómo era el fichero que se abrió: tamaño en bytes y fecha de modificación, desde 1970. false: no salió de un fichero. Antes de
 * sustituirlo hay que ver que sigue siendo ese. Mirar la ruta antes o después de abrir no basta: otro programa pudo acortarlo
 * justo entonces y ponerlo luego como estaba, y lo que se abrió fue lo cortado. */
bool kv_doc_fichero(const kv_doc *d, int64_t *tam, int64_t *segundos, int64_t *nanos);
/* Al empezar a cambiar algo. Si lo que hará falta para guardar solo está en el fichero, lo copia en segundo plano a un
 * temporal de `carpeta`, que desaparece al cerrar: así, aunque otro programa cambie el fichero, kv_doc_guardar puede escribir
 * los cambios sobre lo que se abrió. No bloquea, y las siguientes veces solo dice si ya se puede (true). */
bool kv_doc_asegurar(kv_doc *d, const char *carpeta);
int kv_doc_paginas(const kv_doc *d);
void kv_doc_tam(kv_doc *d, int pagina, float *ancho, float *alto); /* en puntos; nunca 0 */
/* Cuántas páginas, desde la primera, tienen ya su tamaño; las demás dan el de la primera. Donde no hay hilos (la web), sigue
 * midiendo antes unos `ms`. */
int kv_doc_medir(kv_doc *d, int ms);
void kv_doc_soltar_memoria(kv_doc *d); /* aviso de poca memoria */
void kv_doc_recoger(kv_doc *d); /* solo el tercer sitio (kv_prisa), si no se está usando */

/* Metadatos: "Title", "Author", "Subject", "Keywords", "Creator", "Producer", "CreationDate", "ModDate" y, del
 * fichero, "Version" («1.7»). De /Info y, lo que falte, de XMP. Las fechas, en ISO 8601 («2024-01-31T12:34:56+01:00», o
 * hasta donde diga: «2024»); si no se entienden, como estén escritas. NULL si no está. free(). Bloquea. */
char *kv_doc_meta(kv_doc *d, const char *clave);
/* Etiqueta de la página (/PageLabels: «iv», «A-3»...); NULL si no tiene. free(). Bloquea la primera vez; después, no. */
char *kv_doc_etiqueta(kv_doc *d, int pagina);

typedef enum kv_pixel { KV_RGBA = 0, KV_BGRA } kv_pixel;           /* orden de los bytes en memoria; alfa = 255 */

/* Los colores de la página en pantalla. Solo cambian lo que se ve: nada de lo que se guarda, se imprime o se copia. Con
 * KV_CLARO, los del documento. Los demás ponen otro papel y otra tinta y conservan el tono de los colores: gris oscuro
 * (KV_OSCURO), blanco y negro cambiados (KV_INVERTIR) o el papel que dé kv_tema_fondo_propio. */
typedef enum kv_tema { KV_CLARO = 0, KV_SEPIA, KV_OSCURO, KV_INVERTIR, KV_FONDO_PROPIO = 1 << 24 } kv_tema;
kv_tema kv_tema_fondo_propio(uint32_t rgb);        /* la tinta la pone el contraste: negra o blanca */
uint32_t kv_tema_color(kv_tema t, uint32_t rgb);   /* cómo se ve un color de la página; el papel, el de 0xFFFFFF */
bool kv_tema_es_oscuro(kv_tema t);                 /* ¿texto claro sobre papel oscuro? */

/* Un dibujo no se puede interrumpir y los hay de minutos; en un documento caben dos a la vez. Los que no son lo que se está
 * mirando van de uno en uno, para que quede sitio: KV_MINIATURA empieza en cuanto lo hay, y KV_PORTADA, si nadie dibuja.
 * KV_MINIATURA_APARTE no espera al de fondo que esté en marcha: va en un tercer sitio, uno solo, que cuesta abrir el documento
 * otra vez y se cierra con kv_doc_recoger. KV_VISTA_APARTE es lo que se está mirando, y usa ese sitio si los dos están ocupados
 * y uno es de fondo. */
typedef enum kv_prisa { KV_A_LA_VISTA = 0, KV_MINIATURA, KV_PORTADA, KV_MINIATURA_APARTE, KV_VISTA_APARTE } kv_prisa;

typedef struct kv_pintar {
    int pagina;
    int ancho, alto;       /* tamaño en píxeles de la página entera, ya girada */
    int x, y, w, h;        /* recorte que se pinta, en esos píxeles */
    int giro;              /* 0, 90, 180 o 270: giro del usuario, en sentido horario */
    kv_pixel pixel;
    kv_tema tema;
    int hilos;             /* 0 = todos los del equipo */
    kv_prisa prisa;
    bool sin_valores;      /* sin el valor de los KV_CAMPO_SIN_ASPECTO: los escribirá quien llama */
} kv_pintar;
/* Pinta el recorte en `px` (h filas de `paso` bytes). Bloquea; no se puede interrumpir. 0 si va bien. Si ha faltado memoria queda
 * lo que se haya podido pintar, y más tarde puede salir mejor: KV_INCOMPLETA, falta algo; KV_SIMPLE, está todo, pero algo puede
 * haberse pintado con menos detalle o sin su color. Con un error es negativo y `px` queda en blanco (o sin tocar, si no valen
 * los argumentos). */
enum { KV_INCOMPLETA = 1, KV_SIMPLE = 2 };
int kv_doc_pintar(kv_doc *d, const kv_pintar *p, uint8_t *px, size_t paso);

/* Que las páginas las dibuje otro motor (kv_motor.h); NULL, vuelve a KriptaPDF. Texto, enlaces e índice los sigue dando
 * KriptaPDF, que también dibuja las páginas que el otro no pueda o coloque de otra manera. Bloquea. */
struct kv_motor;
kv_err kv_doc_acoplar_motor(kv_doc *d, const struct kv_motor *motor, const char *contrasena);

/* Índice y enlaces (kv_nav.c) */

/* Los destinos salen ya resueltos: con nombre (/Dests y /Names) o por acción GoTo. NextPage y PrevPage dan la página de al
 * lado de la del enlace; FirstPage y LastPage, la primera y la última. Lo demás (otros ficheros, programas, JavaScript,
 * envío de formularios) no se ofrece: ese enlace no sale en la lista, y en el índice queda sin destino.
 * /FitB* se trata como /Fit*; /FitV, como ajustar página; /FitR da la esquina del rectángulo sin cambiar el zoom.
 * Las URI son absolutas, en ASCII (lo demás, como %XX) y solo http, https, ftp, mailto o tel. */
typedef struct kv_destino {
    int pagina;            /* -1: sin destino dentro del documento */
    float x, y;            /* punto que va arriba a la izquierda, dentro de la página; NAN = no cambiar */
    float zoom;            /* 1 = 100 %; 0 = no cambiar; -1 = ajustar página; -2 = ajustar ancho */
} kv_destino;

/* `titulo` nunca es NULL (puede ser ""); una sola línea. Nivel, desde 0 y como mucho 64. */
typedef struct kv_entrada { char *titulo; int nivel; bool abierta; kv_destino destino; char *uri; } kv_entrada;
int kv_doc_indice(kv_doc *d, kv_entrada **lista);  /* bloquea; devuelve cuántas; en orden de lectura */
void kv_indice_liberar(kv_entrada *lista, int n);

/* Un enlace de varias líneas (/QuadPoints) sale como varios. Si dos se tapan, manda el último. */
typedef struct kv_enlace { kv_rect caja; kv_destino destino; char *uri; } kv_enlace; /* uri NULL: enlace interno */
int kv_doc_enlaces(kv_doc *d, int pagina, kv_enlace **lista); /* bloquea */
void kv_enlaces_liberar(kv_enlace *lista, int n);

/* Anotaciones (kv_anotaciones.c) */

typedef struct kv_punto { float x, y; } kv_punto;

/* Las que se pueden crear, cambiar y borrar. */
typedef enum kv_nota_clase {
    KV_NOTA_OTRA = 0,      /* cualquier otra: solo se lee */
    KV_NOTA_RESALTADO, KV_NOTA_SUBRAYADO, KV_NOTA_TACHADO,
    KV_NOTA_ICONO,         /* un icono con un comentario detrás */
    KV_NOTA_TEXTO,         /* texto escrito sobre la página */
    KV_NOTA_TRAZO,         /* a mano */
    KV_NOTA_SELLO          /* una imagen: una firma, un logotipo... Los de otros programas pueden ser dibujos */
} kv_nota_clase;

/* Salen las de esas clases y, de las demás, las que tengan texto que leer. */
typedef struct kv_nota {
    kv_rect caja;              /* toda a 0 si no se ve en la página */
    char *tipo;                /* el /Subtype: «Text», «Highlight»... */
    char *autor, *texto;       /* pueden ser NULL: un resaltado sin comentario también sale */
    char *fecha;               /* del último cambio, en ISO 8601 como en kv_doc_meta; puede ser NULL */
    kv_nota_clase clase;
    int id;                    /* para kv_nota_cambio, y el mismo después de guardar; 0: no se puede cambiar */
    int color;                 /* 0xRRGGBB, en KV_NOTA_TEXTO el de la letra; -1: no lo dice */
    float opacidad;            /* de 0 a 1 */
    kv_cuad *cuadros;          /* resaltado, subrayado y tachado: como en kv_nota_nueva; NULL si no están bien */
    int n_cuadros;
    kv_punto *puntos;          /* trazo: los de todos los tramos, seguidos, y cuántos tiene cada uno; NULL, igual */
    int *tramos;
    int n_puntos, n_tramos;
    float grosor;              /* trazo */
    bool recolorea;            /* admite otro color. No, si no se puede cambiar o si no se sabría volver a dibujar (un trazo
                                * sin puntos, un texto con letras que no tenemos): kv_doc_guardar no haría ningún cambio */
} kv_nota;
int kv_doc_notas(kv_doc *d, int pagina, kv_nota **lista); /* bloquea */
void kv_notas_liberar(kv_nota *lista, int n);

/* Capas (kv_capas.c) */

/* Contenido opcional: lo que se puede encender y apagar por separado (planos, idiomas, marcas de agua). Una fila por capa o
 * rótulo, en el orden y con los niveles que dice el documento; una capa puede salir en más de una. */
typedef struct kv_capa {
    char *nombre;              /* una línea; nunca NULL, puede ser "" */
    int nivel;                 /* desde 0 */
    int id;                    /* para kv_doc_capa_poner; 0: es un rótulo */
    int grupo;                 /* no 0: de las que tienen el mismo, solo una encendida (o ninguna) */
    bool encendida;
    bool bloqueada;            /* el documento no deja cambiarla */
    bool aparte;               /* el documento no la pone en su lista: van al final, para enseñarlas aparte o no */
} kv_capa;
int kv_doc_capas(kv_doc *d, kv_capa **lista); /* bloquea la primera vez; después, no */
void kv_capas_liberar(kv_capa *lista, int n);
/* Enciende o apaga una capa; al encenderla se apagan las otras de su grupo. KV_E_ARGUMENTO si está bloqueada, si lo está la
 * que habría que apagar o si no existe. No toca el fichero. No bloquea si ya se ha pedido la lista.
 *
 * Desde que vuelve, todo sale con las capas nuevas: dibujos (también las teselas: basta con pedir otro fotograma, que
 * enseña las viejas estiradas mientras tanto, y las miniaturas), texto, enlaces, notas y campos. Lo que la aplicación ya
 * tuviera sigue como estaba y tiene que volver a pedirlo: la selección, los enlaces y campos de las páginas a la vista, y
 * la búsqueda, que hay que empezar de nuevo. kv_doc_version dice si hace falta. */
kv_err kv_doc_capa_poner(kv_doc *d, int id, bool encendida);
void kv_doc_capas_reponer(kv_doc *d);           /* todas como las trae el documento */
/* Cambia cada vez que lo hace el aspecto del documento. No bloquea. */
unsigned kv_doc_version(const kv_doc *d);

/* Adjuntos (kv_adjuntos.c) */

typedef struct kv_adjunto {
    int id;                    /* para kv_doc_adjunto_guardar */
    char *nombre;              /* para proponerlo al guardar: sin carpetas ni caracteres peligrosos; nunca vacío */
    char *descripcion;         /* una línea; puede ser NULL, como los dos que siguen */
    char *tipo;                /* «text/plain», según el PDF: puede no ser verdad */
    char *fecha;               /* de modificación o, si falta, de creación; como las de kv_doc_meta */
    int64_t tam;               /* en bytes, según el PDF; -1 si no lo dice */
    kv_rect caja;              /* de la anotación; toda a 0 en los del documento o si no se ve en la página */
} kv_adjunto;
/* Los de las anotaciones de una página o, con `pagina` -1, los del documento. Bloquea. */
int kv_doc_adjuntos(kv_doc *d, int pagina, kv_adjunto **lista);
void kv_adjuntos_liberar(kv_adjunto *lista, int n);
/* Escribe el contenido en `fd` a trozos, sin cerrarlo, y nunca más de `tope` bytes: si no cabe, KV_E_ARGUMENTO con
 * *escritos == tope (un PDF pequeño puede llevar dentro algo enorme). KV_E_FICHERO si falla la escritura y KV_E_FORMATO si
 * está dañado o en un formato que no se sabe leer; si solo está dañado el final, sale lo que se pueda y KV_OK.
 * KV_E_CONTRASENA si el documento se lee sin contraseña pero sus adjuntos la piden: kv_doc_abrir_clave los da.
 * KV_E_CAMBIADO si otro programa toca el fichero mientras tanto, o ya lo había cambiado, y no se leyó a memoria al abrirlo. Tras
 * un error, quien llama borra lo escrito. `escritos` puede ser NULL. No impide leer ni dibujar el documento. Bloquea. */
kv_err kv_doc_adjunto_guardar(kv_doc *d, int id, int fd, int64_t tope, int64_t *escritos);

/* Formularios (kv_formularios.c) */

typedef enum kv_campo_tipo {
    KV_CAMPO_TEXTO = 0, KV_CAMPO_CASILLA, KV_CAMPO_RADIO, KV_CAMPO_DESPLEGABLE, KV_CAMPO_LISTA, KV_CAMPO_BOTON,
    KV_CAMPO_FIRMA
} kv_campo_tipo;
enum {
    KV_CAMPO_SOLO_LECTURA = 1, KV_CAMPO_OBLIGATORIO = 2, KV_CAMPO_VARIAS_LINEAS = 4, KV_CAMPO_CONTRASENA = 8,
    KV_CAMPO_EDITABLE = 16,    /* desplegable en el que también se puede escribir */
    KV_CAMPO_VARIOS = 32,      /* lista con varias elegidas; aquí solo se da y se cambia la primera */
    KV_CAMPO_CASILLAS = 64,    /* texto con un carácter en cada una de sus `largo` casillas iguales */
    KV_CAMPO_AUTOMATICO = 128, /* el tamaño de la letra depende del texto: kv_campo_cuerpo */
    KV_CAMPO_CALCULADO = 256,  /* su valor sale de otros: kv_doc_calcular */
    KV_CAMPO_SIN_CALCULAR = 512, /* también, pero con un JavaScript que no entendemos: se quedará como esté */
    KV_CAMPO_SIN_ASPECTO = 1024, /* el PDF no trae cómo se ve: su valor lo escribe el motor, salvo con kv_pintar.sin_valores */
    KV_CAMPO_SOLO_PANTALLA = 2048 /* el documento no pide que se imprima */
};

typedef struct kv_campo {
    kv_rect caja;
    kv_campo_tipo tipo;
    unsigned marcas;
    int id;                    /* para kv_cambio; 0: no se puede rellenar */
    char *nombre;              /* completo («cliente.calle»); nunca NULL */
    char *rotulo;              /* descripción para quien lo rellena; puede ser NULL */
    char *valor;               /* texto u opción elegida; en casillas y radios, el valor que representan; puede ser NULL */
    bool marcado;              /* casilla o radio; en una firma, si está firmado */
    char **opciones; int n_opciones, elegida; /* desplegable y lista; elegida: -1 si ninguna */
    int largo;                 /* máximo de caracteres del texto; 0 = sin tope */
    /* Cómo se escribe al guardar, para que mientras se rellena se vea igual */
    float cuerpo;              /* tamaño de la letra con el valor de ahora, en puntos de la página como se ve */
    bool fija;                 /* Courier; si no, Helvetica */
    int color;                 /* de la letra, 0xRRGGBB */
    int alineacion;            /* 0 izquierda, 1 centro, 2 derecha */
    int giro;                  /* 0, 90, 180 o 270: cómo se ve girado el texto, en sentido horario; casi siempre 0 */
    float borde;               /* grosor del marco; el texto deja a los lados el doble, y al menos 2 */
    float unidad;              /* el /UserUnit de la página */
    char *formato;             /* cómo se enseña su valor, para kv_campo_visto; NULL si tal cual */
} kv_campo;
int kv_doc_campos(kv_doc *d, int pagina, kv_campo **lista); /* bloquea; los visibles */
void kv_campos_liberar(kv_campo *lista, int n);
/* Cómo se verá otro valor del campo una vez guardado: «1234,5» puede salir «1.234,50 €». `valor` va siempre como se
 * escribe, con los decimales del campo («1234,5», aunque el PDF guarde «1234.5»), aquí, en kv_campo, en kv_cambio y en
 * kv_calculado: se puede enseñar para editarlo y devolverlo sin que cambie. `rojo`: el
 * formato pinta así los negativos, a veces sin el signo; puede ser NULL. free(). No toca el documento. */
char *kv_campo_visto(const kv_campo *c, const char *valor, bool *rojo);
/* El tamaño que tendría la letra con otro valor, tal como se vea (kv_campo_visto). No toca el documento. */
float kv_campo_cuerpo(const kv_campo *c, const char *valor);
/* Lo que avanza un carácter, en milésimas del tamaño, con la letra de los campos: Courier si `fija` y si no Helvetica. */
int kv_letra_ancho(uint32_t unicode, bool fija);

/* Guardar cambios (kv_escribir.c) */

/* Un campo relleno. Texto: el nuevo. Desplegable y lista: una de las opciones, como se leen (o cualquier texto si es
 * editable). Casilla y radio: NULL o "" la desmarca y lo demás la marca, y se desmarcan las otras de su grupo. */
typedef struct kv_cambio { int id; const char *valor; } kv_cambio;

/* Los totales y demás campos calculados que cambian con esos cambios, aún sin guardar, y su valor nuevo. Se entienden las
 * funciones de Acrobat (AFSimple_Calculate y la notación simplificada) y las cuentas sencillas entre campos; no se ejecuta
 * JavaScript. El valor, como en kv_campo: para enseñarlo, kv_campo_visto. kv_doc_guardar los calcula y escribe él: no
 * hay que dárselos, y si se le da uno a mano, vale ese. Bloquea. */
typedef struct kv_calculado { char *nombre, *valor; } kv_calculado;
int kv_doc_calcular(kv_doc *d, const kv_cambio *campos, int n, kv_calculado **lista);
void kv_calculados_liberar(kv_calculado *lista, int n);

/* La imagen de un sello: un JPEG entero, que se guarda sin perder calidad ni repetir los datos de la foto (lugar,
 * cámara), o píxeles RGBA de 8 bits por canal, con el color sin multiplicar por la transparencia y sin huecos entre filas.
 * Si varias anotaciones del mismo guardado apuntan a la misma kv_imagen, va una sola vez en el fichero. */
typedef struct kv_imagen {
    const uint8_t *jpeg; size_t n_jpeg;
    const uint8_t *rgba; int ancho, alto;   /* si no hay jpeg */
} kv_imagen;
/* Su tamaño como se verá (un JPEG puede ir girado, según Exif). false si no vale para un sello. */
bool kv_imagen_tam(const kv_imagen *im, int *ancho, int *alto);

/* Una anotación nueva. Coordenadas, tamaños y grosores, en puntos de la página como se ve (los de todo kv.h). Lo que no
 * use su clase se deja a 0. */
typedef struct kv_nota_nueva {
    int pagina;
    kv_nota_clase clase;
    int color;                 /* 0xRRGGBB; en KV_NOTA_TEXTO, el de la letra */
    float opacidad;            /* de 0 a 1; 0 vale por 1 */
    const char *texto;         /* el comentario, que puede faltar; en KV_NOTA_TEXTO, lo que se escribe */
    const char *autor;         /* puede ser NULL */
    const kv_cuad *cuadros;    /* resaltado, subrayado y tachado: los de kv_texto_cajas */
    int n_cuadros;
    kv_rect caja;              /* icono: su esquina (x0, y0), y mide 24 x 24. Texto: dónde va; si no es bastante alta, crece
                                * hacia abajo, y si no tiene ancho, el que haga falta */
    float cuerpo;              /* texto: tamaño de la letra; 0 vale por 12 */
    const kv_punto *puntos;    /* trazo: los de todos los tramos, seguidos */
    const int *tramos;         /* cuántos puntos tiene cada tramo; NULL si hay uno solo */
    int n_puntos, n_tramos;
    float grosor;              /* trazo: 0 vale por 1 */
    const kv_imagen *imagen;   /* sello: llena su caja; si no tiene alto, el que le toque por su forma */
} kv_nota_nueva;

/* Cómo quedará escrita una de KV_NOTA_TEXTO, para enseñarla igual antes de guardarla: dónde se parte cada renglón y la
 * caja, ya crecida si hacía falta. En puntos de la página como se ve; `y` es la línea base y `ancho` el que tendrá en el
 * PDF, aunque se dibuje con otra letra. No bloquea ni lee el documento. KV_E_LETRA y KV_E_ARGUMENTO, como
 * kv_doc_guardar. Todo va en un bloque: se suelta con free(). */
typedef struct kv_nota_linea { const char *texto; float x, y, ancho; } kv_nota_linea;
typedef struct kv_nota_renglones { kv_rect caja; const kv_nota_linea *v; int n; } kv_nota_renglones;
kv_err kv_nota_lineas(kv_doc *d, const kv_nota_nueva *q, kv_nota_renglones **r);

/* Una anotación de antes, de este programa o de otro, si kv_doc_notas le da un id. Al cambiarla se rehace su aspecto
 * con el estilo de las nuevas. Borrarla borra también sus respuestas y su ventana. */
typedef struct kv_nota_cambio {
    int pagina, id;
    bool borrar;
    int color;                 /* 0xRRGGBB; -1: el que tenga. En un sello no hace nada */
    const char *texto;         /* NULL: el que tenga; "": sin comentario (en KV_NOTA_TEXTO no vale: se borra) */
    const kv_rect *caja;       /* NULL: donde está. Si no: dónde va; sin ancho o sin alto, solo la mueve. Un icono y un
                                * texto que señala algo no cambian de tamaño. Lo que marca texto no se puede mover */
} kv_nota_cambio;

typedef struct kv_edicion {
    const kv_cambio *campos; int n_campos;
    const kv_nota_nueva *nuevas; int n_nuevas;
    const kv_nota_cambio *notas; int n_notas;
    int *ids;                  /* NULL o sitio para n_nuevas: el id de cada una en el documento guardado */
} kv_edicion;

/* Copia los bytes del documento abierto, aunque se haya sustituido el fichero de origen. Si se reparó, copia la
 * versión reparada. Si iba cifrado, siempre copia el original cifrado. No necesita que se pueda editar. En `ruta`
 * (sustitución atómica) o, si es NULL, en `fd` desde su posición actual, que no se cierra ni puede ser el original.
 * Si no se pudo fijar el fichero al abrirlo y se detecta un cambio en el mismo descriptor, da KV_E_FICHERO.
 * Como en kv_doc_guardar, al fallar la escritura en un descriptor puede quedar una copia incompleta. Bloquea. */
kv_err kv_doc_copiar(kv_doc *d, const char *ruta, int fd);

/* Escribe un documento nuevo, que se abre como cualquier otro, con todos los cambios: el original intacto y detrás una
 * sola actualización incremental. En `ruta`, que se sustituye de una vez al acabar (puede ser la del fichero abierto), o,
 * si es NULL, en `fd` (que no puede ser el fichero abierto). O se aplican todos o no se escribe nada:
 *   KV_E_ARGUMENTO   alguno no vale: campo de solo lectura o de contraseña, opción que no existe, texto demasiado largo,
 *                    anotación que no está o no se puede cambiar, medidas imposibles
 *   KV_E_LETRA       una anotación de texto tiene caracteres que no se podrían dibujar (solo hay letra latina occidental)
 *   KV_E_CONTRASENA  va cifrado de una forma que no conocemos
 *   KV_E_FORMATO     el documento o el formulario están dañados
 * No ejecuta el JavaScript del formulario, aunque sí hace los cálculos de kv_doc_calcular, y una firma anterior deja de
 * cubrir el documento entero. Para seguir, se vuelve a abrir el fichero y se le da a la vista con kv_vista_cambiar_doc. Bloquea.
 * Uno cifrado sigue igual de cifrado, con las mismas contraseñas: si hizo falta una para abrirlo, también para volver a
 * abrirlo, salvo con kv_doc_abrir_como. Los permisos que pida el documento (/P: no imprimir, no cambiar) no se hacen cumplir. */
kv_err kv_doc_guardar(kv_doc *d, const kv_edicion *c, const char *ruta, int fd);
/* Lo mismo, solo con campos. */
kv_err kv_doc_rellenar(kv_doc *d, const kv_cambio *campos, int n, const char *ruta, int fd);
/* Un PDF nuevo con esas páginas, en ese orden: para quitar, extraer, reordenar, repetir o girar. `giro`: grados en sentido
 * horario que se suman a los que tenga, múltiplo de 90. No es una actualización: de lo que no pasa no queda nada dentro.
 * Pasan también las anotaciones y los campos de esas páginas (sus valores guardados, no los que estén a medias; al
 * repetir una, sus campos se ven en todas y cambian a la vez), las entradas del índice y los destinos que llevan a ellas, sus etiquetas, los
 * adjuntos y las capas. No pasan las firmas digitales, que ya no valdrían (sí su dibujo, como un sello), ni, al quitar páginas, la
 * estructura para accesibilidad (en una repetida, solo la primera). Uno protegido sigue protegido, con las mismas
 * contraseñas. En `ruta` o `fd`, y con los errores de kv_doc_guardar; vale también con documentos dañados que solo se pueden
 * leer. Bloquea. */
typedef struct kv_copiada { int pagina, giro; } kv_copiada;
kv_err kv_doc_copiar_paginas(kv_doc *d, const kv_copiada *v, int n, const char *ruta, int fd);
/* Lo mismo con páginas de varios documentos, todos distintos y hasta 1024. Manda el primero: de él son las propiedades y la
 * protección, así que si no la tiene, las páginas de uno protegido quedan sin ella. Los demás aportan sus páginas con sus
 * notas, campos (a los de nombre repetido se les añade « (2)»), índice, capas y adjuntos, pero no su estructura para
 * accesibilidad. `doc`: su lugar en `docs`. */
typedef struct kv_unida { int doc, pagina, giro; } kv_unida;
kv_err kv_doc_unir(kv_doc *const *docs, int n_docs, const kv_unida *v, int n, const char *ruta, int fd);
/* Lo que una copia de páginas puede perder, para avisar antes. No recorre las páginas, pero puede bloquear un poco. */
enum {
    KV_DOC_FIRMADO = 1,    /* hay alguna firma digital puesta; una casilla de firma vacía no cuenta */
    KV_DOC_ETIQUETADO = 2, /* lleva la estructura para accesibilidad */
    KV_DOC_PROTEGIDO = 4,  /* va cifrado, aunque se abra sin contraseña */
    KV_DOC_XFA = 8         /* formulario XFA dinámico: sus páginas de verdad solo las sabe hacer Acrobat, y las que se ven
                            * suelen ser un aviso de «espere»: conviene decirlo */
};
int kv_doc_rasgos(kv_doc *d);
/* ¿Se le pueden guardar cambios a este documento? KV_OK, KV_E_CONTRASENA o KV_E_FORMATO, como kv_doc_guardar. No lee
 * más que el final del fichero y, si va cifrado, su tabla de referencias, pero bloquea. */
kv_err kv_doc_guardable(kv_doc *d);

/* Firmas digitales (kv_firmas.c) */

typedef enum kv_firma_estado {
    KV_FIRMA_CUADRA,         /* lo firmado sigue tal cual, y lo firmó quien tiene la clave de ese certificado */
    KV_FIRMA_NO_CUADRA,      /* lo firmado ha cambiado, o la firma está mal hecha */
    KV_FIRMA_SIN_COMPROBAR   /* usa algo que no se sabe comprobar, o no trae el certificado */
} kv_firma_estado;
enum {
    KV_FIRMA_ENTERO = 1,          /* llega hasta el final del fichero; si no, después se añadió algo: kv_doc_copiar_firmado */
    KV_FIRMA_SELLO_TIEMPO = 2,    /* `fecha` es de un sello de tiempo que cuadra y no es débil */
    KV_FIRMA_SOLO_FECHA = 4,      /* no es la firma de nadie: solo certifica que el documento existía */
    KV_FIRMA_CERTIFICA = 8,       /* quien publica el documento limita lo que se puede cambiar: `permite` */
    KV_FIRMA_AUTOFIRMADA = 16,    /* el certificado se lo ha hecho cada cual: no dice nada de quién es */
    KV_FIRMA_FUERA_DE_FECHA = 32, /* el certificado no valía en `fecha` */
    KV_FIRMA_DEBIL = 64           /* con SHA-1 o una clave RSA de menos de 2048 bits */
};
typedef struct kv_certificado { const uint8_t *der; size_t n; } kv_certificado;
typedef struct kv_firma {
    kv_firma_estado estado;
    int marcas;
    int permite;               /* 1 nada, 2 rellenar y firmar, 3 también anotar */
    int campo, pagina;         /* su casilla: kv_campo.id, y la página, o -1 si no se ve */
    char *nombre;              /* el del campo. Este y los demás textos pueden ser NULL */
    char *firmante, *organizacion, *emisor; /* los del certificado; sin él, `firmante` es lo que diga el PDF */
    char *fecha;               /* ISO 8601: la del sello de tiempo o, si no hay, la que dijo quien firmó */
    char *sellador;            /* quién pone el sello de tiempo de la firma */
    char *motivo, *lugar, *contacto;        /* lo que escribió quien firmó */
    char *desde, *hasta;       /* cuándo vale el certificado, ISO 8601 */
    int64_t largo;             /* bytes del fichero hasta los que llega; 0 si no se sabe */
    kv_certificado *certificados;           /* los que trae, el de quien firma el primero */
    int n_certificados;
    kv_certificado *certificados_sello;     /* los del sello de tiempo de la firma, si cuadra; el de `sellador` el primero */
    int n_certificados_sello;
} kv_firma;
/* Las firmas puestas, de la primera a la última. NO dice si la autoridad que da el certificado es de fiar: eso hay que
 * preguntárselo al sistema con `certificados`, y mientras tanto no se puede enseñar como buena del todo. Lee el fichero
 * entero por cada firma: bloquea, pero sin estorbar a los demás hilos. -1 si no se puede leer el documento o falta memoria; si
 * lo que falla es leer el fichero al comprobar una, esa sale SIN_COMPROBAR. */
int kv_doc_firmas(kv_doc *d, kv_firma **lista);
void kv_firmas_liberar(kv_firma *lista, int n);
/* El documento tal como estaba al firmarlo: sus primeros `largo` bytes. Se abre como cualquier otro. Bloquea. */
kv_err kv_doc_copiar_firmado(kv_doc *d, int64_t largo, const char *ruta, int fd);
/* ¿Se ven distintas estas dos páginas? 1 sí, 0 no, -1 si alguna no se puede dibujar. Para saber qué ha cambiado desde la firma, con el documento que da la función
 * anterior; el añadir otra firma también se ve. En `caja` (puede ser NULL), la zona que cambia, en puntos de `b`; la página
 * entera si solo está en un documento o cambia de tamaño. Lo que no se dibuja (enlaces, adjuntos) no lo
 * ve. Dibuja las dos: bloquea. */
int kv_doc_comparar(kv_doc *a, int pagina_a, kv_doc *b, int pagina_b, kv_rect *caja);

/* Texto (kv_texto.c) */

typedef struct kv_texto kv_texto;   /* texto de una página, inmutable y con cuenta de referencias */

enum {
    KV_CAR_FIN_LINEA = 1,   /* tras este carácter acaba una línea visual */
    KV_CAR_FIN_PARRAFO = 2,
    KV_CAR_INVENTADO = 4    /* espacio que no está en el PDF y se deduce del hueco */
};
typedef struct kv_car { uint32_t u; uint32_t marcas; kv_cuad caja; } kv_car;

const kv_texto *kv_doc_texto(kv_doc *d, int pagina);      /* bloquea; nunca NULL salvo sin memoria */
void kv_texto_soltar(const kv_texto *t);
bool kv_uni_es_rtl(uint32_t u);                           /* de una escritura de derecha a izquierda: hebreo, árabe... */
int kv_texto_n(const kv_texto *t);
const kv_car *kv_texto_cars(const kv_texto *t);
/* Posición de cursor (0..n) más cercana al punto; -1 si queda a más de `margen` puntos de cualquier texto
 * (margen < 0: sin límite, para arrastrar una selección). */
int kv_texto_en_punto(const kv_texto *t, float x, float y, float margen);
/* Carácter bajo el punto, o -1 si no hay ninguno a menos de `margen`: el que se pasa a kv_texto_palabra y kv_texto_linea (doble y triple clic). */
int kv_texto_car_en_punto(const kv_texto *t, float x, float y, float margen);
void kv_texto_palabra(const kv_texto *t, int i, int *desde, int *hasta);
void kv_texto_linea(const kv_texto *t, int i, int *desde, int *hasta);
/* Cajas de [desde, hasta), unidas por líneas. Devuelve cuántas hay aunque no quepan en `tope`. */
int kv_texto_cajas(const kv_texto *t, int desde, int hasta, kv_cuad *cajas, int tope);
/* Caja del bloque de texto que hay bajo el punto: párrafos seguidos con el mismo margen y ancho parecido, es decir, una
 * columna. false si no hay ninguno. */
bool kv_texto_bloque(const kv_texto *t, float x, float y, kv_rect *caja);
char *kv_texto_utf8(const kv_texto *t, int desde, int hasta); /* free() */
/* El mismo texto. Si `posiciones` no es NULL, deja también en *posiciones un índice de kv_car por punto de código
 * Unicode emitido (no por byte ni por unidad UTF-16), más uno para el final del intervalo. Los índices son absolutos
 * y no decrecen. Los espacios deducidos y separadores añadidos apuntan al carácter siguiente y un guion que se haya
 * suprimido no ocupa entrada. La selección [a,b) del texto visible corresponde a [pos[a],pos[b]) en la página.
 * Incluso el texto vacío tiene una entrada final. Se liberan ambos con free(). Sin memoria, ambos quedan en NULL. */
char *kv_texto_utf8_mapa(const kv_texto *t, int desde, int hasta, int **posiciones);

/* Direcciones (http, https, www.) y correos escritos en el texto, como enlaces: uno por línea que ocupen y con el mismo
 * `uri`. `ya`, los de kv_doc_enlaces de esa página (puede ser NULL): no se repite lo que cubra alguno. Es rápida y no
 * bloquea, así que lo normal es pintar con los del PDF y añadir estos cuando esté el texto. kv_enlaces_liberar(). */
int kv_texto_enlaces(const kv_texto *t, const kv_enlace *ya, int n_ya, kv_enlace **lista);

enum { KV_BUSCAR_MAYUSCULAS = 1, KV_BUSCAR_ACENTOS = 2, KV_BUSCAR_PALABRA = 4 }; /* distinguir / palabra entera */
typedef struct kv_hallazgo { int pagina, desde, hasta; } kv_hallazgo;
/* Todas las apariciones en una página; devuelve cuántas (tope incluido). No bloquea. */
int kv_texto_buscar(const kv_texto *t, int pagina, const char *consulta, unsigned opciones, kv_hallazgo *v, int tope);

/* Búsqueda en todo el documento, en su propio hilo, desde `pagina` hacia delante y dando la vuelta. */
typedef struct kv_busqueda kv_busqueda;
typedef void (*kv_busqueda_aviso)(void *ctx); /* desde el hilo de búsqueda; hay hallazgos nuevos o ha terminado */
kv_busqueda *kv_busqueda_nueva(kv_doc *d, const char *consulta, unsigned opciones, int pagina,
                               kv_busqueda_aviso aviso, void *ctx);
/* La misma, sin hilo: avanza con kv_busqueda_seguir, que busca durante unos `ms` y devuelve si le queda. */
kv_busqueda *kv_busqueda_por_trozos(kv_doc *d, const char *consulta, unsigned opciones, int pagina);
bool kv_busqueda_seguir(kv_busqueda *b, int ms);
void kv_busqueda_cerrar(kv_busqueda *b); /* la corta y espera a su hilo */
/* Copia los hallazgos desde el número `desde`, por orden de página. Devuelve cuántos ha copiado. */
int kv_busqueda_leer(kv_busqueda *b, int desde, kv_hallazgo *v, int tope);
/* Copia hasta `tope` hallazgos de una página, en orden de lectura, y devuelve cuántos copió. Para dibujar las
 * marcas sin depender de un índice que puede cambiar mientras se busca. Cero si aún no se ha visto la página. */
int kv_busqueda_pagina(kv_busqueda *b, int pagina, kv_hallazgo *v, int tope);
void kv_busqueda_estado(kv_busqueda *b, int *hallazgos, int *paginas_vistas, bool *terminada);
/* Páginas ya vistas en las que no ha habido memoria para buscar. Si no es 0, puede haber más hallazgos. */
int kv_busqueda_sin_leer(kv_busqueda *b);

/* El hallazgo más cercano a un sitio, con su número (desde 0, en el orden de kv_busqueda_leer) y cuántos hay, todo del
 * mismo instante: mientras se busca entran hallazgos por delante y los números cambian, así que no hay que guardarlos ni
 * encadenar llamadas a kv_busqueda_leer.
 *
 * sentido >= 0: el primero que empieza en el carácter `car` de `pagina` o después. sentido < 0: el último que empieza
 * antes. Los dos dan la vuelta al documento. Desde el hallazgo h en que se está: el siguiente, con h.desde + 1; el
 * anterior, con h.desde; y él mismo, para saber qué número tiene ahora, con h.desde y sentido 0. */
typedef enum kv_cerca {
    KV_CERCA_NO_HAY = 0,   /* ninguno en todo el documento */
    KV_CERCA_SEGURO,       /* es ese, y lo seguirá siendo */
    KV_CERCA_SIN_SABER     /* falta por mirar alguna página de en medio: da el mejor hasta ahora (pagina -1 si ninguno) */
} kv_cerca;
kv_cerca kv_busqueda_cercano(kv_busqueda *b, int pagina, int car, int sentido, kv_hallazgo *h, int *numero, int *total);

/* Vista: disposición, zoom y desplazamiento (kv_vista.c) */

typedef struct kv_vista kv_vista;

typedef enum kv_modo { KV_CONTINUO = 0, KV_PAGINA } kv_modo;
typedef enum kv_ajuste { KV_LIBRE = 0, KV_AJUSTE_ANCHO, KV_AJUSTE_PAGINA, KV_AJUSTE_AUTO } kv_ajuste;

kv_vista *kv_vista_nueva(kv_doc *d);
void kv_vista_liberar(kv_vista *v);
/* El fichero ha cambiado y se ha vuelto a abrir: sigue en el mismo sitio, con el mismo zoom y el mismo historial, hasta
 * donde lo permita el documento nuevo. false si no hay memoria (y se queda con el de antes). */
bool kv_vista_cambiar_doc(kv_vista *v, kv_doc *nuevo);
void kv_vista_ventana(kv_vista *v, int ancho, int alto, float densidad); /* densidad: píxeles por punto al 100 % */
/* En píxeles lógicos: se multiplican por la densidad si pasa de 1. `separacion`, entre hojas y con los bordes: 12 si no se
 * cambia. Lo demás, 0: sitio para lo que flote encima del documento (barras, cámara, teclado).
 * `superior` e `inferior`: cuánto se pueden apartar de su borde el principio y el final. `cabecera`: a qué altura se deja
 * lo que se busca al ir a una página o a un destino (la primera, a la de `superior`). No quitan ventana: los ajustes de
 * zoom no los descuentan, y lo que cabe entero se queda centrado. Al cambiarlos, quien esté al principio sigue en él. */
void kv_vista_margenes(kv_vista *v, double separacion, double superior, double inferior, double cabecera);
void kv_vista_modo(kv_vista *v, kv_modo modo, int columnas, bool portada); /* columnas 1 o 2; portada: la 1.ª, sola */
void kv_vista_giro(kv_vista *v, int giro);
void kv_vista_ajustar(kv_vista *v, kv_ajuste a);
void kv_vista_zoom(kv_vista *v, float zoom, float cx, float cy); /* 1 = 100 %; (cx, cy) no se mueve de sitio */
void kv_vista_zoom_paso(kv_vista *v, int pasos, float cx, float cy);
/* Zoom inteligente (doble toque): `caja` ocupa el ancho de la ventana y el punto (cx, cy) queda a la vista. */
void kv_vista_encuadrar(kv_vista *v, int pagina, kv_rect caja, float cx, float cy);
/* Estas dos y kv_vista_giro_actual admiten NULL (1, KV_LIBRE y 0): al cerrar, la interfaz aún puede preguntar. */
float kv_vista_zoom_actual(const kv_vista *v);
kv_ajuste kv_vista_ajuste_actual(const kv_vista *v);
/* Desplaza y devuelve lo que no se ha podido mover (para el rebote o para pasar de página). */
void kv_vista_desplazar(kv_vista *v, double dx, double dy, double *resto_x, double *resto_y);
/* `y` va de -superior a alto_total - alto de la ventana + inferior; los totales no cuentan los márgenes. */
void kv_vista_posicion(const kv_vista *v, double *x, double *y, double *ancho_total, double *alto_total);
/* Entre qué dos `y` se puede mover, sin los márgenes: en página a página, solo por la que se lee; iguales si cabe entera. */
void kv_vista_tramo(const kv_vista *v, double *arriba, double *abajo);
void kv_vista_poner(kv_vista *v, double x, double y);
int kv_vista_pagina(const kv_vista *v);                 /* la que se está leyendo */
void kv_vista_ir_pagina(kv_vista *v, int pagina);
void kv_vista_ir(kv_vista *v, const kv_destino *dst);   /* apunta la posición anterior en el historial */
void kv_vista_mostrar(kv_vista *v, int pagina, kv_rect caja); /* lo mínimo para que `caja` se vea */
bool kv_vista_atras(kv_vista *v);
bool kv_vista_adelante(kv_vista *v);

/* Una página en pantalla: su caja en píxeles (x, y pueden ser negativos) y su tamaño entero. */
typedef struct kv_hoja { int pagina; double x, y; int ancho, alto; } kv_hoja;
/* Hojas que tocan la ventana agrandada en `margen` píxeles por arriba y por abajo. */
int kv_vista_hojas(kv_vista *v, double margen, kv_hoja *h, int tope);
/* Lo mismo, en el orden que espera kv_teselas_fotograma: primero las `*visibles` y, detrás, las cercanas, antes las del
 * sentido de `velocidad` (píxeles/s, con signo). */
int kv_vista_fotograma(kv_vista *v, double margen, double velocidad, kv_hoja *h, int tope, int *visibles);
bool kv_vista_a_pagina(kv_vista *v, double x, double y, int *pagina, float *px, float *py); /* false: fuera de toda hoja (da la más cercana) */
void kv_vista_a_pantalla(kv_vista *v, int pagina, float px, float py, double *x, double *y);
int kv_vista_giro_actual(const kv_vista *v);

/* Teselas: dibujo en segundo plano y caché (kv_teselas.c) */

typedef struct kv_teselas kv_teselas;

typedef struct kv_plataforma {
    void *ctx;
    /* Ninguna de estas funciones se llama con un cerrojo del núcleo tomado; `repintar` solo debe avisar a la interfaz.
     * Desde hilos de dibujo. Reserva una textura de w x h y da su memoria (así se pinta en ella sin copias). */
    void *(*tomar)(void *ctx, int w, int h, uint8_t **px, size_t *paso);
    void (*lista)(void *ctx, void *textura);   /* ya está pintada: último retoque antes de usarla (puede ser NULL) */
    void (*soltar)(void *ctx, void *textura);  /* desde cualquier hilo */
    void (*repintar)(void *ctx);               /* desde un hilo de dibujo: hay algo nuevo que enseñar */
    kv_pixel pixel;
    bool sin_valores;      /* kv_pintar.sin_valores, también en las miniaturas */
} kv_plataforma;

kv_teselas *kv_teselas_nuevas(kv_doc *d, const kv_plataforma *p, size_t tope_bytes);
void kv_teselas_liberar(kv_teselas *t);         /* espera al dibujo en curso: fuera del hilo de interfaz */
void kv_teselas_tope(kv_teselas *t, size_t tope_bytes);

typedef struct kv_fotograma {
    const kv_hoja *hojas; int n;  /* visibles primero y, detrás, las cercanas para adelantar trabajo */
    int n_visibles;
    int ventana_w, ventana_h;
    int giro;
    kv_tema tema;
    double velocidad;             /* píxeles/s del desplazamiento vertical, con signo: orienta lo que se adelanta */
    bool en_gesto;                /* zoom en curso: no pedir tamaños intermedios */
} kv_fotograma;

typedef struct kv_pieza {         /* un rectángulo que dibujar, en orden */
    void *textura;
    float u0, v0, u1, v1;         /* parte de la textura, 0..1 */
    double x, y, w, h;            /* en pantalla */
    bool nitida;                  /* false: de otro tamaño, estirada mientras llega la buena */
} kv_pieza;

/* Un fotograma: no bloquea. Si han cambiado las capas, lo pide todo otra vez. Pide lo que falte, descarta lo que ya no haga falta y da lo que hay que dibujar. Las
 * texturas devueltas, también las de kv_teselas_miniatura, siguen vivas hasta la llamada siguiente. Una textura puede
 * llevar uno o dos píxeles de más en los bordes: hay que respetar u0..v1. */
int kv_teselas_fotograma(kv_teselas *t, const kv_fotograma *f, kv_pieza *piezas, int tope);
/* ¿Hay que decir que a una página que se ve le falta contenido por falta de memoria? Desde el hilo de interfaz, tras el fotograma.
 * true una vez por página y visita. Lo que haya salido así se vuelve a pedir al volver a verlo o con otro zoom, no antes. */
bool kv_teselas_avisar(kv_teselas *t);
/* Miniatura (ancho en píxeles): la textura si está; si no, la pide con la prioridad más baja y devuelve NULL. */
void *kv_teselas_miniatura(kv_teselas *t, int pagina, int ancho, int *w, int *h);
/* La variante anterior equivale a KV_CLARO. El tema forma parte de la clave de la miniatura.
 * La aplicación aplica el giro de la vista al componer la textura. El préstamo dura hasta el siguiente fotograma. */
void *kv_teselas_miniatura_tema(kv_teselas *t, int pagina, int ancho, kv_tema tema, int *w, int *h);

#ifdef __cplusplus
}
#endif
#endif /* KV_H */
