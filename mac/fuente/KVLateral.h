/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVVisor.h"

typedef enum KVPestana { KVMiniaturas = 0, KVIndice } KVPestana;

/* Miniaturas e índice. No crea nada hasta que se enseña por primera vez. */
@interface KVLateral : NSViewController <NSTableViewDataSource, NSTableViewDelegate, NSOutlineViewDataSource, NSOutlineViewDelegate>
@property (nonatomic) KVPestana pestana;
@property (nonatomic, copy) void (^alElegir)(void); /* otra pestaña */
- (instancetype)initConVisor:(KVVisor *)v;
- (void)mostrar;             /* se ha desplegado */
- (void)ocultar;
- (void)documentoCambiado;
- (void)paginaCambiada;
- (void)hayDibujo;
@end
