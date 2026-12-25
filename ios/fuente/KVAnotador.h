/* SPDX-License-Identifier: AGPL-3.0-only */
/* Poner, cambiar y quitar anotaciones; la barra para escribir en un campo, y el tirador del borde. */
#import "KVPagina.h"
#import "KVPaneles.h"

NS_ASSUME_NONNULL_BEGIN

@protocol KVSitio <NSObject>
- (void)abrirHoja:(NSString *)nombre contenido:(UIView *)v junto:(CGRect)caja;
- (void)cerrarHojaY:(nullable dispatch_block_t)despues;
- (void)ensenar:(UIViewController *)c;
- (void)alCambiarNotas;
- (void)alEscribirNota;                         /* ha cambiado el texto de una que no está acabada */
- (void)alCambiarModo;                          /* ha empezado o acabado el de dibujar o el de poner una nota */
- (void)avisar:(NSString *)texto;
@end

@interface KVAnotador : NSObject
@property (nonatomic, readonly) UIView *barra;  /* sustituye a la de abajo mientras se dibuja o se busca dónde poner una nota */
@property (nonatomic, readonly) BOOL activo;
- (instancetype)initCon:(KVPagina *)p sitio:(id<KVSitio>)s;
- (void)marcar:(kv_nota_clase)clase color:(int)color;
- (void)comentar;                               /* lo seleccionado o, si no hay nada, suelto donde se toque */
- (void)ponerNota:(int)pagina punto:(kv_punto)p;
- (void)ver:(KVFicha *)f;
- (void)dibujar;
- (void)acabar;
- (void)refrescar;
- (void)alUsarLapiz;
- (void)deshacer:(BOOL)alReves;
@end
NSString *KVNombreNota(KVNota *n);

/* Pegada al teclado; lo escrito se va viendo en la página. Aquí la letra tiene siempre el tamaño del sistema. */
@interface KVEditorCampo : UIView
@property (nonatomic, readonly, nullable) KVCampo *campo;
@property (nonatomic, copy) void (^alEscribir)(KVCampo *c, NSString *s);
@property (nonatomic, copy) void (^alSeguir)(int paso);     /* -1: el campo anterior; 1: el siguiente; 0: se acabó */
- (void)abrir:(KVCampo *)c valor:(NSString *)v haySiguiente:(BOOL)si;
- (void)cerrar;
@end

/* Para recorrer el documento deprisa. */
@interface KVTirador : UIView
@property (nonatomic, copy) void (^alArrastrar)(CGFloat fraccion, BOOL fin);
@property (nonatomic, readonly) BOOL arrastrando;
- (void)pista:(CGFloat)arriba abajo:(CGFloat)abajo derecha:(CGFloat)x;
- (void)poner:(double)fraccion;
@end

NS_ASSUME_NONNULL_END
