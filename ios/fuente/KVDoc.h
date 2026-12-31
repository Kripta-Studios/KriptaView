/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un documento abierto, sus teselas y lo que se ha leído de sus páginas. */
#import "KVDatos.h"
#import <CoreGraphics/CoreGraphics.h>
#import <IOSurface/IOSurfaceRef.h>

NS_ASSUME_NONNULL_BEGIN

/* ---------- hilos de trabajo ---------- */

dispatch_queue_t KVFondo(void);          /* abrir, índice, propiedades, guardar */
dispatch_queue_t KVFicheros(void);       /* leer y escribir recientes, en orden */
dispatch_queue_t KVCierre(void);         /* lo que espera a otros hilos: que un cierre lento no retrase la apertura siguiente */
/* Texto, enlaces y notas de una página. Primero lo último que se pide: al desplazarse, las páginas que se ven ahora van
 * antes que las que ya pasaron. */
void KVEnTexto(dispatch_block_t b);
/* Hace algo en un hilo con pila para dibujar (kv_hilo.h) y espera a que acabe. */
void KVConPila(dispatch_block_t b);

/* Una sola vez, antes de abrir nada: letras, memoria del motor y ficheros que otro acorta. */
void KVPrepararMotor(NSString *_Nullable carpetaDeLetras);
/* Memoria para texturas: 1/32 de la del aparato, entre 64 y 256 MB. */
size_t KVTopeTexturas(void);

/* ---------- documento ---------- */

/* Se cierra en segundo plano cuando ya no lo usa nadie: basta con que cada trabajo lo tenga retenido. */
@interface KVDoc : NSObject
@property (nonatomic, readonly) kv_doc *d;
@property (nonatomic, readonly, nullable) kv_teselas *teselas;
@property (nonatomic, readonly) int paginas;
@property (nonatomic, readonly) BOOL guardable;     /* se le pueden escribir cambios */
@property (nonatomic, copy, nullable) dispatch_block_t alRepintar;  /* hilo principal: hay dibujos nuevos */
/* Bloquea. `clave`: se deja a cero al acabar. `como`: lo guardado desde ese documento, sin volver a pedir la contraseña. */
+ (nullable instancetype)abrirFd:(int)fd clave:(nullable NSMutableData *)clave como:(nullable KVDoc *)de error:(kv_err *)err;
- (nullable NSString *)meta:(NSString *)clave;       /* bloquea */
- (void)tope:(size_t)bytes;
/* Otra aplicación ha cambiado el fichero mientras se leía de él: salen páginas en blanco hasta volver a abrirlo. */
@property (nonatomic, readonly) BOOL cambiado;
/* Al empezar a cambiar algo: así, aunque otra aplicación cambie el fichero, se podrá guardar una copia. No espera. */
- (void)asegurar;
/* A lo que se ve le falta contenido porque no hay memoria. Tras cada fotograma; YES una vez por página y visita. */
- (BOOL)leFaltaContenido;
/* La interfaz ha terminado con él: no se dibuja nada más. */
- (void)parar;
@end

/* La superficie de una textura de las que da kv_teselas. */
IOSurfaceRef KVSuperficie(void *textura);
/* Una página en memoria, RGBA con la de color de la pantalla. Bloquea; con pila. */
CGImageRef _Nullable KVImagenDePagina(KVDoc *d, int pagina, int ancho, int alto) CF_RETURNS_RETAINED;
/* La primera, para recientes: espera a que nadie más dibuje ese documento. Bloquea. */
CGImageRef _Nullable KVPortada(KVDoc *d, int ancho, int alto) CF_RETURNS_RETAINED;

/* ---------- lo que se ha leído de las páginas ---------- */

@interface KVPaginaLeida : NSObject
@property (nonatomic, readonly) int n;
@property (nonatomic, readonly) const kv_texto *texto;      /* mientras viva la página */
@property (nonatomic, readonly) NSArray<KVEnlace *> *enlaces;
@property (nonatomic, readonly) NSArray<KVNota *> *notas;
@property (nonatomic, readonly) NSArray<KVCampo *> *campos;
@end

/* Texto, enlaces, notas y campos de las páginas que se están viendo. Se piden en segundo plano y se consultan solo desde el
 * hilo de interfaz, que nunca espera: si no están, no están. */
@interface KVTextos : NSObject
- (instancetype)initCon:(KVDoc *)d;
@property (nonatomic, copy, nullable) void (^alLlegar)(int pagina);
@property (nonatomic) int fijada;                           /* la de la selección no se descarta; -1: ninguna */
- (void)pedir:(int)n;                                       /* se puede llamar en cada fotograma */
/* Pide, de las que se están viendo, las más cercanas a la actual. YES: ya han llegado todas esas. */
- (BOOL)pedir:(const int *)vistas cuantas:(int)n actual:(int)p;
- (nullable KVPaginaLeida *)pagina:(int)n;
- (nullable const kv_texto *)texto:(int)n;
- (nullable KVEnlace *)enlaceEn:(int)n punto:(kv_punto)p margen:(float)m;
- (nullable KVCampo *)campoEn:(int)n punto:(kv_punto)p margen:(float)m; /* el que se puede rellenar */
- (void)recortar:(NSUInteger)tope;
- (void)vaciar;                                             /* ha cambiado lo que dicen las páginas */
- (void)cerrar;
@end

/* ---------- búsqueda ---------- */

/* El resultado en el que se está de una búsqueda en marcha. Se guarda el sitio y no el número: mientras se busca aparecen
 * otros por delante. Solo del hilo de interfaz. */
@interface KVHallazgos : NSObject
@property (nonatomic, readonly) kv_hallazgo actual;         /* pagina -1: ninguno */
@property (nonatomic, readonly) int numero, total;          /* numero desde 0; -1: ninguno */
@property (nonatomic, readonly) BOOL fin, buscando;
@property (nonatomic, readonly) BOOL incompleta;            /* en alguna página no ha habido memoria para buscar: puede haber más */
@property (nonatomic, readonly) NSUInteger version;
@property (nonatomic, copy, nullable) dispatch_block_t alEncontrar; /* hilo principal, como mucho cada 80 ms */
- (void)buscar:(NSString *)s opciones:(unsigned)o en:(KVDoc *)d desde:(int)pagina;
- (void)acabar;
- (BOOL)leer;                                               /* YES: ya se sabe el que estaba pedido, y es el actual */
- (BOOL)mover:(int)paso desde:(int)vista;                   /* siguiente (+1) o anterior (-1), dando la vuelta */
- (int)de:(int)pagina en:(kv_hallazgo *)v tope:(int)n;
@end

NS_ASSUME_NONNULL_END
