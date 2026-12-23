/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFichero.h"

/* Imprime dibujando con el motor, a la resolución de la impresora y en el hilo de impresión. */
@interface KVImpresion : NSView
+ (NSPrintOperation *)operacionDe:(KVFichero *)f info:(NSPrintInfo *)i titulo:(NSString *)t pagina:(int)actual alFallar:(void (^)(int pagina))mal;
@end
