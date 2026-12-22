/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"

/* Página y zoom: aparece abajo al moverse y se va solo. Al pulsarlo, o con ⌥⌘G, se escribe a qué página ir. */
@interface KVIndicador : NSView <NSTextFieldDelegate>
@property (nonatomic, copy) void (^alElegir)(NSString *); /* lo escrito; nil si se cancela */
- (void)pagina:(NSString *)p de:(int)n zoom:(double)z enseñar:(BOOL)si;
- (void)escribir;
@end
