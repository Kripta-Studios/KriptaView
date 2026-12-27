/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVVisor.h"

typedef enum KVPestana { KVMiniaturas = 0, KVIndice, KVMarcadores, KVPestanaCapas, KVPestanaAdjuntos } KVPestana;

/* Páginas, índice, marcadores y, si el documento tiene, capas y adjuntos. No crea nada hasta que se enseña por primera vez. */
@interface KVLateral : NSViewController <NSTableViewDataSource, NSTableViewDelegate, NSOutlineViewDataSource, NSOutlineViewDelegate>
@property (nonatomic) KVPestana pestana;
@property (nonatomic, copy) void (^alElegir)(void); /* otra pestaña */
@property (nonatomic, copy) NSIndexSet *marcadores;       /* páginas */
@property (nonatomic, copy) void (^alQuitar)(int pagina); /* un marcador, desde la lista */
- (instancetype)initConVisor:(KVVisor *)v;
@property (nonatomic, readonly) BOOL hayCapas, hayAdjuntos; /* no se sabe hasta un momento después de abrir */
@property (nonatomic, copy) void (^alCambiarCapas)(void);
@property (nonatomic, copy) void (^alGuardarAdjunto)(NSString *); /* qué ha pasado */
- (void)leerExtras;
- (void)mostrar;             /* se ha desplegado */
- (void)ocultar;
- (void)cerrar;              /* con la ventana */
- (void)documentoCambiado;
- (void)paginaCambiada;
- (void)hayDibujo;
@end
