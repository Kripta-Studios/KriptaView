/* SPDX-License-Identifier: AGPL-3.0-only */
/* Prueba sin interacción: solo con -DKV_GUION=ON, nunca en lo que se distribuye. KV_GUION_FICHERO tiene una orden por línea:
 *   abrir RUTA | espera SEGUNDOS | tam ANCHO ALTO | captura FICHERO.png | lector MENSAJE | pagina MENSAJE | anotador MENSAJE
 *   ir PÁGINA | buscar TEXTO | mira CLAVE (de la página) | toca X Y | pulsa TEXTO DE ACCESIBILIDAD | desplaza PUNTOS FOTOGRAMAS | movil | hoja FICHERO.png
 *   rellena N TEXTO | marca N | campos | notas | ficha N QUÉ | pon X Y | resalta TIPO COLOR | letra CATEGORÍA | opciones [CUÁL] | voz | primero RUTA | salto PÁGINA | acerca | dialogo | escribe TEXTO | responde BOTÓN | sesion | recupera
 *   zoom FACTOR (hasta que está nítido) | amplia FACTOR FOTOGRAMAS (como un pellizco, fotograma a fotograma)
 *   menus | manda MENSAJE (como un atajo) | copiado | adjuntos [N] | papel FICHERO.pdf | provisionales | ajuste CLAVE VALOR | tema N | aspecto N | arbol | inicio | memoria | salir
 *   lee CLAVE (del lector) | encima (qué hay) | arriba MENSAJE | comenta TEXTO (en el comentario abierto) | anade FICHERO (un byte)
 *   panel PESTAÑA | fila N | desfila N | marcador N (como si lo cambiara otra ventana) | sinpaneles (uno de mentira al elegir ficheros) | elige RUTA | suelta RUTA [datos]
 *   fondo (como al pasar a segundo plano) | sesiones | rescata NOMBRE (ese aviso) | cambia CLAVE NÚMERO | duplica DE A | quita RUTA
 *   cancela (el de elegir ficheros) | piezas (vuelve a leer capas, adjuntos y firmas) | muere (sin avisar)
 *   muerealponer (al ir a relevar el documento, ya guardado) | muerealescribir BYTES (a mitad, escribiendo encima) */
#import "KVLector.h"
#import "KVPagina.h"
#import "KVAnotador.h"
#import "KVSesion.h"
#include <dlfcn.h>
#include <mach/mach.h>
#include <objc/message.h>
#include <objc/objc-exception.h>
#include <sys/resource.h>

@interface UIView (KVGuion)
- (UIView *)kv_con:(NSString *)t;
@end
@implementation UIView (KVGuion)
- (UIView *)kv_con:(NSString *)t {
    if (self.hidden || self.alpha < 0.01) return nil;
    if ([self.accessibilityLabel hasPrefix:t] || ([self isKindOfClass:UIButton.class] && [((UIButton *)self).configuration.title hasPrefix:t])) return self;
    for (UIView *v in self.subviews.reverseObjectEnumerator) {
        UIView *x = [v kv_con:t];
        if (x) return x;
    }
    return nil;
}
@end

/* El de elegir ficheros es del sistema y saldría en el Mac. */
@interface KVDeMentira : UIViewController
@property (nonatomic, weak) id<UIDocumentPickerDelegate> delegate;
@property (nonatomic) BOOL shouldShowFileExtensions;
@property (nonatomic, copy) NSArray<NSURL *> *lleva;
@end
@implementation KVDeMentira
@end
__attribute__((ns_returns_retained)) static id deMentira(__attribute__((ns_consumed)) id yo, SEL s, NSArray *v, BOOL copia) {
    (void)yo, (void)s, (void)copia;
    KVDeMentira *m = [KVDeMentira new];
    m.lleva = v;
    return m;
}

@interface KVGuion : NSObject
@end
@implementation KVGuion {
    UIWindow *_w;
    NSMutableArray<NSString *> *_o;
    CADisplayLink *_reloj;
    int _quedan, _hechos, _huecos;
    CGFloat _paso, _aumento;
    NSDictionary *_sesion;
    double _peor, _suma, _antes;
}
static KVGuion *uno;
static double ya(void) { return CACurrentMediaTime(); }
static double cpu(void) {
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
}
static id revienta(id o) { /* al lanzarla: AppKit se queda con ellas */
    NSException *e = o;
    printf("EXCEPCIÓN %s: %s\n%s\n", e.name.UTF8String, e.reason.UTF8String, [e.callStackSymbols componentsJoinedByString:@"\n"].UTF8String);
    fflush(stdout);
    return o;
}
void KVGuionEmpezar(UIWindow *w);
void KVGuionEmpezar(UIWindow *w) {
    if (uno) return;
    NSString *s = [NSString stringWithContentsOfFile:@(getenv("KV_GUION_FICHERO") ?: "") encoding:NSUTF8StringEncoding error:NULL];
    if (!s) return;
    setvbuf(stdout, NULL, _IOLBF, 0);
    objc_setExceptionPreprocessor(revienta);
    uno = [KVGuion new];
    uno->_w = w;
    uno->_o = [[s componentsSeparatedByString:@"\n"] mutableCopy];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [uno sigue]; });
}
- (UIViewController *)arriba {
    UIViewController *c = _w.rootViewController;
    while (c.presentedViewController) c = c.presentedViewController;
    if (getenv("KV_VERBOSO")) printf("  arriba: %s, vista %s en %s, %s, ventana %s %s\n", object_getClassName(c), NSStringFromCGRect(c.view.frame).UTF8String, object_getClassName(c.view.superview), object_getClassName(c.presentationController), object_getClassName(c.view.window), c.view.window == _w ? "(la de siempre)" : "(otra)");
    return c;
}
- (KVLector *)lector {
    UIViewController *c = ((UINavigationController *)_w.rootViewController).topViewController;
    return [c isKindOfClass:KVLector.class] ? (KVLector *)c : nil;
}
- (KVPaginaLeida *)leida {
    KVPagina *v = (KVPagina *)[self.lector pagina];
    return [(KVTextos *)[self.lector valueForKey:@"textos"] pagina:v.pagina];
}
- (NSArray<KVCampo *> *)campos { return [self leida].campos; }
- (void)campo:(int)n tipo:(BOOL)casilla {
    for (KVCampo *c in [self campos]) if (c.rellenable && c.marcable == casilla && (casilla || c.c->tipo == KV_CAMPO_TEXTO) && --n == 0) {
        printf("  campo «%s»\n", c.nombre.UTF8String);
        [(id<KVPaginaOyente>)self.lector alPulsarCampo:c];
        return;
    }
    printf("  no hay tantos campos\n");
}
/* Un segmento de KVSelector o UISegmentedControl también se busca por su texto. */
- (BOOL)segmento:(NSString *)t en:(UIView *)v {
    if ([v isKindOfClass:UISegmentedControl.class]) {
        UISegmentedControl *s = (UISegmentedControl *)v;
        for (NSUInteger i = 0; i < s.numberOfSegments; i++) if ([[s titleForSegmentAtIndex:i] isEqual:t]) {
            s.selectedSegmentIndex = (NSInteger)i;
            [s sendActionsForControlEvents:UIControlEventValueChanged];
            return YES;
        }
    }
    for (UIView *x in v.subviews) if ([self segmento:t en:x]) return YES;
    return NO;
}
- (void)manda:(NSString *)m a:(id)o {
    SEL s = NSSelectorFromString(m);
    if (![o respondsToSelector:s]) {
        printf("  %s no responde a %s\n", object_getClassName(o), m.UTF8String);
        return;
    }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
    [o performSelector:s withObject:nil];
#pragma clang diagnostic pop
}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
- (void)sigue {
    while (_o.count) {
        NSString *l = [_o.firstObject stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        [_o removeObjectAtIndex:0];
        if (!l.length || [l hasPrefix:@"#"]) continue;
        NSRange e = [l rangeOfString:@" "];
        NSString *q = e.length ? [l substringToIndex:e.location] : l, *r = e.length ? [l substringFromIndex:e.location + 1] : @"";
        NSArray<NSString *> *p = [r componentsSeparatedByString:@" "];
        KVPagina *v = (KVPagina *)[self.lector pagina];
        printf("[%8.3f] %s\n", ya(), l.UTF8String);
        if ([q isEqual:@"espera"]) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(r.doubleValue * 1e9)), dispatch_get_main_queue(), ^{ [self sigue]; });
            return;
        } else if ([q isEqual:@"abrir"]) {
            [(id)_w.windowScene.delegate performSelector:NSSelectorFromString(@"abrir:") withObject:[NSURL fileURLWithPath:r]];
        } else if ([q isEqual:@"inicio"]) {
            [self manda:@"volver" a:_w.windowScene.delegate];
        } else if ([q isEqual:@"tam"]) {
            CGSize t = CGSizeMake(p[0].doubleValue, p[1].doubleValue);
            _w.windowScene.sizeRestrictions.minimumSize = t;
            _w.windowScene.sizeRestrictions.maximumSize = t;
        } else if ([q isEqual:@"lector"]) {
            [self manda:r a:self.lector];
        } else if ([q isEqual:@"pagina"]) {
            [self manda:r a:v];
        } else if ([q isEqual:@"anotador"]) {
            [self manda:r a:[self.lector valueForKey:@"anotador"]];
        } else if ([q isEqual:@"ir"]) {
            [v irPagina:r.intValue - 1];
        } else if ([q isEqual:@"buscar"]) {
            [self.lector performSelector:NSSelectorFromString(@"abrirBusqueda:") withObject:r];
        } else if ([q isEqual:@"mira"]) {
            printf("  %s = %s\n", r.UTF8String, [[v valueForKeyPath:r] description].UTF8String);
        } else if ([q isEqual:@"ajuste"]) {
            [KVAjustes setValue:@(p[1].integerValue) forKey:p[0]];
        } else if ([q isEqual:@"olvida"]) { /* recientes, marcadores, por dónde se iba y cambios sin guardar */
            dispatch_sync(KVColaSesiones(), ^{ [NSFileManager.defaultManager removeItemAtURL:KVSesiones() error:NULL]; });
            for (KVReciente *x in KVAlmacen.comun.visibles) {
                x.marcas = [KVMarcas new];
                [KVAlmacen.comun quitar:x];
            }
            dispatch_sync(KVFicheros(), ^{}); /* se quitan en esa cola: si lo siguiente se abre antes, hereda la página del que se ha borrado */
        } else if ([q isEqual:@"aspecto"]) { /* 1 claro, 2 oscuro; tampoco se guarda */
            _w.overrideUserInterfaceStyle = (UIUserInterfaceStyle)r.integerValue;
        } else if ([q isEqual:@"tema"]) { /* solo aquí: los ajustes los comparten todas las pasadas */
            v.tema = r.intValue;
        } else if ([q isEqual:@"pulsa"]) {
            UIView *b = [self.arriba.view kv_con:r] ?: [_w kv_con:r];
            if ([b isKindOfClass:UIControl.class]) [(UIControl *)b sendActionsForControlEvents:[b isKindOfClass:UIButton.class] ? UIControlEventPrimaryActionTriggered : UIControlEventTouchUpInside];
            else if (![self segmento:r en:self.arriba.view]) printf("  no hay botón «%s»\n", r.UTF8String);
        } else if ([q isEqual:@"toca"]) {
            CGPoint c = CGPointMake(p[0].doubleValue, p[1].doubleValue);
            UIView *b = [_w hitTest:c withEvent:nil];
            printf("  en (%g, %g): %s\n", c.x, c.y, object_getClassName(b));
        } else if ([q isEqual:@"captura"]) {
            [self captura:r];
        } else if ([q isEqual:@"hoja"]) { /* un globo es otra ventana en el Mac */
            UIView *h = self.arriba.view;
            UIGraphicsImageRenderer *g = [[UIGraphicsImageRenderer alloc] initWithBounds:h.bounds];
            NSData *d = [g PNGDataWithActions:^(UIGraphicsImageRendererContext *c) {
                [KVPintura(KVPlanoAlto) setFill];
                UIRectFill(h.bounds);
                [h drawViewHierarchyInRect:h.bounds afterScreenUpdates:YES];
            }];
            printf("  %s: %s (%g x %g)\n", object_getClassName(self.arriba), [d writeToFile:r atomically:YES] ? "hecha" : "NO", h.bounds.size.width, h.bounds.size.height);
        } else if ([q isEqual:@"rellena"]) { /* el campo de texto número N de la página, contando desde 1 */
            [self campo:p[0].intValue tipo:NO];
            UITextView *t = [[self.lector valueForKey:@"editor"] valueForKey:@"t"];
            t.text = [[p subarrayWithRange:NSMakeRange(1, p.count - 1)] componentsJoinedByString:@" "];
            [t.delegate textViewDidChange:t];
        } else if ([q isEqual:@"marca"]) { /* la casilla número N */
            [self campo:r.intValue tipo:YES];
        } else if ([q isEqual:@"campos"]) {
            for (KVCampo *c in [self campos]) if (c.marcable || [[self.lector valueForKeyPath:@"guardado.formulario"] valor:c].length) printf("  %s «%s» = «%s»\n", c.marcable ? "casilla" : c.c->tipo == KV_CAMPO_TEXTO ? "texto" : "otro", c.nombre.UTF8String, [[self.lector valueForKeyPath:@"guardado.formulario"] valor:c].UTF8String);
        } else if ([q isEqual:@"notas"]) {
            for (KVNota *n in [self leida].notas) printf("  nota %s\n", n.description.UTF8String);
            printf("  sin guardar: %d\n", [[self.lector valueForKeyPath:@"guardado.hay"] boolValue]);
        } else if ([q isEqual:@"resalta"]) { /* toda la página, con ese tipo de marca y color */
            [v seleccionarPagina];
            [(KVAnotador *)[self.lector valueForKey:@"anotador"] marcar:p[0].intValue color:(int)strtol(p[1].UTF8String, NULL, 16)];
        } else if ([q isEqual:@"ficha"]) { /* ficha N ver | borrar | color RRGGBB: la nota número N que trae la página */
            KVAnotaciones *a = [self.lector valueForKeyPath:@"guardado.notas"];
            NSArray<KVNota *> *n = [self leida].notas;
            if (p[0].integerValue > (NSInteger)n.count) printf("  solo hay %lu notas\n", (unsigned long)n.count);
            else {
                KVFicha *f = [a ficha:n[(NSUInteger)p[0].integerValue - 1]];
                if ([p[1] isEqual:@"ver"]) [(id<KVPaginaOyente>)self.lector alPulsarNota:f];
                else if ([p[1] isEqual:@"borrar"]) [a borrar:f];
                else [a cambiar:f color:(int)strtol(p[2].UTF8String, NULL, 16) texto:nil];
                [(id<KVSitio>)self.lector alCambiarNotas];
                [v setNeedsLayout];
            }
        } else if ([q isEqual:@"pon"]) { /* pon X Y: una nota en ese punto de la página */
            [(id<KVPaginaOyente>)self.lector alPonerNota:v.pagina punto:(kv_punto){p[0].floatValue, p[1].floatValue}];
        } else if ([q isEqual:@"opciones"]) { /* lo que ofrece «Más», y con un nombre detrás, lo elige */
            for (UIMenu *g in (NSArray *)[self.lector performSelector:NSSelectorFromString(@"opciones")]) for (UIAction *a in g.children) {
                if (!r.length) printf("  %s\n", a.title.UTF8String);
                else if ([a.title isEqual:r]) [a performWithSender:nil target:nil];
            }
        } else if ([q isEqual:@"menus"]) { /* los de verdad, ya montados, y los atajos repetidos */
            id app = [NSClassFromString(@"NSApplication") valueForKey:@"sharedApplication"];
            [self menu:[app valueForKey:@"mainMenu"] hondo:0 vistos:[NSMutableDictionary new]];
        } else if ([q isEqual:@"papel"]) { /* lo que se manda a la impresora cuando dibuja el motor, en A4 */
            UIPrintPageRenderer *g = [NSClassFromString(@"KVPaginas") new];
            CGRect a4 = CGRectMake(0, 0, 595, 842);
            [g setValue:v.doc forKey:@"doc"];
            [g setValue:[NSValue valueWithCGRect:a4] forKey:@"paperRect"];
            [g setValue:[NSValue valueWithCGRect:CGRectInset(a4, 18, 18)] forKey:@"printableRect"];
            NSInteger n = MIN(3, g.numberOfPages);
            [[[[UIGraphicsPDFRenderer alloc] initWithBounds:a4] PDFDataWithActions:^(UIGraphicsPDFRendererContext *c) {
                for (NSInteger i = 0; i < n; i++) {
                    [c beginPage];
                    [g drawPageAtIndex:i inRect:a4];
                }
            }] writeToFile:r atomically:YES];
            printf("  %ld de %ld páginas\n", (long)n, (long)g.numberOfPages);
        } else if ([q isEqual:@"provisionales"]) { /* las copias que se hacen para compartir e imprimir */
            for (NSString *x in [NSFileManager.defaultManager subpathsAtPath:NSTemporaryDirectory()]) if ([x hasPrefix:@"copia-"] || [x hasPrefix:@"adjunto-"]) printf("  %s\n", x.UTF8String);
            printf("  encima: %s\n", object_getClassName(self.arriba));
        } else if ([q isEqual:@"adjuntos"]) { /* y con un número detrás, pide dónde guardarlo */
            NSArray *a = [self.lector valueForKey:@"_adjuntos"];
            if (r.length) ((void (*)(id, SEL, id))objc_msgSend)(self.lector, NSSelectorFromString(@"pedirSitio:"), a[(NSUInteger)r.intValue]);
            else for (id x in a) printf("  «%s»\n", [[x valueForKey:@"nombre"] UTF8String]);
        } else if ([q isEqual:@"copiado"]) {
            NSString *s = [UIPasteboard pasteboardWithName:@"com.kriptastudios.kriptaview.guion" create:YES].string;
            printf("  %lu letras: %s\n", (unsigned long)s.length, [s substringToIndex:MIN(60u, s.length)].UTF8String);
        } else if ([q isEqual:@"manda"]) { /* como un atajo o un menú: desde quien tiene el teclado hacia arriba */
            SEL s = NSSelectorFromString(r);
            UIResponder *x = [self conTeclado:_w] ?: v;
            while (x && !([x respondsToSelector:s] && [x canPerformAction:s withSender:nil])) x = x.nextResponder;
            printf("  %s -> %s\n", r.UTF8String, x ? object_getClassName(x) : "nadie");
            if (x) [UIApplication.sharedApplication sendAction:s to:x from:nil forEvent:nil];
#if TARGET_OS_MACCATALYST
        } else if ([q isEqual:@"tecla"]) { /* tecla CÓDIGO [MODIFICADORES]: una pulsación de verdad, solo para esta aplicación; 53 es Esc */
            id a = ((id (*)(id, SEL))objc_msgSend)(NSClassFromString(@"NSApplication"), NSSelectorFromString(@"sharedApplication"));
            id w = [a valueForKey:@"keyWindow"] ?: [[a valueForKey:@"windows"] firstObject];
            CFTypeRef (*nueva)(CFTypeRef, uint16_t, bool) = (CFTypeRef (*)(CFTypeRef, uint16_t, bool))dlsym(RTLD_DEFAULT, "CGEventCreateKeyboardEvent");
            void (*con)(CFTypeRef, uint64_t) = (void (*)(CFTypeRef, uint64_t))dlsym(RTLD_DEFAULT, "CGEventSetFlags");
            for (int k = 0; k < 2 && nueva && con; k++) {
                CFTypeRef c = nueva(NULL, (uint16_t)p[0].intValue, !k);
                con(c, p.count > 1 ? (uint64_t)p[1].longLongValue : 0);
                id ev = ((id (*)(id, SEL, CFTypeRef))objc_msgSend)(NSClassFromString(@"NSEvent"), NSSelectorFromString(@"eventWithCGEvent:"), c);
                ((void (*)(id, SEL, id))objc_msgSend)(w, NSSelectorFromString(@"sendEvent:"), ev);
                CFRelease(c);
            }
            printf("  a %s%s\n", object_getClassName(w), [[a valueForKey:@"active"] boolValue] ? "" : ", sin estar delante");
#endif
#if TARGET_OS_MACCATALYST
        } else if ([q isEqual:@"boton"]) { /* boton X Y: el otro botón del ratón de verdad, solo para esta aplicación */
            id a = ((id (*)(id, SEL))objc_msgSend)(NSClassFromString(@"NSApplication"), NSSelectorFromString(@"sharedApplication"));
            id w = [a valueForKey:@"keyWindow"] ?: [[a valueForKey:@"windows"] firstObject];
            CGRect c = [[w valueForKeyPath:@"contentView.frame"] CGRectValue];
            CGPoint x = CGPointMake(p[0].doubleValue * c.size.width / _w.bounds.size.width, c.size.height - p[1].doubleValue * c.size.height / _w.bounds.size.height);
            for (NSUInteger k = 3; k < 5; k++) { /* pulsar y soltar */
                id ev = ((id (*)(id, SEL, NSUInteger, CGPoint, NSUInteger, double, NSInteger, id, NSInteger, NSInteger, float))objc_msgSend)(NSClassFromString(@"NSEvent"),
                    NSSelectorFromString(@"mouseEventWithType:location:modifierFlags:timestamp:windowNumber:context:eventNumber:clickCount:pressure:"),
                    k, x, 0, NSProcessInfo.processInfo.systemUptime, [[w valueForKey:@"windowNumber"] integerValue], nil, 1, 1, k == 3 ? 1 : 0);
                ((void (*)(id, SEL, id))objc_msgSend)(w, NSSelectorFromString(@"sendEvent:"), ev);
            }
#endif
        } else if ([q isEqual:@"secundario"]) { /* secundario X Y: lo que ofrece ahí el otro botón del ratón, pedido como lo pide el sistema */
            UIEditMenuConfiguration *c = [UIEditMenuConfiguration configurationWithIdentifier:nil sourcePoint:CGPointMake(p[0].doubleValue, p[1].doubleValue)];
            UIMenu *m = [(id<UIEditMenuInteractionDelegate>)self.lector editMenuInteraction:[self.lector valueForKey:@"menuTexto"] menuForConfiguration:c suggestedActions:@[]];
            printf("  %s\n", [[m.children valueForKey:@"title"] componentsJoinedByString:@" | "].UTF8String);
        } else if ([q isEqual:@"primero"]) { /* desde que se pide abrir hasta que la primera página está nítida */
            double t0 = ya();
            [(id)_w.windowScene.delegate performSelector:NSSelectorFromString(@"abrir:") withObject:[NSURL fileURLWithPath:r]];
            [self hasta:^BOOL { return [[self.lector pagina] llena]; } desde:t0 que:"primera página" y:^{ [self hasta:^BOOL { return [[self.lector pagina] nitida]; } desde:t0 que:"nítida" y:nil]; }];
            return;
        } else if ([q isEqual:@"salto"]) {
            double t0 = ya();
            [v irPagina:r.intValue - 1];
            [self hasta:^BOOL { return v.llena; } desde:t0 que:"salto" y:^{ [self hasta:^BOOL { return v.nitida; } desde:t0 que:"nítido" y:nil]; }];
            return;
        } else if ([q isEqual:@"zoom"]) { /* el movimiento entero, y lo que tarda después en verse nítido */
            double t0 = ya();
            [v zoomSuave:r.doubleValue];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 320 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ /* lo que dura la animación, y algo */
                [self hasta:^BOOL { return v.llena; } desde:t0 que:"zoom" y:^{ [self hasta:^BOOL { return v.nitida; } desde:t0 que:"nítido" y:nil]; }];
            });
            return;
        } else if ([q isEqual:@"voz"]) { /* lo que lee VoiceOver, en orden */
            [self voz:self.arriba.view nivel:0];
        } else if ([q isEqual:@"letra"]) {
            if (@available(iOS 17, *)) _w.windowScene.traitOverrides.preferredContentSizeCategory = r;
        } else if ([q isEqual:@"lee"]) {
            printf("  %s = %s\n", r.UTF8String, [[self.lector valueForKeyPath:r] description].UTF8String);
        } else if ([q isEqual:@"encima"]) {
            printf("  %s, en %s\n", object_getClassName(self.arriba), object_getClassName(self.lector ?: (id)_w.rootViewController));
        } else if ([q isEqual:@"arriba"]) {
            [self manda:r a:self.arriba];
        } else if ([q isEqual:@"comenta"]) {
            UITextView *t = [self.arriba valueForKey:@"_t"];
            t.text = r;
            [NSNotificationCenter.defaultCenter postNotificationName:UITextViewTextDidChangeNotification object:t];
        } else if ([q isEqual:@"anade"]) {
            NSFileHandle *f = [NSFileHandle fileHandleForWritingAtPath:r];
            [f seekToEndOfFile];
            [f writeData:[NSData dataWithBytes:"\n" length:1]];
            [f closeFile];
        } else if ([q isEqual:@"panel"]) {
            KVAjustes.pestana = r.intValue;
            [self.lector performSelector:NSSelectorFromString(@"abrirPanel:") withObject:v];
        } else if ([q isEqual:@"lateral"]) { /* lateral 0 | 1 [pestaña]: el panel del iPad, sin tocar los ajustes de otras pasadas */
            [self.lector setValue:@(p[0].boolValue) forKey:@"_lateralAbierto"];
            [self.lector.view setNeedsLayout];
            [self.lector.view layoutIfNeeded];
            if (p.count > 1) ((void (*)(id, SEL, NSInteger))objc_msgSend)([self.lector valueForKey:@"_lateral"], NSSelectorFromString(@"ensenar:"), p[1].integerValue);
        } else if ([q isEqual:@"fila"] || [q isEqual:@"desfila"]) {
            id panel = [self.lector valueForKey:@"_panel"];
            UITableView *t = [panel valueForKey:@"_lista"];
            NSIndexPath *i = [NSIndexPath indexPathForRow:r.integerValue - 1 inSection:0];
            printf("  %ld filas\n", (long)[t numberOfRowsInSection:0]);
            if (i.row < [t numberOfRowsInSection:0]) {
                if (q.length == 4) [t.delegate tableView:t didSelectRowAtIndexPath:i];
                else [t.dataSource tableView:t commitEditingStyle:UITableViewCellEditingStyleDelete forRowAtIndexPath:i];
            }
            printf("  quedan %ld\n", (long)[t numberOfRowsInSection:0]);
        } else if ([q isEqual:@"marcador"]) {
            [(KVMarcas *)[self.lector valueForKeyPath:@"ap.entrada.marcas"] alternarDe:r.intValue - 1 a:r.intValue];
        } else if ([q isEqual:@"suelta"]) { /* suelta RUTA [datos]: como si se arrastrara desde otra aplicación, el fichero o solo su contenido */
            BOOL datos = [p.lastObject isEqual:@"datos"];
            NSURL *u = [NSURL fileURLWithPath:datos ? [r substringToIndex:r.length - 6] : r];
            NSItemProvider *x = [NSItemProvider new];
            x.suggestedName = u.lastPathComponent.stringByDeletingPathExtension;
            if (datos) [x registerDataRepresentationForTypeIdentifier:@"com.adobe.pdf" visibility:NSItemProviderRepresentationVisibilityAll loadHandler:^NSProgress *(void (^d)(NSData *, NSError *)) {
                d([NSData dataWithContentsOfURL:u], nil);
                return nil;
            }];
            else [x registerFileRepresentationForTypeIdentifier:@"com.adobe.pdf" fileOptions:NSItemProviderFileOptionOpenInPlace visibility:NSItemProviderRepresentationVisibilityAll loadHandler:^NSProgress *(void (^d)(NSURL *, BOOL, NSError *)) {
                d(u, YES, nil);
                return nil;
            }];
            [(id)_w.windowScene.delegate performSelector:NSSelectorFromString(@"soltar:") withObject:x];
        } else if ([q isEqual:@"sinpaneles"]) {
            Method m = class_getInstanceMethod(UIDocumentPickerViewController.class, @selector(initForExportingURLs:asCopy:));
            method_setImplementation(m, (IMP)deMentira);
        } else if ([q isEqual:@"elige"]) {
            KVDeMentira *m = (KVDeMentira *)self.arriba;
            NSURL *u = [NSURL fileURLWithPath:r];
            if (![m isKindOfClass:KVDeMentira.class]) printf("  no está eligiendo: %s\n", object_getClassName(m));
            else {
                [NSFileManager.defaultManager moveItemAtURL:m.lleva.firstObject toURL:u error:NULL];
                id<UIDocumentPickerDelegate> d = m.delegate;
                [m dismissViewControllerAnimated:YES completion:nil];
                [d documentPicker:(id)m didPickDocumentsAtURLs:@[u]];
            }
        } else if ([q isEqual:@"cancela"]) {
            KVDeMentira *m = (KVDeMentira *)self.arriba;
            id<UIDocumentPickerDelegate> d = [m isKindOfClass:KVDeMentira.class] ? m.delegate : nil;
            if (d) [m dismissViewControllerAnimated:YES completion:^{ [d documentPickerWasCancelled:(id)m]; }];
            else printf("  no está eligiendo: %s\n", object_getClassName(m));
        } else if ([q isEqual:@"piezas"]) {
            ((void (*)(id, SEL, id))objc_msgSend)(self.lector, NSSelectorFromString(@"leerPiezas:"), v.doc);
        } else if ([q isEqual:@"fondo"]) {
            id<UIWindowSceneDelegate> d = (id)_w.windowScene.delegate;
            [d sceneDidEnterBackground:_w.windowScene];
            _sesion = [d stateRestorationActivityForScene:_w.windowScene].userInfo;
            [_sesion writeToURL:[NSURL fileURLWithPath:[NSHomeDirectory() stringByAppendingPathComponent:@"guion.sesion"]] error:NULL];
        } else if ([q isEqual:@"sesiones"]) {
            dispatch_sync(KVColaSesiones(), ^{});
            for (NSString *x in [NSFileManager.defaultManager contentsOfDirectoryAtPath:KVSesiones().path error:NULL]) {
                NSDictionary *d = [NSDictionary dictionaryWithContentsOfURL:[KVSesiones() URLByAppendingPathComponent:x]];
                NSMutableArray *m = [NSMutableArray new];
                for (NSArray *k in d[@"campos"]) [m addObject:[NSString stringWithFormat:@"%@=%@", k[0], k[4]]];
                printf("  sesión de %s%s: campos [%s], %d notas\n", [d[@"nombre"] UTF8String], x.pathExtension.length ? " guardándose" : "", [m componentsJoinedByString:@", "].UTF8String, (int)[d[@"notas"] count]);
            }
        } else if ([q isEqual:@"rescata"]) {
            ((void (*)(id, SEL, id))objc_msgSend)(_w.windowScene.delegate, NSSelectorFromString(@"rescatados:"), @[r]);
        } else if ([q isEqual:@"cambia"]) {
            [self.lector setValue:@(p[1].doubleValue) forKey:p[0]];
        } else if ([q isEqual:@"duplica"]) {
            [NSFileManager.defaultManager removeItemAtPath:p[1] error:NULL];
            [NSFileManager.defaultManager copyItemAtPath:p[0] toPath:p[1] error:NULL];
        } else if ([q isEqual:@"quita"]) {
            [NSFileManager.defaultManager removeItemAtPath:r error:NULL];
        } else if ([q isEqual:@"muere"]) {
            fflush(stdout);
            _exit(7);
        } else if ([q isEqual:@"muerealescribir"]) {
            int64_t tras = r.longLongValue;
            KVAlEscribir = ^(int64_t van) { if (van > tras) _exit(7); };
        } else if ([q isEqual:@"muerealponer"]) {
            [[self.lector valueForKey:@"_guardado"] setValue:^{ _exit(7); } forKey:@"relevar"];
        } else if ([q isEqual:@"acerca"]) {
            [(UINavigationController *)_w.rootViewController pushViewController:[NSClassFromString(@"KVAcerca") new] animated:NO];
        } else if ([q isEqual:@"dialogo"]) { /* lo que se ve de un aviso */
            UIAlertController *a = (UIAlertController *)self.arriba;
            if (![a isKindOfClass:UIAlertController.class]) printf("  no hay diálogo: %s\n", object_getClassName(a));
            else printf("  «%s» %s [%s]\n", a.title.UTF8String, a.message.UTF8String, [[a.actions valueForKey:@"title"] componentsJoinedByString:@" | "].UTF8String);
        } else if ([q isEqual:@"escribe"]) {
            ((UIAlertController *)self.arriba).textFields.firstObject.text = r;
        } else if ([q isEqual:@"responde"]) {
            UIAlertController *a = (UIAlertController *)self.arriba;
            UIAlertAction *x = nil;
            if ([a isKindOfClass:UIAlertController.class]) for (UIAlertAction *y in a.actions) if ([y.title isEqual:r]) x = y;
            if (!x) printf("  no hay «%s»\n", r.UTF8String);
            void (^h)(UIAlertAction *) = [x valueForKey:@"handler"];
            if (x) [a dismissViewControllerAnimated:NO completion:^{ if (h) h(x); }];
        } else if ([q isEqual:@"sesion"]) { /* como al pasar a segundo plano, y se queda para «recupera» */
            _sesion = [self.lector sesion];
            printf("  %lu claves\n", (unsigned long)_sesion.count);
            [_sesion writeToURL:[NSURL fileURLWithPath:[NSHomeDirectory() stringByAppendingPathComponent:@"guion.sesion"]] error:NULL];
        } else if ([q isEqual:@"recupera"]) {
            KVLector *otro = [[KVLector alloc] initConSesion:[NSDictionary dictionaryWithContentsOfURL:[NSURL fileURLWithPath:[NSHomeDirectory() stringByAppendingPathComponent:@"guion.sesion"]] error:NULL]];
            [(UINavigationController *)_w.rootViewController pushViewController:otro animated:NO];
        } else if ([q isEqual:@"movil"]) {
            if (@available(iOS 17, *)) {
                id<UITraitOverrides> o = _w.windowScene.traitOverrides;
                o.horizontalSizeClass = UIUserInterfaceSizeClassCompact;
                o.verticalSizeClass = UIUserInterfaceSizeClassRegular;
            }
        } else if ([q isEqual:@"arbol"]) {
            [self arbol:_w nivel:0];
        } else if ([q isEqual:@"memoria"]) {
            task_vm_info_data_t i;
            mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
            task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&i, &n);
            printf("  huella %.1f MB, cpu %.3f s\n", (double)i.phys_footprint / 1e6, cpu());
        } else if ([q isEqual:@"desplaza"] || [q isEqual:@"amplia"]) {
            _paso = p[0].doubleValue;
            _quedan = p.count > 1 ? p[1].intValue : 120;
            _aumento = q.length == 6 ? pow(_paso, 1.0 / MAX(1, _quedan)) : 0; /* amplia */
            _hechos = _huecos = 0;
            _peor = _suma = 0;
            _antes = cpu();
            _reloj = [CADisplayLink displayLinkWithTarget:self selector:@selector(cuadro:)];
            [_reloj addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
            return;
        } else if ([q isEqual:@"salir"]) {
            fflush(stdout);
            exit(0);
        } else {
            printf("  no conozco «%s»\n", q.UTF8String);
        }
    }
    fflush(stdout);
}
#pragma clang diagnostic pop
- (UIView *)conTeclado:(UIView *)v {
    if (v.isFirstResponder) return v;
    for (UIView *x in v.subviews) {
        UIView *y = [self conTeclado:x];
        if (y) return y;
    }
    return nil;
}
- (void)menu:(id)m hondo:(int)n vistos:(NSMutableDictionary *)v {
    for (id x in [m valueForKey:@"itemArray"]) {
        NSString *t = [x valueForKey:@"title"], *k = [x valueForKey:@"keyEquivalent"];
        NSNumber *mas = [x valueForKey:@"keyEquivalentModifierMask"];
        if ([[x valueForKey:@"separatorItem"] boolValue]) continue;
        NSString *a = k.length ? [NSString stringWithFormat:@"%@%@%@%@%@", mas.intValue & 1 << 18 ? @"⌃" : @"", mas.intValue & 1 << 19 ? @"⌥" : @"", mas.intValue & 1 << 17 ? @"⇧" : @"",
            mas.intValue & 1 << 20 ? @"⌘" : @"", [k characterAtIndex:0] > 0xf000 ? [NSString stringWithFormat:@"%x", [k characterAtIndex:0]] : k] : @"";
        printf("  %*s%s%s %s%s\n", 2 * n, "", t.UTF8String, [[x valueForKey:@"enabled"] boolValue] ? "" : " (apagado)", a.UTF8String,
            a.length && v[a] ? [@"  REPETIDO con " stringByAppendingString:v[a]].UTF8String : "");
        if (a.length) v[a] = t;
        id s = [x valueForKey:@"submenu"];
        if (s) {
            if ([s respondsToSelector:NSSelectorFromString(@"update")]) ((void (*)(id, SEL))objc_msgSend)(s, NSSelectorFromString(@"update"));
            [self menu:s hondo:n + 1 vistos:v];
        }
    }
}
- (void)hasta:(BOOL (^)(void))c desde:(double)t0 que:(const char *)n y:(dispatch_block_t)luego {
    [_w layoutIfNeeded];
    if (!c() && ya() - t0 < 15) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [self hasta:c desde:t0 que:n y:luego]; });
        return;
    }
    printf("  %s: %.0f ms\n", n, (ya() - t0) * 1e3);
    if (luego) luego();
    else [self sigue];
}
/* Desplaza como un dedo que no para y mide cada fotograma en el hilo de interfaz. */
- (void)cuadro:(CADisplayLink *)c {
    KVPagina *v = (KVPagina *)[self.lector pagina];
    double a = ya(), p, t;
    if (_aumento > 0) {
        ((void (*)(id, SEL, double, CGPoint))objc_msgSend)(v, NSSelectorFromString(@"zoomPor:en:"), _aumento, CGPointMake(v.bounds.size.width / 2, v.bounds.size.height / 2));
        [self manda:@"movida" a:v];
    } else {
        [v recorrido:&p total:&t];
        [v ponerRecorrido:p + _paso * _w.traitCollection.displayScale];
    }
    [v layoutIfNeeded];
    [CATransaction flush];
    double d = ya() - a;
    if (!v.llena) _huecos++;
    _peor = MAX(_peor, d);
    _suma += d;
    _hechos++;
    if (_hechos < _quedan) return;
    [_reloj invalidate];
    _reloj = nil;
    printf("  %d fotogramas: media %.2f ms, peor %.2f ms, cpu %.3f s, con huecos %d\n", _hechos, _suma / _hechos * 1e3, _peor * 1e3, cpu() - _antes, _huecos);
    [self sigue];
}
- (void)captura:(NSString *)f {
    UIGraphicsImageRenderer *g = [[UIGraphicsImageRenderer alloc] initWithBounds:_w.bounds];
    __block BOOL bien = NO;
    NSData *d = [g PNGDataWithActions:^(UIGraphicsImageRendererContext *c) {
        for (UIWindow *w in self->_w.windowScene.windows) bien |= [w drawViewHierarchyInRect:w.bounds afterScreenUpdates:YES];
    }];
    printf("  %s %s (%g x %g)\n", [d writeToFile:f atomically:YES] ? "hecha" : "NO se ha podido", bien ? "" : "sin dibujar", _w.bounds.size.width, _w.bounds.size.height);
}
- (void)voz:(NSObject *)o nivel:(int)n {
    if (n > 40 || o.accessibilityElementsHidden || ([o isKindOfClass:UIView.class] && (((UIView *)o).hidden || ((UIView *)o).alpha < 0.01))) return;
    if (o.isAccessibilityElement) {
        CGRect r = o.accessibilityFrame;
        printf("  %s%s%s [%.0f x %.0f]\n", (o.accessibilityLabel ?: @"(SIN NOMBRE)").UTF8String, o.accessibilityValue.length ? " = " : "", (o.accessibilityValue ?: @"").UTF8String, r.size.width, r.size.height);
        return;
    }
    NSArray *v = o.accessibilityElements ?: ([o isKindOfClass:UIView.class] ? ((UIView *)o).subviews : nil);
    for (NSObject *x in v) [self voz:x nivel:n + 1];
}
- (void)arbol:(UIView *)v nivel:(int)n {
    CGRect r = [v convertRect:v.bounds toView:nil];
    printf("  %*s%s (%.0f %.0f %.0f %.0f)%s %s\n", n * 2, "", object_getClassName(v), r.origin.x, r.origin.y, r.size.width, r.size.height, v.hidden ? " escondida" : "", (v.accessibilityLabel ?: @"").UTF8String);
    if (!v.hidden) for (UIView *x in v.subviews) [self arbol:x nivel:n + 1];
}
@end
