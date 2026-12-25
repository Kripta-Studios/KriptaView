/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVAjustes.h"
#import "KVEstilo.h"

enum { OTRO = 4 };

/* Texto sobre el fondo elegido, con la tinta que le toca. */
@interface KVMuestra : NSView @property (nonatomic) kv_tema tema; @end
@implementation KVMuestra
- (void)setTema:(kv_tema)t { _tema = t; self.needsDisplay = YES; }
- (NSSize)intrinsicContentSize { return NSMakeSize(NSViewNoIntrinsicMetric, 48); }
- (void)drawRect:(NSRect)r {
    NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, .5, .5) xRadius:10 yRadius:10];
    [KVColor(kv_tema_color(_tema, 0xFFFFFF)) setFill];
    [KVTono(TonoContorno) setStroke];
    [p fill];
    [p stroke];
    NSMutableParagraphStyle *c = [NSMutableParagraphStyle new];
    c.alignment = NSTextAlignmentCenter;
    NSDictionary *a = @{NSFontAttributeName: [NSFont systemFontOfSize:14], NSForegroundColorAttributeName: KVColor(kv_tema_color(_tema, 0)), NSParagraphStyleAttributeName: c};
    [L(@"Texto sobre este fondo") drawInRect:NSMakeRect(4, (self.bounds.size.height - 18) / 2, self.bounds.size.width - 8, 18) withAttributes:a];
}
- (BOOL)isAccessibilityElement { return NO; }
@end

@implementation KVAjustes {
    __weak KVVentana *_v;
    KVSelector *_color, *_disposicion;
    NSStackView *_propio;
    KVMuestra *_muestra;
    NSColorWell *_pozo;
    NSSlider *_barras[3];
    NSSwitch *_portada;
}

- (instancetype)initConVentana:(KVVentana *)v {
    if ((self = [super initWithNibName:nil bundle:nil])) _v = v;
    return self;
}

- (NSStackView *)fila:(NSString *)t con:(NSView *)c {
    NSTextField *l = KVRotulo(t, 13, TonoTexto, NO);
    l.lineBreakMode = NSLineBreakByTruncatingTail;
    [l setContentHuggingPriority:100 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [l setContentCompressionResistancePriority:400 forOrientation:NSLayoutConstraintOrientationHorizontal];
    c.accessibilityLabel = t;
    NSStackView *f = [NSStackView stackViewWithViews:@[l, c]];
    [f.heightAnchor constraintGreaterThanOrEqualToConstant:28].active = YES;
    return f;
}

- (NSSwitch *)interruptor:(BOOL)si accion:(SEL)a {
    NSSwitch *s = [NSSwitch new];
    s.state = si;
    s.target = self;
    s.action = a;
    return s;
}

- (void)loadView {
    KVVisor *visor = _v.visor;
    __weak KVAjustes *yo = self;
    _color = [[KVSelector alloc] initConTextos:@[L(@"Original"), L(@"Sepia"), L(@"Gris"), L(@"Invertir"), L(@"Otro")] simbolos:nil
        rotulo:L(@"Colores de la página") al:^(NSInteger i) { [yo color:i]; }];

    _muestra = [KVMuestra new];
    _pozo = [NSColorWell new];
    _pozo.target = self;
    _pozo.action = @selector(delPozo:);
    _pozo.toolTip = _pozo.accessibilityLabel = L(@"Elegir con el panel de color");
    [_pozo.widthAnchor constraintEqualToConstant:44].active = YES;
    [_pozo.heightAnchor constraintEqualToConstant:28].active = YES;
    NSStackView *m = [NSStackView stackViewWithViews:@[_muestra, _pozo]];
    _propio = [NSStackView stackViewWithViews:@[m]];
    _propio.orientation = NSUserInterfaceLayoutOrientationVertical;
    _propio.spacing = 4;
    [m.widthAnchor constraintEqualToAnchor:_propio.widthAnchor].active = YES;
    NSArray *nombres = @[L(@"Tono"), L(@"Saturación"), L(@"Brillo")];
    for (int i = 0; i < 3; i++) {
        NSSlider *s = _barras[i] = [NSSlider sliderWithValue:0 minValue:0 maxValue:i ? 100 : 360 target:self action:@selector(deslizado:)];
        [s.widthAnchor constraintEqualToConstant:200].active = YES;
        NSStackView *f = [self fila:nombres[(NSUInteger)i] con:s];
        [_propio addArrangedSubview:f];
        [f.widthAnchor constraintEqualToAnchor:_propio.widthAnchor].active = YES;
    }

    KVSelector *aspecto = [[KVSelector alloc] initConTextos:@[L(@"Sistema"), L(@"Claro"), L(@"Oscuro")] simbolos:nil rotulo:L(@"Aspecto") al:^(NSInteger i) {
        NSMenuItem *x = [NSMenuItem new];
        x.tag = i;
        [NSApp sendAction:@selector(ponerAspecto:) to:NSApp.delegate from:x];
    }];
    aspecto.elegida = [NSUserDefaults.standardUserDefaults integerForKey:@"aspecto"];
    _disposicion = [[KVSelector alloc] initConTextos:@[L(@"Continua"), L(@"Por páginas"), L(@"Doble")] simbolos:@[@"scroll", @"doc", @"book"]
        rotulo:L(@"Disposición") al:^(NSInteger i) { [yo disponer:i]; }];

    KVBoton *(^boton)(NSString *, NSString *, SEL) = ^(NSString *t, NSString *s, SEL a) {
        KVBoton *b = [KVBoton titulo:t simbolo:s al:^{ KVAjustes *y = yo; if (y) [NSApp sendAction:a to:y->_v from:y]; }];
        b.tinta = TonoTexto;
        b.fondo = TonoSuperficieMasAlta;
        b.alto = 30;
        return b;
    };
    NSStackView *ajustar = [NSStackView stackViewWithViews:@[boton(L(@"Ajustar al ancho"), nil, @selector(ajustarAncho:)), boton(L(@"Ajustar a la página"), nil, @selector(ajustarPagina:))]];
    ajustar.distribution = NSStackViewDistributionFillEqually;
    KVBoton *girar = boton(L(@"Girar las páginas"), @"rotate.right", @selector(girarDerecha:));

    NSArray *v = @[KVRotulo(L(@"Colores de la página"), 12, TonoTextoSuave, YES), _color, _propio, KVRotulo(L(@"Aspecto"), 12, TonoTextoSuave, YES), aspecto,
                   KVRotulo(L(@"Disposición"), 12, TonoTextoSuave, YES), _disposicion,
                   [self fila:L(@"Doble con la ventana ancha") con:[self interruptor:visor.dobleAncha accion:@selector(doble:)]],
                   [self fila:L(@"Primera página sola") con:_portada = [self interruptor:visor.portada accion:@selector(sola:)]], girar, ajustar];
    NSStackView *p = [NSStackView stackViewWithViews:v];
    p.orientation = NSUserInterfaceLayoutOrientationVertical;
    p.alignment = NSLayoutAttributeLeading;
    p.edgeInsets = NSEdgeInsetsMake(18, 18, 18, 18);
    p.spacing = 6;
    [p setCustomSpacing:16 afterView:_propio];
    [p setCustomSpacing:16 afterView:aspecto];
    [p setCustomSpacing:12 afterView:_disposicion];
    [p setCustomSpacing:10 afterView:v[8]];
    for (NSView *x in v) if (![x isKindOfClass:NSTextField.class]) [x.widthAnchor constraintEqualToConstant:324].active = YES;
    self.view = p;
    _color.elegida = visor.tema >= KV_FONDO_PROPIO ? OTRO : (NSInteger)visor.tema;
    [self leerColor];
    [self alDia];
}

- (void)alDia {
    KVVisor *v = _v.visor;
    _disposicion.elegida = v.columnas == 2 ? 2 : v.modo == KV_PAGINA;
    _portada.state = v.portada;
    _propio.hidden = _color.elegida != OTRO;
    [(NSStackView *)self.view setCustomSpacing:_propio.hidden ? 16 : 8 afterView:_color];
    _muestra.tema = kv_tema_fondo_propio(self.rgb);
    _pozo.color = KVColor(self.rgb);
    self.preferredContentSize = self.view.fittingSize;
}

/* ---------- colores ---------- */

- (void)leerColor {
    NSNumber *n = [NSUserDefaults.standardUserDefaults objectForKey:@"fondo"];
    kv_tema t = _v.visor.tema;
    [self barrasDe:KVColor(t >= KV_FONDO_PROPIO ? kv_tema_color(t, 0xFFFFFF) : n ? n.unsignedIntValue : 0xC7EDCC)];
}

- (void)barrasDe:(NSColor *)c {
    CGFloat h, s, b;
    [c getHue:&h saturation:&s brightness:&b alpha:NULL];
    _barras[0].doubleValue = h * 360;
    _barras[1].doubleValue = s * 100;
    _barras[2].doubleValue = b * 100;
}

- (uint32_t)rgb {
    NSColor *c = [NSColor colorWithColorSpace:NSColorSpace.sRGBColorSpace hue:_barras[0].doubleValue / 360 saturation:_barras[1].doubleValue / 100
                                   brightness:_barras[2].doubleValue / 100 alpha:1];
    return (uint32_t)lround(c.redComponent * 255) << 16 | (uint32_t)lround(c.greenComponent * 255) << 8 | (uint32_t)lround(c.blueComponent * 255);
}

- (void)color:(NSInteger)i {
    if (i == OTRO) [self poner];
    else [_v tema:(kv_tema)i];
    [self alDia];
}

- (void)poner {
    uint32_t c = self.rgb;
    if (!KVEnPrueba()) [NSUserDefaults.standardUserDefaults setInteger:c forKey:@"fondo"];
    [_v tema:kv_tema_fondo_propio(c)];
}

/* La muestra va a la vez; las páginas se vuelven a dibujar al soltar. */
- (void)deslizado:(NSSlider *)s {
    [self alDia];
    if (NSApp.currentEvent.type != NSEventTypeLeftMouseDragged && NSApp.currentEvent.type != NSEventTypeLeftMouseDown) [self poner];
}

- (void)delPozo:(NSColorWell *)p {
    NSColor *c = [p.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!c) return;
    [self barrasDe:c];
    [self poner];
    _muestra.tema = kv_tema_fondo_propio(self.rgb);
}

/* ---------- disposición ---------- */

- (void)disponer:(NSInteger)i {
    KVVisor *v = _v.visor;
    if (i == 2) [_v disponer:v.modo columnas:2 portada:v.portada];
    else [_v disponer:i == 1 ? KV_PAGINA : KV_CONTINUO columnas:1 portada:v.portada];
    [self alDia];
}
- (void)doble:(NSSwitch *)s { [_v dobleAncha:s.state == NSControlStateValueOn]; }
- (void)sola:(NSSwitch *)s { KVVisor *v = _v.visor; [_v disponer:v.modo columnas:v.columnas portada:s.state == NSControlStateValueOn]; }

@end
