/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVIndicador.h"
#import "KVVentana.h"

@implementation KVIndicador {
    NSView *_fondo;
    NSStackView *_fila;
    NSTextField *_pagina, *_zoom, *_pide, *_campo, *_total;
    NSUInteger _turno;
    BOOL _escribiendo, _encima;
    NSString *_num;
    int _n;
}

- (instancetype)init {
    if (!(self = [super initWithFrame:NSZeroRect])) return nil;
    self.translatesAutoresizingMaskIntoConstraints = NO;
    NSFont *f = [NSFont monospacedDigitSystemFontOfSize:12.5 weight:NSFontWeightMedium];
    _pagina = [NSTextField labelWithString:@""];
    _zoom = [NSTextField labelWithString:@""];
    _pide = [NSTextField labelWithString:L(@"Ir a la página")];
    _total = [NSTextField labelWithString:@""];
    for (NSTextField *t in @[_pagina, _zoom, _pide, _total]) t.font = f;
    _zoom.textColor = _total.textColor = NSColor.secondaryLabelColor;
    _fila = [NSStackView stackViewWithViews:@[_pide, _pagina, _total, _zoom]];
    _fila.edgeInsets = NSEdgeInsetsMake(0, 14, 0, 14);
    _fila.spacing = 7;
    [_fila.heightAnchor constraintEqualToConstant:30].active = YES;
    _pide.hidden = YES;
    _fondo = KVCristal(_fila, 15);
    [self addSubview:_fondo];
    [NSLayoutConstraint activateConstraints:@[
        [_fondo.leadingAnchor constraintEqualToAnchor:self.leadingAnchor], [_fondo.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [_fondo.topAnchor constraintEqualToAnchor:self.topAnchor], [_fondo.bottomAnchor constraintEqualToAnchor:self.bottomAnchor]]];
    self.alphaValue = 0; /* y no oculto: volver a colocarlo costaría un fotograma */
    self.toolTip = L(@"Ir a la página");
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
    BOOL quieto = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = quieto ? 0 : si ? 0.12 : 0.35;
        self.animator.alphaValue = si;
    } completionHandler:^{ [self.window invalidateCursorRectsForView:self]; }];
}

- (void)pagina:(NSString *)p de:(int)n zoom:(double)z enseñar:(BOOL)si {
    _num = p;
    _n = n;
    if (_escribiendo) return;
    _pagina.stringValue = p;
    _total.stringValue = [NSString stringWithFormat:@"/ %d", n];
    _zoom.stringValue = [NSString stringWithFormat:@"%.0f %%", z * 100];
    if (!si) return;
    if (self.alphaValue < 1) [self ver:YES];
    [self irseEn:1.3];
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
    _campo.hidden = _pide.hidden = NO;
    _pagina.hidden = _zoom.hidden = YES;
    [self ver:YES];
    [self layoutSubtreeIfNeeded]; /* la fila saca de la ventana lo que está oculto */
    [self.window makeFirstResponder:_campo]; /* deja el texto seleccionado */
}

- (void)acabar:(NSString *)s {
    if (!_escribiendo) return;
    _escribiendo = NO;
    _campo.hidden = _pide.hidden = YES;
    _pagina.hidden = _zoom.hidden = NO;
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

- (void)mouseEntered:(NSEvent *)e { (void)e; _encima = YES; }
- (void)mouseExited:(NSEvent *)e { (void)e; _encima = NO; if (self.alphaValue > 0) [self irseEn:0.6]; }
- (void)mouseDown:(NSEvent *)e { (void)e; [self escribir]; }
- (void)resetCursorRects { if (!_escribiendo && self.alphaValue > 0.2) [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor]; }
- (NSView *)hitTest:(NSPoint)p {
    if (self.alphaValue < 0.2) return nil;
    NSView *v = [super hitTest:p];
    return v && !_escribiendo ? self : v;
}

- (BOOL)isAccessibilityElement { return !_escribiendo; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString *)accessibilityLabel { return [NSString stringWithFormat:L(@"Página %@ de %d, zoom %@"), _num, _n, _zoom.stringValue]; }
- (BOOL)accessibilityPerformPress { [self escribir]; return YES; }

@end
