/* SPDX-License-Identifier: AGPL-3.0-only */
/* El lector: la página a pantalla completa y, al tocarla, dos barras ligeras. */
#import "KVComun.h"

NS_ASSUME_NONNULL_BEGIN

@interface KVLector : UIViewController
- (instancetype)initCon:(NSURL *)u;
- (nullable instancetype)initConSesion:(NSDictionary *)d;   /* lo que dio `sesion`, tras cerrar el sistema la aplicación */
- (nullable NSDictionary *)sesion;                          /* y los cambios sin guardar, en un fichero. nil: nada abierto */
@property (nonatomic, readonly, nullable) NSURL *url;      /* nil: aún se está buscando */
@property (nonatomic, readonly) BOOL fallido;              /* no se ha podido abrir */
@property (nonatomic, copy) void (^alSalir)(void);
@property (nonatomic, copy) void (^alAbrirOtro)(NSURL *u);
@property (nonatomic, copy) void (^alReabrir)(NSURL *u);    /* el mismo, que ha cambiado: otra vez desde el principio */
- (BOOL)puedeSalir;                 /* NO: hay cambios, y ya ha empezado a preguntar */
- (BOOL)dejaVolver;                 /* con el gesto desde el borde */
- (void)aSegundoPlano;
- (void)aPrimerPlano;
- (void)avisar:(NSString *)texto;
- (void)despejarY:(dispatch_block_t)seguir;                 /* quita lo que haya encima y sigue cuando ya no esté */
- (void)conCambios:(NSString *)sinGuardar seguir:(dispatch_block_t)seguir;
@property (nonatomic, readonly) id pagina;                  /* KVPagina: para las medidas */
@end

/* Elegir un PDF con el selector del sistema. */
void KVElegir(UIViewController *desde, void (^al)(NSURL *u));

NS_ASSUME_NONNULL_END
