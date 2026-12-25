/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVEstilo.h"

NSColor *KVTono(KVTonos t) {
    static const uint32_t v[][2] = {
        {0x4a4fa3, 0xc0c2ff}, {0xffffff, 0x1b1f72}, {0xe1e0ff, 0x33378a}, {0x1c1d4f, 0xe1e0ff}, {0xfbf8ff, 0x131318}, {0xf0edf7, 0x1f1f25},
        {0xe4e1ec, 0x2e2d35}, {0x1b1b21, 0xe5e1e9}, {0x5c5b66, 0xb0adb9}, {0xc8c5d0, 0x47464f}, {0xba1a1a, 0xffb4ab}};
    static NSColor *c[TonoNinguno];
    if (t >= TonoNinguno) return NSColor.clearColor;
    if (c[t]) return c[t];
    return c[t] = [NSColor colorWithName:nil dynamicProvider:^NSColor *(NSAppearance *a) {
        BOOL oscuro = [[a bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqual:NSAppearanceNameDarkAqua];
        NSColor *x = KVColor(v[t][oscuro]);
        if (!NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast) return x;
        return t == TonoTexto || t == TonoTextoSuave || t == TonoContorno ? NSColor.labelColor : t == TonoSuperficie ? NSColor.windowBackgroundColor : x;
    }];
}

NSImage *KVSimbolo(NSString *n, NSString *texto, CGFloat cuerpo) {
    return [[NSImage imageWithSystemSymbolName:n accessibilityDescription:texto]
        imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:cuerpo weight:NSFontWeightRegular]];
}

NSTextField *KVRotulo(NSString *s, CGFloat cuerpo, KVTonos t, BOOL medio) {
    NSTextField *l = [NSTextField labelWithString:s ?: @""];
    l.font = [NSFont systemFontOfSize:cuerpo weight:medio ? NSFontWeightMedium : NSFontWeightRegular];
    l.textColor = KVTono(t);
    return l;
}

NSString *KVEncoger(NSString *s, NSFont *f, CGFloat ancho, int lineas) {
    NSDictionary *a = @{NSFontAttributeName: f};
    double alto = ceil(f.ascender - f.descender + f.leading) * lineas + 2;
    BOOL (^cabe)(NSString *) = ^BOOL(NSString *x) {
        return [x boundingRectWithSize:NSMakeSize(ancho, 1e4) options:NSStringDrawingUsesLineFragmentOrigin attributes:a].size.height <= alto;
    };
    if (ancho < 20 || cabe(s)) return s;
    NSUInteger bien = 1, mal = s.length;
    NSString *(^corto)(NSUInteger) = ^NSString *(NSUInteger n) { /* n letras, sin partir ninguna compuesta */
        NSUInteger i = [s rangeOfComposedCharacterSequenceAtIndex:MIN(n - n / 2, s.length - 1)].location;
        NSUInteger j = NSMaxRange([s rangeOfComposedCharacterSequenceAtIndex:s.length - 1 - MIN(n / 2, s.length - 1)]);
        return [NSString stringWithFormat:@"%@…%@", [s substringToIndex:i], [s substringFromIndex:j]];
    };
    while (mal - bien > 1) {
        NSUInteger m = (bien + mal) / 2;
        if (cabe(corto(m))) bien = m;
        else mal = m;
    }
    return corto(bien);
}

void KVAnunciar(NSString *s) {
    if (NSWorkspace.sharedWorkspace.voiceOverEnabled)
        NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification,
            @{NSAccessibilityAnnouncementKey: s, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityHigh)});
}

/* ---------- botón ---------- */

@implementation KVBoton { BOOL _encima; }

+ (instancetype)titulo:(NSString *)t simbolo:(NSString *)s al:(void (^)(void))al {
    KVBoton *b = [[self alloc] initWithFrame:NSZeroRect];
    b.bordered = NO;
    b.title = t ?: @"";
    if (s && t.length) { /* un hueco entre el icono y el texto */
        b.title = [@"\u2002" stringByAppendingString:t];
    }
    if (s) {
        b.image = KVSimbolo(s, t, 15); /* con icono, su nombre es el que lee VoiceOver */
        b.imagePosition = NSImageLeading;
        b.imageHugsTitle = YES;
    }
    b.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
    b->_fondo = TonoNinguno;
    b->_radio = 14;
    b->_alto = 28;
    b->_lados = 12;
    b.al = al;
    b.target = b;
    b.action = @selector(pulsado:);
    b.tinta = TonoAcento;
    b.translatesAutoresizingMaskIntoConstraints = NO;
    [b setContentHuggingPriority:NSLayoutPriorityDefaultHigh forOrientation:NSLayoutConstraintOrientationHorizontal];
    return b;
}

+ (instancetype)icono:(NSString *)s texto:(NSString *)t al:(void (^)(void))al {
    KVBoton *b = [self titulo:@"" simbolo:s al:al];
    b.imagePosition = NSImageOnly;
    b.image = KVSimbolo(s, t, 15);
    b.toolTip = t;
    b.accessibilityLabel = t;
    b.alto = 32;
    b.radio = 16;
    b.lados = 0;
    b.tinta = TonoTexto;
    return b;
}

- (void)pulsado:(id)s { if (_al) _al(); }
- (void)setTinta:(KVTonos)t { _tinta = t; self.contentTintColor = KVTono(t); self.needsDisplay = YES; }
- (void)setFondo:(KVTonos)t { _fondo = t; self.needsDisplay = YES; }
- (void)setAlto:(CGFloat)a { _alto = a; [self invalidateIntrinsicContentSize]; }
- (void)setLados:(CGFloat)a { _lados = a; [self invalidateIntrinsicContentSize]; }
- (NSSize)intrinsicContentSize {
    NSSize t = super.intrinsicContentSize;
    return NSMakeSize(self.imagePosition == NSImageOnly ? _alto : ceil(t.width) + 2 * _lados, _alto);
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *t in self.trackingAreas) if (t.owner == self) [self removeTrackingArea:t];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp | NSTrackingInVisibleRect owner:self userInfo:nil]];
}
- (void)mouseEntered:(NSEvent *)e { _encima = YES; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { _encima = NO; self.needsDisplay = YES; }
- (void)drawRect:(NSRect)r {
    double radio = fmin(_radio, self.bounds.size.height / 2);
    NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:radio yRadius:radio];
    if (_fondo != TonoNinguno) { [KVTono(_fondo) setFill]; [p fill]; }
    double k = !self.enabled ? 0 : self.highlighted ? .18 : _encima ? .09 : 0;
    if (k > 0) { [[KVTono(TonoAcento) colorWithAlphaComponent:k] setFill]; [p fill]; }
    if (self.imagePosition != NSImageAbove) { [super drawRect:r]; return; }
    double h = super.intrinsicContentSize.height + 5; /* solo, lo pegaría arriba */
    [self.cell drawInteriorWithFrame:NSMakeRect(0, round((self.bounds.size.height - h) / 2), self.bounds.size.width, h) inView:self];
}
- (void)drawFocusRingMask { [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:_radio yRadius:_radio] fill]; }
- (NSRect)focusRingMaskBounds { return self.bounds; }
@end

/* ---------- selector ---------- */

@interface KVOpcion : KVBoton { @public BOOL puesta; } @end
@implementation KVOpcion
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityRadioButtonRole; }
- (id)accessibilityValue { return @(puesta); }
- (NSString *)accessibilitySubrole { return nil; }
@end

@implementation KVSelector { NSArray<KVOpcion *> *_v; void (^_al)(NSInteger); }

- (instancetype)initConTextos:(NSArray<NSString *> *)t simbolos:(NSArray<NSString *> *)s rotulo:(NSString *)rotulo al:(void (^)(NSInteger))al {
    if (!(self = [super initWithFrame:NSZeroRect])) return nil;
    _al = [al copy];
    NSMutableArray *v = [NSMutableArray new];
    __weak KVSelector *yo = self;
    for (NSUInteger i = 0; i < t.count; i++) {
        KVOpcion *o = [KVOpcion titulo:t[i] simbolo:nil al:^{ [yo tocada:(NSInteger)i]; }];
        o.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
        if (s) {
            o.image = KVSimbolo(s[i], nil, 15);
            o.imagePosition = NSImageAbove;
        }
        o.alto = s ? 46 : 28;
        o.lados = 6;
        o.toolTip = t[i];
        o.lineBreakMode = NSLineBreakByTruncatingTail;
        [o setContentCompressionResistancePriority:300 forOrientation:NSLayoutConstraintOrientationHorizontal];
        [v addObject:o];
    }
    _v = v;
    NSStackView *f = [NSStackView stackViewWithViews:v];
    f.distribution = NSStackViewDistributionFillEqually;
    f.spacing = 0;
    f.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:f];
    [NSLayoutConstraint activateConstraints:@[
        [f.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:3], [f.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-3],
        [f.topAnchor constraintEqualToAnchor:self.topAnchor constant:3], [f.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-3]]];
    self.translatesAutoresizingMaskIntoConstraints = NO;
    self.accessibilityElement = YES;
    self.accessibilityRole = NSAccessibilityRadioGroupRole;
    self.accessibilityLabel = rotulo;
    self.elegida = -1;
    return self;
}

- (void)tocada:(NSInteger)i {
    if (i == _elegida) return;
    self.elegida = i;
    _al(i);
}

- (void)setElegida:(NSInteger)n {
    _elegida = n;
    for (NSUInteger i = 0; i < _v.count; i++) {
        KVOpcion *o = _v[i];
        o->puesta = (NSInteger)i == n;
        o.fondo = o->puesta ? TonoAcentoSuave : TonoNinguno;
        o.tinta = o->puesta ? TonoSobreAcentoSuave : TonoTexto;
    }
}

/* Con las flechas, a la de al lado. */
- (void)keyDown:(NSEvent *)e {
    unichar c = KVTecla(e);
    NSInteger i = _elegida + (c == NSRightArrowFunctionKey) - (c == NSLeftArrowFunctionKey);
    if (i == _elegida || i < 0 || i >= (NSInteger)_v.count) { [super keyDown:e]; return; }
    [self tocada:i];
    if ([self.window.firstResponder isKindOfClass:KVOpcion.class]) [self.window makeFirstResponder:_v[(NSUInteger)i]];
}

- (void)drawRect:(NSRect)r {
    [KVTono(TonoSuperficieMasAlta) setFill];
    double radio = fmin(self.bounds.size.height / 2, 17);
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:radio yRadius:radio] fill];
}
@end

/* ---------- dibujo ---------- */

@implementation KVDibujo
- (BOOL)isFlipped { return YES; }
- (BOOL)isAccessibilityElement { return NO; }
- (void)drawRect:(NSRect)r {
    CGContextRef c = NSGraphicsContext.currentContext.CGContext;
    double k = self.bounds.size.width / 640; /* docs/icono.svg: la hoja va de 316 a 708 y de 236 a 788 */
    CGContextScaleCTM(c, k, k);
    CGContextTranslateCTM(c, -192, -192);
    CGMutablePathRef p = CGPathCreateMutable();
    CGPathMoveToPoint(p, NULL, 356, 236);
    CGPathAddLineToPoint(p, NULL, 556, 236);
    CGPathAddArcToPoint(p, NULL, 556, 388, 708, 388, 64);
    CGPathAddLineToPoint(p, NULL, 708, 388);
    CGPathAddArcToPoint(p, NULL, 708, 788, 316, 788, 40);
    CGPathAddArcToPoint(p, NULL, 316, 788, 316, 236, 40);
    CGPathAddArcToPoint(p, NULL, 316, 236, 556, 236, 40);
    CGPathCloseSubpath(p);
    CGPathMoveToPoint(p, NULL, 512 - 76 * cos(.986), 520 + 76 * sin(.986));
    CGPathAddArc(p, NULL, 512, 520, 76, M_PI - .986, .986, false);
    CGPathAddArcToPoint(p, NULL, 584, 709, 512, 709, 14);
    CGPathAddArcToPoint(p, NULL, 440, 709, 470, 583, 14);
    CGPathCloseSubpath(p);
    CGContextAddPath(c, p);
    CGPathRelease(p);
    [KVTono(TonoContorno) setFill];
    CGContextEOFillPath(c);
    CGContextMoveToPoint(c, 580, 236);
    CGContextAddLineToPoint(c, 708, 364);
    CGContextAddLineToPoint(c, 620, 364);
    CGContextAddArcToPoint(c, 580, 364, 580, 236, 40);
    CGContextClosePath(c);
    CGContextFillPath(c);
}
@end
