/* SPDX-License-Identifier: AGPL-3.0-only */
/* La página a pantalla completa: dibujo, movimiento, dedos, ratón, lápiz, selección y campos. En el hilo de interfaz solo
 * hay aritmética del encuadre, preguntar qué texturas hay y recolocar capas: las texturas ya están donde las lee la GPU. */
#import <UIKit/UIKit.h>
#import "KVDoc.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, KVMano) { KVLeer = 0, KVLapiz, KVPonerNota };

/* Texto seleccionado de una página: dos extremos que se mueven con los tiradores, por palabras o por caracteres. */
@interface KVSeleccion : NSObject
@property (nonatomic, readonly) int pagina, desde, hasta;
@property (nonatomic, readonly) BOOL hay;
- (void)quitar;
- (void)empezar:(int)pagina desde:(int)a hasta:(int)b;
- (BOOL)extender:(int)a hasta:(int)b;           /* sin levantar el dedo: crece por palabras enteras */
- (void)tomarTirador:(BOOL)inicio;
- (BOOL)moverTirador:(int)i de:(int)n;          /* al cruzar el otro extremo se cambian los papeles */
@end

@protocol KVPaginaOyente <NSObject>
- (void)alTocar;                                /* un toque que no ha dado en nada */
- (void)alMover;                                /* se ha movido o ha cambiado lo que se ve */
- (void)alEmpezarArrastre;
- (void)alPulsarEnlace:(KVEnlace *)e;
- (void)alPulsarCampo:(KVCampo *)c;
- (void)alPulsarNota:(KVFicha *)f;
- (void)alCambiarNotas;                         /* se ha dibujado o borrado algo a mano */
- (void)alPonerNota:(int)pagina punto:(kv_punto)p;
- (void)alSaltarDesde:(int)pagina;
- (void)alSeleccionar:(BOOL)hay;
- (void)alCambiarCajaSeleccion;
- (void)alCambiarTamano;                        /* ya mide lo nuevo */
- (void)alFaltar;                               /* a una página que se ve le falta contenido: no hay memoria */
- (void)alSecundario:(CGPoint)p enlace:(nullable KVEnlace *)e;      /* clic con el otro botón, sin texto debajo */
- (void)alDejarPresentacion;                    /* en una presentación, se ha mantenido el dedo */
- (void)alUsarLapiz;                            /* por primera vez, o ha cambiado entre dibujar y borrar */
@end

@interface KVPagina : UIView
@property (nonatomic, weak, nullable) id<KVPaginaOyente> oyente;
@property (nonatomic, readonly, nullable) KVDoc *doc;
@property (nonatomic, readonly, nullable) KVTextos *textos;
@property (nonatomic, readonly) BOOL listo;
- (void)poner:(nullable KVDoc *)d textos:(nullable KVTextos *)t;    /* nil para soltarlo */
/* Cambia el documento por otra versión suya en cuanto esa tenga dibujado lo que se está viendo. */
- (void)relevar:(KVDoc *)d textos:(KVTextos *)t hecho:(dispatch_block_t)hecho;
- (void)acabarRelevo;                           /* si hay uno a medias, ya */
- (void)repintar;

@property (nonatomic) int tema, giro;
/* Lo que pueden apartarse el principio y el final, y lo que el sistema tapa siempre arriba. En puntos. */
- (void)rellenosArriba:(CGFloat)sup abajo:(CGFloat)inf borde:(CGFloat)borde;
- (void)modo:(kv_modo)m columnas:(int)n portada:(BOOL)portada;      /* sin perder el renglón por el que se iba */
@property (nonatomic, readonly) kv_modo modo;

/* moverse */
@property (nonatomic, readonly) int pagina;
- (void)irPagina:(int)p;
- (void)ir:(kv_destino)d;                       /* apuntando de dónde se viene */
- (BOOL)volverDelSalto;
- (BOOL)adelante;                               /* deshace un «volver» */
- (BOOL)pasarPagina:(int)pasos;
- (void)avanzar:(int)sentido;                   /* una pantalla menos un poco, para no perder el hilo */
- (void)desplazarSuave:(CGFloat)puntos;
- (void)aUnLado:(int)sentido;                   /* si cabe a lo ancho, pasa de página */
- (void)aUnLado:(int)sentido pasando:(BOOL)si;
- (void)alPrincipio;
- (void)alFinal;
- (void)zoomSuave:(double)k;
- (void)ajustarA:(kv_ajuste)a;                  /* a lo ancho o la página entera, y así sigue al cambiar de tamaño */
@property (nonatomic, readonly) kv_ajuste ajuste;
@property (nonatomic, readonly) double zoom;    /* 1: un punto de la página, un punto de la pantalla */
- (void)zoomA:(double)z;
/* Una presentación: un toque pasa de página, y en el primer tercio vuelve; no se selecciona ni se amplía. */
@property (nonatomic) BOOL presentacion;
- (void)mostrar:(int)pagina caja:(kv_rect)c;
- (void)recorrido:(double *)pos total:(double *)total;              /* píxeles; en modo página, páginas */
- (void)ponerRecorrido:(double)pos;
- (int)finDeFila;                               /* la primera página que ya no es de la fila a la vista */

/* por dónde se va */
- (int)altura:(float *)y;                       /* la página y la altura de ella que hay arriba */
@property (nonatomic, readonly) float zoomRelativo;                 /* al ajuste; 0 si está ajustado */
- (void)restaurar:(int)pagina y:(float)y zoom:(float)z;
- (BOOL)seVe:(int)pagina;
- (int)visibles:(int *)v tope:(int)n;
- (CGRect)cajaDe:(kv_rect)c en:(int)pagina;     /* en puntos de esta vista */

/* seleccionar y buscar */
@property (nonatomic, readonly) KVSeleccion *seleccion;
@property (nonatomic, readonly) BOOL llena;                  /* en el último fotograma no había huecos, aunque algo se viera borroso */
@property (nonatomic, readonly) BOOL nitida;                 /* todo lo que se ve, ya a su tamaño. Para las medidas */
@property (nonatomic, readonly) BOOL manejando;
@property (nonatomic, strong, nullable) KVHallazgos *hallazgos;
- (void)quitarSeleccion;
- (KVEnlace *)senalar:(CGPoint)p;      /* lo que hay bajo el otro botón del ratón; si es texto, lo selecciona */
- (void)seleccionarPagina;
- (NSString *)textoSeleccionado;
- (nullable NSData *)cuadrosSeleccion;          /* kv_cuad por renglón */
- (CGRect)cajaSeleccion;                        /* CGRectNull si no se ve */

/* formularios y anotaciones */
@property (nonatomic, strong, nullable) KVFormulario *formulario;
@property (nonatomic, strong, nullable) KVAnotaciones *notas;
@property (nonatomic, strong, nullable) KVCampo *editado;
- (void)camposCambiados;
- (void)asomar:(KVCampo *)c arriba:(CGFloat)a abajo:(CGFloat)b;     /* que quede entre esas dos alturas */
- (void)mano:(KVMano)m color:(int)color;
@property (nonatomic) BOOL goma;
@property (nonatomic, readonly) BOOL conLapiz;  /* se ha usado un Apple Pencil: el dedo ya no dibuja */
- (void)hayTexto:(int)pagina;
- (void)pulsar:(id)cosa;                        /* enlace, campo o nota: para VoiceOver */

- (void)gestoAntes:(UIGestureRecognizer *)g;    /* el de volver, que manda sobre el arrastre */
@end

/* VoiceOver (KVAccesible.m) */
@interface KVPagina (Accesible)
- (void)accesibleReiniciar;
- (void)accesibleMovida;
@end

NS_ASSUME_NONNULL_END
