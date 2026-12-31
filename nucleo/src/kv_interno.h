/* SPDX-License-Identifier: AGPL-3.0-only */
/* Interior del núcleo y única puerta a las funciones internas del motor (bp_internal.h). El motor va fijado a una
 * etiqueta: si al subirla cambia algo de lo que se usa aquí, se arregla en kv_doc.c, kv_nav.c y kv_texto.c. */
#ifndef KV_INTERNO_H
#define KV_INTERNO_H

#include <pthread.h>
#include <stdatomic.h>
#include <sys/types.h>
#include <time.h>

#include "bp_internal.h"
#include "kv.h"

/* Clave de un documento cifrado y los métodos de sus flujos, cadenas y adjuntos. kv_cifrado.c */
typedef struct kv_llave {
    uint8_t k[32];
    int n, v, r;
    int flujo, cadena, adjunto;
    bool metadatos;
} kv_llave;

/* Un kv_doc abre el fichero en el motor hasta cuatro veces: las de `bp` solo dibujan y `bt` lee texto, enlaces e
 * índice. Los topes por página del motor son del documento, no de la llamada, así que mezclarlos en uno haría que sacar
 * texto gastase el presupuesto del dibujo. `bp[1]` se abre si piden un dibujo con otro en marcha: el motor no se puede
 * interrumpir, y sin ella una página que tarda segundos dejaría en blanco a las demás. `bp[2]`, mientras tarda una miniatura,
 * es de las demás, o de lo que se mira si también tarda una página (KV_MINIATURA_APARTE, KV_VISTA_APARTE). */
struct kv_doc {
    int fd;                    /* propio, para reabrir el mismo fichero aunque lo hayan sustituido; -1 en memoria */
    const uint8_t *datos;      /* si no es NULL, el motor lee de aquí y no de `fd` */
    size_t n_datos;
    const uint8_t *sellado;    /* antes de abrir o reparar el cifrado, propio si fd >= 0 */
    size_t n_archivo;
    dev_t dispositivo;
    ino_t inodo;               /* los del fichero de entrada, antes de clonarlo */
    bool de_fiar;              /* su disco lleva la fecha del último toque: kv_archivo_toque */
    struct timespec fecha;     /* para detectar escrituras sobre el mismo descriptor cuando no hay copia */
    atomic_bool cambiado;      /* se ha detectado una */
    atomic_bool con_ceros;     /* y se ha leído donde ya no había fichero: lo que tiene el motor no es de fiar (kv_hueco.c) */
    bool clonado;              /* `fd` es un clon: nadie más lo puede cambiar */
    bool proyectado;           /* `datos` es una proyección propia */
    uint64_t resumen;          /* de lo que se copió del fichero al abrirlo, si `resumido`: donde la fecha no es de fiar */
    bool resumido;
    atomic_bool otro;          /* y ya no es eso lo que hay (kv_archivo_otro) */
    bool copiado;              /* `datos` es una copia propia, de malloc (fichero pequeño, reparado o descifrado) */
    bool reparado;             /* `datos` lleva detrás una tabla de referencias rehecha: no es el fichero tal cual */
    bool a_su_manera;          /* el motor ha tenido que rehacer la tabla: se puede leer, no editar */
    bool adjuntos_cifrados;    /* se abrió sin contraseña y ellos la piden */
    bool conservar_cifrado;    /* el motor tiene otra versión (reparada o en claro): nunca copiarla */
    bool en_claro;             /* `datos` es la versión descifrada con `llave` */
    kv_llave llave;

    bp_doc *bp[3];
    bool ocupado[3];           /* bajo mu_bp, como bp1_fallo; quien ocupa bp[i] es el único que lo toca */
    bool de_fondo[3];          /* quien ocupa bp[i] no es lo que se está mirando (kv_prisa) */
    bool bp1_fallo;
    pthread_mutex_t mu_bp;
    pthread_cond_t cv_bp;      /* ha quedado uno libre */
    atomic_uint sin_letra;     /* kv_doc_sin_letra */
    struct kv_ajeno *ajeno;    /* otro motor que dibuja en lugar de `bp`; casi siempre NULL. De quien ocupa bp[0] */
    bp_doc *bt;                /* se abre la primera vez que hace falta */
    _Atomic double texto_sin_esperar; /* hasta entonces, kv_doc_texto no espera a que haya memoria; en ms */
    double bt_desde;           /* hasta entonces no se vuelve a intentar abrirla; en ms */
    unsigned faltas_bt;        /* kv_faltas() del hilo que la tiene, al tomarla */
    bool bt_a_medias;          /* ha faltado memoria con ella: se abre otra */
    pthread_mutex_t mu_bt;
    atomic_int esperan;        /* hilos esperando mu_bt */
    pthread_mutex_t mu_turno;
    pthread_cond_t cv_turno;   /* ya no espera ninguno */

    int n;                     /* páginas */
    float *tam;                /* 2 * n: ancho y alto en puntos; valen las n_tam primeras */
    atomic_int n_tam;
    float tam0[2];             /* lo que se supone de las que faltan */
    pthread_t hilo_tam;
    bool hay_hilo_tam;
    int tam_malas;             /* kv_doc_medir: seguidas que no se han podido medir */
    pthread_t hilo_foto;       /* kv_doc_asegurar */
    bool hay_hilo_foto;
    atomic_bool foto_pedida;
    pthread_mutex_t mu_foto;   /* la hace uno solo */
    atomic_int foto;           /* su descriptor más uno, o 0 */
    char *carpeta_foto;
    atomic_bool cerrando;

    pthread_mutex_t mu_textos;
    struct kv_textos *textos;  /* kv_texto.c */
    struct kv_nav *nav;        /* kv_nav.c, bajo mu_bt */

    pthread_mutex_t mu_capas;
    struct kv_capas *capas;    /* kv_capas.c */
    atomic_uint version;       /* sube cada vez que se encienden o apagan capas */
    atomic_bool capas_cambiadas; /* no están como las trae el documento */
    unsigned v_bp[3], v_bt;    /* la versión que tiene puesta cada instancia; de quien la ocupa */
};

bool kv_archivo_intacto(const kv_doc *d); /* y si alguna vez no lo estuvo, ya no, aunque lo repongan igual */
/* Donde la fecha no es de fiar: es la misma, pero en el fichero ya no está lo que se copió a memoria al abrirlo. */
bool kv_archivo_otro(kv_doc *d); /* y si alguna vez lo dijo, siempre */
/* Quien lo vacía, lo agranda de golpe, lo rellena y le devuelve su fecha lo deja intacto, pero lo leído entre medias son ceros.
 * Eso solo lo delata la fecha del último toque (ctime), que no se puede poner. También cambia al renombrarlo o al darle permisos,
 * así que se compara la de empezar una operación con la de acabarla, y nunca con la de abrir.
 * En FAT32, exFAT y por red no la hay, o no es de fiar: vale la de modificación, y para guardar se aparta una copia. */
struct timespec kv_archivo_toque(const kv_doc *d);
/* La de empezar: si lo acaban de tocar, espera a que otro cambio no pueda llevar la misma fecha: 20 ms; en HFS+,
 * un segundo; en FAT32, dos. */
struct timespec kv_archivo_asentado(const kv_doc *d);
/* ¿Lo que hace falta para guardar está solo en el fichero, y es el mismo que otros pueden cambiar? De un cifrado se guarda el
 * original, aunque el motor lea una copia en claro. */
bool kv_solo_en_fichero(const kv_doc *d);
bool kv_archivo_quieto(const kv_doc *d, struct timespec desde); /* intacto, y sin tocar desde entonces; o todo en memoria */
/* El documento con el que hay que guardar: NULL en `*v` si vale `d`, u otro que cierra quien llama, abierto desde la foto.
 * KV_E_CAMBIADO si han cambiado el fichero y no la hay. */
kv_err kv_de_la_foto(kv_doc *d, kv_doc **v);
/* La foto no tiene nombre y su descriptor es nuestro: nadie más la puede cambiar. Va como `clonado`: ni su fecha (en FAT32, macOS
 * la mueve solo) ni su tamaño se miran mientras se guarda. En Windows, sí. */
kv_doc *kv_abrir_foto(const kv_doc *de, int foto);
/* Lo han tocado mientras se guardaba: otro sin nada de lo que ya se leyó, desde la foto o, si el fichero ha quedado como estaba,
 * desde él. */
kv_err kv_otra_vez(kv_doc *d, kv_doc **v);
/* Antes y después de leer una página: false si al fichero, leído directamente, le falta un trozo. Si lo acortan mientras se
 * lee, kv_hueco.c pone ceros donde falte. */
bool kv_archivo_entero(kv_doc *d);
/* Hubo que rehacerle la tabla y el fichero ya no es el que se abrió: lo estaban escribiendo, y aquí falta un trozo. */
bool kv_archivo_a_medias(kv_doc *d);

/* kv_hueco.c: desde kv_hueco_vigilar hasta kv_hueco_dejar, antes de quitarla, leer una proyección a la que le falta fichero
 * da ceros en vez de cerrar el programa. Entre kv_hueco_abriendo y kv_hueco_abierto(lo que dio), cualquiera de `fd`. Las
 * demás caídas siguen su camino. `*aviso` pasa a true si ha habido que ponerlos. */
int kv_hueco_abriendo(int fd, atomic_bool *aviso);
void kv_hueco_abierto(int cual);
void kv_hueco_vigilar(const void *p, size_t n, atomic_bool *aviso);
void kv_hueco_dejar(const void *p);

static inline double ahora_ms(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

/* El valor de una cifra hexadecimal; -1 si no lo es. */
static inline int kv_hexa(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* Documento de lectura con su cerrojo tomado (NULL, y sin cerrojo, si no se puede abrir). */
/* Los cerrojos no guardan turno: quien lo suelta y lo vuelve a pedir al momento se lo suele quedar. Un hilo de fondo deja
 * pasar antes con esto a quien espera para leer. Sin nadie esperando, vuelve al momento. */
void kv_ceder(kv_doc *d);
/* Si cambia mientras se lee algo, ha faltado memoria y puede estar a medias. Fuera del dibujo la cuenta es de todos los hilos: puede
 * cambiar por la falta de otro. */
static inline unsigned kv_faltas(void) { return bp_faltas + bp_reserva_faltas(); }
/* Lo que se espera a que vuelva a haber memoria (ms); las pruebas lo acortan. kv_esperar_memoria: false, si se está cerrando. */
extern int kv_espera_memoria;
bool kv_esperar_memoria(kv_doc *d, int veces);
bool kv_lectura_falta(const kv_doc *d); /* desde que se tomó, y el mismo hilo: lo leído puede estar a medias */
bp_doc *kv_lectura_tomar(kv_doc *d);
void kv_lectura_dejar(kv_doc *d);

/* Ocupa una de las instancias de dibujo y da cuál; `primera`: tiene que ser bp[0]. Espera si no hay ninguna libre. */
int kv_dibujo_tomar(kv_doc *d, bool primera, kv_prisa prisa);
void kv_dibujo_dejar(kv_doc *d, int i);

/* Documento cifrado que el motor no ha podido abrir: lo escribe en claro en *datos (free). KV_E_CONTRASENA si no
 * vale. Sin contraseña (NULL) vale la llave de otro (`de`) si es la misma, y sin ninguna, solo si basta para leer el
 * documento: los adjuntos quedan como estaban. kv_cifrado.c */
kv_err kv_descifrar(bp_doc *b, const char *contrasena, const kv_llave *de, uint8_t **datos, size_t *n, kv_llave *llave);
bool kv_sacar_llave(bp_doc *b, const char *contrasena, kv_llave *llave);
/* /Encrypt como está en el tráiler, y la primera mitad de /ID, de la que sale la clave (NULL si no hay). */
const bp_val *kv_cifrado_de(bp_doc *b, bp_arena *a, const bp_val **id);

/* Un fichero sano, pero cifrado de modo que sin la contraseña no se ve ni el árbol de páginas: el motor no lo abre. Lo
 * abre desde *copia (free, después de cerrar), que lleva detrás de los `n` bytes un catálogo de mentira y conserva la
 * tabla de referencias. NULL si no es eso lo que le pasa. kv_reparar.c */
bp_doc *kv_abrir_tapado(const uint8_t *datos, size_t n, uint8_t **copia, size_t *n_copia);

/* Copia del fichero con la tabla de referencias rehecha detrás, en *salida (free). false si no se reconoce un PDF.
 * kv_reparar.c */
bool kv_reparar(const uint8_t *datos, size_t n, uint8_t **salida, size_t *n_salida);
/* ¿Lleva la tabla de referencias a objetos que no son los que dice? kv_reparar.c */
bool kv_tabla_corrida(const bp_doc *b);

/* Caja que se ve de la página, igual que la calcula el dibujo del motor. */
void kv_caja_visible(const bp_page_resolved *p, double caja[4]);
/* Del espacio de usuario de la página a los puntos de kv.h. */
bp_mat kv_matriz_pagina(const bp_page_resolved *p);

/* Cuántas páginas, desde la primera, tienen ya su tamaño real. kv_vista la mira para rehacer la disposición. */
int kv_doc_tam_sabidos(kv_doc *d);

void kv_textos_liberar(kv_doc *d);
void kv_textos_recortar(kv_doc *d);
void kv_nav_liberar(kv_doc *d);
void kv_nav_olvidar(kv_doc *d); /* con la lectura tomada: lo que sabe del documento, menos las etiquetas, que se leen sin cerrojo */

/* Pone en `b`, que tiene ocupado quien llama, las capas como estén ahora; `version`, su v_bp o v_bt. */
void kv_capas_aplicar(kv_doc *d, bp_doc *b, unsigned *version);
void kv_capas_soltar(kv_doc *d);

#endif /* KV_INTERNO_H */
