/* SPDX-License-Identifier: MIT */
/* KriptaView: interfaz binaria con un motor de PDF ajeno.
 *
 * Un módulo exporta UNA función, kv_motor_v1, que devuelve una tabla constante. Todo lo demás debe ir oculto.
 *
 * Reglas
 *  - Solo tipos de C con tamaño fijo. Ninguna excepción ni pánico cruza la frontera: se convierte en un código.
 *  - Todas las estructuras empiezan por su tamaño (`tam`), que rellena quien las crea. Para ampliar la interfaz se
 *    añaden campos al final y no se toca lo que hay; si algún día hay que tocarlo, será kv_motor_v2.
 *  - La memoria la libera quien la reservó. Los píxeles son siempre de quien llama.
 *  - Páginas desde 0. Puntos: 1/72", origen arriba a la izquierda, con /Rotate y /UserUnit ya aplicados.
 *  - Un documento se abre y se cierra sin nadie más usándolo. Sin KV_MC_PARALELO, el lector no hace nunca dos
 *    llamadas a la vez sobre el mismo documento; sobre documentos distintos, sí, en cualquier motor. */
#ifndef KV_MOTOR_H
#define KV_MOTOR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KV_MOTOR_ABI 1u
#define KV_MOTOR_SIMBOLO "kv_motor_v1"

#if defined(_WIN32)
#define KV_MOTOR_EXPORTA __declspec(dllexport)
#else
#define KV_MOTOR_EXPORTA __attribute__((visibility("default")))
#endif

/* Resultado de las llamadas: 0 o uno de estos. */
enum {
    KV_ME_OK = 0,
    KV_ME_ARGUMENTO = -1,
    KV_ME_FORMATO = -2,     /* no es un PDF o está demasiado dañado para este motor */
    KV_ME_CONTRASENA = -3,  /* cifrado, y `clave` falta o no vale */
    KV_ME_MEMORIA = -4,
    KV_ME_PAGINA = -5,      /* la página no existe o no se puede leer */
    KV_ME_DIBUJO = -6,
    KV_ME_CANCELADO = -7,   /* el contenido del búfer no vale */
    KV_ME_NO_SOPORTADO = -8 /* p. ej. un recorte mayor de lo que admite: el lector reintenta con teselas menores */
};

/* Capacidades: solo lo que cambia lo que hace el lector. */
enum {
    KV_MC_RECORTE = 1u << 0,    /* un recorte cuesta en proporción a su tamaño. Sin ella, `dibujar` lo admite igual,
                                   pero hace la página entera: el lector pide páginas enteras y recorta él */
    KV_MC_PARALELO = 1u << 1,   /* `dibujar` y `pagina` admiten varias llamadas a la vez sobre un documento */
    KV_MC_CANCELA = 1u << 2,    /* hace caso de `cancelar` */
    KV_MC_HILOS = 1u << 3,      /* hace caso de `hilos` */
    KV_MC_CONTRASENA = 1u << 4, /* hace caso de `clave` */
    KV_MC_JIT = 1u << 5         /* genera código en marcha: en macOS pide el permiso allow-jit */
};

typedef struct kv_motor_fuente {
    uint32_t tam;
    const char *clave;      /* UTF-8; NULL = solo la contraseña vacía */
    const uint8_t *datos;   /* el fichero entero, proyectado; vive hasta `cerrar`. Nunca NULL */
    size_t n;
    const char *ruta;       /* UTF-8, el mismo fichero, para el motor que lo prefiera; puede ser NULL */
} kv_motor_fuente;

typedef struct kv_motor_pagina {
    uint32_t tam;
    double ancho, alto;     /* en puntos, finitos y > 0 */
    /* Del espacio de usuario del PDF a puntos: x' = m0 x + m2 y + m4, y' = m1 x + m3 y + m5. Es la que usa este motor al
     * dibujar. Con ella se coloca el texto que lea otro motor, aunque entiendan distinto la CropBox o el giro. */
    double m[6];
} kv_motor_pagina;

typedef struct kv_motor_dibujo {
    uint32_t tam;
    int32_t pagina;
    int32_t ancho, alto;    /* píxeles de la página entera */
    int32_t x, y, w, h;     /* recorte que se pinta, dentro de la página */
    int32_t hilos;          /* 0 = los que quiera el motor */
    uint8_t *px;            /* h filas de `paso` bytes; R, G, B, A con A = 255, sobre blanco. Lo que sobra de cada fila, sin tocar */
    size_t paso;            /* >= 4 * w */
    const uint8_t *cancelar; /* NULL, o un byte que otro hilo pone a 1 (lectura atómica relajada) para cortar */
} kv_motor_dibujo;

/* Salidas de las funciones opcionales: el motor llama una vez por elemento, en orden, desde el mismo hilo. Las cadenas
 * valen solo durante la llamada. Coordenadas en puntos de la página (o de la de destino). */
enum { KV_MCAR_FIN_LINEA = 1, KV_MCAR_FIN_PARRAFO = 2, KV_MCAR_INVENTADO = 4 }; /* las mismas que KV_CAR_* */
typedef void (*kv_motor_sale_car)(void *ctx, uint32_t u, uint32_t marcas, const float x[4], const float y[4]);
/* pagina -1 y uri NULL: sin destino. x, y: NAN = no cambiar. */
typedef void (*kv_motor_sale_enlace)(void *ctx, const float caja[4], int32_t pagina, float x, float y, const char *uri);
typedef void (*kv_motor_sale_entrada)(void *ctx, const char *titulo, int32_t nivel, int32_t pagina, float x, float y,
                                      const char *uri);

typedef struct kv_motor {
    uint32_t abi;           /* KV_MOTOR_ABI */
    uint32_t tam;           /* sizeof(kv_motor) con el que se compiló el módulo */
    const char *nombre;     /* "Centollo PDF" */
    const char *version;    /* "1.1.0" */
    const char *licencia;   /* SPDX: "Apache-2.0". El lector la enseña en «Acerca de» */
    uint32_t capacidades;   /* KV_MC_* */
    uint32_t pila;          /* bytes de pila que necesita quien llama; 0 = le bastan 512 KB */

    /* ---- Obligatorio ---- */
    int32_t (*abrir)(const kv_motor_fuente *f, void **doc);
    void (*cerrar)(void *doc);
    int32_t (*paginas)(void *doc);                                   /* > 0, o un KV_ME_* */
    int32_t (*pagina)(void *doc, int32_t i, kv_motor_pagina *sale);
    int32_t (*dibujar)(void *doc, const kv_motor_dibujo *d);

    /* ---- Opcional: NULL si no lo tiene, y entonces lo da KriptaPDF ---- */
    void (*soltar_memoria)(void *doc);
    int32_t (*texto)(void *doc, int32_t i, kv_motor_sale_car sale, void *ctx);
    int32_t (*enlaces)(void *doc, int32_t i, kv_motor_sale_enlace sale, void *ctx);
    int32_t (*indice)(void *doc, kv_motor_sale_entrada sale, void *ctx);
} kv_motor;

/* Lo mínimo que tiene que traer un módulo de la versión 1. */
#define KV_MOTOR_TAM_MIN offsetof(kv_motor, soltar_memoria)

typedef const kv_motor *(*kv_motor_entrada)(void);
#ifdef KV_MOTOR_MODULO
KV_MOTOR_EXPORTA const kv_motor *kv_motor_v1(void);
#endif

/* ---- Lado del lector ---- */

/* Comprueba la tabla y la copia en *m. NULL si vale; si no, el motivo. */
const char *kv_motor_adoptar(const kv_motor *tabla, kv_motor *m);
/* Lo mismo desde un módulo (.so, .dylib). Ejecuta código ajeno: solo con módulos que el usuario haya elegido. */
const char *kv_motor_cargar(const char *ruta, kv_motor *m);

#ifdef __cplusplus
}
#endif
#endif /* KV_MOTOR_H */
