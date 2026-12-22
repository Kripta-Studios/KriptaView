/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFichero.h"

@class KVVentana;

/* NSDocument aporta el panel de abrir, los recientes, las pestañas, el icono del título y volver a abrir las ventanas. */
@interface KVDocumento : NSDocument
@property (nonatomic, readonly) KVFichero *fichero; /* nil mientras falte la contraseña */
- (KVVentana *)ventana;
- (void)desbloquear:(NSString *)clave listo:(void (^)(BOOL))listo; /* la clave no se guarda */
- (void)guardarPosicion;
@end

/* Cualquier fichero se intenta abrir como PDF, tenga la extensión que tenga. */
@interface KVControlador : NSDocumentController
@end
