/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVVisor.h"

typedef enum KVPestana { KVMiniaturas = 0, KVIndice, KVMarcadores } KVPestana;

/* Miniaturas, índice y marcadores. No crea nada hasta que se enseña por primera vez. */
@interface KVLateral : NSViewController <NSTableViewDataSource, NSTableViewDelegate, NSOutlineViewDataSource, NSOutlineViewDelegate>
@property (nonatomic) KVPestana pestana;
@property (nonatomic, copy) void (^alElegir)(void); /* otra pestaña */
@property (nonatomic, copy) NSIndexSet *marcadores;       /* páginas */
@property (nonatomic, copy) void (^alQuitar)(int pagina); /* un marcador, desde la lista */
- (instancetype)initConVisor:(KVVisor *)v;
- (void)mostrar;             /* se ha desplegado */
- (void)ocultar;
- (void)documentoCambiado;
- (void)paginaCambiada;
- (void)hayDibujo;
@end
