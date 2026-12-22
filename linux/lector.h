/* SPDX-License-Identifier: AGPL-3.0-only */
#ifndef LECTOR_H
#define LECTOR_H

#include <gtk/gtk.h>
#include "kv.h"

#define KV_ID "com.kriptastudios.KriptaView"
#define KV_ICONO "/com/kriptastudios/KriptaView/icono.svg"
#define MIB (1024u * 1024u)

typedef struct ventana ventana;
typedef struct documento documento;
typedef struct avisador avisador;

struct documento {
    int refs;
    kv_doc *pdf;
    kv_vista *vista;
    kv_teselas *teselas;
    avisador *avisos;
    char *ruta;
    int paginas;
    kv_modo modo;
    int columnas;
    kv_tema tema;
};

struct ventana {
    int refs;
    GtkWidget *marco, *barra, *herramientas, *hoja, *pagina, *total, *zoom;
    GtkWidget *atras, *adelante, *pila, *inicio, *recientes, *espera, *aviso, *mensaje;
    GtkWidget *horizontal, *vertical, *menu;
    GtkAdjustment *x, *y;
    documento *doc;
    guint abrir_id, ocultar_id;
    int escala, ancho, alto;
    bool actualizando, completa, presentacion, barra_oculta, mano, arrastre, en_gesto;
    bool completa_antes, dos_g;
    kv_modo modo_antes;
    kv_ajuste ajuste_antes;
    int columnas_antes, pagina_anterior;
    float zoom_antes, inicio_zoom, zoom_doble;
    double x_gesto, y_gesto, px, py, vx, vy;
    gint64 ultimo, t_pulsado;
    guint inercia, fin_gesto;
    GtkGesture *pinza, *toque, *deslizar;
    gint64 t_apertura;
    bool primera_pintura;
};

/* Las tareas retienen tanto la ventana como el documento. La finalización
 * se omite si ya se cerró la ventana o se sustituyó el documento. */
typedef void (*trabajo_fn)(documento *, gpointer);
typedef void (*fin_fn)(ventana *, documento *, gpointer);
void tarea(ventana *v, documento *d, gpointer datos, trabajo_fn ejecutar, fin_fn fin, GDestroyNotify limpiar);
void dejar_ventana(ventana *v);
void dejar_documento(documento *d);
void desconectar(ventana *v);
void abrir(ventana *v, const char *ruta, const char *clave);
void elegir(ventana *v);
void cargar_recientes(ventana *v);
void aviso(ventana *v, const char *mensaje);
void actualizar(ventana *v);
void activar(ventana *v, const char *accion);
void presentar(ventana *v, bool si);
void ir_a(ventana *v, int pagina);
void paso(ventana *v, int n);
void ajustar(ventana *v, kv_ajuste a);
void desplazar(ventana *v, double dx, double dy, bool pasar);
void configurar_entrada(ventana *v);
void detener_gestos(ventana *v);
void instalar_lienzo(ventana *v);
void avisar_interfaz(void *ctx);
kv_plataforma plataforma_cairo(avisador *avisos);
GtkWidget *boton(ventana *v, const char *icono, const char *ayuda, const char *accion);
void nombre_accesible(GtkWidget *w, const char *nombre);
gint64 inicio_programa(void);
bool medir(void);

#endif
