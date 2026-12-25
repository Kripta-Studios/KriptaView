/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVIndicador.h"
#import "KVEstilo.h"
#import "KVOrdenes.h"
#import "KVVentana.h"

@implementation KVIndicador {
    NSView *_fondo;
    NSStackView *_fila;
    KVBoton *_pagina, *_zoom;
    NSArray<NSView *> *_mandos; /* todo menos lo de escribir */
    NSTextField *_pide, *_campo, *_total;
    NSUInteger _turno;
    BOOL _escribiendo, _encima, _seVe;
    NSString *_num;
    int _n;
}

- (instancetype)init {
    if (!(self = [super initWithFrame:NSZeroRect])) return nil;
    self.translatesAutoresizingMaskIntoConstraints = NO;
    __weak KVIndicador *yo = self;
    KVBoton *(^icono)(NSString *, NSString *, SEL) = ^(NSString *s, NSString *t, SEL a) {
        return [KVBoton icono:s texto:t al:^{ [yo tryToPerform:a with:yo]; }];
    };
    NSFont *f = [NSFont monospacedDigitSystemFontOfSize:12.5 weight:NSFontWeightMedium];
    KVBoton *(^texto)(NSString *, void (^)(void)) = ^(NSString *t, void (^al)(void)) {
        KVBoton *b = [KVBoton titulo:t simbolo:nil al:al];
        b.font = f;
        b.tinta = TonoTexto;
        b.alto = 32;
        b.radio = 16;
        b.lados = 8;
        return b;
    };
    _pagina = texto(@"1 / 1", ^{ [yo escribir]; });
    _pagina.toolTip = L(@"Ir a la página");
    _zoom = texto(@"100 %", ^{ [yo menuZoom]; });
    [_zoom.widthAnchor constraintGreaterThanOrEqualToConstant:58].active = YES; /* que los botones no bailen al ampliar */
    _zoom.toolTip = L(@"Zoom");
    _mandos = @[icono(@"square.grid.2x2", L(@"Páginas, índice y marcadores"), @selector(panel:)), _pagina,
                icono(@"minus", L(@"Alejar"), @selector(zoomMenos:)), _zoom, icono(@"plus", L(@"Acercar"), @selector(zoomMas:)),
                icono(@"slider.horizontal.3", L(@"Ajustes de lectura"), @selector(ajustes:))];
    _pide = KVRotulo(L(@"Ir a la página"), 12.5, TonoTexto, YES);
    _total = KVRotulo(@"", 12.5, TonoTextoSuave, YES);
    _total.font = f;
    _fila = [NSStackView stackViewWithViews:_mandos];
    [_fila insertArrangedSubview:_pide atIndex:0];
    [_fila addArrangedSubview:_total];
    _fila.edgeInsets = NSEdgeInsetsMake(0, 6, 0, 6);
    _fila.spacing = 2;
    [_fila.heightAnchor constraintEqualToConstant:44].active = YES;
    _pide.hidden = _total.hidden = YES;
    _fondo = KVCristal(_fila, 22);
    [self addSubview:_fondo];
    [NSLayoutConstraint activateConstraints:@[
        [_fondo.leadingAnchor constraintEqualToAnchor:self.leadingAnchor], [_fondo.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [_fondo.topAnchor constraintEqualToAnchor:self.topAnchor], [_fondo.bottomAnchor constraintEqualToAnchor:self.bottomAnchor]]];
    self.alphaValue = 0; /* y no oculto: volver a colocarlo costaría un fotograma */
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil]];
    return self;
}

- (NSTextField *)campo { /* solo si se llega a escribir */
    if (_campo) return _campo;
    _campo = [NSTextField textFieldWithString:@""];
    _campo.font = _pagina.font;
    _campo.alignment = NSTextAlignmentCenter;
    _campo.bezelStyle = NSTextFieldRoundedBezel;
    _campo.focusRingType = NSFocusRingTypeNone;
    _campo.delegate = self;
    _campo.accessibilityLabel = L(@"Número o etiqueta de página");
    [_campo.widthAnchor constraintEqualToConstant:64].active = YES;
    [_fila insertArrangedSubview:_campo atIndex:1];
    return _campo;
}

- (void)ver:(BOOL)si {
    _seVe = si;
    BOOL quieto = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = quieto ? 0 : si ? 0.12 : 0.35;
        self.animator.alphaValue = si;
    }];
}

- (void)pagina:(NSString *)p de:(int)n zoom:(double)z enseñar:(BOOL)si {
    _num = p;
    _n = n;
    if (_escribiendo) return;
    NSString *a = [NSString stringWithFormat:@"%@ / %d", p, n], *b = [NSString stringWithFormat:@"%.0f %%", z * 100];
    if (![a isEqual:_pagina.title]) {
        _pagina.title = a;
        _pagina.accessibilityLabel = [NSString stringWithFormat:L(@"Página %@ de %d"), p, n];
    }
    if (![b isEqual:_zoom.title]) {
        _zoom.title = b;
        _zoom.accessibilityLabel = [NSString stringWithFormat:@"%@, %@", L(@"Zoom"), b];
    }
    if (!si) return;
    if (!_seVe) [self ver:YES];
    [self irseEn:1.3];
}

- (void)cerca:(BOOL)si {
    if (si && !_seVe) [self ver:YES];
    if (_seVe) [self irseEn:1.3];
}

- (void)irseEn:(double)s {
    NSUInteger t = ++_turno;
    __weak KVIndicador *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        KVIndicador *y = yo;
        if (y && y->_turno == t && !y->_escribiendo && !y->_encima) [y ver:NO];
    });
}

- (void)escribir {
    if (_escribiendo) return;
    _escribiendo = YES;
    _turno++;
    self.campo.stringValue = _num ?: @"";
    _total.stringValue = [NSString stringWithFormat:@"/ %d", _n];
    _campo.hidden = _pide.hidden = _total.hidden = NO;
    for (NSView *v in _mandos) v.hidden = YES;
    _fila.edgeInsets = NSEdgeInsetsMake(0, 16, 0, 16);
    _fila.spacing = 7;
    [self ver:YES];
    [self layoutSubtreeIfNeeded]; /* la fila saca de la ventana lo que está oculto */
    [self.window makeFirstResponder:_campo]; /* deja el texto seleccionado */
}

- (void)acabar:(NSString *)s {
    if (!_escribiendo) return;
    _escribiendo = NO;
    _campo.hidden = _pide.hidden = _total.hidden = YES;
    for (NSView *v in _mandos) v.hidden = NO;
    _fila.edgeInsets = NSEdgeInsetsMake(0, 6, 0, 6);
    _fila.spacing = 2;
    [self irseEn:s ? 1.0 : 0];
    if (_alElegir) _alElegir(s);
}

- (BOOL)control:(NSControl *)c textView:(NSTextView *)t doCommandBySelector:(SEL)a {
    (void)c;
    if (a == @selector(insertNewline:)) { [self acabar:[t.string copy]]; return YES; }
    if (a == @selector(cancelOperation:)) { [self acabar:nil]; return YES; }
    return NO;
}
- (void)controlTextDidEndEditing:(NSNotification *)n { (void)n; [self acabar:nil]; }

- (void)menuZoom {
    NSMenu *m = [NSMenu new];
    [m addItemWithTitle:L(@"Ajustar al ancho") action:@selector(ajustarAncho:) keyEquivalent:@""];
    [m addItemWithTitle:L(@"Ajustar a la página") action:@selector(ajustarPagina:) keyEquivalent:@""];
    [m addItem:NSMenuItem.separatorItem];
    for (NSNumber *z in @[@50, @75, @100, @125, @150, @200, @300, @400])
        [m addItemWithTitle:[NSString stringWithFormat:@"%@ %%", z] action:@selector(zoomDeMenu:) keyEquivalent:@""].tag = z.integerValue;
    for (NSMenuItem *i in m.itemArray) i.target = i.separatorItem ? nil : self.window.windowController;
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, -4) inView:_zoom];
}

- (void)mouseEntered:(NSEvent *)e { (void)e; _encima = YES; if (_seVe) [self ver:YES]; }
- (void)mouseExited:(NSEvent *)e { (void)e; _encima = NO; if (_seVe) [self irseEn:0.6]; }
- (void)mouseDown:(NSEvent *)e { (void)e; } /* entre los botones, no a la página de debajo */
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.arrowCursor]; }
- (NSView *)hitTest:(NSPoint)p { return _seVe ? [super hitTest:p] : nil; }

@end
