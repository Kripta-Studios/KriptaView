/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVLienzo.h"

/* Los campos de los formularios, como controles nativos encima de la página.
 *
 * Mientras un campo no cambia se ve el dibujo del propio PDF, con un velo que dice que se puede rellenar. El control se
 * crea al ir a usarlo, o si lo pide VoiceOver (hay páginas con cientos), y desde entonces se conserva. Cada hoja tiene
 * una vista con las coordenadas de la página: al ampliar solo cambia esa vista, y al desplazarse no cambia nada. */
@interface KVFormulario : NSObject <NSTextFieldDelegate, NSTableViewDataSource, NSTableViewDelegate>
- (instancetype)initEn:(KVLienzo *)l;
- (void)colocar; /* en cada fotograma */
- (void)llegan:(KVDatos *)d pagina:(int)p;
- (void)documentoCambiado:(BOOL)recarga;
- (void)dibujoListo; /* tras recargar, las páginas a la vista ya son las nuevas */

/* ¿Hay un campo en ese punto del lienzo? Dice si se escribe en él y para qué es. */
- (BOOL)campoEn:(NSPoint)p escribir:(BOOL *)escribir rotulo:(NSString **)rotulo;
- (NSArray<NSView *> *)camposDe:(int)pagina;    /* para VoiceOver */
- (void)tabular:(int)n;                         /* +1, -1: desde el que tiene el foco o desde la página que se lee */

- (NSArray<KVCambio *> *)cambios;               /* lo que aún no está en el fichero */
- (NSArray<KVCambio *> *)cambiosParaGuardar;    /* y lo que se escriba a partir de ahora ya es otro cambio */
- (void)guardados:(NSArray<KVCambio *> *)v;     /* el documento que se va a poner ya los lleva */
- (void)refrescarTodo;                         /* ha cambiado el tema */
- (void)olvidar;                                /* volver a lo guardado */
@end
