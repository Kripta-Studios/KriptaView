/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"
#import <objc/runtime.h>

/* ==================== Textos ==================== */

UIView *KVSinTeclado(UIResponder *r) {
    if (!r.isFirstResponder) return nil;
    static char marca;
    UIView *v = objc_getAssociatedObject(r, &marca); /* una para cada uno: puede haber varias ventanas */
    if (!v) objc_setAssociatedObject(r, &marca, v = [[UIView alloc] initWithFrame:CGRectZero], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return v;
}
NSString *L(NSString *k) { return [NSBundle.mainBundle localizedStringForKey:k value:nil table:nil]; }
/* generar_textos.py comprueba que los dos idiomas piden lo mismo */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
NSString *LF(NSString *k, ...) {
    va_list v;
    va_start(v, k);
    NSString *s = [[NSString alloc] initWithFormat:L(k) locale:NSLocale.currentLocale arguments:v];
    va_end(v);
    return s;
}
#pragma clang diagnostic pop
NSString *LN(NSString *k, int n) { return LF([k stringByAppendingString:n == 1 ? @".uno" : @".varios"], n); }
NSString *KVTamano(int64_t b) { return [NSByteCountFormatter stringFromByteCount:b countStyle:NSByteCountFormatterCountStyleFile]; }

/* ==================== Colores ==================== */

UIColor *KVDeRGB(uint32_t c, CGFloat a) {
    return [UIColor colorWithRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:a];
}

UIColor *KVPintura(KVColor c) {
    static const struct { uint32_t claro, oscuro; CGFloat alfa; } T[] = {
        [KVAcento] = {0x4a4fa3, 0xc0c2ff, 1}, [KVSobreAcento] = {0xffffff, 0x1b1f72, 1},
        [KVAcentoSuave] = {0xe1e0ff, 0x33378a, 1}, [KVSobreAcentoSuave] = {0x1c1d4f, 0xe1e0ff, 1},
        [KVPlano] = {0xfbf8ff, 0x131318, 1}, [KVPlanoAlto] = {0xf0edf7, 0x1f1f25, 1},
        [KVPlanoMasAlto] = {0xe4e1ec, 0x2e2d35, 1}, [KVTexto] = {0x1b1b21, 0xe5e1e9, 1},
        [KVTextoSuave] = {0x5c5b66, 0xb0adb9, 1}, [KVContorno] = {0xc8c5d0, 0x47464f, 1},
        [KVError] = {0xba1a1a, 0xffb4ab, 1}, [KVMesa] = {0xe3e2e8, 0x0e0e11, 1},
        [KVHallazgo] = {0xffc400, 0xffc400, 0.4}, [KVHallazgoActual] = {0xff7a00, 0xff7a00, 0.6},
        [KVTransparente] = {0, 0, 0},
    };
    static UIColor *hecho[KVTransparente + 1];
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        for (int i = 0; i <= KVTransparente; i++) {
            UIColor *a = KVDeRGB(T[i].claro, T[i].alfa), *b = KVDeRGB(T[i].oscuro, T[i].alfa);
            hecho[i] = [UIColor colorWithDynamicProvider:^(UITraitCollection *t) { return t.userInterfaceStyle == UIUserInterfaceStyleDark ? b : a; }];
        }
    });
    /* con más contraste, los textos suaves y los bordes finos se leen como los demás */
    if (UIAccessibilityDarkerSystemColorsEnabled() && (c == KVTextoSuave || c == KVContorno)) c = KVTexto;
    return hecho[c];
}

/* ==================== Letra e iconos ==================== */

static CGFloat medida(CGFloat p) {
#ifdef KV_GUION
    if (getenv("KV_LETRA")) return p * atof(getenv("KV_LETRA")); /* en el Mac no se puede pedir la letra enorme de Accesibilidad */
#endif
    return p;
}
UIFont *KVLetraDe(CGFloat p, BOOL medio) {
    return [UIFontMetrics.defaultMetrics scaledFontForFont:[UIFont systemFontOfSize:medida(p) weight:medio ? UIFontWeightMedium : UIFontWeightRegular]];
}
UIFont *KVLetraBarra(CGFloat p, BOOL fija) {
    UIContentSizeCategory c = UIApplication.sharedApplication.preferredContentSizeCategory, tope = UIContentSizeCategoryExtraExtraLarge;
    if (UIContentSizeCategoryCompareToCategory(c, tope) == NSOrderedDescending) c = tope;
    UIFont *f = fija ? [UIFont monospacedDigitSystemFontOfSize:medida(p) weight:UIFontWeightMedium] : [UIFont systemFontOfSize:medida(p) weight:UIFontWeightMedium];
    return [UIFontMetrics.defaultMetrics scaledFontForFont:f compatibleWithTraitCollection:[UITraitCollection traitCollectionWithPreferredContentSizeCategory:c]];
}
UIFont *KVLetraFija(CGFloat p, BOOL medio) {
    return [UIFontMetrics.defaultMetrics scaledFontForFont:[UIFont monospacedDigitSystemFontOfSize:medida(p) weight:medio ? UIFontWeightMedium : UIFontWeightRegular]];
}

typedef struct KVTrazoIcono { float grosor; bool parimpar; const float *datos; int n; } KVTrazoIcono;
typedef struct KVIcono { const char *nombre; const KVTrazoIcono *trazos; int n; } KVIcono;
#include "iconos.inc"

UIImage *KVIconoGrande(NSString *nombre, CGFloat lado) {
    static NSCache *c;
    static dispatch_once_t una;
    dispatch_once(&una, ^{ c = [NSCache new]; });
    NSString *k = [NSString stringWithFormat:@"%@ %g", nombre, lado];
    UIImage *ya = [c objectForKey:k];
    if (ya) return ya;
    const KVIcono *x = NULL;
    for (size_t i = 0; i < sizeof(kv_iconos) / sizeof(*kv_iconos); i++) if (!strcmp(kv_iconos[i].nombre, nombre.UTF8String)) x = &kv_iconos[i];
    if (!x) return nil;
    CGFloat caja = [nombre hasPrefix:@"icono_"] ? 108 : 24;
    UIImage *im = [[[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(lado, lado)] imageWithActions:^(UIGraphicsImageRendererContext *r) {
        CGContextRef g = r.CGContext;
        CGContextScaleCTM(g, lado / caja, lado / caja);
        [UIColor.blackColor set];
        for (int i = 0; i < x->n; i++) {
            const KVTrazoIcono *t = &x->trazos[i];
            for (int j = 0; j < t->n; ) {
                const float *d = t->datos + j;
                switch ((int)d[0]) {
                    case 'M': CGContextMoveToPoint(g, d[1], d[2]); j += 3; break;
                    case 'L': CGContextAddLineToPoint(g, d[1], d[2]); j += 3; break;
                    case 'C': CGContextAddCurveToPoint(g, d[1], d[2], d[3], d[4], d[5], d[6]); j += 7; break;
                    default: CGContextClosePath(g); j++; break;
                }
            }
            if (t->grosor > 0) {
                CGContextSetLineWidth(g, t->grosor);
                CGContextSetLineCap(g, kCGLineCapRound);
                CGContextSetLineJoin(g, kCGLineJoinRound);
                CGContextStrokePath(g);
            } else {
                CGContextDrawPath(g, t->parimpar ? kCGPathEOFill : kCGPathFill);
            }
        }
    }];
    im = [im imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
    /* los que indican un sentido se dan la vuelta donde se lee de derecha a izquierda */
    if ([@[@"ic_atras", @"ic_volver", @"ic_expandir", @"ic_deshacer", @"ic_rehacer"] containsObject:nombre]) im = im.imageFlippedForRightToLeftLayoutDirection;
    [c setObject:im forKey:k];
    return im;
}
UIImage *KVIconoDe(NSString *n) { return KVIconoGrande(n, 24); }

/* ==================== Piezas ==================== */

UILabel *KVRotulo(CGFloat p, KVColor color, BOOL medio) {
    UILabel *t = [UILabel new];
    t.font = KVLetraDe(p, medio);
    t.adjustsFontForContentSizeCategory = YES;
    t.textColor = KVPintura(color);
    return t;
}

void KVFondoPulsable(UIButton *b, KVColor color, CGFloat radio) {
    b.configurationUpdateHandler = ^(UIButton *x) {
        UIButtonConfiguration *c = x.configuration;
        BOOL pulsado = x.isHighlighted;
        c.background.cornerRadius = radio;
        c.background.backgroundColor = pulsado && color == KVTransparente ? [KVPintura(KVAcento) colorWithAlphaComponent:0.16] : KVPintura(color);
        c.background.backgroundColorTransformer = pulsado && color != KVTransparente ? ^UIColor *(UIColor *y) { return [y colorWithAlphaComponent:0.7]; } : nil;
        x.configuration = c;
        x.alpha = x.isEnabled ? 1 : 0.35;
    };
}

UIButton *KVBotonIcono(NSString *icono, NSString *texto, void (^al)(UIButton *)) {
    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.image = KVIconoDe(icono);
    c.baseForegroundColor = KVPintura(KVTexto);
    c.contentInsets = NSDirectionalEdgeInsetsZero;
    c.cornerStyle = UIButtonConfigurationCornerStyleFixed;
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:!al ? nil : [UIAction actionWithHandler:^(UIAction *a) { al(a.sender); }]];
    KVFondoPulsable(b, KVTransparente, 24);
    b.accessibilityLabel = texto;
    b.toolTip = texto;
    b.pointerInteractionEnabled = YES;
    b.showsLargeContentViewer = YES;    /* con la letra muy grande, los iconos se ven ampliados al dejar el dedo */
    b.largeContentTitle = texto;
    b.largeContentImage = KVIconoDe(icono);
    [b addInteraction:[UILargeContentViewerInteraction new]];
    [b setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    [b setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    [NSLayoutConstraint activateConstraints:@[[b.widthAnchor constraintEqualToConstant:48], [b.heightAnchor constraintEqualToConstant:48]]];
    return b;
}

UIButton *KVBoton(NSString *texto, BOOL lleno, void (^al)(UIButton *)) {
    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.title = texto;
    c.baseForegroundColor = KVPintura(lleno ? KVSobreAcento : KVAcento);
    c.contentInsets = NSDirectionalEdgeInsetsMake(8, 24, 8, 24);
    c.cornerStyle = UIButtonConfigurationCornerStyleFixed;
    c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraDe(15, YES);
        return m;
    };
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) { al(a.sender); }]];
    KVFondoPulsable(b, lleno ? KVAcento : KVTransparente, 24);
    b.pointerInteractionEnabled = YES;
    [b.heightAnchor constraintGreaterThanOrEqualToConstant:48].active = YES;
    return b;
}

static UIStackView *pila(NSArray *v, UILayoutConstraintAxis eje) {
    UIStackView *s = [[UIStackView alloc] initWithArrangedSubviews:v];
    s.axis = eje;
    s.alignment = eje == UILayoutConstraintAxisHorizontal ? UIStackViewAlignmentCenter : UIStackViewAlignmentFill;
    s.layoutMarginsRelativeArrangement = YES;
    s.directionalLayoutMargins = NSDirectionalEdgeInsetsZero;
    s.insetsLayoutMarginsFromSafeArea = NO;
    return s;
}
UIStackView *KVFila(NSArray *v) { return pila(v, UILayoutConstraintAxisHorizontal); }
UIStackView *KVColumna(NSArray *v) { return pila(v, UILayoutConstraintAxisVertical); }

void KVPegar(UIView *d, UIView *f, UIEdgeInsets m) {
    d.translatesAutoresizingMaskIntoConstraints = NO;
    if (d.superview != f) [f addSubview:d];
    [NSLayoutConstraint activateConstraints:@[
        [d.topAnchor constraintEqualToAnchor:f.topAnchor constant:m.top], [f.bottomAnchor constraintEqualToAnchor:d.bottomAnchor constant:m.bottom],
        [d.leadingAnchor constraintEqualToAnchor:f.leadingAnchor constant:m.left], [f.trailingAnchor constraintEqualToAnchor:d.trailingAnchor constant:m.right]]];
}

void KVAparecer(UIView *v, BOOL si, NSTimeInterval dura) {
    if (si == !v.hidden && v.tag != 1) return;
    if (UIAccessibilityIsReduceMotionEnabled()) dura = MIN(dura, 0.1);
    if (si && v.hidden) {
        v.alpha = 0;
        v.hidden = NO;
    }
    v.tag = si ? 0 : 1; /* 1: yéndose */
    if (dura <= 0) {
        v.alpha = 1;
        v.hidden = !si;
        v.tag = 0;
        return;
    }
    [UIView animateWithDuration:dura delay:0 options:UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction
                     animations:^{ v.alpha = si ? 1 : 0; }
                     completion:^(BOOL f) {
        (void)f;
        if (si || v.tag != 1) return; /* ha vuelto a aparecer mientras se iba */
        v.hidden = YES;
        v.tag = 0;
    }];
}

UIView *KVApartado(NSString *s) {
    UILabel *t = KVRotulo(13, KVTextoSuave, YES);
    t.text = s;
    t.accessibilityTraits = UIAccessibilityTraitHeader;
    UIStackView *f = KVColumna(@[t]);
    f.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(12, 4, 8, 4);
    return f;
}

@implementation KVSelector {
    NSArray<UIButton *> *_botones;
    NSArray<NSString *> *_textos;
    CGFloat _letra;
    void (^_al)(NSInteger);
}
static UIFont *deSelector(CGFloat p) { return [UIFont systemFontOfSize:p weight:UIFontWeightMedium]; }
/* La letra crece con la del sistema mientras quepan enteras todas las palabras. */
- (void)layoutSubviews {
    CGFloat w = self.bounds.size.width / MAX(1u, _botones.count) - 10, p = MIN(KVLetraDe(13, YES).pointSize, 13 * 1.5);
    for (NSString *t in _textos) for (NSString *x in [t componentsSeparatedByString:@" "]) {
        CGFloat a = [x sizeWithAttributes:@{NSFontAttributeName: deSelector(13)}].width;
        if (w > 0 && a > 0) p = MIN(p, floor(13 * w / a * 2) / 2);
    }
    if (p != _letra) {
        _letra = p;
        for (UIButton *b in _botones) [b setNeedsUpdateConfiguration];
    }
    [super layoutSubviews];
}
- (instancetype)initCon:(NSArray<NSString *> *)textos iconos:(NSArray<NSString *> *)iconos elegido:(NSInteger)i al:(void (^)(NSInteger))al {
    if (!(self = [super initWithFrame:CGRectZero])) return nil;
    __weak KVSelector *yo = self;
    _al = [al copy];
    _textos = [textos copy];
    self.backgroundColor = KVPintura(KVPlanoMasAlto);
    self.layer.cornerRadius = 24;
    self.layer.cornerCurve = kCACornerCurveContinuous;
    NSMutableArray *v = [NSMutableArray new];
    for (NSUInteger k = 0; k < textos.count; k++) {
        UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
        c.title = textos[k];
        c.image = iconos ? KVIconoDe(iconos[k]) : nil;
        c.imagePlacement = NSDirectionalRectEdgeTop;
        c.imagePadding = 2;
        c.contentInsets = NSDirectionalEdgeInsetsMake(6, 4, 6, 4);
        c.titleAlignment = UIButtonConfigurationTitleAlignmentCenter;
        c.cornerStyle = UIButtonConfigurationCornerStyleFixed;
        c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
            NSMutableDictionary *m = [a mutableCopy];
            KVSelector *y = yo;
            m[NSFontAttributeName] = deSelector(y && y->_letra > 0 ? y->_letra : 13);
            return m;
        };
        UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) {
            (void)a;
            [yo pulsar:(NSInteger)k];
        }]];
        b.titleLabel.adjustsFontSizeToFitWidth = YES;
        b.titleLabel.minimumScaleFactor = 0.7;
        b.titleLabel.numberOfLines = 2;
        b.configurationUpdateHandler = ^(UIButton *x) {
            UIButtonConfiguration *y = x.configuration;
            y.baseForegroundColor = KVPintura(x.isSelected ? KVSobreAcentoSuave : KVTextoSuave);
            y.background.cornerRadius = 24;
            y.background.backgroundColor = x.isSelected ? KVPintura(KVAcentoSuave) : x.isHighlighted ? [KVPintura(KVAcento) colorWithAlphaComponent:0.16] : UIColor.clearColor;
            x.configuration = y;
        };
        [b.heightAnchor constraintGreaterThanOrEqualToConstant:iconos ? 60 : 48].active = YES;
        [v addObject:b];
    }
    _botones = v;
    UIStackView *f = KVFila(v);
    f.distribution = UIStackViewDistributionFillEqually;
    f.alignment = UIStackViewAlignmentFill;
    KVPegar(f, self, UIEdgeInsetsZero);
    self.elegido = i;
    return self;
}
- (void)setElegido:(NSInteger)i {
    _elegido = i;
    for (NSInteger k = 0; k < (NSInteger)_botones.count; k++) _botones[(NSUInteger)k].selected = k == i;
}
- (void)pulsar:(NSInteger)i {
    self.elegido = i;
    _al(i);
}
@end

@interface KVEtiqueta : UILabel
@end
@implementation KVEtiqueta
static const UIEdgeInsets AIRE = {10, 18, 10, 18};
- (void)drawTextInRect:(CGRect)r { [super drawTextInRect:UIEdgeInsetsInsetRect(r, AIRE)]; }
- (CGRect)textRectForBounds:(CGRect)r limitedToNumberOfLines:(NSInteger)n {
    return UIEdgeInsetsInsetRect([super textRectForBounds:UIEdgeInsetsInsetRect(r, AIRE) limitedToNumberOfLines:n], (UIEdgeInsets){-10, -18, -10, -18});
}
@end

dispatch_block_t KVSinCortar(void) {
    __block UIBackgroundTaskIdentifier t = UIBackgroundTaskInvalid;
    dispatch_block_t fin = ^{
        if (t == UIBackgroundTaskInvalid) return;
        [UIApplication.sharedApplication endBackgroundTask:t];
        t = UIBackgroundTaskInvalid;
    };
    t = [UIApplication.sharedApplication beginBackgroundTaskWithExpirationHandler:fin];
    return fin;
}
void KVAviso(UIView *en, NSString *s) {
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, s);
    if (!en) return;
    static const NSInteger AVISO = 0x4b56;
    [[en viewWithTag:AVISO] removeFromSuperview];
    if (!s.length) return;
    KVEtiqueta *t = [KVEtiqueta new];
    t.tag = AVISO;
    t.font = KVLetraDe(14, NO);
    t.numberOfLines = 0;
    t.textAlignment = NSTextAlignmentCenter;
    t.text = s;
    t.textColor = KVPintura(KVPlano);
    t.backgroundColor = [KVPintura(KVTexto) colorWithAlphaComponent:0.92];
    t.layer.cornerRadius = 20;
    t.layer.cornerCurve = kCACornerCurveContinuous;
    t.clipsToBounds = YES;
    t.isAccessibilityElement = NO;
    t.translatesAutoresizingMaskIntoConstraints = NO;
    [en addSubview:t];
    [NSLayoutConstraint activateConstraints:@[[t.centerXAnchor constraintEqualToAnchor:en.centerXAnchor],
        [t.widthAnchor constraintLessThanOrEqualToAnchor:en.safeAreaLayoutGuide.widthAnchor constant:-48], [t.widthAnchor constraintLessThanOrEqualToConstant:420],
        [t.bottomAnchor constraintEqualToAnchor:en.keyboardLayoutGuide.topAnchor constant:-84]]];
    t.alpha = 0;
    [UIView animateWithDuration:0.2 animations:^{ t.alpha = 1; }];
    NSTimeInterval dura = MIN(6.0, 1.6 + (double)s.length * 0.04);
    [UIView animateWithDuration:0.3 delay:dura options:UIViewAnimationOptionCurveEaseIn animations:^{ t.alpha = 0.01; } completion:^(BOOL f) { (void)f; [t removeFromSuperview]; }];
}

UIAlertAction *KVAccion(NSString *s, UIAlertActionStyle e, void (^al)(void)) {
    return [UIAlertAction actionWithTitle:s style:e handler:^(UIAlertAction *a) {
        (void)a;
        if (al) al();
    }];
}

/* ==================== Ajustes ==================== */

@implementation KVAjustes
#define D NSUserDefaults.standardUserDefaults
static NSInteger entre(NSInteger x, NSInteger a, NSInteger b) { return x < a || x > b ? a : x; }
+ (NSInteger)aspecto { return entre([D integerForKey:@"aspecto"], 0, 2); }
+ (void)setAspecto:(NSInteger)a {
    [D setInteger:a forKey:@"aspecto"];
    for (UIScene *s in UIApplication.sharedApplication.connectedScenes) {
        if (![s isKindOfClass:UIWindowScene.class]) continue;
        for (UIWindow *w in ((UIWindowScene *)s).windows) [self aplicarAspecto:w];
    }
}
+ (void)aplicarAspecto:(UIWindow *)w {
    static const UIUserInterfaceStyle E[] = {UIUserInterfaceStyleUnspecified, UIUserInterfaceStyleLight, UIUserInterfaceStyleDark};
    w.overrideUserInterfaceStyle = E[self.aspecto];
}
+ (int)tema {
    NSInteger t = [D integerForKey:@"tema"];
    return t < 0 || t >= 2 * (NSInteger)KV_FONDO_PROPIO || (t > KV_INVERTIR && t < KV_FONDO_PROPIO) ? KV_CLARO : (int)t;
}
+ (void)setTema:(int)t { [D setInteger:t forKey:@"tema"]; }
+ (uint32_t)colorPropio { return [D objectForKey:@"color"] ? (uint32_t)[D integerForKey:@"color"] & 0xffffff : 0xc7edcc; }
+ (void)setColorPropio:(uint32_t)c { [D setInteger:c forKey:@"color"]; }
+ (NSInteger)modo { return entre([D integerForKey:@"modo"], 0, 2); }
+ (void)setModo:(NSInteger)m { [D setInteger:m forKey:@"modo"]; }
/* Un iPad está casi siempre apaisado: ahí, como en macOS, solo si se pide. */
+ (BOOL)dobleGirar { return [D objectForKey:@"doble_girar"] ? [D boolForKey:@"doble_girar"] : UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone; }
+ (void)setDobleGirar:(BOOL)s { [D setBool:s forKey:@"doble_girar"]; }
+ (BOOL)portada { return ![D objectForKey:@"portada"] || [D boolForKey:@"portada"]; }
+ (void)setPortada:(BOOL)s { [D setBool:s forKey:@"portada"]; }
+ (NSInteger)pestana { return entre([D integerForKey:@"panel"], 0, 2); }
+ (void)setPestana:(NSInteger)p { [D setInteger:p forKey:@"panel"]; }
+ (BOOL)lateral { return [D boolForKey:@"lateral"]; }
+ (void)setLateral:(BOOL)s { [D setBool:s forKey:@"lateral"]; }
+ (NSInteger)pestanaLateral { return entre([D integerForKey:@"lateral_pestana"], 0, 4); }
+ (void)setPestanaLateral:(NSInteger)p { [D setInteger:p forKey:@"lateral_pestana"]; }
+ (CGFloat)anchoLateral {
    double w = [D doubleForKey:@"lateral_ancho"];
    return w < 200 || w > 480 ? 264 : w;
}
+ (void)setAnchoLateral:(CGFloat)w { [D setDouble:w forKey:@"lateral_ancho"]; }
#undef D
@end
