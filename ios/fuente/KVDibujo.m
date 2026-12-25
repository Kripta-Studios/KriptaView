/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVDibujo.h"
#import <CoreText/CoreText.h>

static UIColor *rgb(uint32_t c, CGFloat a) {
    return [UIColor colorWithRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:a];
}
static UIColor *tinta(KVTinte t, uint32_t c) { return rgb(kv_tema_color((kv_tema)t.tema, c), 1); }

KVTinte KVTinteDe(int tema, double zoom) {
    return (KVTinte){tema, kv_tema_color((kv_tema)tema, 0xffffff), kv_tema_es_oscuro((kv_tema)tema), (float)zoom};
}

CAShapeLayer *KVForma(CGPathRef p, UIColor *relleno, UIColor *linea, CGFloat grosor) {
    CAShapeLayer *c = [CAShapeLayer layer];
    c.path = p;
    c.fillColor = relleno.CGColor;
    c.strokeColor = linea.CGColor;
    c.lineWidth = grosor;
    c.lineCap = kCALineCapRound;
    c.lineJoin = kCALineJoinRound;
    return c;
}
static void poner(CALayer *en, CGPathRef p, UIColor *relleno, UIColor *linea, CGFloat grosor) {
    [en addSublayer:KVForma(p, relleno, linea, grosor)];
}

@implementation KVMezcla
+ (instancetype)con:(CGPathRef)r por:(uint32_t)k mas:(uint32_t)m deshace:(BOOL)si {
    KVMezcla *y = [self new];
    y->_ruta = CGPathRetain(r);
    y->_por = k;
    y->_mas = m;
    y->_deshace = si;
    return y;
}
- (void)dealloc { CGPathRelease(_ruta); }
@end

CGImageRef KVMezclar(IOSurfaceRef s, CGRect parte, NSArray<KVMezcla *> *v, CGAffineTransform m) {
    size_t x = (size_t)parte.origin.x, y = (size_t)parte.origin.y, w = (size_t)parte.size.width, h = (size_t)parte.size.height;
    static CGColorSpaceRef espacio;
    static dispatch_once_t una;
    dispatch_once(&una, ^{ espacio = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); });
    if (!w || !h || x + w > IOSurfaceGetWidth(s) || y + h > IOSurfaceGetHeight(s)) return NULL;
    CGContextRef g = CGBitmapContextCreate(NULL, w, h, 8, 0, espacio, (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    if (!g) return NULL;
    if (IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL) != kIOReturnSuccess) {
        CGContextRelease(g);
        return NULL;
    }
    uint8_t *a = CGBitmapContextGetData(g);
    const uint8_t *b = IOSurfaceGetBaseAddress(s);
    size_t pa = CGBitmapContextGetBytesPerRow(g), pb = IOSurfaceGetBytesPerRow(s);
    for (size_t i = 0; i < h; i++) memcpy(a + i * pa, b + (y + i) * pb + x * 4, w * 4);
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
    CGContextConcatCTM(g, CGAffineTransformConcat(m, CGAffineTransformMake(1, 0, 0, -1, -(CGFloat)x, (CGFloat)(h + y))));
    CGContextSetFillColorSpace(g, espacio);
    for (KVMezcla *q in v) {
        /* entre k es lo que hace ColorDodge con 1 - k */
        const struct { CGBlendMode modo; uint32_t color; } P[2] = {
            {q.deshace ? kCGBlendModeDifference : kCGBlendModeMultiply, q.deshace ? q.mas : q.por},
            {q.deshace ? kCGBlendModeColorDodge : kCGBlendModePlusLighter, q.deshace ? q.por ^ 0xffffff : q.mas}};
        for (int i = 0; i < 2; i++) {
            uint32_t c = P[i].color;
            if (!c) continue; /* sumar, restar o aclarar con negro no cambia nada */
            CGContextSetBlendMode(g, P[i].modo);
            CGContextSetFillColor(g, (CGFloat[]){(c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0, 1});
            CGContextBeginPath(g);
            CGContextAddPath(g, q.ruta);
            CGContextFillPath(g);
        }
    }
    CGImageRef r = CGBitmapContextCreateImage(g);
    CGContextRelease(g);
    return r;
}

void KVCurva(CGMutablePathRef s, const kv_punto *v, int n) {
    if (n <= 0) return;
    CGPathMoveToPoint(s, NULL, v[0].x, v[0].y);
    if (n == 1) CGPathAddLineToPoint(s, NULL, v[0].x + 0.01, v[0].y);
    for (int i = 0; i + 1 < n; i++) {
        const kv_punto o = v[MAX(0, i - 1)], p = v[i], q = v[i + 1], u = v[MIN(n - 1, i + 2)];
        CGPathAddCurveToPoint(s, NULL, p.x + (q.x - o.x) / 6, p.y + (q.y - o.y) / 6, q.x - (u.x - p.x) / 6, q.y - (u.y - p.y) / 6, q.x, q.y);
    }
}

CGPathRef KVRutaDeCuads(const kv_cuad *v, int n, CGFloat m, CGFloat radio) {
    CGMutablePathRef s = CGPathCreateMutable();
    for (int i = 0; i < n; i++) {
        const kv_cuad *q = &v[i];
        if (fabsf(q->y[0] - q->y[1]) < 0.2f && fabsf(q->x[0] - q->x[3]) < 0.2f) {
            CGRect r = CGRectInset(CGRectStandardize(CGRectMake(q->x[0], q->y[0], q->x[2] - q->x[0], q->y[2] - q->y[0])), -m, -m);
            CGFloat k = MIN(radio, MIN(r.size.width, r.size.height) / 2);
            CGPathAddRoundedRect(s, NULL, r, k, k);
            continue;
        }
        CGPathMoveToPoint(s, NULL, q->x[0], q->y[0]);
        for (int k = 1; k < 4; k++) CGPathAddLineToPoint(s, NULL, q->x[k], q->y[k]);
        CGPathCloseSubpath(s);
    }
    return s;
}

/* ==================== Anotaciones ==================== */

static uint32_t mezcla(KVNota *n) {
    uint32_t r = 0;
    for (int i = 16; i >= 0; i -= 8) r |= (uint32_t)lroundf(255 * (1 - n.opacidad) + (float)(n.color >> i & 255) * n.opacidad) << i;
    return r;
}
/* Multiplicar la página por el color del resaltado y ponerle luego los colores del tema es lo mismo que esto con ella ya en
 * esos colores: tinta (1 - k) + k página, con k distinta en cada canal. En los grises es exacto. */
static uint32_t factor(KVNota *n, KVTinte t, uint32_t *mas) {
    uint32_t c = kv_tema_color((kv_tema)t.tema, mezcla(n)), tinta = kv_tema_color((kv_tema)t.tema, 0), k = 0;
    *mas = 0;
    for (int i = 16; i >= 0; i -= 8) {
        float a = (float)(tinta >> i & 255), p = (float)(t.papel >> i & 255), x = p == a ? 1 : MAX(0, MIN(1, ((float)(c >> i & 255) - a) / (p - a)));
        k |= (uint32_t)lroundf(255 * x) << i;
        *mas |= (uint32_t)lroundf(a * (1 - x)) << i;
    }
    return k;
}
/* Todos los renglones de una vez: donde se tocan no se oscurece dos veces. */
static CGPathRef marcas(KVNota *n) CF_RETURNS_RETAINED {
    if (n.cuadros) return KVRutaDeCuads(n.cuadros.bytes, (int)(n.cuadros.length / sizeof(kv_cuad)), 0, 0);
    return CGPathCreateWithRect(CGRectMake(n.caja.x0, n.caja.y0, n.caja.x1 - n.caja.x0, n.caja.y1 - n.caja.y0), NULL);
}

static void icono(CALayer *en, KVNota *n, uint32_t color, BOOL papel, KVTinte t) {
    static CGPathRef bocadillo, lineas;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        CGMutablePathRef p = CGPathCreateMutable(), q = CGPathCreateMutable();
        CGPathMoveToPoint(p, NULL, 4, 1);
        CGPathAddLineToPoint(p, NULL, 16, 1);
        CGPathAddCurveToPoint(p, NULL, 17.7, 1, 19, 2.3, 19, 4);
        CGPathAddLineToPoint(p, NULL, 19, 11);
        CGPathAddCurveToPoint(p, NULL, 19, 12.7, 17.7, 14, 16, 14);
        CGPathAddLineToPoint(p, NULL, 10, 14);
        CGPathAddLineToPoint(p, NULL, 5, 19);
        CGPathAddLineToPoint(p, NULL, 5, 14);
        CGPathAddLineToPoint(p, NULL, 4, 14);
        CGPathAddCurveToPoint(p, NULL, 2.3, 14, 1, 12.7, 1, 11);
        CGPathAddLineToPoint(p, NULL, 1, 4);
        CGPathAddCurveToPoint(p, NULL, 1, 2.3, 2.3, 1, 4, 1);
        CGPathCloseSubpath(p);
        for (int i = 0; i < 3; i++) {
            CGPathMoveToPoint(q, NULL, 5, 4.7 + 2.8 * i);
            CGPathAddLineToPoint(q, NULL, i < 2 ? 15 : 11, 4.7 + 2.8 * i);
        }
        bocadillo = p;
        lineas = q;
    });
    CGAffineTransform m = CGAffineTransformMake((n.caja.x1 - n.caja.x0) / 20, 0, 0, (n.caja.y1 - n.caja.y0) / 20, n.caja.x0, n.caja.y0);
    CGPathRef a = CGPathCreateCopyByTransformingPath(bocadillo, &m), b = CGPathCreateCopyByTransformingPath(lineas, &m);
    uint32_t c = 0;
    for (int i = 16; i >= 0; i -= 8) c |= (uint32_t)((float)(color >> i & 255) * 0.45f) << i;
    UIColor *linea = papel ? rgb(t.papel, 1) : tinta(t, c);
    poner(en, a, papel ? rgb(t.papel, 1) : tinta(t, color), linea, m.a);
    poner(en, b, nil, linea, m.a);
    CGPathRelease(a);
    CGPathRelease(b);
}

/* `papel`: del color del papel, para tapar la que ya está. `encima`: hay otra igual debajo. */
static void nota(CALayer *en, NSMutableArray<KVMezcla *> *mz, KVNota *n, BOOL papel, BOOL encima, KVTinte t) {
    uint32_t c = (uint32_t)MAX(0, n.color);
    UIColor *color = papel ? rgb(t.papel, 1) : tinta(t, c);
    CGFloat mas = encima ? 1 / t.zoom : 0; /* que no asome el borde de la de debajo */
    if (n.clase == KV_NOTA_RESALTADO || (!n.cuadros && !n.puntos && n.clase != KV_NOTA_ICONO)) {
        CGPathRef p = marcas(n);
        uint32_t suma, por = factor(n, t, &suma);
        [mz addObject:[KVMezcla con:p por:por mas:suma deshace:NO]];
        CGPathRelease(p);
    } else if (n.clase == KV_NOTA_ICONO) {
        icono(en, n, c, papel, t);
    } else if (n.clase == KV_NOTA_TRAZO) {
        CGMutablePathRef p = CGPathCreateMutable();
        const kv_punto *v = n.puntos.bytes;
        const int *tramo = n.tramos.bytes;
        for (NSUInteger i = 0; i < n.tramos.length / sizeof(int); v += tramo[i++]) KVCurva(p, v, tramo[i]);
        poner(en, p, nil, color, n.grosor + mas);
        CGPathRelease(p);
    } else {
        CGFloat a = n.clase == KV_NOTA_SUBRAYADO ? 0.08 : 0.42;
        const kv_cuad *q = n.cuadros.bytes;
        for (NSUInteger i = 0; i < n.cuadros.length / sizeof(kv_cuad); i++, q++) {
            CGFloat alto = hypot(q->x[0] - q->x[3], q->y[0] - q->y[3]);
            CGMutablePathRef p = CGPathCreateMutable();
            CGPathMoveToPoint(p, NULL, q->x[3] + a * (q->x[0] - q->x[3]), q->y[3] + a * (q->y[0] - q->y[3]));
            CGPathAddLineToPoint(p, NULL, q->x[2] + a * (q->x[1] - q->x[2]), q->y[2] + a * (q->y[1] - q->y[2]));
            CAShapeLayer *k = KVForma(p, nil, color, MAX(alto * 0.06, 0.5) + mas);
            k.lineCap = kCALineCapButt;
            [en addSublayer:k];
            CGPathRelease(p);
        }
    }
}

/* Quita un resaltado de lo ya dibujado haciendo la cuenta al revés. NO: no queda color que recuperar. */
static BOOL deshacer(NSMutableArray<KVMezcla *> *mz, KVNota *n, KVTinte t) {
    if (n.color < 0) return NO;
    uint32_t mas, k = factor(n, t, &mas);
    if (MIN(k >> 16 & 255, MIN(k >> 8 & 255, k & 255)) < 90) return NO;
    CGPathRef p = marcas(n);
    [mz addObject:[KVMezcla con:p por:k mas:mas deshace:YES]];
    CGPathRelease(p);
    return YES;
}

/* Una del documento que se ha borrado o ha cambiado de color. */
static void cambiada(CALayer *en, NSMutableArray<KVMezcla *> *mz, KVNota *n, KVNota *ahora, KVTinte t) {
    if (ahora && ahora.color == n.color) return;
    BOOL resalta = n.clase == KV_NOTA_RESALTADO, conForma = n.cuadros || n.puntos;
    if (!resalta && n.completa && (ahora || conForma)) {
        nota(en, mz, ahora ?: n, !ahora, YES, t); /* la nueva, o el papel, tapa la de antes */
        return;
    }
    BOOL cabe = conForma || n.caja.y1 - n.caja.y0 < 30;
    if (resalta && (!ahora || cabe) && deshacer(mz, n, t)) {
        if (ahora) nota(en, mz, ahora, NO, YES, t);
        return;
    }
    CGPathRef r = CGPathCreateWithRect(CGRectMake(n.caja.x0, n.caja.y0, n.caja.x1 - n.caja.x0, n.caja.y1 - n.caja.y0), NULL);
    CAShapeLayer *k = KVForma(r, ahora ? nil : rgb(t.papel, 0.75), ahora ? tinta(t, (uint32_t)ahora.color) : tinta(t, 0x808080), (ahora ? 6 : 1.5) / t.zoom);
    if (!ahora) k.lineDashPattern = @[@(6 / t.zoom), @(5 / t.zoom)];
    [en addSublayer:k];
    CGPathRelease(r);
}

void KVDibujarFicha(CALayer *en, NSMutableArray<KVMezcla *> *mz, KVFicha *f, KVTinte t) {
    if (f.antes) cambiada(en, mz, f.antes, f.ahora, t);
    else if (f.ahora) nota(en, mz, f.ahora, NO, NO, t);
}

/* ==================== Campos ==================== */

/* Un renglón como trazado: nítido a cualquier zoom, y con el ancho justo que tendrá al guardarlo. */
static void renglon(CGMutablePathRef p, KVRenglon *r, UIFont *letra) {
    if (!r.texto.length) return;
    CTLineRef l = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)[[NSAttributedString alloc] initWithString:r.texto attributes:@{NSFontAttributeName: letra}]);
    double w = CTLineGetTypographicBounds(l, NULL, NULL, NULL), k = w > 0 && r.ancho > 0 ? r.ancho / w : 1;
    for (id tramo in (__bridge NSArray *)CTLineGetGlyphRuns(l)) {
        CTRunRef c = (__bridge CTRunRef)tramo;
        CFIndex n = CTRunGetGlyphCount(c);
        CTFontRef f = CFDictionaryGetValue(CTRunGetAttributes(c), kCTFontAttributeName);
        NSMutableData *g = [NSMutableData dataWithLength:(NSUInteger)n * sizeof(CGGlyph)], *q = [NSMutableData dataWithLength:(NSUInteger)n * sizeof(CGPoint)];
        CTRunGetGlyphs(c, CFRangeMake(0, 0), g.mutableBytes);
        CTRunGetPositions(c, CFRangeMake(0, 0), q.mutableBytes);
        for (CFIndex i = 0; i < n; i++) {
            CGPoint d = ((const CGPoint *)q.bytes)[i];
            CGAffineTransform m = CGAffineTransformMake(k, 0, 0, -1, r.x + d.x * k, r.base - d.y);
            CGPathRef s = CTFontCreatePathForGlyph(f, ((const CGGlyph *)g.bytes)[i], &m);
            if (s) CGPathAddPath(p, NULL, s);
            CGPathRelease(s);
        }
    }
    CFRelease(l);
}

static void texto(CALayer *en, KVCampo *k, NSString *valor, KVTinte t) {
    KVLetra *l = [k componer:valor];
    CGFloat w = k.ancho, h = k.alto, b = k.c->borde;
    /* el marco ya está en la página */
    CALayer *hueco = [CALayer layer];
    hueco.anchorPoint = CGPointZero;
    hueco.frame = CGRectMake(b, b, MAX(0, w - 2 * b), MAX(0, h - 2 * b));
    hueco.bounds = CGRectMake(b, b, MAX(0, w - 2 * b), MAX(0, h - 2 * b));
    hueco.masksToBounds = YES;
    hueco.backgroundColor = rgb(t.papel, 1).CGColor;
    [en addSublayer:hueco];
    if (l.elegida >= 0) {
        CGPathRef r = CGPathCreateWithRect(CGRectMake(b, l.elegida, w - 2 * b, l.paso), NULL);
        poner(hueco, r, tinta(t, 0x99c1da), nil, 0);
        CGPathRelease(r);
    }
    UIFont *letra = [UIFont fontWithName:k.c->fija ? @"Courier" : @"Helvetica" size:MAX(0.1, l.cuerpo)] ?: [UIFont systemFontOfSize:MAX(0.1, l.cuerpo)];
    CGMutablePathRef p = CGPathCreateMutable();
    for (KVRenglon *r in l.renglones) renglon(p, r, letra);
    poner(hueco, p, tinta(t, l.rojo ? 0xff0000 : (uint32_t)k.c->color), nil, 0);
    CGPathRelease(p);
}

static void marca(CALayer *en, KVCampo *k, BOOL si, CGFloat w, CGFloat h, KVTinte t) {
    CGFloat m = MIN(w, h) * 0.16, l = MIN(w, h) - 2 * m, x = (w - l) / 2, y = (h - l) / 2;
    UIColor *papel = rgb(t.papel, 1), *negro = tinta(t, 0);
    CGRect r = CGRectMake(x, y, l, l);
    if (k.c->tipo == KV_CAMPO_RADIO) {
        CGPathRef a = CGPathCreateWithEllipseInRect(r, NULL), b = CGPathCreateWithEllipseInRect(CGRectInset(r, l * 0.18, l * 0.18), NULL);
        poner(en, a, papel, nil, 0);
        if (si) poner(en, b, negro, nil, 0);
        CGPathRelease(a);
        CGPathRelease(b);
        return;
    }
    CGPathRef a = CGPathCreateWithRect(r, NULL);
    poner(en, a, papel, nil, 0);
    CGPathRelease(a);
    if (!si) return;
    CGMutablePathRef p = CGPathCreateMutable();
    CGPathMoveToPoint(p, NULL, x + l * 0.12, y + l * 0.55);
    CGPathAddLineToPoint(p, NULL, x + l * 0.4, y + l * 0.83);
    CGPathAddLineToPoint(p, NULL, x + l * 0.88, y + l * 0.2);
    poner(en, p, nil, negro, l * 0.14);
    CGPathRelease(p);
}

void KVDibujarCampo(CALayer *en, KVCampo *k, KVFormulario *f, KVTinte t) {
    BOOL conTexto = !k.marcable;
    kv_rect c = k.caja;
    CGFloat w = conTexto ? k.ancho : c.x1 - c.x0, h = conTexto ? k.alto : c.y1 - c.y0;
    CALayer *caja = [CALayer layer];
    caja.bounds = CGRectMake(0, 0, w, h);
    caja.position = CGPointMake((c.x0 + c.x1) / 2, (c.y0 + c.y1) / 2);
    caja.affineTransform = CGAffineTransformMakeRotation(k.c->giro * M_PI / 180);
    [en addSublayer:caja];
    if (conTexto) texto(caja, k, [f valor:k], t);
    else marca(caja, k, [f marcado:k], w, h, t);
}
