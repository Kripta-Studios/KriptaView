/* SPDX-License-Identifier: AGPL-3.0-only */
/* Prueba sin interacción: solo con -DKV_GUION=ON, nunca en lo que se distribuye. KV_GUION_FICHERO tiene una orden por línea:
 *   abrir RUTA | espera SEGUNDOS | tam ANCHO ALTO | captura FICHERO.png | lector MENSAJE | pagina MENSAJE | anotador MENSAJE
 *   ir PÁGINA | buscar TEXTO | mira CLAVE (de la página) | toca X Y | pulsa TEXTO DE ACCESIBILIDAD | desplaza PUNTOS FOTOGRAMAS | movil | hoja FICHERO.png
 *   rellena N TEXTO | marca N | campos | notas | resalta TIPO COLOR | dialogo | escribe TEXTO | responde BOTÓN | sesion | recupera
 *   ajuste CLAVE VALOR | tema N | arbol | inicio | memoria | salir */
#import "KVLector.h"
#import "KVPagina.h"
#import "KVAnotador.h"
#include <mach/mach.h>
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

@interface KVGuion : NSObject
@end
@implementation KVGuion {
    UIWindow *_w;
    NSMutableArray<NSString *> *_o;
    CADisplayLink *_reloj;
    int _quedan, _hechos, _huecos;
    CGFloat _paso;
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
            [NSUserDefaults.standardUserDefaults setObject:_sesion forKey:@"guion_sesion"];
            [NSUserDefaults.standardUserDefaults synchronize];
        } else if ([q isEqual:@"recupera"]) {
            KVLector *otro = [[KVLector alloc] initConSesion:[NSUserDefaults.standardUserDefaults objectForKey:@"guion_sesion"]];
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
        } else if ([q isEqual:@"desplaza"]) {
            _paso = p[0].doubleValue;
            _quedan = p.count > 1 ? p[1].intValue : 120;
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
/* Desplaza como un dedo que no para y mide cada fotograma en el hilo de interfaz. */
- (void)cuadro:(CADisplayLink *)c {
    KVPagina *v = (KVPagina *)[self.lector pagina];
    double a = ya(), p, t;
    [v recorrido:&p total:&t];
    [v ponerRecorrido:p + _paso * _w.traitCollection.displayScale];
    [v layoutIfNeeded];
    [CATransaction flush];
    double d = ya() - a;
    _peor = MAX(_peor, d);
    _suma += d;
    _hechos++;
    if (_hechos < _quedan) return;
    [_reloj invalidate];
    _reloj = nil;
    printf("  %d fotogramas: media %.2f ms, peor %.2f ms, cpu %.3f s\n", _hechos, _suma / _hechos * 1e3, _peor * 1e3, cpu() - _antes);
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
- (void)arbol:(UIView *)v nivel:(int)n {
    CGRect r = [v convertRect:v.bounds toView:nil];
    printf("  %*s%s (%.0f %.0f %.0f %.0f)%s %s\n", n * 2, "", object_getClassName(v), r.origin.x, r.origin.y, r.size.width, r.size.height, v.hidden ? " escondida" : "", (v.accessibilityLabel ?: @"").UTF8String);
    if (!v.hidden) for (UIView *x in v.subviews) [self arbol:x nivel:n + 1];
}
@end
