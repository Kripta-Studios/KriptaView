/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFormulario.h"

/* Un campo a la vista (un widget): varios pueden ser el mismo campo del formulario, y entonces comparten la clave. */
@interface KVCampo : NSObject {
@public
    __weak KVFormulario *de;
    KVDatos *datos;         /* dueño de `c` */
    const kv_campo *c;
    int pagina;
    NSString *clave;
    NSView *vista, *flecha; /* flecha: la lista de un desplegable en el que también se escribe */
    NSRect sitio;           /* en la hoja */
    BOOL tapa;              /* se ve el control; si no, lo que dibuja la página */
    BOOL apuntado;          /* lo que se está escribiendo ya tiene su paso para deshacer */
}
@end
@implementation KVCampo @end

/* La hoja, en puntos de la página y ya girada. */
@interface KVHojaCampos : NSView { @public __weak KVFormulario *de; CAShapeLayer *velo, *flechas; NSMutableArray<KVCampo *> *campos; KVDatos *datos; int giro; BOOL vieja; /* sus campos son los de antes de recargar */ } @end
@interface KVFormulario ()
- (void)crear:(KVCampo *)c;
- (kv_tema)tema;
- (NSString *)textoDe:(KVCampo *)c;
- (BOOL)marcado:(KVCampo *)c;
- (void)conFoco:(KVCampo *)c;
- (void)tabular:(int)n desde:(KVCampo *)c;
@end

@implementation KVHojaCampos
- (BOOL)isFlipped { return YES; }
- (BOOL)isAccessibilityElement { return NO; }
- (KVCampo *)campoEn:(NSPoint)q {
    for (KVCampo *c in campos) if (NSPointInRect(q, c->sitio)) return c;
    return nil;
}
- (NSView *)hitTest:(NSPoint)p {
    NSEventType t = NSApp.currentEvent.type;
    if (t == NSEventTypeLeftMouseDown || KVEnPrueba()) { /* el control se crea para el clic que lo va a usar */
        KVCampo *c = [self campoEn:[self convertPoint:p fromView:self.superview]];
        if (c) [de crear:c];
    }
    NSView *v = [super hitTest:p];
    return v == self ? nil : v; /* lo demás es de la página */
}
@end

/* ---------- aspecto ---------- */

static NSColor *papel(kv_tema t) {
    return t == KV_OSCURO ? [NSColor colorWithSRGBRed:24 / 255.0 green:24 / 255.0 blue:24 / 255.0 alpha:1]
         : t == KV_SEPIA ? [NSColor colorWithSRGBRed:244 / 255.0 green:236 / 255.0 blue:216 / 255.0 alpha:1] : NSColor.whiteColor;
}
static NSColor *tinta(kv_tema t) { return t == KV_OSCURO ? [NSColor colorWithSRGBRed:.88 green:.88 blue:.88 alpha:1] : [NSColor colorWithSRGBRed:0 green:0 blue:0 alpha:1]; }

/* El núcleo no dice qué letra pide el campo: la que cabe, sin pasar de la corriente. Al guardar se dibuja con la suya. */
static NSFont *letra(const kv_campo *c) {
    double h = c->caja.y1 - c->caja.y0;
    BOOL varias = c->tipo == KV_CAMPO_LISTA || c->marcas & KV_CAMPO_VARIAS_LINEAS;
    double t = varias ? 11 : fmin(fmax(h / 1.35, 4), 12);
    return [NSFont fontWithName:@"Helvetica" size:t] ?: [NSFont systemFontOfSize:t];
}

static double velo(kv_tema t) { return t == KV_OSCURO ? .16 : .10; }

/* Un renglón centrado en alto, donde lo pone también el editor de texto. */
static void renglon(NSString *s, KVCampo *c, NSRect r, double x) {
    NSFont *f = letra(c->c);
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
    p.lineBreakMode = NSLineBreakByTruncatingTail;
    double h = f.ascender - f.descender;
    [s drawInRect:NSMakeRect(x, (r.size.height - h) / 2 - .8, r.size.width - x - 2, h + 1)
        withAttributes:@{NSFontAttributeName: f, NSForegroundColorAttributeName: tinta(c->de.tema), NSParagraphStyleAttributeName: p}];
}

static void fondo(KVCampo *c, NSRect r, BOOL foco) {
    if (c->tapa || foco) { /* deja ver el marco que dibuja la página */
        [papel(c->de.tema) setFill];
        double m = fmin(1.0, fmin(r.size.width, r.size.height) * 0.1);
        NSRectFill(NSInsetRect(r, m, m));
    }
    if (c->tapa || foco) { /* el papel tapa el velo de la hoja, que está debajo */
        [[NSColor.controlAccentColor colorWithAlphaComponent:velo(c->de.tema)] setFill];
        NSRectFillUsingOperation(r, NSCompositingOperationSourceOver);
    }
    if (!foco) return;
    [NSColor.controlAccentColor setStroke];
    NSBezierPath *b = [NSBezierPath bezierPathWithRect:NSInsetRect(r, .75, .75)];
    b.lineWidth = 1.5;
    [b stroke];
}

static BOOL conTeclado(NSView *v) { return v.window.firstResponder == v && (v.window.isKeyWindow || KVEnPrueba()); }

/* ---------- controles ---------- */

@interface KVCeldaTexto : NSTextFieldCell @end
@implementation KVCeldaTexto
- (NSRect)centrado:(NSRect)r {
    r = NSInsetRect(r, 1, 0);
    if (!self.usesSingleLineMode) return NSInsetRect(r, 0, 1);
    double h = ceil(self.font.ascender - self.font.descender) + 1;
    r.origin.y += (r.size.height - h) / 2 - .8;
    r.size.height = h;
    return r;
}
- (NSRect)drawingRectForBounds:(NSRect)r { return [self centrado:r]; }
- (NSRect)titleRectForBounds:(NSRect)r { return [self centrado:r]; }
- (void)editWithFrame:(NSRect)r inView:(NSView *)v editor:(NSText *)t delegate:(id)d event:(NSEvent *)e {
    [super editWithFrame:[self centrado:r] inView:v editor:t delegate:d event:e];
}
- (void)selectWithFrame:(NSRect)r inView:(NSView *)v editor:(NSText *)t delegate:(id)d start:(NSInteger)a length:(NSInteger)n {
    [super selectWithFrame:[self centrado:r] inView:v editor:t delegate:d start:a length:n];
}
@end

@interface KVTextoCampo : NSTextField { @public __weak KVCampo *campo; } @end
@implementation KVTextoCampo
+ (Class)cellClass { return KVCeldaTexto.class; }
- (NSUndoManager *)undoManagerForTextView:(NSTextView *)t { (void)t; return self.superview.undoManager; }
- (void)drawRect:(NSRect)r {
    KVCampo *c = campo;
    BOOL escribe = self.currentEditor != nil;
    if (!c) return;
    fondo(c, self.bounds, escribe);
    (void)r;
    if (!c->tapa || escribe) return;
    if (self.usesSingleLineMode) renglon(self.stringValue, c, self.bounds, 3);
    else [self.cell drawInteriorWithFrame:self.bounds inView:self];
}
- (BOOL)becomeFirstResponder {
    BOOL si = [super becomeFirstResponder];
    NSTextView *t = (NSTextView *)self.currentEditor;
    if (si && t) {
        t.drawsBackground = NO;
        t.allowsUndo = NO; /* deshacer lo lleva el documento, por campos */
        t.insertionPointColor = self.textColor;
        if (campo) [campo->de conFoco:campo];
    }
    self.needsDisplay = YES;
    return si;
}
@end

@interface KVBotonCampo : NSButton { @public __weak KVCampo *campo; } @end
@implementation KVBotonCampo
- (BOOL)acceptsFirstResponder { return YES; } /* también sin el acceso total por teclado del sistema */
- (BOOL)becomeFirstResponder { self.needsDisplay = YES; if (campo) [campo->de conFoco:campo]; return [super becomeFirstResponder]; }
- (BOOL)resignFirstResponder { self.needsDisplay = YES; return [super resignFirstResponder]; }
- (void)keyDown:(NSEvent *)e {
    unichar u = e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if (u == NSTabCharacter || u == NSBackTabCharacter) [campo->de tabular:u == NSTabCharacter ? 1 : -1 desde:campo];
    else if (u == ' ') [self performClick:nil];
    else [self.nextResponder keyDown:e];
}
- (void)drawRect:(NSRect)sucio {
    (void)sucio;
    KVCampo *c = campo;
    if (!c) return;
    NSRect r = self.bounds;
    fondo(c, r, NO);
    if (c->tapa && self.state == NSControlStateValueOn) {
        double l = fmin(r.size.width, r.size.height), x = NSMidX(r), y = NSMidY(r);
        [tinta(c->de.tema) set];
        if (c->c->tipo == KV_CAMPO_RADIO) {
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - l * .23, y - l * .23, l * .46, l * .46)] fill];
        } else {
            NSBezierPath *b = [NSBezierPath bezierPath];
            [b moveToPoint:NSMakePoint(x - l * .27, y + l * .01)];
            [b lineToPoint:NSMakePoint(x - l * .07, y + l * .22)];
            [b lineToPoint:NSMakePoint(x + l * .27, y - l * .25)];
            b.lineWidth = l * .11;
            b.lineCapStyle = NSLineCapStyleRound;
            b.lineJoinStyle = NSLineJoinStyleRound;
            [b stroke];
        }
    }
    if (conTeclado(self)) {
        [NSColor.controlAccentColor setStroke];
        NSBezierPath *b = [NSBezierPath bezierPathWithRect:NSInsetRect(r, .75, .75)];
        b.lineWidth = 1.5;
        [b stroke];
    }
}
@end

@interface KVMenuCampo : NSPopUpButton { @public __weak KVCampo *campo; } @end
@implementation KVMenuCampo
- (BOOL)acceptsFirstResponder { return !self.pullsDown; }
- (BOOL)becomeFirstResponder { self.needsDisplay = YES; if (campo) [campo->de conFoco:campo]; return [super becomeFirstResponder]; }
- (BOOL)resignFirstResponder { self.needsDisplay = YES; return [super resignFirstResponder]; }
- (void)keyDown:(NSEvent *)e {
    unichar u = e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if (u == NSTabCharacter || u == NSBackTabCharacter) [campo->de tabular:u == NSTabCharacter ? 1 : -1 desde:campo];
    else if (u == ' ' || u == NSDownArrowFunctionKey || u == NSUpArrowFunctionKey) [self performClick:nil];
    else [self.nextResponder keyDown:e];
}
- (void)drawRect:(NSRect)sucio {
    (void)sucio;
    KVCampo *c = campo;
    if (!c) return;
    NSRect r = self.bounds;
    double l = fmin(r.size.height * .5, 7), x = NSMaxX(r) - l * .5 - 5, y = NSMidY(r);
    if (!self.pullsDown) {
        fondo(c, r, conTeclado(self));
        r.size.width -= l + 8;
        if (c->tapa || conTeclado(self)) renglon([c->de textoDe:c], c, r, 3);
    } else {
        fondo(c, r, NO);
    }
    if (!c->tapa && !conTeclado(self)) return; /* la de la hoja */
    [[NSColor.controlAccentColor colorWithAlphaComponent:.9] setStroke];
    NSBezierPath *b = [NSBezierPath bezierPath];
    [b moveToPoint:NSMakePoint(x - l * .5, y - l * .25)];
    [b lineToPoint:NSMakePoint(x, y + l * .25)];
    [b lineToPoint:NSMakePoint(x + l * .5, y - l * .25)];
    b.lineWidth = 1.2;
    b.lineCapStyle = NSLineCapStyleRound;
    [b stroke];
}
@end

@interface KVFilaCampo : NSTableRowView @end
@implementation KVFilaCampo
- (void)drawSelectionInRect:(NSRect)r { /* el texto no cambia de color */
    (void)r;
    [[NSColor.controlAccentColor colorWithAlphaComponent:.35] setFill];
    NSRectFillUsingOperation(self.bounds, NSCompositingOperationSourceOver);
}
@end

@interface KVTablaCampo : NSTableView { @public __weak KVCampo *campo; } @end
@implementation KVTablaCampo
- (BOOL)becomeFirstResponder { if (campo) [campo->de conFoco:campo]; return [super becomeFirstResponder]; }
- (void)keyDown:(NSEvent *)e {
    unichar u = e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if (u == NSTabCharacter || u == NSBackTabCharacter) [campo->de tabular:u == NSTabCharacter ? 1 : -1 desde:campo];
    else [super keyDown:e];
}
@end

/* ==================== Formulario ==================== */

@implementation KVFormulario {
    __weak KVLienzo *_lienzo;
    NSMutableDictionary<NSNumber *, KVHojaCampos *> *_hojas;
    NSMutableDictionary<NSString *, KVCambio *> *_cambios;
    NSMutableDictionary<NSString *, KVCambio *> *_recientes; /* guardados, pero la página aún no los enseña */
    BOOL _dibujado;
    BOOL _poniendo;
    NSUInteger _turnoTab;
}

- (instancetype)initEn:(KVLienzo *)l {
    if (!(self = [super init])) return nil;
    _lienzo = l;
    _hojas = [NSMutableDictionary new];
    _cambios = [NSMutableDictionary new];
    _recientes = [NSMutableDictionary new];
    return self;
}

- (kv_tema)tema { return _lienzo.visor.tema; }

/* ---------- valores ---------- */

- (KVCambio *)cambioDe:(KVCampo *)c { return _cambios[c->clave] ?: _recientes[c->clave]; }

/* Lo que tiene ahora un campo, esté o no cambiado. */
- (KVCambio *)actual:(KVCampo *)c {
    KVCambio *x = [self cambioDe:c];
    if (x) return x;
    x = [KVCambio new];
    x->clave = c->clave;
    x->ident = c->c->id;
    x->boton = c->c->tipo == KV_CAMPO_CASILLA || c->c->tipo == KV_CAMPO_RADIO;
    if (!x->boton) {
        x->valor = @(c->c->valor ?: "") ?: @"";
        return x;
    }
    for (KVHojaCampos *h in _hojas.objectEnumerator) /* el que esté marcado de su grupo, si se sabe */
        for (KVCampo *k in h->campos)
            if (k->c->marcado && [k->clave isEqual:c->clave]) {
                x->ident = k->c->id;
                x->valor = @(k->c->valor ?: "") ?: @"";
            }
    return x;
}

- (NSString *)textoDe:(KVCampo *)c {
    KVCambio *x = [self cambioDe:c];
    return x ? x->valor : @(c->c->valor ?: "") ?: @"";
}

- (BOOL)marcado:(KVCampo *)c {
    KVCambio *x = [self cambioDe:c];
    if (!x) return c->c->marcado;
    if (!x->valor) return NO;
    /* las casillas de un mismo campo con el mismo valor van a una */
    return x->ident == c->c->id || (c->c->tipo == KV_CAMPO_CASILLA && c->c->valor && [x->valor isEqual:@(c->c->valor)]);
}

/* `antes`: lo que había, si no estaba entre los cambios. */
- (void)poner:(KVCambio *)x antes:(KVCambio *)antes deshacer:(BOOL)si {
    antes = _cambios[x->clave] ?: antes;
    if (si) {
        NSUndoManager *u = _lienzo.undoManager;
        [u beginUndoGrouping];
        [[u prepareWithInvocationTarget:self] poner:antes antes:x deshacer:YES];
        if (!u.undoing && !u.redoing) [u setActionName:L(@"Rellenar")];
        [u endUndoGrouping];
    }
    _cambios[x->clave] = x;
    for (KVHojaCampos *h in _hojas.objectEnumerator)
        for (KVCampo *c in h->campos)
            if ([c->clave isEqual:x->clave]) [self refrescar:c];
}

- (BOOL)pon:(NSString *)valor en:(KVCampo *)c deshacer:(BOOL)si {
    KVCambio *antes = [self actual:c], *x = [KVCambio new];
    x->clave = c->clave;
    x->ident = c->c->id;
    x->boton = antes->boton;
    x->valor = [valor copy];
    if (antes->valor == valor || ([antes->valor isEqual:valor] && antes->ident == x->ident)) return NO;
    [self poner:x antes:antes deshacer:si];
    return YES;
}

- (NSArray<KVCambio *> *)cambios { return _cambios.allValues; }

- (NSArray<KVCambio *> *)cambiosParaGuardar {
    for (KVHojaCampos *h in _hojas.objectEnumerator) for (KVCampo *c in h->campos) c->apuntado = NO;
    return self.cambios;
}

- (void)guardados:(NSArray<KVCambio *> *)v {
    for (KVCambio *x in v) {
        if (_cambios[x->clave] == x) [_cambios removeObjectForKey:x->clave]; /* si no, ha cambiado mientras se guardaba */
        _recientes[x->clave] = x;
    }
}

- (void)olvidar {
    [_cambios removeAllObjects];
    [self terminar];
    [self refrescarTodo];
}

- (void)refrescarTodo {
    for (KVHojaCampos *h in _hojas.objectEnumerator) [self vestir:h];
    for (KVHojaCampos *h in _hojas.objectEnumerator) for (KVCampo *c in h->campos) [self refrescar:c];
}

/* Los controles van con el color de la página, no con el de la ventana. */
- (void)vestir:(KVHojaCampos *)h {
    h.appearance = [NSAppearance appearanceNamed:self.tema == KV_OSCURO ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    [h.effectiveAppearance performAsCurrentDrawingAppearance:^{
        h->velo.fillColor = [NSColor.controlAccentColor colorWithAlphaComponent:velo(self.tema)].CGColor;
        h->flechas.strokeColor = NSColor.controlAccentColor.CGColor;
    }];
}

- (void)refrescar:(KVCampo *)c {
    BOOL tapa = [self cambioDe:c] != nil;
    if (!c->vista && !tapa) return;
    [self crear:c];
    [self poner:c tapa:tapa];
}

- (void)poner:(KVCampo *)c tapa:(BOOL)tapa {
    _poniendo = YES;
    if ([c->vista isKindOfClass:KVTextoCampo.class]) {
        KVTextoCampo *t = (KVTextoCampo *)c->vista;
        NSString *s = [self textoDe:c];
        NSTextView *e = (NSTextView *)t.currentEditor;
        if (e && !e.hasMarkedText && ![e.string isEqual:s]) { e.string = s; c->apuntado = NO; }
        if (!e && ![t.stringValue isEqual:s]) t.stringValue = s;
        t.textColor = tinta(self.tema);
        e.textColor = t.textColor;
    } else if ([c->vista isKindOfClass:KVMenuCampo.class]) {
        KVMenuCampo *m = (KVMenuCampo *)c->vista;
        NSInteger i = [m indexOfItemWithTitle:[self textoDe:c]];
        if (m.indexOfSelectedItem != i) [m selectItemAtIndex:i];
    } else if ([c->vista isKindOfClass:KVBotonCampo.class]) {
        ((KVBotonCampo *)c->vista).state = [self marcado:c] ? NSControlStateValueOn : NSControlStateValueOff;
    } else {
        NSTableView *t = ((NSScrollView *)c->vista).documentView;
        NSColor *b = [papel(self.tema) blendedColorWithFraction:velo(self.tema) ofColor:NSColor.controlAccentColor];
        if (![t.backgroundColor isEqual:b]) { t.backgroundColor = b; [t reloadData]; }
        NSString *s = [self textoDe:c];
        NSInteger f = -1;
        for (int i = 0; i < c->c->n_opciones && f < 0; i++) if ([s isEqual:@(c->c->opciones[i])]) f = i;
        if (t.selectedRow != f) {
            [t selectRowIndexes:f < 0 ? NSIndexSet.indexSet : [NSIndexSet indexSetWithIndex:(NSUInteger)f] byExtendingSelection:NO];
            if (f >= 0) [t scrollRowToVisible:f];
        }
    }
    _poniendo = NO;
    c->tapa = tapa;
    c->vista.needsDisplay = YES;
    c->flecha.needsDisplay = YES;
}

- (void)dibujoListo {
    _dibujado = YES;
    [self asentar];
}

- (void)asentar {
    if (!_dibujado || !_recientes.count) return;
    for (KVHojaCampos *h in _hojas.objectEnumerator) if (h->vieja) return;
    [_recientes removeAllObjects];
    [self refrescarTodo];
}

/* ---------- vistas ---------- */

- (void)documentoCambiado:(BOOL)recarga {
    _turnoTab++;
    if (recarga) { /* se reaprovechan cuando lleguen los campos nuevos */
        _dibujado = NO;
        for (NSNumber *k in _hojas.allKeys) {
            KVHojaCampos *h = _hojas[k];
            h->vieja = YES;
            if (!h.hidden || [self conElFoco:h]) continue;
            [h removeFromSuperview];
            [_hojas removeObjectForKey:k];
        }
        return;
    }
    for (NSView *v in _hojas.objectEnumerator) [v removeFromSuperview];
    [_hojas removeAllObjects];
    [_cambios removeAllObjects];
    [_recientes removeAllObjects];
}

static NSRect cajaEn(kv_rect c, float w, float h, int giro) {
    double x0 = c.x0, y0 = c.y0, x1 = c.x1, y1 = c.y1;
    switch (giro) {
    case 90: x0 = h - c.y1; x1 = h - c.y0; y0 = c.x0; y1 = c.x1; break;
    case 180: x0 = w - c.x1; x1 = w - c.x0; y0 = h - c.y1; y1 = h - c.y0; break;
    case 270: x0 = c.y0; x1 = c.y1; y0 = w - c.x1; y1 = w - c.x0; break;
    default: break;
    }
    return NSMakeRect(x0, y0, x1 - x0, y1 - y0);
}

- (NSSize)tam:(int)p giro:(int)giro {
    float w, h;
    kv_doc_tam(_lienzo.visor.fichero.doc, p, &w, &h);
    return giro % 180 ? NSMakeSize(h, w) : NSMakeSize(w, h);
}

- (void)situar:(KVHojaCampos *)h pagina:(int)p {
    float w, a;
    kv_doc_tam(_lienzo.visor.fichero.doc, p, &w, &a);
    CGMutablePathRef v = CGPathCreateMutable(), g = CGPathCreateMutable();
    for (KVCampo *c in h->campos) {
        NSRect r = c->sitio = cajaEn(c->c->caja, w, a, h->giro);
        CGPathAddRect(v, NULL, r);
        if (c->c->tipo == KV_CAMPO_DESPLEGABLE) {
            double l = fmin(r.size.height * .5, 7), x = NSMaxX(r) - l * .5 - 5, y = NSMidY(r);
            CGPathMoveToPoint(g, NULL, x - l * .5, y - l * .25);
            CGPathAddLineToPoint(g, NULL, x, y + l * .25);
            CGPathAddLineToPoint(g, NULL, x + l * .5, y - l * .25);
        }
        [self colocarControl:c];
    }
    h->velo.path = v;
    h->flechas.path = g;
    CGPathRelease(v);
    CGPathRelease(g);
}

- (void)colocarControl:(KVCampo *)c {
    NSRect r = c->sitio;
    if (c->flecha) {
        double l = fmin(16, r.size.width / 3);
        c->flecha.frame = NSMakeRect(NSMaxX(r) - l, r.origin.y, l, r.size.height);
        r.size.width -= l;
    }
    if (c->vista && !NSEqualRects(c->vista.frame, r)) c->vista.frame = r;
}

- (void)crear:(KVCampo *)c {
    KVHojaCampos *h = _hojas[@(c->pagina)];
    if (c->vista || !h) return;
    c->vista = [self controlPara:c];
    [h addSubview:c->vista];
    if (c->flecha) [h addSubview:c->flecha];
    [self rotular:c];
    [self colocarControl:c];
    [self poner:c tapa:[self cambioDe:c] != nil];
}

- (void)rotular:(KVCampo *)c {
    if (!c->vista) return;
    NSString *dice = @(c->c->rotulo ?: c->c->nombre) ?: @"";
    if (c->c->tipo == KV_CAMPO_RADIO && c->c->valor) dice = [NSString stringWithFormat:@"%@: %@", dice, @(c->c->valor) ?: @""];
    NSView *a = [c->vista isKindOfClass:NSScrollView.class] ? ((NSScrollView *)c->vista).documentView : c->vista;
    /* en los controles, quien habla con VoiceOver es la celda */
    id voz = [a isKindOfClass:NSTableView.class] ? a : ((NSControl *)a).cell;
    [voz setAccessibilityLabel:dice];
    [voz setAccessibilityRequired:(c->c->marcas & KV_CAMPO_OBLIGATORIO) != 0];
    [((NSControl *)c->flecha).cell setAccessibilityLabel:dice];
}

- (KVMenuCampo *)menu:(KVCampo *)c soloFlecha:(BOOL)flecha {
    KVMenuCampo *m = [[KVMenuCampo alloc] initWithFrame:NSZeroRect pullsDown:flecha];
    m->campo = c;
    m.bordered = NO;
    m.autoenablesItems = NO;
    if (flecha) [m.menu addItem:[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""]]; /* el título */
    for (int i = 0; i < c->c->n_opciones; i++) /* addItemWithTitle: quitaría las repetidas */
        [m.menu addItem:[[NSMenuItem alloc] initWithTitle:@(c->c->opciones[i]) ?: @"" action:NULL keyEquivalent:@""]];
    m.target = self;
    m.action = @selector(elegido:);
    return m;
}

- (NSView *)controlPara:(KVCampo *)c {
    const kv_campo *k = c->c;
    if (k->tipo == KV_CAMPO_TEXTO || (k->tipo == KV_CAMPO_DESPLEGABLE && k->marcas & KV_CAMPO_EDITABLE)) {
        KVTextoCampo *t = [[KVTextoCampo alloc] initWithFrame:NSZeroRect];
        BOOL varias = (k->marcas & KV_CAMPO_VARIAS_LINEAS) != 0;
        t->campo = c;
        t.bordered = t.bezeled = t.drawsBackground = NO;
        t.editable = t.selectable = YES;
        t.focusRingType = NSFocusRingTypeNone;
        t.usesSingleLineMode = !varias;
        t.cell.wraps = varias;
        t.cell.scrollable = !varias;
        t.font = letra(k);
        t.delegate = self;
        if (k->tipo == KV_CAMPO_DESPLEGABLE) c->flecha = [self menu:c soloFlecha:YES];
        return t;
    }
    if (k->tipo == KV_CAMPO_DESPLEGABLE) return [self menu:c soloFlecha:NO];
    if (k->tipo == KV_CAMPO_LISTA) {
        KVTablaCampo *t = [[KVTablaCampo alloc] initWithFrame:NSZeroRect];
        NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:@"opcion"];
        t->campo = c;
        [t addTableColumn:col];
        t.headerView = nil;
        t.style = NSTableViewStylePlain;
        t.intercellSpacing = NSZeroSize;
        t.rowHeight = letra(k).pointSize * 1.3;
        t.focusRingType = NSFocusRingTypeNone;
        t.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
        t.dataSource = self;
        t.delegate = self;
        NSScrollView *s = [[NSScrollView alloc] initWithFrame:NSZeroRect];
        s.documentView = t;
        s.hasVerticalScroller = YES;
        s.autohidesScrollers = YES;
        s.scrollerStyle = NSScrollerStyleOverlay;
        s.borderType = NSNoBorder;
        s.verticalScrollElasticity = NSScrollElasticityNone;
        return s;
    }
    KVBotonCampo *b = [KVBotonCampo new];
    b->campo = c;
    [b setButtonType:k->tipo == KV_CAMPO_RADIO ? NSButtonTypeRadio : NSButtonTypeSwitch];
    b.title = @"";
    b.target = self;
    b.action = @selector(pulsado:);
    return b;
}

static BOOL rellenable(const kv_campo *c) {
    return c->id > 0 && !(c->marcas & (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_CONTRASENA)) && c->tipo <= KV_CAMPO_LISTA;
}

- (void)llegan:(KVDatos *)d pagina:(int)p {
    KVHojaCampos *h = _hojas[@(p)];
    if (h && h->datos != d) [self rehacer:h pagina:p con:d];
}

/* Los controles que siguen valiendo se conservan, con su foco y lo que se esté escribiendo. */
- (void)rehacer:(KVHojaCampos *)h pagina:(int)p con:(KVDatos *)d {
    NSMutableDictionary<NSNumber *, KVCampo *> *habia = [NSMutableDictionary new];
    for (KVCampo *c in h->campos) habia[@(c->c->id)] = c;
    NSMutableArray *v = [NSMutableArray new];
    for (int i = 0; i < d.nCampos; i++) {
        const kv_campo *k = &d.campos[i];
        if (!rellenable(k)) continue;
        KVCampo *c = habia[@(k->id)];
        BOOL vale = c && c->c->tipo == k->tipo && c->c->marcas == k->marcas && c->c->n_opciones == k->n_opciones;
        if (vale) [habia removeObjectForKey:@(k->id)];
        else c = [KVCampo new];
        c->de = self;
        c->datos = d;
        c->c = k;
        c->pagina = p;
        c->clave = *k->nombre ? @(k->nombre) ?: @(k->id).stringValue : @(k->id).stringValue;
        [self rotular:c];
        [v addObject:c];
    }
    for (KVCampo *c in habia.objectEnumerator) {
        [c->vista removeFromSuperview];
        [c->flecha removeFromSuperview];
    }
    h->campos = v;
    h->datos = d;
    h->vieja = NO;
    [self situar:h pagina:p];
    for (KVCampo *c in v) [self refrescar:c];
    [self asentar];
}

- (void)colocar {
    KVVisor *v = _lienzo.visor;
    if (!v.vista) return;
    int giro = kv_vista_giro_actual(v.vista);
    for (int i = 0; i < v.nHojas; i++) {
        const KVHoja *b = &v.hojas[i];
        KVHojaCampos *h = _hojas[@(b->pagina)];
        if (!h) {
            KVDatos *d = [_lienzo datos:b->pagina];
            if (d.nCampos == 0) continue;
            h = [[KVHojaCampos alloc] initWithFrame:b->caja];
            h->de = self;
            h->giro = giro;
            h.boundsSize = [self tam:b->pagina giro:giro];
            h.wantsLayer = YES;
            h->velo = [CAShapeLayer layer];
            h->flechas = [CAShapeLayer layer];
            h->flechas.fillColor = NULL;
            h->flechas.lineWidth = 1.2;
            h->flechas.lineCap = kCALineCapRound;
            h->velo.zPosition = h->flechas.zPosition = -1;
            [h.layer addSublayer:h->velo];
            [h.layer addSublayer:h->flechas];
            [self vestir:h];
            [_lienzo addSubview:h];
            h.layer.zPosition = 3; /* por encima de las teselas y de las marcas */
            _hojas[@(b->pagina)] = h;
            [self rehacer:h pagina:b->pagina con:d];
            [self hacerSitio];
        }
        if (v.enGesto && h->giro == giro) { /* se estira lo que hay, como las teselas: volver a dibujar cada campo costaría */
            NSRect f = h.frame;
            /* AppKit ya da a la capa las unidades de la página, con su propia transformación */
            double e = b->caja.size.width / f.size.width, k = f.size.width / h.bounds.size.width;
            h.layer.sublayerTransform = CATransform3DScale(CATransform3DMakeTranslation((b->caja.origin.x - f.origin.x) / k, (b->caja.origin.y - f.origin.y) / k, 0), e, e, 1);
            continue;
        }
        if (!CATransform3DIsIdentity(h.layer.sublayerTransform)) h.layer.sublayerTransform = CATransform3DIdentity;
        if (h->giro != giro || !NSEqualRects(h.frame, b->caja)) {
            BOOL girado = h->giro != giro;
            h->giro = giro;
            h.frame = b->caja;
            h.boundsSize = [self tam:b->pagina giro:giro];
            if (girado) [self situar:h pagina:b->pagina];
        }
    }
    if (!_hojas.count) return;
    [_hojas enumerateKeysAndObjectsUsingBlock:^(NSNumber *k, KVHojaCampos *h, BOOL *fin) {
        (void)fin;
        BOOL seVe = NO;
        for (int i = 0; i < v.nHojas && !seVe; i++) seVe = v.hojas[i].pagina == k.intValue;
        seVe &= !v.presentacion;
        /* la que se está rellenando no se oculta: AppKit le quitaría el foco */
        if (h.hidden == seVe && (seVe || ![self conElFoco:h])) h.hidden = !seVe;
    }];
}

- (BOOL)conElFoco:(NSView *)h {
    if (!h) return NO;
    NSResponder *r = h.window.firstResponder;
    if ([r isKindOfClass:NSTextView.class] && ((NSTextView *)r).fieldEditor) r = (NSResponder *)((NSTextView *)r).delegate;
    return [r isKindOfClass:NSView.class] && [(NSView *)r isDescendantOf:h];
}

- (void)hacerSitio {
    int p = _lienzo.visor.pagina;
    while (_hojas.count > 16) {
        NSNumber *lejos = nil;
        for (NSNumber *k in _hojas)
            if (![self conElFoco:_hojas[k]] && (!lejos || abs(k.intValue - p) > abs(lejos.intValue - p))) lejos = k;
        if (!lejos) return;
        [_hojas[lejos] removeFromSuperview];
        [_hojas removeObjectForKey:lejos];
    }
}

- (BOOL)campoEn:(NSPoint)p escribir:(BOOL *)escribir rotulo:(NSString **)rotulo {
    for (KVHojaCampos *h in _hojas.objectEnumerator) {
        if (h.hidden || !NSPointInRect(p, h.frame)) continue;
        KVCampo *c = [h campoEn:[h convertPoint:p fromView:_lienzo]];
        if (!c) continue;
        if (escribir) *escribir = c->c->tipo == KV_CAMPO_TEXTO;
        if (rotulo) *rotulo = c->c->rotulo ? @(c->c->rotulo) : nil;
        return YES;
    }
    return NO;
}

- (NSArray<NSView *> *)camposDe:(int)p {
    KVHojaCampos *h = _hojas[@(p)];
    if (!h || h.hidden) return @[];
    NSMutableArray *v = [NSMutableArray new];
    for (KVCampo *c in h->campos) {
        [self crear:c];
        [v addObject:c->vista];
        if (c->flecha) [v addObject:c->flecha];
    }
    return v;
}

/* ---------- lo que hace quien rellena ---------- */

- (void)terminar { if ([self elDelFoco]) [_lienzo.window makeFirstResponder:_lienzo]; }

- (void)pulsado:(KVBotonCampo *)b {
    KVCampo *c = b->campo;
    BOOL si = c->c->tipo == KV_CAMPO_RADIO || ![self marcado:c];
    [self pon:si ? @(c->c->valor ?: "") ?: @"" : nil en:c deshacer:YES];
    [self refrescar:c];
    if (b.window.firstResponder != b) [b.window makeFirstResponder:b];
}

- (void)elegido:(KVMenuCampo *)m {
    KVCampo *c = m->campo;
    NSString *s = m.titleOfSelectedItem;
    if (s) [self pon:s en:c deshacer:YES];
    [c->vista.window makeFirstResponder:c->vista];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)t { KVCampo *c = ((KVTablaCampo *)t)->campo; return c ? c->c->n_opciones : 0; }

- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)col row:(NSInteger)i {
    (void)col;
    KVCampo *c = ((KVTablaCampo *)t)->campo;
    NSTextField *x = [t makeViewWithIdentifier:@"opcion" owner:nil];
    if (!x) {
        x = [NSTextField labelWithString:@""];
        x.identifier = @"opcion";
        x.font = letra(c->c);
        x.lineBreakMode = NSLineBreakByTruncatingTail;
    }
    x.textColor = tinta(self.tema);
    x.stringValue = @(c->c->opciones[i]) ?: @"";
    return x;
}

- (NSTableRowView *)tableView:(NSTableView *)t rowViewForRow:(NSInteger)i { (void)t; (void)i; return [KVFilaCampo new]; }

- (void)tableViewSelectionDidChange:(NSNotification *)n {
    KVTablaCampo *t = n.object;
    KVCampo *c = t->campo;
    if (_poniendo || !c || t.selectedRow < 0 || t.selectedRow >= c->c->n_opciones) return;
    [self pon:@(c->c->opciones[t.selectedRow]) en:c deshacer:YES];
}

static NSUInteger letras(NSString *s) { return [s lengthOfBytesUsingEncoding:NSUTF32LittleEndianStringEncoding] / 4; }

- (void)controlTextDidChange:(NSNotification *)n {
    KVTextoCampo *t = n.object;
    KVCampo *c = t->campo;
    NSTextView *e = (NSTextView *)t.currentEditor;
    if (!c || !e || e.hasMarkedText) return;
    NSString *s = [e.string copy];
    if (c->c->largo > 0 && letras(s) > (NSUInteger)c->c->largo) {
        NSRange donde = e.selectedRange;
        while (s.length && letras(s) > (NSUInteger)c->c->largo) s = [s substringToIndex:[s rangeOfComposedCharacterSequenceAtIndex:s.length - 1].location];
        e.string = s;
        e.selectedRange = NSMakeRange(MIN(donde.location, s.length), 0);
        NSBeep();
    }
    if ([self pon:s en:c deshacer:!c->apuntado]) c->apuntado = YES;
}

- (void)controlTextDidEndEditing:(NSNotification *)n {
    KVTextoCampo *t = n.object;
    if (!t->campo) return;
    t->campo->apuntado = NO;
    [self refrescar:t->campo];
}

- (BOOL)control:(NSControl *)t textView:(NSTextView *)e doCommandBySelector:(SEL)a {
    KVCampo *c = ((KVTextoCampo *)t)->campo;
    if (!c) return NO;
    if (a == @selector(insertTab:) || a == @selector(insertBacktab:)) { [self tabular:a == @selector(insertTab:) ? 1 : -1 desde:c]; return YES; }
    if (a == @selector(cancelOperation:)) { [self terminar]; return YES; }
    if (a == @selector(insertNewline:)) {
        if (c->c->marcas & KV_CAMPO_VARIAS_LINEAS) [e insertNewlineIgnoringFieldEditor:nil];
        else [self tabular:1 desde:c];
        return YES;
    }
    return NO;
}

/* ---------- tabulador ---------- */

- (void)conFoco:(KVCampo *)c { (void)c; _turnoTab++; }

- (void)enfocar:(KVCampo *)c {
    [self crear:c];
    [_lienzo.visor mostrarPagina:c->pagina caja:c->c->caja tapa:NSZeroRect];
    NSView *v = [c->vista isKindOfClass:NSScrollView.class] ? ((NSScrollView *)c->vista).documentView : c->vista;
    [v.window makeFirstResponder:v];
}

- (KVCampo *)elDelFoco {
    for (KVHojaCampos *h in _hojas.objectEnumerator)
        for (KVCampo *c in h->campos) if ([self conElFoco:c->vista]) return c;
    return nil;
}

- (void)tabular:(int)n { [self tabular:n desde:[self elDelFoco]]; }

- (void)tabular:(int)n desde:(KVCampo *)c {
    int p = c ? c->pagina : _lienzo.visor.pagina;
    NSArray<KVCampo *> *v = _hojas[@(p)] ? _hojas[@(p)]->campos : @[];
    NSInteger i = c ? (NSInteger)[v indexOfObjectIdenticalTo:c] + n : n > 0 ? 0 : (NSInteger)v.count - 1;
    if (i >= 0 && i < (NSInteger)v.count) { [self enfocar:v[(NSUInteger)i]]; return; }
    [self buscarPagina:p sentido:n];
}

/* La página siguiente que tenga algo que rellenar, dando la vuelta. En segundo plano y sin pasarse en documentos enormes. */
- (void)buscarPagina:(int)p sentido:(int)n {
    enum { TOPE = 3000 };
    KVFichero *f = _lienzo.visor.fichero;
    NSUInteger t = ++_turnoTab;
    int total = f.paginas;
    __weak KVFormulario *yo = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        int hay = -1;
        if (f.rellenable)
            for (int i = 1; i <= total && i <= TOPE && hay < 0; i++) {
                int q = ((p + n * i) % total + total) % total;
                kv_campo *v = NULL;
                int k = kv_doc_campos(f.doc, q, &v);
                for (int j = 0; j < k && hay < 0; j++) if (rellenable(&v[j])) hay = q;
                kv_campos_liberar(v, k);
            }
        dispatch_async(dispatch_get_main_queue(), ^{ [yo pagina:hay sentido:n turno:t]; });
    });
}

- (void)pagina:(int)p sentido:(int)n turno:(NSUInteger)t {
    if (t != _turnoTab) return; /* entre tanto se ha hecho otra cosa */
    if (p < 0) { NSBeep(); return; }
    __weak KVFormulario *yo = self;
    [_lienzo datos:p listos:^(KVDatos *d) {
        KVFormulario *y = yo;
        if (!y || t != y->_turnoTab || !d.nCampos) return;
        for (int k = 0; k < d.nCampos; k++) {
            const kv_campo *c = &d.campos[n > 0 ? k : d.nCampos - 1 - k];
            if (!rellenable(c)) continue;
            [y->_lienzo.visor mostrarPagina:p caja:c->caja tapa:NSZeroRect]; /* crea sus controles */
            [y colocar];
            for (KVCampo *x in y->_hojas[@(p)]->campos) if (x->c->id == c->id) [y enfocar:x];
            return;
        }
    }];
}

@end
