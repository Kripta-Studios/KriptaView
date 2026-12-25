/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"

/* La barra de abajo: páginas, por dónde se va, el zoom y los ajustes de lectura. Aparece al moverse o al acercar el
 * ratón, y se va sola. Al pulsar el número, o con ⌥⌘G, se escribe a qué página ir. */
@interface KVIndicador : NSView <NSTextFieldDelegate>
@property (nonatomic, copy) void (^alElegir)(NSString *); /* lo escrito; nil si se cancela */
- (void)pagina:(NSString *)p de:(int)n zoom:(double)z enseñar:(BOOL)si;
- (void)escribir;
- (void)cerca:(BOOL)si; /* el ratón ronda por ahí */
@end
