/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVExtras.h"
#import "KVOrdenes.h"
#import "KVVisor.h"

/* Texto, enlaces y notas de una página, sacados en segundo plano. */
@interface KVDatos : NSObject
@property (nonatomic, readonly) const kv_texto *texto;
@property (nonatomic, readonly) const kv_enlace *enlaces;
@property (nonatomic, readonly) int nEnlaces;
@property (nonatomic, readonly) const kv_nota *notas;
@property (nonatomic, readonly) int nNotas;
@property (nonatomic, readonly) const kv_campo *campos; /* los que se pueden rellenar están entre estos */
@property (nonatomic, readonly) int nCampos;
@property (nonatomic, readonly) NSArray<KVAdjunto *> *adjuntos; /* los que se ven en la página */
@end

@class KVFormulario, KVNotas;

/* Lo que se hace encima de las páginas: ratón, teclado, selección, resaltados y accesibilidad. */
@interface KVLienzo : NSView <NSServicesMenuRequestor, NSMenuItemValidation, KVOrdenesLienzo>
- (instancetype)initConVisor:(KVVisor *)v;
@property (nonatomic, weak, readonly) KVVisor *visor;
@property (nonatomic, readonly) KVFormulario *formulario;
@property (nonatomic, readonly) KVNotas *notas;
- (void)documentoCambiado:(BOOL)recarga;
- (void)colocarMarcas; /* en cada fotograma */

- (KVDatos *)datos:(int)pagina;                              /* nil si aún no están */
- (void)datos:(int)pagina listos:(void (^)(KVDatos *))hacer; /* ya mismo, o cuando lleguen */

@property (nonatomic, readonly) BOOL haySeleccion;
- (void)quitarSeleccion;
- (void)seguirEnlace:(const kv_enlace *)l;
- (void)guardarAdjunto:(KVAdjunto *)a;
- (void)dobleToque:(NSPoint)p; /* en el lienzo */
- (void)textoSeleccionado:(void (^)(NSString *))listo;
- (void)cuadrosSeleccionados:(void (^)(NSDictionary<NSNumber *, NSData *> *))listo; /* los kv_cuad de cada página */
- (NSString *)textoSeleccionadoYa; /* solo de las páginas que ya tienen su texto */
/* De la página: [desde, hasta) seleccionado. */
- (BOOL)seleccionEn:(int)pagina de:(int)n desde:(int *)desde hasta:(int *)hasta;

/* `v`, ordenados por página; se copian. */
- (void)hallazgos:(const kv_hallazgo *)v n:(int)n actual:(int)actual;
@end

/* KVAccesible.m */
@interface KVLienzo (Accesible)
- (void)accesibleCambio;
- (void)accesibleTexto:(int)pagina;
@end
