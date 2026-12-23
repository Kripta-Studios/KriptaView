/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que comparten kv_escribir.c, kv_formularios.c y kv_anotaciones.c: la actualización incremental que se va
 * juntando (una «obra») y el dibujo de los aspectos. */
#ifndef KV_ESCRIBIR_H
#define KV_ESCRIBIR_H

#include "kv_nav_interno.h"

/* ==================== Sintaxis ==================== */

void kv_esc_nombre(kv_buf *b, const char *s);
void kv_esc_hex(kv_buf *b, const void *datos, size_t n);
void kv_esc_num(kv_buf *b, double x);
void kv_esc_valor(kv_buf *b, const bp_val *v);
void kv_esc_texto(kv_buf *b, const char *s); /* UTF-8 a cadena de texto de PDF */
/* `f` con cada # cambiado por el double que toque, con tres decimales. */
void kv_dibujar(kv_buf *b, const char *f, ...);

/* Un objeto escrito por kv_escribir.c (un valor, o un diccionario y su flujo), ya cifrado, detrás de *b. kv_cifrado.c */
bool kv_cifrar_objeto(const kv_llave *c, int m, const char *s, size_t n, int num, int gen, kv_buf *b);
/* Con qué va cifrado un flujo, según su diccionario y el de cifrado; llave.flujo si no dice nada. */
int kv_metodo_flujo(bp_doc *d, bp_arena *a, const bp_val *enc, const kv_llave *c, const bp_val *dic);

/* ==================== Letra ==================== */

/* Letra y color de /DA, y lo que hace falta saber de la caja. El aspecto se escribe siempre con números propios: nada de
 * /DA se copia tal cual. */
typedef struct kv_estilo {
    double w, h;       /* caja del aspecto, ya con el giro */
    double w_rect, h_rect;
    int giro;          /* contra el reloj, como /MK /R */
    double borde;
    double cuerpo;     /* 0: el que quepa */
    bool fija;         /* Courier */
    int n_color, n_fondo, n_marco;
    double color[4], fondo[4], marco[4];
    int q;
} kv_estilo;

/* UTF-8 a WinAnsiEncoding; lo que no tiene sitio pasa a «?» y lo cuenta en *faltan. free(). */
uint8_t *kv_winansi(const char *s, size_t *n, int *faltan);
uint32_t kv_winansi_u(uint8_t c); /* al revés */
double kv_ancho(const kv_estilo *e, const uint8_t *s, size_t n); /* a cuerpo 1 */
void kv_leer_da(kv_estilo *e, bp_arena *ar, const char *s, size_t n);
int kv_leer_color(kv_lector *l, const bp_val *dic, const char *k, double c[4]); /* componentes: 0, 1, 3 o 4 */

typedef struct kv_renglon { size_t de, n; } kv_renglon;
/* Parte el texto en renglones de como mucho `tope` (ancho a cuerpo 1), por espacios si se puede. -1 sin memoria. */
int kv_partir(const kv_estilo *e, const uint8_t *s, size_t n, double tope, kv_renglon **v);
void kv_escribir_renglon(kv_buf *b, const kv_estilo *e, const uint8_t *s, size_t n, double cuerpo, double margen, double y);

void kv_poner_color(kv_buf *b, const double *c, int n, bool trazo);
void kv_circulo(kv_buf *b, double x, double y, double r);
void kv_fondo(kv_buf *b, const kv_estilo *e, bool redondo);

/* ==================== Obra ==================== */

typedef struct kv_clave { const char *k; char *txt; } kv_clave; /* txt NULL: se quita */

/* Un objeto de la actualización: un diccionario de antes con unas claves cambiadas, o uno nuevo ya escrito. */
typedef struct kv_obj {
    int num, gen;
    const bp_val *dic;
    kv_clave c[16];
    int n;
    char *nuevo;
    size_t n_nuevo;
    size_t pos;
} kv_obj;

typedef struct kv_obra {
    kv_lector *l;
    const bp_doc *b; /* el fichero al que se añade: el de `l`, o el cifrado si `l` lee una copia en claro */
    const bp_val *acro;
    kv_obj *v;
    int n, cap;
    int sig;        /* próximo número de objeto libre */
    int faltan;     /* caracteres que la letra de los campos no tiene */
    bool mal;       /* sin memoria */
    bool raro;      /* el documento no cuadra: mejor no escribir nada */
} kv_obra;

void kv_obra_liberar(kv_obra *o);
/* Objeto nuevo con el contenido de `b`, que se libera. Devuelve su número. */
int kv_obra_nuevo(kv_obra *o, kv_buf *b);
/* Cambia una clave de un objeto que ya existe; se queda con `txt`. `k` no se copia. */
void kv_obra_cambiar(kv_obra *o, int num, const char *k, char *txt, bool quitar);
/* Aspecto (formulario XObject) con esas claves en su diccionario, además de /Type, /Subtype y /Length. Libera los dos. */
int kv_obra_aspecto(kv_obra *o, kv_buf *claves, kv_buf *dibujo);
/* El de una caja de w por h con su giro. `letra`: usa /KvF; `imagen`: su objeto, si usa /KvI; `alfa`: si no es 1, lo
 * pone en /G. */
int kv_obra_aspecto_caja(kv_obra *o, const kv_estilo *e, kv_buf *dibujo, bool letra, int imagen, double alfa);
/* Imagen nueva: devuelve su objeto y cómo hay que girarla (Exif, de 1 a 8). 0 si no vale o sin memoria. kv_imagen.c */
int kv_obra_imagen(kv_obra *o, const kv_imagen *im, int *orienta);
/* Generación con que está escrito un objeto suelto; 0 si va en un object stream. */
int kv_generacion(const bp_doc *b, int num);
size_t kv_posicion(const bp_doc *b, int num); /* dónde está en lo que lee el motor; 0 si no está suelto */

/* Texto que llega de la aplicación: UTF-8 válido, saltos como \n (o espacios si no se admiten) y sin más controles. */
char *kv_texto_limpio(const char *s, bool saltos);

/* Para escribir otro documento con la protección de este: su clave, /Encrypt y la mitad de /ID de la que sale. Sin
 * protección, los deja vacíos. */
kv_err kv_proteccion(kv_lector *l, kv_llave *llave, kv_buf *cifrado, kv_buf *id);
/* Llama a `fn` para que escriba en `fd`, o en un temporal que acaba en `ruta` si todo va bien. KV_E_FICHERO si no. */
kv_err kv_fichero_nuevo(const kv_doc *d, const char *ruta, int fd, bool (*fn)(void *ctx, int fd), void *ctx);
bool kv_es_original(const kv_doc *d, int fd); /* ¿es el fichero del que se lee? */
bool kv_escribir_todo(int fd, const uint8_t *s, size_t n);

/* Cada parte de kv_doc_guardar. KV_E_ARGUMENTO si algún cambio no vale; los demás fallos, en la obra. */
kv_err kv_rellenar(kv_obra *o, const kv_cambio *v, int n);
kv_err kv_anotar(kv_obra *o, const kv_edicion *c);

#endif /* KV_ESCRIBIR_H */
