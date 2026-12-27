/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que se recuerda entre un día y otro (almacen.cpp). */
#ifndef AJUSTES_H
#define AJUSTES_H

#include "comun.h"

struct Ajustes {
    int aspecto;               /* 0 el del sistema, 1 claro, 2 oscuro */
    int color_pagina;          /* kv_tema */
    int color_propio = 0xc7edcc;
    int pestana;
    int modo;                  /* 0 continua, 1 por páginas, 2 doble */
    int doble_ancha;
    int portada = 1;
    int panel;                 /* si está abierto */
    int x = INT_MIN, y, w, h, maximizada;
};
extern Ajustes ajustes;
void ajustes_leer();
void ajustes_escribir();

/* Un documento que se ha abierto alguna vez. Los que se han quitado de la lista conservan sus marcadores. */
struct Reciente {
    Txt ruta, nombre;
    int64_t tam;
    uint64_t fecha;            /* ms desde 1970 */
    int paginas, pagina;
    float y;                   /* altura de la página que quedaba arriba, en puntos */
    float zoom;                /* respecto a ajustado al ancho; 0: ajustado */
    int giro, modo;            /* modo: -1, el de la aplicación */
    bool visible;
    int *marcas;               /* de menor a mayor */
    int n_marcas;
};
void reciente_copiar(Reciente &a, const Reciente &de);
void reciente_soltar(Reciente &r);
void recientes_leer(Vec<Reciente> &v); /* bloquea */
void recientes_soltar(Vec<Reciente> &v);
/* El de esa ruta o, si ha cambiado de sitio, el del mismo nombre y tamaño. Bloquea. */
bool reciente_buscar(const wchar_t *ruta, int64_t tam, Reciente *r);
void reciente_apuntar(const Reciente &r);         /* el primero de la lista; bloquea */
void reciente_quitar(const wchar_t *ruta);        /* bloquea */
Txt portada_ruta(const wchar_t *ruta);
bool portada_hacer(kv_doc *d, const wchar_t *ruta, bool otra); /* bloquea */

/* Guardar encima de un fichero que alguien tiene abierto, donde no se puede sustituir (guardar.cpp): el original pasa a llamarse
 * `copia`, en la misma carpeta, y `de` se pone en su sitio con `poner`. Se apunta antes de empezar, así que si el programa se
 * corta en cualquier punto, apartados_revisar devuelve el original a su sitio o borra la copia. false: todo sigue como estaba,
 * o como mucho el original con su otro nombre y apuntado. Bloquea. */
bool apartado_sustituir(const wchar_t *de, const wchar_t *a, const wchar_t *copia, bool (*poner)(const wchar_t *, const wchar_t *), bool (*cambiado)(void *),
                        void *dato);
void apartados_revisar();      /* bloquea */
void apartados_al_arrancar();  /* antes de abrir nada: quizá lo que falta es lo que se va a abrir. Espera poco. */
#ifdef KV_PRUEBAS_UI
void prueba_punto(int n);      /* aquí se puede cortar el programa */
#else
inline void prueba_punto(int) {}
#endif

#endif
