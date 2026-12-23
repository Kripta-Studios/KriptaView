/* SPDX-License-Identifier: AGPL-3.0-only */
/* Parte de la capa de texto que depende del motor: lo que comparten kv_texto_extraer.c y kv_texto_fuentes.c. */
#ifndef KV_TEXTO_MOTOR_H
#define KV_TEXTO_MOTOR_H

#include "kripta_fnt_prog.h"
#include "kripta_fuentes.h"
#include "kv_interno.h"
#include "kv_texto.h"

/* Tabla de dispersión de claves de 64 bits distintas de 0. */
typedef struct kvm_mapa { uint64_t *k; void **v; size_t cap, n; } kvm_mapa;
bool kvm_mapa_buscar(const kvm_mapa *m, uint64_t k, void **v);
bool kvm_mapa_poner(kvm_mapa *m, uint64_t k, void *v); /* false: sin memoria */
void kvm_mapa_vaciar(kvm_mapa *m);

/* Descodifica un flujo hasta `tope` bytes (lo que pase se pierde); NULL si no se puede. free(). */
uint8_t *kvm_leer_flujo(bp_doc *b, bp_arena *a, const bp_val *stm, size_t tope, size_t *n);

/* Texto y ancho de un código. `u`: un carácter, 0 si no se sabe, KVF_NADA si no representa ninguno, o KVF_VARIOS más
 * la posición en `varios` de una secuencia precedida por su longitud. */
#define KVF_NADA 0xFFFFFFFFu
#define KVF_VARIOS 0x80000000u
typedef struct kvf_codigo { uint32_t u; float ancho; } kvf_codigo;

typedef struct kvf_rango { uint32_t a, b, v; } kvf_rango; /* códigos a..b -> v, v + 1... */
typedef struct kvf_rangos { kvf_rango *r; int n, cap; } kvf_rangos;
typedef struct kvf_espacio { uint32_t a, b; int nb; } kvf_espacio;
typedef struct kvf_ancho { uint32_t a, b; float w, vx, vy; } kvf_ancho;
typedef struct kvf_anchos { kvf_ancho *r; int n, cap; } kvf_anchos;

typedef enum kvf_corte { KVF_DOS = 0, KVF_CMAP, KVF_UTF8, KVF_UTF16, KVF_UTF32 } kvf_corte;

typedef struct kvf_fuente {
    bool compuesta, vertical;
    float asc, desc;             /* en unidades de Tf */
    float em;                    /* cuerpo de la letra, en esas unidades: 1 salvo en Type3 */
    kvf_codigo simple[256];
    /* compuesta */
    kvf_corte corte;             /* cómo se parte la cadena en códigos */
    bool codigo_es_unicode;      /* /Encoding UniXX-... */
    int coleccion;               /* de Adobe, para kv_cid_unicode; -1 si no es ninguna */
    int cid_latino;              /* con un CMap Unicode, el CID del espacio, al que sigue el ASCII; 0: el CID es el código */
    kvf_espacio esp[32];
    int n_esp;
    kvf_rangos cid;              /* código -> CID */
    kvf_rangos cid_base;         /* lo mismo, del CMap en que se apoya el otro */
    kvf_rangos uni;              /* código -> Unicode */
    uint32_t *varios;
    int n_varios, cap_varios;
    uint16_t *gid_uni;           /* CID -> Unicode sacado del cmap de la fuente incrustada, si no hay otra cosa */
    int n_gid_uni;
    int orden;                   /* 1: los glifos siguen el orden de Mac; 2: el de Arial, más largo */
    kvf_anchos w, w2;
    float dw, dw2_vy, dw2_w1;
    kvf_codigo *pag[256];        /* memoria de los códigos de dos bytes ya vistos */
    size_t bytes;                /* lo que ocupa */
    size_t coste;                /* lo que ha costado cargarla, en bytes leídos */
} kvf_fuente;

/* `fd`: el diccionario de la fuente ya resuelto (NULL: ninguna). `res` y `nombre`, los del Tf. NULL sin memoria. */
kvf_fuente *kvf_cargar(bp_doc *b, bp_arena *a, const bp_val *fd, const bp_val *res, const char *nombre);
void kvf_liberar(kvf_fuente *f);
/* Siguiente código de una cadena de fuente compuesta (n > 0): bytes que ocupa. */
int kvf_siguiente(const kvf_fuente *f, const uint8_t *s, size_t n, uint32_t *cod);
kvf_codigo kvf_buscar(kvf_fuente *f, uint32_t cod);
/* Origen vertical (vx, vy) del código, en em. */
void kvf_origen_vertical(const kvf_fuente *f, uint32_t cod, float ancho, float *vx, float *vy, float *w1);

#endif /* KV_TEXTO_MOTOR_H */
