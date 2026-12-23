/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVVisor.h"

/* La barra de búsqueda y lo que encuentra. */
@interface KVBuscador : NSObject <NSSearchFieldDelegate>
@property (nonatomic, strong) NSLayoutConstraint *arriba; /* su sitio: baja si no hay otra forma de no tapar el hallazgo */
@property (nonatomic, readonly) NSView *vista;
@property (nonatomic, readonly) BOOL abierto;
- (instancetype)initConVisor:(KVVisor *)v;
- (void)abrir:(NSString *)texto;  /* nil: lo último que se buscó */
- (void)cerrar;
- (void)saltar:(int)n;            /* +1, -1 */
- (void)repetir;                  /* el documento ha cambiado */
- (NSString *)resumen;            /* «3 de 57» */
@end
