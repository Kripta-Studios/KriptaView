/* SPDX-License-Identifier: AGPL-3.0-only */
/* La pantalla de inicio: los documentos recientes, por donde iba cada uno. */
#import "KVComun.h"

NS_ASSUME_NONNULL_BEGIN

extern NSString *const KVHanCambiadoRecientes;          /* aviso, para todas las ventanas */
extern NSString *const KVActividadDocumento;            /* NSUserActivity: una ventana con un documento */

@interface KVInicio : UIViewController
@property (nonatomic, copy) void (^alAbrir)(NSURL *u);
@end

/* Versión, licencia y avisos de lo que lleva dentro la aplicación. */
@interface KVAcerca : UIViewController
@end

extern NSString *const KVCodigo; /* dónde está el código fuente */

NS_ASSUME_NONNULL_END
