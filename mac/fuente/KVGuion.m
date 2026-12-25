/* SPDX-License-Identifier: AGPL-3.0-only */
/* Prueba sin interacción: KV_GUION=«orden; orden; ...» (o la ruta de un fichero con una por línea).
 * Solo se compila con -DKV_GUION=ON. La aplicación no se activa ni sale en el Dock, la ventana queda detrás de todas y no se guarda nada. */
#import "KVGuion.h"
#import "KVBuscador.h"
#import "KVDocumento.h"
#import "KVExtras.h"
#import "KVFormulario.h"
#import "KVImpresion.h"
#import "KVInicio.h"
#import "KVNotas.h"
#import "KVVentana.h"

#include <pthread.h>
#include <dlfcn.h>
#include <sys/sysctl.h>

BOOL KVEnPrueba(void) {
    static int si = -1;
    if (si < 0) si = getenv("KV_GUION") != NULL;
    return si;
}

BOOL KVSinGuardar(void) { return KVEnPrueba() && !getenv("KV_GUARDAR"); }

/* Milisegundos desde que se creó el proceso, no desde main(): cuenta también lo que tarda dyld. */
void KVMarca(const char *que) {
    static int activa = -1;
    static struct timeval nace;
    if (activa < 0) {
        activa = getenv("KV_TIEMPOS") != NULL;
        struct kinfo_proc p;
        size_t n = sizeof(p);
        int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
        if (activa && sysctl(mib, 4, &p, &n, NULL, 0) == 0) nace = p.kp_proc.p_starttime;
    }
    if (!activa) return;
    struct timeval t;
    gettimeofday(&t, NULL);
    fprintf(stderr, "%8.1f ms  %6.1f cpu  %s\n", (double)(t.tv_sec - nace.tv_sec) * 1e3 + (double)(t.tv_usec - nace.tv_usec) / 1e3, clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) / 1e6, que);
}

/* AppKit no deja fabricar gestos de trackpad. */
@interface KVPinza : NSEvent { @public NSPoint sitio; double cuanto; NSEventPhase fase; } @end
@implementation KVPinza
- (NSPoint)locationInWindow { return sitio; }
- (CGFloat)magnification { return cuanto; }
- (NSEventPhase)phase { return fase; }
@end

/* Y tampoco un arrastre desde otra aplicación: esto es lo único que se le pide. */
@interface KVSuelta : NSObject { @public NSPasteboard *tabla; } @end
@implementation KVSuelta
- (NSPasteboard *)draggingPasteboard { return tabla; }
@end

static NSMutableArray<NSString *> *ordenes;
static KVDocumento *doc;

static KVVentana *v(void) { return doc.ventana; }
static KVVisor *visor(void) { return v().visor; }
static void decir(NSString *s) { printf("%s\n", s.UTF8String); fflush(stdout); }
static NSWindow *ventana(void) { /* la del documento o, sin él, la que haya */
    if (doc) return doc.ventana.window;
    for (NSWindow *w in NSApp.windows) if (w.visible) return w;
    return nil;
}

static void png(NSWindow *w, NSString *ruta) {
    [CATransaction flush];
    CGImageRef (*f)(CGRect, uint32_t, uint32_t, uint32_t) = (CGImageRef(*)(CGRect, uint32_t, uint32_t, uint32_t))dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
    CGImageRef im = f ? f(CGRectNull, 1 << 3, (uint32_t)w.windowNumber, 1 | 8) : NULL; /* solo esa ventana, sin sombra, a resolución real */
    if (!im) { decir(@"sin captura"); return; }
    NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithCGImage:im];
    [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:ruta atomically:YES];
    CGImageRelease(im);
}

/* KV_FOTOS=prefijo: lo que se ve en pantalla desde que hay ventana, un PNG por cada cambio. En otro hilo, para que se
 * vea también lo que pasa mientras el principal está ocupado. Dura dos segundos y medio. */
static void *fotos(void *prefijo) {
    CGImageRef (*f)(CGRect, uint32_t, uint32_t, uint32_t) = (CGImageRef(*)(CGRect, uint32_t, uint32_t, uint32_t))dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
    CGWindowID w = 0;
    NSData *antes = nil;
    double t0 = 0;
    for (int i = 0; f && (!t0 || CACurrentMediaTime() - t0 < 2.5);) @autoreleasepool {
        for (NSDictionary *d in w ? nil : CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, 0)))
            if ([d[(id)kCGWindowOwnerPID] intValue] == getpid() && [d[(id)kCGWindowBounds][@"Width"] intValue] > 200) w = [d[(id)kCGWindowNumber] unsignedIntValue];
        if (!w) { usleep(1000); continue; }
        if (!t0) t0 = CACurrentMediaTime();
        CGImageRef im = f(CGRectNull, 1 << 3, w, 1 | 8);
        NSData *px = im ? CFBridgingRelease(CGDataProviderCopyData(CGImageGetDataProvider(im))) : nil;
        if (px && ![px isEqual:antes]) {
            antes = px;
            NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithCGImage:im];
            [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                writeToFile:[NSString stringWithFormat:@"%s%02d-%04.0f.png", (const char *)prefijo, i++, (CACurrentMediaTime() - t0) * 1e3] atomically:NO];
        }
        if (im) CGImageRelease(im);
        usleep(4000);
    }
    return NULL;
}

static void fotografiar(char *prefijo) {
    pthread_t h;
    if (prefijo && pthread_create(&h, NULL, fotos, prefijo) == 0) pthread_detach(h);
}
__attribute__((constructor)) static void empezarFotos(void) {
    fotografiar(getenv("KV_FOTOS"));
}

static NSEvent *raton(NSEventType t, double x, double y, NSInteger clics, NSEventModifierFlags m) {
    NSWindow *w = ventana();
    return [NSEvent mouseEventWithType:t location:NSMakePoint(x, w.frame.size.height - y) modifierFlags:m timestamp:NSProcessInfo.processInfo.systemUptime
                          windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:clics pressure:1];
}

static void tecla(NSString *s) {
    NSEventModifierFlags m = 0;
    while (s.length > 1 && [s characterAtIndex:1] == '-') {
        unichar c = [s characterAtIndex:0];
        m |= c == 'S' ? NSEventModifierFlagShift : c == 'M' ? NSEventModifierFlagCommand : c == 'A' ? NSEventModifierFlagOption : NSEventModifierFlagControl;
        s = [s substringFromIndex:2];
    }
    NSDictionary *n = @{@"espacio": @(' '), @"esc": @27, @"tab": @9, @"atab": @25, @"intro": @13, @"abajo": @(NSDownArrowFunctionKey), @"arriba": @(NSUpArrowFunctionKey),
                        @"derecha": @(NSRightArrowFunctionKey), @"izquierda": @(NSLeftArrowFunctionKey), @"inicio": @(NSHomeFunctionKey), @"fin": @(NSEndFunctionKey)};
    unichar c = n[s] ? [n[s] unsignedShortValue] : [s characterAtIndex:0];
    if (s.length == 1 && c >= 'A' && c <= 'Z') m |= NSEventModifierFlagShift;
    NSString *t = [NSString stringWithCharacters:&c length:1];
    NSWindow *w = ventana();
    [w sendEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:m timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:w.windowNumber context:nil characters:t charactersIgnoringModifiers:t isARepeat:NO keyCode:0]];
}

static NSTextField *campoDe(NSView *x, Class c, BOOL activo) {
    if ([x isKindOfClass:c] && ((NSTextField *)x).isEditable && (!activo || ((NSTextField *)x).currentEditor)) return (NSTextField *)x;
    for (NSView *h in x.subviews) { NSTextField *t = campoDe(h, c, activo); if (t) return t; }
    return nil;
}

static void medirRodar(int n, double paso) {
    NSClipView *c = visor().contentView;
    double total = 0, peor = 0, tarde = 0;
    for (int i = 0; i < n; i++) {
        double a = CACurrentMediaTime();
        NSRect b = c.bounds;
        b.origin.y += paso;
        [c scrollToPoint:[c constrainBoundsRect:b].origin];
        [visor() reflectScrolledClipView:c];
        [CATransaction flush];
        double d = (CACurrentMediaTime() - a) * 1e3;
        total += d;
        peor = fmax(peor, d);
        /* lo que se atienda entre medias también puede hacer perder un fotograma */
        a = CACurrentMediaTime();
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1 / 120.0]];
        tarde = fmax(tarde, (CACurrentMediaTime() - a) * 1e3 - 1e3 / 120);
    }
    decir([NSString stringWithFormat:@"desplazar: %d fotogramas, media %.3f ms, peor %.3f ms del hilo principal; entre fotogramas, peor retraso %.3f ms", n, total / n, peor, tarde]);
}

static void imprimir(NSString *ruta, int a, int b) {
    NSPrintInfo *i = [NSPrintInfo.sharedPrintInfo copy];
    i.jobDisposition = NSPrintSaveJob;
    i.dictionary[NSPrintJobSavingURL] = [NSURL fileURLWithPath:ruta];
    i.dictionary[NSPrintAllPages] = @NO;
    i.dictionary[NSPrintFirstPage] = @(a);
    i.dictionary[NSPrintLastPage] = @(b);
    NSPrintOperation *o = [KVImpresion operacionDe:doc.fichero info:i titulo:@"prueba" pagina:0 alFallar:^(int p) { decir([NSString stringWithFormat:@"imprimir: falla la página %d", p + 1]); }];
    o.showsPrintPanel = NO;
    o.showsProgressPanel = NO;
    decir([NSString stringWithFormat:@"imprimir: %d", [o runOperation]]);
}

/* Lo que oye VoiceOver, de arriba abajo; «SIN NOMBRE», lo que se puede usar y no dice para qué es. */
static void arbol(id e, int nivel) {
    if (nivel > 14) return;
    NSString *r = [e respondsToSelector:@selector(accessibilityRole)] ? [e accessibilityRole] : @"?";
    NSString *(^t)(SEL) = ^NSString *(SEL s) {
        if (![e respondsToSelector:s]) return @"";
        id x = ((id(*)(id, SEL))[e methodForSelector:s])(e, s);
        NSString *d = [x isKindOfClass:NSAttributedString.class] ? [x string] : [x description] ?: @"";
        return [[d substringToIndex:MIN(d.length, 60u)] stringByReplacingOccurrencesOfString:@"\n" withString:@"⏎"];
    };
    NSString *nombre = t(@selector(accessibilityLabel)), *titulo = t(@selector(accessibilityTitle)), *ayuda = t(@selector(accessibilityHelp));
    BOOL usa = [@[@"AXButton", @"AXTextField", @"AXCheckBox", @"AXRadioButton", @"AXPopUpButton", @"AXMenuButton", @"AXTable", @"AXOutline", @"AXLink", @"AXImage"] containsObject:r];
    id padre = [e respondsToSelector:@selector(accessibilityParent)] ? [e accessibilityParent] : nil;
    if (![r isEqual:@"AXUnknown"])
        decir([NSString stringWithFormat:@"%*s%@ «%@»%@ = %@%@%@", nivel * 2, "", r, nombre.length ? nombre : titulo, ayuda.length ? [@" ayuda " stringByAppendingString:ayuda] : @"", t(@selector(accessibilityValue)),
               usa && !nombre.length && !titulo.length ? @"  <<< SIN NOMBRE" : @"", padre || nivel == 0 ? @"" : @"  <<< sin padre"]);
    if ([e respondsToSelector:@selector(accessibilityChildren)]) for (id h in [e accessibilityChildren]) arbol(h, nivel + 1);
}

/* El primero que se llame así, en cualquier ventana. */
static id nombrado(id e, NSString *s, int nivel) {
    if (nivel > 14) return nil;
    for (NSString *m in @[@"accessibilityLabel", @"accessibilityTitle"]) {
        SEL q = NSSelectorFromString(m);
        NSString *t = [e respondsToSelector:q] ? ((id(*)(id, SEL))[e methodForSelector:q])(e, q) : nil;
        if ([t isKindOfClass:NSString.class] && [t hasPrefix:s] && [e respondsToSelector:@selector(accessibilityPerformPress)]) return e;
    }
    if ([e respondsToSelector:@selector(accessibilityChildren)])
        for (id h in [e accessibilityChildren]) { id x = nombrado(h, s, nivel + 1); if (x) return x; }
    return nil;
}

/* Un botón por su nombre, en la ventana que sea. */
static NSButton *boton(NSView *x, NSString *nombre) {
    if ([x isKindOfClass:NSButton.class] && !x.hiddenOrHasHiddenAncestor && ([((NSButton *)x).title isEqual:nombre] || [x.accessibilityLabel isEqual:nombre])) return (NSButton *)x;
    for (NSView *h in x.subviews) { NSButton *b = boton(h, nombre); if (b) return b; }
    return nil;
}

static NSTextView *escrito(NSView *x) {
    if ([x isKindOfClass:NSTextView.class] && ((NSTextView *)x).editable) return (NSTextView *)x;
    for (NSView *h in x.subviews) { NSTextView *t = escrito(h); if (t) return t; }
    return nil;
}

static NSMenuItem *delMenu(NSMenu *m, NSString *t) {
    for (NSMenuItem *i in m.itemArray) {
        if (i.action) [[v() supplementalTargetForAction:i.action sender:i] validateMenuItem:i]; /* el título de alguna depende de la selección */
        NSMenuItem *q = i.submenu ? delMenu(i.submenu, t) : [i.title isEqual:t] ? i : nil;
        if (q) return q;
    }
    return nil;
}

static void seguir(void);
static void dentroDe(double s) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ seguir(); }); }

static void seguir(void) {
    if (doc && ![NSDocumentController.sharedDocumentController.documents containsObject:doc]) doc = nil; /* se cerró */
    if (!doc) doc = NSDocumentController.sharedDocumentController.documents.firstObject;
    if (!ordenes.count) { fflush(stdout); exit(0); }
    NSString *o = [ordenes[0] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    [ordenes removeObjectAtIndex:0];
    if (!o.length) { seguir(); return; }
    NSArray<NSString *> *p = [o componentsSeparatedByString:@" "];
    NSString *k = p[0], *resto = o.length > k.length ? [o substringFromIndex:k.length + 1] : @"";
    double (^n)(NSUInteger) = ^(NSUInteger i) { return p.count > i ? p[i].doubleValue : 0.0; };
    double espera = 0.03;
    BOOL visto = [k isEqual:@"abrirycerrar"];
    if (visto || [k isEqual:@"abrir"]) {
        [NSDocumentController.sharedDocumentController openDocumentWithContentsOfURL:[NSURL fileURLWithPath:resto] display:YES
            completionHandler:^(NSDocument *d, BOOL ya, NSError *e) {
                doc = (KVDocumento *)d;
                if (visto) { [d close]; doc = nil; } /* antes de que salga la ventana */
                if (e) decir([NSString stringWithFormat:@"error %ld: %@ | %@", e.code, e.localizedDescription, e.localizedRecoverySuggestion]);
                dentroDe(0.05);
            }];
        return;
    }
    if ([k isEqual:@"espera"]) espera = n(1) / 1000;
    else if ([k isEqual:@"nitida"]) { /* hasta que no quede nada por pintar */
        if (!visor().completo && n(1) < 200) { [ordenes insertObject:[NSString stringWithFormat:@"nitida %g", n(1) + 1] atIndex:0]; espera = 0.02; }
    }
    else if ([k isEqual:@"tamano"]) [ventana() setFrame:NSMakeRect(60, 60, n(1), n(2)) display:YES];
    else if ([k isEqual:@"menus"])
        for (NSMenuItem *m in NSApp.mainMenu.itemArray) {
            [m.submenu update];
            decir([NSString stringWithFormat:@"%@: %@", m.title, [[[m.submenu.itemArray filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"hidden == NO"]] valueForKey:@"title"] componentsJoinedByString:@" | "]]);
        }
    else if ([k isEqual:@"marcas"]) {
        NSMutableArray *m = [NSMutableArray new];
        [doc.marcadores enumerateIndexesUsingBlock:^(NSUInteger q, BOOL *no) { [m addObject:@(q + 1)]; }];
        decir([NSString stringWithFormat:@"%@: página %d, marcadores %@", resto, visor().pagina + 1, [m componentsJoinedByString:@" "]]);
    }
    else if ([k isEqual:@"ventanas"])
        for (NSWindow *w in NSApp.windows) decir([NSString stringWithFormat:@"%@ «%@» visible %d barra %lu pestañas %lu marco %@", w.className, w.title, w.visible, w.toolbar.items.count, w.tabbedWindows.count, NSStringFromRect(w.frame)]);
    else if ([k isEqual:@"subtitulo"]) decir([NSString stringWithFormat:@"%@: página %d, «%@»%@", resto, visor().pagina + 1, ventana().subtitle,
        [ventana().subtitle hasPrefix:[NSString stringWithFormat:@"Página %d de", visor().pagina + 1]] ? @"" : @"  MAL"]);
    else if ([k isEqual:@"captura"]) png(ventana(), resto);
    else if ([k isEqual:@"fotos"]) fotografiar(strdup(resto.UTF8String)); /* como KV_FOTOS, desde ahora */
    else if ([k isEqual:@"capturas"]) { /* todas: hojas, globos y paneles */
        int i = 0;
        for (NSWindow *w in NSApp.windows) if (w.visible && w.windowNumber > 0) png(w, [NSString stringWithFormat:@"%@-%d.png", resto, i++]);
    }
    else if ([k isEqual:@"accion"]) { if (![ventana().firstResponder tryToPerform:NSSelectorFromString(p[1]) with:nil] && !([doc respondsToSelector:NSSelectorFromString(p[1])] && [NSApp sendAction:NSSelectorFromString(p[1]) to:doc from:nil])
        && ![NSApp sendAction:NSSelectorFromString(p[1]) to:[v() supplementalTargetForAction:NSSelectorFromString(p[1]) sender:nil] ?: NSApp.delegate from:nil]) decir([@"nadie atiende " stringByAppendingString:p[1]]); }
    else if ([k isEqual:@"tecla"]) tecla(p[1]);
    else if ([k isEqual:@"tema"]) [v() tema:(kv_tema)n(1)];
    else if ([k isEqual:@"apariencia"]) NSApp.appearance = [NSAppearance appearanceNamed:n(1) ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    else if ([k isEqual:@"pagina"]) [visor() irAPagina:(int)n(1) - 1];
    else if ([k isEqual:@"zoom"]) [visor() zoomA:n(1)];
    else if ([k isEqual:@"desplazar"]) [visor() desplazar:n(1) horizontal:n(2)];
    else if ([k isEqual:@"buscar"]) [v() visor:visor() buscar:resto];
    else if ([k isEqual:@"escribir"]) { /* en el campo que tenga el foco, y ⏎ */
        NSTextField *c = ventana().attachedSheet ? nil : campoDe(ventana().contentView, NSTextField.class, YES);
        if (c) { c.currentEditor.string = resto; [(NSTextView *)c.currentEditor doCommandBySelector:@selector(insertNewline:)]; }
        else {
            NSWindow *h = ventana().attachedSheet;
            campoDe(h.contentView, NSSecureTextField.class, NO).stringValue = resto;
            decir([@"botón " stringByAppendingString:h.defaultButtonCell.title ?: @"ninguno"]);
            [h.defaultButtonCell performClick:nil];
        }
    }
    else if ([k isEqual:@"mover"]) [visor().lienzo mouseMoved:raton(NSEventTypeMouseMoved, n(1), n(2), 0, 0)];
    else if ([k isEqual:@"clic"]) {
        NSEventModifierFlags m = n(4) ? NSEventModifierFlagShift : 0;
        for (int i = 1; i <= (int)fmax(n(3), 1); i++) {
            [visor().lienzo mouseDown:raton(NSEventTypeLeftMouseDown, n(1), n(2), i, m)];
            [visor().lienzo mouseUp:raton(NSEventTypeLeftMouseUp, n(1), n(2), i, m)];
        }
    }
    else if ([k isEqual:@"arrastrar"]) {
        [visor().lienzo mouseDown:raton(NSEventTypeLeftMouseDown, n(1), n(2), 1, 0)];
        for (int i = 1; i <= 10; i++) [visor().lienzo mouseDragged:raton(NSEventTypeLeftMouseDragged, n(1) + (n(3) - n(1)) * i / 10, n(2) + (n(4) - n(2)) * i / 10, 1, 0)];
        [visor().lienzo mouseUp:raton(NSEventTypeLeftMouseUp, n(3), n(4), 1, 0)];
    }
    else if ([k isEqual:@"toque"]) [visor().lienzo dobleToque:[visor().lienzo convertPoint:NSMakePoint(n(1), ventana().frame.size.height - n(2)) fromView:nil]];
    else if ([k isEqual:@"pinza"]) { /* x y factor soltar */
        KVPinza *e = [KVPinza new];
        e->sitio = NSMakePoint(n(1), ventana().frame.size.height - n(2));
        e->fase = NSEventPhaseBegan;
        [visor() gestoZoom:e];
        e->fase = NSEventPhaseChanged;
        e->cuanto = pow(n(3), 0.1) - 1;
        double a = CACurrentMediaTime();
        for (int i = 0; i < 10; i++) { [visor() gestoZoom:e]; [CATransaction flush]; }
        decir([NSString stringWithFormat:@"pinza: %.3f ms por paso", (CACurrentMediaTime() - a) * 100]);
        e->cuanto = 0;
        e->fase = NSEventPhaseEnded;
        if (n(4)) [visor() gestoZoom:e];
    }
    else if ([k isEqual:@"rueda"]) {
        CGEventRef c = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, (int32_t)-n(1), (int32_t)-n(2));
        [visor() scrollWheel:[NSEvent eventWithCGEvent:c]];
        CFRelease(c);
    }
    else if ([k isEqual:@"medir"]) medirRodar((int)n(1), n(2));
    else if ([k isEqual:@"imprimir"]) imprimir(p[1], (int)n(2), (int)n(3));
    else if ([k isEqual:@"inicio"]) KVEnsenarInicio();
    else if ([k isEqual:@"decir"]) {
        double x, y;
        if (visor().vista) kv_vista_posicion(visor().vista, &x, &y, NULL, NULL);
        decir([NSString stringWithFormat:@"página %d de %d, zoom %.3f, en %.1f %.1f (recorte %.1f, %d de lado), búsqueda «%@», selección «%@»", visor().pagina + 1, visor().fichero.paginas,
               visor().vista ? kv_vista_zoom_actual(visor().vista) : 0, visor().vista ? x : 0, visor().vista ? y : 0, visor().contentView.bounds.origin.x, visor().hasHorizontalScroller, v().buscador.resumen ?: @"", visor().lienzo.textoSeleccionadoYa ?: @""]);
    }
    else if ([k isEqual:@"teclear"]) { /* donde esté el foco, letra a letra */
        NSTextView *t = (NSTextView *)ventana().firstResponder;
        for (NSUInteger i = 0; i < resto.length; i++) [t insertText:[resto substringWithRange:NSMakeRange(i, 1)] replacementRange:NSMakeRange(NSNotFound, 0)];
    }
    else if ([k isEqual:@"pinchar"]) { /* un clic de verdad, a quien le toque */
        NSEvent *arriba = raton(NSEventTypeLeftMouseUp, n(1), n(2), 1, 0);
        [NSApp postEvent:arriba atStart:NO];
        [ventana() sendEvent:raton(NSEventTypeLeftMouseDown, n(1), n(2), 1, 0)];
    }
    else if ([k isEqual:@"tirar"]) { /* arrastrar de verdad lo que haya en x y: el divisor del panel, por ejemplo */
        NSMutableArray *ev = [NSMutableArray new];
        for (int i = 1; i <= 10; i++) [ev addObject:raton(NSEventTypeLeftMouseDragged, n(1) + (n(3) - n(1)) * i / 10, n(2) + (n(4) - n(2)) * i / 10, 1, 0)];
        [ev addObject:raton(NSEventTypeLeftMouseUp, n(3), n(4), 1, 0)];
        dispatch_queue_t otra = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0); /* el principal está dentro del arrastre */
        for (NSUInteger i = 0; i < ev.count; i++)
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(i + 1) * 60 * NSEC_PER_MSEC), otra, ^{ [NSApp postEvent:ev[i] atStart:NO]; });
        [ventana() sendEvent:raton(NSEventTypeLeftMouseDown, n(1), n(2), 1, 0)];
    }
    else if ([k isEqual:@"arbol"]) arbol(NSAccessibilityUnignoredDescendant(ventana()), 0);
    else if ([k isEqual:@"pulsar"]) { /* lo que se llame así, como VoiceOver */
        id e = nil;
        for (NSWindow *w in NSApp.windows) if (!e && w.visible) e = nombrado(NSAccessibilityUnignoredDescendant(w), resto, 0);
        decir([NSString stringWithFormat:@"pulsar «%@»: %@", resto, !e ? @"no está" : @"sí"]);
        if (e) dispatch_async(dispatch_get_main_queue(), ^{ [e accessibilityPerformPress]; }); /* puede abrir algo que no vuelva */
    }
    else if ([k isEqual:@"soltar"]) { /* un fichero encima de la ventana */
        KVSuelta *s = [KVSuelta new];
        s->tabla = [NSPasteboard pasteboardWithUniqueName];
        [s->tabla writeObjects:@[[NSURL fileURLWithPath:resto]]];
        NSView *x = ventana().contentView;
        while (x && !x.registeredDraggedTypes.count) x = x.subviews.firstObject;
        decir([NSString stringWithFormat:@"soltar en %@: %d", x.className, x && [x draggingEntered:(id)s] == NSDragOperationCopy && [x performDragOperation:(id)s]]);
    }
    else if ([k isEqual:@"campos"]) {
        NSMutableArray *c = [NSMutableArray new];
        for (KVCambio *x in visor().lienzo.formulario.cambios) [c addObject:[NSString stringWithFormat:@"%@=%@", x->clave, x->valor]];
        decir([NSString stringWithFormat:@"editado %d, foco %@, cambios: %@", doc.documentEdited, ventana().firstResponder.className, [[c sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@" | "]]);
        for (int q = 0; q < visor().nHojas; q++)
            for (NSView *x in [visor().lienzo.formulario camposDe:visor().hojas[q].pagina]) {
                id a = NSAccessibilityUnignoredDescendant([x isKindOfClass:NSScrollView.class] ? ((NSScrollView *)x).documentView : x);
                decir([NSString stringWithFormat:@"  %@ «%@» = %@", [a accessibilityRole], [a accessibilityLabel], [a accessibilityValue]]);
            }
    }
    else if ([k isEqual:@"notas"]) {
        NSUndoManager *u = visor().lienzo.undoManager;
        KVEdicion *e = visor().lienzo.notas.edicion;
        kv_edicion c = e.notas;
        decir([NSString stringWithFormat:@"%@: página %d, editado %d, nuevas %d, cambios %d, deshacer %d «%@», rehacer %d «%@»", resto, visor().pagina + 1, doc.documentEdited, c.n_nuevas, c.n_notas,
               u.canUndo, u.undoActionName, u.canRedo, u.redoActionName]);
        for (int q = 0; q < visor().nHojas; q++)
            for (KVNota *x in [visor().lienzo.notas de:visor().hojas[q].pagina])
                decir([NSString stringWithFormat:@"  p%d «%@» id %d color %06x caja %.1f %.1f %.1f %.1f cuadros %lu tramos %lu fecha %@ = %@", x->pagina + 1, x.nombre, x->ident, x->color, x->caja.x0, x->caja.y0, x->caja.x1, x->caja.y1,
                       x->cuadros.length / sizeof(kv_cuad), x->tramos.length / sizeof(int), x->fecha, x->texto]);
    }
    else if ([k isEqual:@"pulsa"]) { /* un botón por su nombre: de la ficha, de la barra o de un cuadro */
        NSButton *b = nil;
        for (NSWindow *w in NSApp.windows) if (w.visible && !b) b = boton(w.contentView.superview ?: w.contentView, resto);
        if (b.enabled) [b performClick:nil];
        else decir([(b ? @"apagado: " : @"no hay botón ") stringByAppendingString:resto]);
    }
    else if ([k isEqual:@"nota"]) { /* lo que se escribe en el cuadro; \n, otra línea */
        NSTextView *t = escrito(v().window.attachedSheet.contentView);
        if (t) [t insertText:[resto stringByReplacingOccurrencesOfString:@"\\n" withString:@"\n"] replacementRange:NSMakeRange(0, t.string.length)];
        else decir(@"no hay dónde escribir");
    }
    else if ([k isEqual:@"trazar"]) { /* x y x y…: por donde pasa el ratón */
        [visor().lienzo mouseDown:raton(NSEventTypeLeftMouseDown, n(1), n(2), 1, 0)];
        double t0 = CACurrentMediaTime();
        int c = 0;
        for (NSUInteger i = 3; i + 1 < p.count; i += 2)
            for (int j = 1; j <= 20; j++, c++) [visor().lienzo mouseDragged:raton(NSEventTypeLeftMouseDragged, n(i - 2) + (n(i) - n(i - 2)) * j / 20, n(i - 1) + (n(i + 1) - n(i - 1)) * j / 20, 1, 0)];
        if (c) decir([NSString stringWithFormat:@"trazo: %.3f ms por punto", (CACurrentMediaTime() - t0) * 1e3 / c]);
        if (![p.lastObject isEqual:@"sigue"]) [visor().lienzo mouseUp:raton(NSEventTypeLeftMouseUp, n(p.count - 2), n(p.count - 1), 1, 0)];
    }
    else if ([k isEqual:@"elige"]) { /* de la barra de menús, por su título */
        NSMenuItem *i = delMenu(NSApp.mainMenu, resto);
        id a = i.target ?: [v() supplementalTargetForAction:i.action sender:i] ?: visor().lienzo;
        if (!i) decir([@"no está en el menú: " stringByAppendingString:resto]);
        else if ([a respondsToSelector:@selector(validateMenuItem:)] && ![a validateMenuItem:i]) decir([@"desactivado: " stringByAppendingString:i.title]);
        else [NSApp sendAction:i.action to:a from:i];
    }
    else if ([k isEqual:@"ficha"]) { /* la de la anotación n de la página */
        NSArray<KVNota *> *t = [visor().lienzo.notas de:visor().pagina];
        if (n(1) <= t.count && n(1) > 0) [visor().lienzo.notas abrir:t[(NSUInteger)n(1) - 1]];
    }
    else if ([k isEqual:@"goma"]) [KVNotas goma:n(1) != 0];
    else if ([k isEqual:@"menu"]) { /* el contextual en x y, y si se da un título se elige */
        NSMenu *m = [visor().lienzo menuForEvent:raton(NSEventTypeRightMouseDown, n(1), n(2), 1, 0)];
        NSMenuItem *q = p.count > 3 ? delMenu(m, [[p subarrayWithRange:NSMakeRange(3, p.count - 3)] componentsJoinedByString:@" "]) : nil;
        if (q) [q.menu performActionForItemAtIndex:[q.menu indexOfItem:q]];
        else for (NSMenuItem *i in m.itemArray)
            decir([NSString stringWithFormat:@"  %@%@", i.separatorItem ? @"--" : i.title, i.submenu ? [@": " stringByAppendingString:[[i.submenu.itemArray valueForKey:@"title"] componentsJoinedByString:@" | "]] : @""]);
    }
    else if ([k isEqual:@"guardar"]) {
        void (^b)(NSError *) = ^(NSError *e) { decir(e ? [NSString stringWithFormat:@"%@ %@", e.localizedDescription, e.localizedRecoverySuggestion] : @"guardado"); };
        if (resto.length) [doc saveToURL:[NSURL fileURLWithPath:resto] ofType:@"com.adobe.pdf" forSaveOperation:NSSaveAsOperation completionHandler:b];
        else [doc saveToURL:doc.fileURL ofType:@"com.adobe.pdf" forSaveOperation:NSSaveOperation completionHandler:b];
    }
    else if ([k isEqual:@"copiar"]) [visor().lienzo textoSeleccionado:^(NSString *s) { decir([NSString stringWithFormat:@"copiado %lu: %@", s.length, [s substringToIndex:MIN(s.length, 300u)]]); }];
    else if ([k isEqual:@"voz"]) {
        for (id<NSAccessibilityStaticText> e in [visor().lienzo accessibilityChildren]) {
            NSString *t = [e accessibilityValue];
            decir([NSString stringWithFormat:@"%@ %@ %lu: %@", [(id)e accessibilityLabel], NSStringFromRect([(id)e accessibilityFrame]), t.length, [t substringToIndex:MIN(t.length, 80u)]]);
            if (--espera < -3) break;
        }
        espera = 0.03;
    }
    else if ([k isEqual:@"orden"]) system(resto.UTF8String);
    else if ([k isEqual:@"imprimirdoc"]) /* por el camino del menú, a un PDF y sin panel */
        [doc printDocumentWithSettings:@{NSPrintJobDisposition: NSPrintSaveJob, NSPrintJobSavingURL: [NSURL fileURLWithPath:resto]} showPrintPanel:NO delegate:nil didPrintSelector:NULL contextInfo:NULL];
    else if ([k isEqual:@"panelimprimir"]) [doc printDocument:nil];
    else if ([k isEqual:@"cerrar"]) [doc close];
    else if ([k isEqual:@"capas"]) { /* las pone todas a 0 o 1, y las dice */
        kv_capa *c;
        int m = kv_doc_capas(doc.fichero.doc, &c);
        for (int i = 0; i < m && p.count > 1; i++) if (c[i].id) kv_doc_capa_poner(doc.fichero.doc, c[i].id, n(1) != 0);
        kv_capas_liberar(c, m);
        m = kv_doc_capas(doc.fichero.doc, &c);
        for (int i = 0; i < m; i++) decir([NSString stringWithFormat:@"capa %d nivel %d «%s» %d%s", c[i].id, c[i].nivel, c[i].nombre, c[i].encendida, c[i].bloqueada ? " bloqueada" : ""]);
        kv_capas_liberar(c, m);
        if (p.count > 1) [visor() capasCambiadas];
    }
    else if ([k isEqual:@"adjuntos"]) { /* los guarda en una carpeta */
        for (KVAdjunto *a in [KVAdjunto de:doc.fichero pagina:-1])
            [a escribirDe:doc.fichero en:[NSURL fileURLWithPath:[resto stringByAppendingPathComponent:a.nombre]] listo:^(NSString *s) { decir([NSString stringWithFormat:@"%@ (%@): %@", a.nombre, a.detalle, s]); }];
        espera = 0.5;
    }
    else if ([k isEqual:@"hojas"]) decir([NSString stringWithFormat:@"%@: hoja «%@» %@", resto, ventana().attachedSheet.title, [ventana().attachedSheet.contentView.subviews valueForKey:@"className"]]);
    else decir([@"orden desconocida: " stringByAppendingString:o]);
    dentroDe(espera);
}

void KVEmpezarGuion(void) {
    NSString *s = @(getenv("KV_GUION"));
    if ([s hasPrefix:@"/"]) s = [NSString stringWithContentsOfFile:s encoding:NSUTF8StringEncoding error:NULL] ?: @"";
    ordenes = [[s componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@";\n"]] mutableCopy];
    /* que una prueba atascada no se quede en el equipo */
    /* en otro hilo: un menú abierto se queda con el principal */
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(atoi(getenv("KV_LIMITE") ?: "50")) * (int64_t)NSEC_PER_SEC), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ decir(@"tiempo agotado"); _exit(2); });
    dentroDe(0.01);
}
