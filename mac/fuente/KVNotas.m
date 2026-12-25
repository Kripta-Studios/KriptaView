/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVNotas.h"
#import "KVEstilo.h"
#import "KVVentana.h"

/* Los de resaltar y los demás; el primero, el que se usa si no se elige. Como en Nota.java. */
static const int CLAROS[4] = {0xffdc38, 0x7ed87e, 0x7cc0ff, 0xff8fbc}, VIVOS[4] = {0x245fbb, 0xc43830, 0x2a8a4a, 0x202020};
enum { SUBRAYAR = 0x2866cd, TACHAR = 0xc43830, AMARILLA = 0xffd85c, LADO = 24 };
static const float GROSOR = 2, OPACIDAD = 0.45f;

typedef enum KVModo { ModoLeer = 0, ModoLapiz, ModoPoner } KVModo;

/* ==================== Una anotación ==================== */

static double lejosDe(kv_rect c, double x, double y) { return fmax(0, fmax(fmax(c.x0 - x, x - c.x1), fmax(c.y0 - y, y - c.y1))); }

@implementation KVNota

+ (instancetype)clase:(kv_nota_clase)k pagina:(int)p color:(int)rgb texto:(NSString *)t {
    KVNota *n = [self new];
    n->clase = k;
    n->pagina = p;
    n->color = rgb;
    n->texto = t;
    n->opacidad = 1;
    n->recolorea = YES;
    return n;
}

+ (instancetype)marca:(kv_nota_clase)k pagina:(int)p color:(int)rgb cuadros:(NSData *)q texto:(NSString *)t {
    KVNota *n = [self clase:k pagina:p color:rgb texto:t];
    if (k == KV_NOTA_RESALTADO) n->opacidad = OPACIDAD;
    n->cuadros = q;
    [n medir];
    return n;
}

/* Con la punta en ese sitio y entera dentro de la página. */
+ (instancetype)icono:(int)p x:(float)x y:(float)y ancho:(float)w alto:(float)h texto:(NSString *)t {
    KVNota *n = [self clase:KV_NOTA_ICONO pagina:p color:AMARILLA texto:t];
    x = fmaxf(0, fminf(x - LADO / 4, w - LADO));
    y = fmaxf(0, fminf(y - LADO, h - LADO));
    n->caja = (kv_rect){x, y, x + LADO, y + LADO};
    return n;
}

+ (instancetype)trazo:(int)p color:(int)rgb tramo:(NSData *)v {
    KVNota *n = [self clase:KV_NOTA_TRAZO pagina:p color:rgb texto:nil];
    n->grosor = GROSOR;
    n->puntos = v;
    n->tramos = [NSData dataWithBytes:&(int){(int)(v.length / sizeof(kv_punto))} length:sizeof(int)];
    [n medir];
    return n;
}

+ (instancetype)de:(const kv_nota *)k pagina:(int)p {
    NSString *(^s)(const char *) = ^NSString *(const char *c) { return c ? @(c) : nil; };
    KVNota *n = [self clase:k->clase pagina:p color:k->color texto:s(k->texto)];
    n->ident = k->id;
    n->caja = k->caja;
    n->opacidad = k->opacidad;
    n->grosor = k->grosor;
    n->autor = s(k->autor);
    n->fecha = s(k->fecha);
    n->recolorea = k->recolorea;
    if (k->cuadros) n->cuadros = [NSData dataWithBytes:k->cuadros length:(size_t)k->n_cuadros * sizeof(kv_cuad)];
    if (k->puntos && k->tramos) {
        n->puntos = [NSData dataWithBytes:k->puntos length:(size_t)k->n_puntos * sizeof(kv_punto)];
        n->tramos = [NSData dataWithBytes:k->tramos length:(size_t)k->n_tramos * sizeof(int)];
    }
    return n;
}

- (KVNota *)conColor:(int)rgb texto:(NSString *)t {
    KVNota *n = [KVNota clase:clase pagina:pagina color:rgb texto:t];
    n->ident = ident;
    n->caja = caja;
    n->opacidad = opacidad;
    n->grosor = grosor;
    n->autor = autor;
    n->fecha = fecha;
    n->recolorea = recolorea;
    n->cuadros = cuadros;
    n->puntos = puntos;
    n->tramos = tramos;
    return n;
}

- (KVNota *)conTramo:(NSData *)v {
    KVNota *n = [self conColor:color texto:texto];
    NSMutableData *p = [puntos mutableCopy], *t = [tramos mutableCopy];
    int k = (int)(v.length / sizeof(kv_punto));
    [p appendData:v];
    [t appendBytes:&k length:sizeof(k)];
    n->puntos = p;
    n->tramos = t;
    [n medir];
    return n;
}

- (void)medir {
    const float *v = cuadros ? cuadros.bytes : puntos.bytes;
    float m = grosor / 2;
    kv_rect c = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    size_t n = (cuadros ?: puntos).length / sizeof(float);
    for (size_t i = 0; i < n; i++) { /* en un cuadro, las cuatro x y luego las cuatro y; en un trazo, alternadas */
        BOOL y = cuadros ? i / 4 % 2 : i % 2;
        float *a = y ? &c.y0 : &c.x0, *b = y ? &c.y1 : &c.x1;
        *a = fminf(*a, v[i] - m);
        *b = fmaxf(*b, v[i] + m);
    }
    caja = c;
}

- (NSString *)nombre {
    NSString *s = clase == KV_NOTA_RESALTADO ? L(@"Resaltado") : clase == KV_NOTA_SUBRAYADO ? L(@"Subrayado") : clase == KV_NOTA_TACHADO ? L(@"Tachado")
                : clase == KV_NOTA_ICONO ? L(@"Nota") : clase == KV_NOTA_TEXTO ? L(@"Texto añadido") : clase == KV_NOTA_TRAZO ? L(@"Dibujo") : L(@"Anotación");
    return autor.length ? [NSString stringWithFormat:L(@"%1$@ de %2$@"), s, autor] : s;
}

/* Si se sabe todo lo que hace falta para volver a crearla. */
- (BOOL)completa { return clase == KV_NOTA_ICONO || cuadros || puntos; }
- (BOOL)mismoDibujo:(KVNota *)n {
    return (cuadros == n->cuadros || [cuadros isEqual:n->cuadros]) && (puntos == n->puntos || ([puntos isEqual:n->puntos] && [tramos isEqual:n->tramos]));
}
- (BOOL)mismoTexto:(KVNota *)n { return [texto ?: @"" isEqual:n->texto ?: @""]; }

/* De una marca de varios renglones o de un trazo, a lo dibujado y no a la caja entera. */
- (double)distancia:(double)x :(double)y {
    double d = cuadros || puntos ? INFINITY : lejosDe(caja, x, y);
    const kv_cuad *q = cuadros.bytes;
    for (size_t i = 0; i < cuadros.length / sizeof(*q); i++) {
        kv_rect c = {INFINITY, INFINITY, -INFINITY, -INFINITY};
        for (int k = 0; k < 4; k++) c = (kv_rect){fminf(c.x0, q[i].x[k]), fminf(c.y0, q[i].y[k]), fmaxf(c.x1, q[i].x[k]), fmaxf(c.y1, q[i].y[k])};
        d = fmin(d, lejosDe(c, x, y));
    }
    const kv_punto *p = puntos.bytes;
    const int *t = tramos.bytes;
    for (size_t i = 0; i < tramos.length / sizeof(*t); p += t[i++])
        for (int k = 0; k < t[i]; k++) {
            kv_punto a = p[k], b = p[MIN(k + 1, t[i] - 1)];
            double vx = b.x - a.x, vy = b.y - a.y, l = vx * vx + vy * vy;
            double u = l > 0 ? fmin(fmax(((x - a.x) * vx + (y - a.y) * vy) / l, 0), 1) : 0;
            d = fmin(d, fmax(hypot(a.x + u * vx - x, a.y + u * vy - y) - grosor / 2, 0));
        }
    return d;
}

@end

static BOOL iguales(KVNota *a, KVNota *b) {
    return a == b || (a && b && a->color == b->color && [a mismoDibujo:b] && [a mismoTexto:b]);
}

/* Una anotación de principio a fin, aunque al guardarla cambie de sitio en el fichero. */
@interface KVFicha : NSObject {
@public
    __weak KVNotas *de;
    KVNota *antes; /* en el documento abierto; nil si no está */
    KVNota *ahora; /* como se quiere; nil si se ha borrado */
    int ident;
}
- (void)poner:(KVNota *)n;
@end

@interface KVNotas ()
- (void)poner:(KVNota *)n en:(KVFicha *)f;
@end

@implementation KVFicha
- (void)poner:(KVNota *)n { [de poner:n en:self]; }
- (BOOL)pendiente { return !iguales(antes, ahora); }
/* Hay que escribirla entera: no estaba, o tiene otros trazos. */
- (BOOL)nueva { return ahora && (!antes || ![antes mismoDibujo:ahora]); }
@end

/* ==================== Lo que se guarda ==================== */

@implementation KVEdicion {
@public
    NSMutableArray<KVFicha *> *_fichas;
    NSMutableArray *_como;             /* cada una, como se escribe; NSNull, borrada */
    NSMutableData *_nuevas, *_cambios, *_ids;
}

- (instancetype)init {
    if (!(self = [super init])) return nil;
    _fichas = [NSMutableArray new];
    _como = [NSMutableArray new];
    return self;
}

- (BOOL)vacia { return !campos.count && !_fichas.count; }
- (KVNota *)nota:(NSUInteger)i { return _como[i] == NSNull.null ? nil : _como[i]; }

- (void)mas:(KVFicha *)f {
    [_fichas addObject:f];
    [_como addObject:f->ahora ?: NSNull.null];
}

/* Los identificadores se miran al guardar: `_fichas` no se toca hasta que se acaba. */
- (kv_edicion)notas {
    _nuevas = [NSMutableData new];
    _cambios = [NSMutableData new];
    for (NSUInteger i = 0; i < _fichas.count; i++) {
        KVFicha *f = _fichas[i];
        KVNota *n = [self nota:i], *a = f->antes;
        BOOL nueva = n && (!a || ![a mismoDibujo:n]);
        if (nueva) {
            kv_nota_nueva q = {
                .pagina = n->pagina, .clase = n->clase, .color = MAX(n->color, 0), .opacidad = n->opacidad, .texto = n->texto.UTF8String, .autor = n->autor.UTF8String,
                .cuadros = n->cuadros.bytes, .n_cuadros = (int)(n->cuadros.length / sizeof(kv_cuad)), .caja = n->caja,
                .puntos = n->puntos.bytes, .tramos = n->tramos.bytes, .n_puntos = (int)(n->puntos.length / sizeof(kv_punto)),
                .n_tramos = (int)(n->tramos.length / sizeof(int)), .grosor = n->grosor};
            [_nuevas appendBytes:&q length:sizeof(q)];
        }
        if (!a) continue;
        kv_nota_cambio c = {.pagina = a->pagina, .id = f->ident, .borrar = !n || nueva, .color = -1};
        if (!c.borrar) {
            if (n->color != a->color) c.color = n->color;
            if (![n mismoTexto:a]) c.texto = n->texto.UTF8String ?: "";
        }
        [_cambios appendBytes:&c length:sizeof(c)];
    }
    kv_edicion e = {.nuevas = _nuevas.bytes, .n_nuevas = (int)(_nuevas.length / sizeof(kv_nota_nueva)),
                    .notas = _cambios.bytes, .n_notas = (int)(_cambios.length / sizeof(kv_nota_cambio))};
    _ids = [NSMutableData dataWithLength:((size_t)e.n_nuevas + 1) * sizeof(int)];
    e.ids = _ids.mutableBytes;
    return e;
}
@end

/* ==================== Dibujo ==================== */

/* Un bocadillo con tres renglones, en 20 x 20. */
static CGPathRef bocadillo(BOOL renglones) {
    static CGMutablePathRef c, r;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        c = CGPathCreateMutable();
        r = CGPathCreateMutable();
        CGPathMoveToPoint(c, NULL, 4, 1);
        CGPathAddLineToPoint(c, NULL, 16, 1);
        CGPathAddCurveToPoint(c, NULL, 17.7, 1, 19, 2.3, 19, 4);
        CGPathAddLineToPoint(c, NULL, 19, 11);
        CGPathAddCurveToPoint(c, NULL, 19, 12.7, 17.7, 14, 16, 14);
        CGPathAddLineToPoint(c, NULL, 10, 14);
        CGPathAddLineToPoint(c, NULL, 5, 19);
        CGPathAddLineToPoint(c, NULL, 5, 14);
        CGPathAddLineToPoint(c, NULL, 4, 14);
        CGPathAddCurveToPoint(c, NULL, 2.3, 14, 1, 12.7, 1, 11);
        CGPathAddLineToPoint(c, NULL, 1, 4);
        CGPathAddCurveToPoint(c, NULL, 1, 2.3, 2.3, 1, 4, 1);
        CGPathCloseSubpath(c);
        for (int i = 0; i < 3; i++) {
            CGPathMoveToPoint(r, NULL, 5, 4.7 + 2.8 * i);
            CGPathAddLineToPoint(r, NULL, i < 2 ? 15 : 11, 4.7 + 2.8 * i);
        }
    });
    return renglones ? r : c;
}

/* Suave y pasando por todos los puntos (Catmull-Rom). */
static void curva(CGMutablePathRef s, const kv_punto *v, int n) {
    if (n <= 0) return;
    CGPathMoveToPoint(s, NULL, v[0].x, v[0].y);
    if (n == 1) CGPathAddLineToPoint(s, NULL, v[0].x + 0.01, v[0].y);
    for (int i = 0; i + 1 < n; i++) {
        kv_punto o = v[MAX(i - 1, 0)], p = v[i], q = v[i + 1], u = v[MIN(i + 2, n - 1)];
        CGPathAddCurveToPoint(s, NULL, p.x + (q.x - o.x) / 6, p.y + (q.y - o.y) / 6, q.x - (u.x - p.x) / 6, q.y - (u.y - p.y) / 6, q.x, q.y);
    }
}

static int mezcla(KVNota *n) {
    int r = 0;
    for (int i = 16; i >= 0; i -= 8) r |= (int)lround(255 * (1 - n->opacidad) + (n->color >> i & 255) * n->opacidad) << i;
    return r;
}

/* Por lo que multiplica al papel un resaltado. */
static int multiplica(KVNota *n, kv_tema t) {
    int k = (int)kv_tema_color(t, (uint32_t)mezcla(n)), papel = (int)kv_tema_color(t, 0xFFFFFF), r = 0;
    for (int i = 16; i >= 0; i -= 8) r |= MIN(255, (k >> i & 255) * 255 / MAX(1, papel >> i & 255)) << i;
    return r;
}

/* `m`: de la página a la capa. Un color, -1: sin él. */
static CAShapeLayer *capa(CGPathRef p, CGAffineTransform m, int relleno, int trazo, double grosor) {
    CAShapeLayer *c = [CAShapeLayer layer];
    CGPathRef q = CGPathCreateCopyByTransformingPath(p, &m);
    c.path = q;
    CGPathRelease(q);
    c.zPosition = 1.5; /* entre las teselas y las marcas */
    c.fillColor = relleno < 0 ? NULL : KVColor((uint32_t)relleno).CGColor;
    if (trazo >= 0) {
        c.strokeColor = KVColor((uint32_t)trazo).CGColor;
        c.lineWidth = grosor * hypot(m.a, m.b);
        c.lineCap = kCALineCapRound;
        c.lineJoin = kCALineJoinRound;
    }
    return c;
}

static NSArray<CAShapeLayer *> *capasDe(KVNota *n, CGAffineTransform m, kv_tema t) {
    int color = (int)kv_tema_color(t, (uint32_t)MAX(n->color, 0));
    if (n->clase == KV_NOTA_ICONO) {
        int b = 0;
        for (int i = 16; i >= 0; i -= 8) b |= (int)((n->color >> i & 255) * 0.45) << i;
        b = (int)kv_tema_color(t, (uint32_t)b);
        m = CGAffineTransformScale(CGAffineTransformTranslate(m, n->caja.x0, n->caja.y0), (n->caja.x1 - n->caja.x0) / 20, (n->caja.y1 - n->caja.y0) / 20);
        return @[capa(bocadillo(NO), m, color, b, 1), capa(bocadillo(YES), m, -1, b, 1)];
    }
    CGMutablePathRef s = CGPathCreateMutable();
    CAShapeLayer *c;
    if (n->puntos) {
        const kv_punto *p = n->puntos.bytes;
        const int *k = n->tramos.bytes;
        for (size_t i = 0; i < n->tramos.length / sizeof(*k); p += k[i++]) curva(s, p, k[i]);
        c = capa(s, m, -1, color, n->grosor);
    } else {
        const kv_cuad *q = n->cuadros.bytes, *fin = q + n->cuadros.length / sizeof(*q);
        BOOL resalta = n->clase == KV_NOTA_RESALTADO, oscuro = kv_tema_es_oscuro(t);
        for (; q < fin; q++) { /* todos en un trazado: donde se tocan no se oscurece dos veces */
            CGPoint v[4];
            for (int k = 0; k < 4; k++) v[k] = CGPointMake(q->x[k], q->y[k]);
            if (!resalta) { /* una raya, como un rectángulo */
                double alto = fmin(hypot(v[0].x - v[3].x, v[0].y - v[3].y), hypot(v[1].x - v[2].x, v[1].y - v[2].y));
                double w = fmax(alto * 0.06, 0.5) / 2, z = n->clase == KV_NOTA_TACHADO ? 0.42 : 0.08;
                CGPoint a = {v[3].x + z * (v[0].x - v[3].x), v[3].y + z * (v[0].y - v[3].y)}, b = {v[2].x + z * (v[1].x - v[2].x), v[2].y + z * (v[1].y - v[2].y)};
                double l = fmax(hypot(b.x - a.x, b.y - a.y), 1e-6), nx = -(b.y - a.y) / l * w, ny = (b.x - a.x) / l * w;
                v[0] = CGPointMake(a.x + nx, a.y + ny);
                v[1] = CGPointMake(b.x + nx, b.y + ny);
                v[2] = CGPointMake(b.x - nx, b.y - ny);
                v[3] = CGPointMake(a.x - nx, a.y - ny);
            }
            CGPathAddLines(s, NULL, v, 4);
            CGPathCloseSubpath(s);
        }
        c = capa(s, m, !resalta ? color : oscuro ? (int)kv_tema_color(t, (uint32_t)mezcla(n)) : multiplica(n, t), -1, 0);
        if (resalta) c.compositingFilter = oscuro ? @"lightenBlendMode" : @"multiplyBlendMode";
    }
    CGPathRelease(s);
    if (n->clase != KV_NOTA_RESALTADO) c.opacity = n->opacidad;
    return @[c];
}

/* ==================== Piezas ==================== */

@interface KVPulsador : NSButton { @public void (^al)(void); } @end
@implementation KVPulsador
+ (instancetype)titulo:(NSString *)t imagen:(NSImage *)im al:(void (^)(void))al {
    KVPulsador *b = [self new];
    b->al = al;
    b.target = b;
    b.action = @selector(pulsado:);
    b.bezelStyle = NSBezelStyleRounded;
    b.title = t;
    if (im) { /* solo el dibujo: el nombre, para la ayuda y VoiceOver */
        b.bordered = NO;
        b.image = im;
        b.imagePosition = NSImageOnly;
        b.toolTip = b.accessibilityLabel = im.accessibilityDescription = t;
    }
    return b;
}
- (void)pulsado:(id)s { if (al) al(); }
@end

static NSString *nombreColor(int c) {
    if (c == CLAROS[0] || c == AMARILLA) return L(@"amarillo");
    if (c == CLAROS[1] || c == VIVOS[2]) return L(@"verde");
    if (c == CLAROS[3]) return L(@"rosa");
    if (c == VIVOS[1]) return L(@"rojo");
    return c == VIVOS[3] ? L(@"negro") : L(@"azul");
}

static NSImage *circulo(int color, double lado, BOOL puesto) {
    NSImage *im = [NSImage imageWithSize:NSMakeSize(lado, lado) flipped:NO drawingHandler:^BOOL(NSRect r) {
        [KVColor((uint32_t)color) setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r, 3, 3)] fill];
        [(puesto ? NSColor.labelColor : [NSColor.labelColor colorWithAlphaComponent:.3]) setStroke];
        NSBezierPath *b = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r, puesto ? 1 : 3, puesto ? 1 : 3)];
        b.lineWidth = puesto ? 2 : 1;
        [b stroke];
        return YES;
    }];
    im.accessibilityDescription = nombreColor(color);
    return im;
}

/* Una fila de colores en la que se elige uno. */
static NSStackView *colores(const int v[4], int puesto, void (^al)(int)) {
    NSStackView *fila = [NSStackView new];
    fila.spacing = 8;
    for (int i = 0; i < 4; i++) {
        int c = v[i];
        __weak NSStackView *f = fila;
        KVPulsador *b = [KVPulsador titulo:nombreColor(c) imagen:circulo(c, 24, c == puesto) al:^{
            for (KVPulsador *x in f.arrangedSubviews) {
                BOOL este = x.tag == c;
                x.image = circulo((int)x.tag, 24, este);
                x.state = este;
            }
            al(c);
        }];
        [b setButtonType:NSButtonTypeRadio];
        b.imagePosition = NSImageOnly;
        ((NSButtonCell *)b.cell).highlightsBy = ((NSButtonCell *)b.cell).showsStateBy = NSNoCellMask;
        b.image = circulo(c, 24, c == puesto);
        b.tag = c;
        b.state = c == puesto;
        [fila addArrangedSubview:b];
    }
    return fila;
}

void KVNotasColores(NSMenu *m, NSString *tecla) {
    for (int i = 0; i < 4; i++) {
        NSMenuItem *x = [m addItemWithTitle:[NSString stringWithFormat:L(@"Resaltar en %@"), nombreColor(CLAROS[i])] action:@selector(resaltar:) keyEquivalent:i ? @"" : tecla];
        if (!i) x.keyEquivalentModifierMask = NSEventModifierFlagShift | NSEventModifierFlagCommand;
        x.tag = i;
        x.image = circulo(CLAROS[i], 16, NO);
        x.image.accessibilityDescription = nil; /* ya lo dice el título */
    }
}

/* Donde se escribe una nota. Intro cambia de línea; ⌘ Intro acaba. */
@interface KVEscrito : NSTextView { @public __weak NSButton *hecho, *cancelar; } @end
@implementation KVEscrito
- (void)drawRect:(NSRect)r {
    [super drawRect:r];
    if (self.string.length) return;
    NSPoint p = self.textContainerOrigin;
    [L(@"Escribe aquí") drawAtPoint:NSMakePoint(p.x + self.textContainer.lineFragmentPadding, p.y)
                     withAttributes:@{NSFontAttributeName: self.font, NSForegroundColorAttributeName: NSColor.placeholderTextColor}];
}
- (void)didChangeText { [super didChangeText]; self.needsDisplay = YES; }
- (void)cancelOperation:(id)s { [cancelar performClick:s]; }
- (BOOL)performKeyEquivalent:(NSEvent *)e {
    if (KVTecla(e) != 13 || !(e.modifierFlags & NSEventModifierFlagCommand)) return [super performKeyEquivalent:e];
    [hecho performClick:nil];
    return YES;
}
@end

/* Las capas de una hoja a la vista. */
@interface KVHojaNotas : NSObject { @public NSMutableArray<CAShapeLayer *> *capas; NSUInteger version; CGRect caja; int giro; kv_tema tema; } @end
@implementation KVHojaNotas @end

/* Las de una página, para no volver a juntarlas. */
@interface KVListaNotas : NSObject { @public KVDatos *datos; NSUInteger version; NSArray<KVNota *> *leidas, *todas; } @end
@implementation KVListaNotas @end

/* ==================== KVNotas ==================== */

static BOOL goma;

@implementation KVNotas {
    __weak KVLienzo *_lienzo;
    NSMutableArray<KVFicha *> *_fichas;
    KVFicha *_dibujo;                    /* la del último trazo, mientras se sigue dibujando */
    NSUInteger _version;
    BOOL _vaAAsentar;
    KVNota *_mostrar;                    /* lo que ha cambiado al deshacer */

    NSMutableDictionary<NSNumber *, KVListaNotas *> *_listas;
    NSMutableDictionary<NSNumber *, KVHojaNotas *> *_hojas;
    NSArray<KVNota *> *_recientes;       /* guardadas, pero la página aún no las enseña */
    BOOL _hayEncima;

    NSString *_aspecto;                  /* qué cambios de las que ya estaban lleva la copia que se está dibujando */
    BOOL _preparando;
    NSUInteger _turno;                   /* cambia con el documento */

    KVModo _modo;
    int _color;
    NSView *_barra;
    KVPulsador *_deshacer, *_rehacer;

    BOOL _pulsado, _borra;
    int _pagina;                         /* en la que empezó el trazo */
    NSMutableData *_tramo;
    kv_punto _ultimo;
    CAShapeLayer *_tinta;

    NSPopover *_globo;
}

- (instancetype)initEn:(KVLienzo *)l {
    if (!(self = [super init])) return nil;
    _lienzo = l;
    _fichas = [NSMutableArray new];
    _listas = [NSMutableDictionary new];
    _hojas = [NSMutableDictionary new];
    _aspecto = @"";
    _color = VIVOS[0];
    return self;
}

- (KVVisor *)visor { return _lienzo.visor; }
- (BOOL)activo { return _modo != ModoLeer; }
- (BOOL)abierta { return _globo.shown; }

/* ---------- las que hay ---------- */

- (NSArray<KVNota *> *)de:(int)p {
    KVDatos *d = [_lienzo datos:p];
    KVListaNotas *l = _listas[@(p)];
    if (l && l->datos == d && l->version == _version) return l->todas;
    if (!l || l->datos != d) {
        if (_listas.count > 32) [_listas removeAllObjects];
        _listas[@(p)] = l = [KVListaNotas new];
        l->datos = d;
        NSMutableArray *v = [NSMutableArray new];
        for (int i = 0; i < d.nNotas; i++) [v addObject:[KVNota de:&d.notas[i] pagina:p]];
        l->leidas = v;
    }
    l->version = _version;
    NSMutableDictionary<NSNumber *, KVFicha *> *suyas = [NSMutableDictionary new];
    for (KVFicha *f in _fichas) if (f->antes && f->ident > 0 && f->antes->pagina == p) suyas[@(f->ident)] = f;
    NSMutableArray *v = [NSMutableArray new];
    for (KVNota *n in l->leidas) {
        KVFicha *f = n->ident > 0 ? suyas[@(n->ident)] : nil;
        if (f && f->ahora && !f->ahora->fecha) f->ahora->fecha = n->fecha; /* la que se le ha puesto al guardarla */
        KVNota *q = f ? f->ahora : n;
        if (q) [v addObject:q];
    }
    for (KVFicha *f in _fichas) if (!f->antes && f->ahora && f->ahora->pagina == p) [v addObject:f->ahora];
    return l->todas = v;
}

/* nil si no se puede cambiar. */
- (KVFicha *)fichaDe:(KVNota *)n {
    for (KVFicha *f in _fichas) if (f->ahora == n) return f;
    if (n->ident <= 0 || !self.visor.fichero.editable) return nil;
    KVFicha *f = [KVFicha new];
    f->de = self;
    f->antes = f->ahora = n;
    f->ident = n->ident;
    [_fichas addObject:f];
    return f;
}

- (KVNota *)en:(int)pag x:(double)x y:(double)y margen:(double)d vale:(BOOL (^)(KVNota *))vale {
    KVNota *mejor = nil;
    for (KVNota *n in [self de:pag]) { /* si varias se tapan, la última, que es la de encima */
        double q = n->caja.x1 > n->caja.x0 && n->caja.y1 > n->caja.y0 ? [n distancia:x :y] : INFINITY;
        if (q > d || !vale(n)) continue;
        mejor = n;
        d = q;
    }
    return mejor;
}

- (KVNota *)notaEn:(NSPoint)p {
    int pag;
    float x, y;
    if (![self.visor punto:p enPagina:&pag x:&x y:&y]) return nil;
    BOOL si = self.visor.fichero.editable;
    return [self en:pag x:x y:y margen:3 / kv_vista_zoom_actual(self.visor.vista) vale:^BOOL(KVNota *n) {
        return n->texto.length || (si && [self fichaExiste:n]);
    }];
}
- (BOOL)fichaExiste:(KVNota *)n {
    if (n->ident > 0) return YES;
    for (KVFicha *f in _fichas) if (f->ahora == n) return YES;
    return NO;
}

/* ---------- cambiar ---------- */

- (BOOL)sePuede {
    KVVisor *v = self.visor;
    if (!v.fichero) return NO;
    if (!v.fichero.editable) [v.delegado visor:v aviso:L(@"Este documento está protegido y no se puede modificar.")];
    return v.fichero.editable;
}

- (void)paso:(NSString *)nombre hacer:(void (^)(void))hacer {
    NSUndoManager *u = _lienzo.undoManager;
    [u beginUndoGrouping];
    hacer();
    [u setActionName:nombre];
    [u endUndoGrouping];
}

- (void)poner:(KVNota *)n en:(KVFicha *)f {
    NSUndoManager *u = _lienzo.undoManager;
    KVNota *antes = f->ahora;
    [u beginUndoGrouping];
    [[u prepareWithInvocationTarget:f] poner:antes];
    [u endUndoGrouping];
    f->ahora = n;
    if (u.undoing || u.redoing) { /* que se vea qué ha cambiado; si es en varias páginas, la primera */
        KVNota *q = n ?: antes;
        if (!_mostrar || q->pagina < _mostrar->pagina) _mostrar = q;
    }
    [self cambio];
}

- (KVFicha *)anadir:(KVNota *)n {
    KVFicha *f = [KVFicha new];
    f->de = self;
    [_fichas addObject:f];
    [self poner:n en:f];
    return f;
}

- (void)marcar:(kv_nota_clase)k color:(int)rgb cuadros:(NSDictionary<NSNumber *, NSData *> *)d texto:(NSString *)t nombre:(NSString *)nombre {
    if (!d.count) { NSBeep(); return; }
    _dibujo = nil;
    [self paso:nombre hacer:^{
        for (NSNumber *p in [d.allKeys sortedArrayUsingSelector:@selector(compare:)])
            [self anadir:[KVNota marca:k pagina:p.intValue color:rgb cuadros:d[p] texto:t]];
    }];
    KVAnunciar(k == KV_NOTA_RESALTADO ? L(@"Resaltado") : k == KV_NOTA_SUBRAYADO ? L(@"Subrayado") : L(@"Tachado"));
}

- (void)cambiar:(KVFicha *)f color:(int)rgb texto:(NSString *)t nombre:(NSString *)nombre {
    KVNota *n = [f->ahora conColor:rgb texto:t.length ? t : nil];
    _dibujo = nil;
    if (f->ahora && !iguales(n, f->ahora)) [self paso:nombre hacer:^{ [self poner:n en:f]; }];
}

- (void)borrar:(KVFicha *)f {
    if (f->ahora) [self paso:L(@"Borrar") hacer:^{ [self poner:nil en:f]; }];
}

/* Varios cambios seguidos cuentan como uno. */
- (void)cambio {
    _version++;
    if (_vaAAsentar) return;
    _vaAAsentar = YES;
    dispatch_async(dispatch_get_main_queue(), ^{ [self asentar]; });
}

- (void)asentar {
    KVVisor *v = self.visor;
    KVNota *n = _mostrar;
    _vaAAsentar = NO;
    _mostrar = nil;
    _hayEncima = _recientes.count > 0;
    for (KVFicha *f in _fichas) _hayEncima |= f.nueva;
    if (!v.vista) return;
    if (n) [v mostrarPagina:n->pagina caja:n->caja tapa:NSZeroRect];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [self colocar];
    [CATransaction commit];
    [self renovar];
    NSAccessibilityPostNotification(_lienzo, NSAccessibilityLayoutChangedNotification);
}

/* ---------- guardar ---------- */

- (KVEdicion *)edicion {
    KVEdicion *e = [KVEdicion new];
    _dibujo = nil; /* lo que se dibuje ahora ya es otra */
    for (KVFicha *f in _fichas) if (f.pendiente) [e mas:f];
    return e;
}

- (void)guardadas:(KVEdicion *)e {
    const int *ids = e->_ids.bytes;
    NSMutableArray *v = [NSMutableArray new];
    for (NSUInteger i = 0; i < e->_fichas.count; i++) {
        KVFicha *f = e->_fichas[i];
        KVNota *n = [e nota:i], *a = f->antes;
        BOOL nueva = n && (!a || ![a mismoDibujo:n]);
        if (nueva) { f->ident = *ids++; [v addObject:n]; }
        else if (!n) f->ident = 0;
        f->antes = n;
        /* una que solo estaba en el fichero no se puede volver a crear */
        if (!n && !a.completa) [_lienzo.undoManager removeAllActionsWithTarget:f];
    }
    _recientes = v;
    [self cambio];
}

- (void)dibujoListo {
    if (!_recientes.count) return;
    _recientes = nil;
    _version++;
    _hayEncima = NO;
    for (KVFicha *f in _fichas) _hayEncima |= f.nueva;
    [self colocar]; /* en el mismo fotograma en que cambia la página */
}

- (void)olvidar {
    for (KVFicha *f in _fichas) [_lienzo.undoManager removeAllActionsWithTarget:f];
    [_fichas removeAllObjects];
    _dibujo = nil;
    [self cambio];
}

- (void)documentoCambiado:(BOOL)recarga {
    _turno++;
    _aspecto = @"";
    [_listas removeAllObjects];
    [self cerrarFicha];
    if (!recarga) {
        [self modo:ModoLeer];
        [self olvidar];
        _recientes = nil;
    }
    [self cambio];
}

/* ---------- las que ya estaban: una copia del documento con sus cambios ---------- */

- (NSString *)aspectoDe:(KVEdicion *)e {
    NSMutableString *s = [NSMutableString new];
    for (KVFicha *f in _fichas) {
        KVNota *a = f->antes, *n = f->ahora;
        if (!a) continue;
        if (!n || f.nueva) [s appendFormat:@"-%d ", f->ident];
        else if (n->color != a->color || (n->clase == KV_NOTA_TEXTO && ![n mismoTexto:a])) [s appendFormat:@"%d=%d %@ ", f->ident, n->color, n->clase == KV_NOTA_TEXTO ? n->texto : @""];
        else continue;
        KVFicha *q = [KVFicha new]; /* sin los trazos nuevos, que ya van encima */
        q->antes = a;
        q->ahora = f.nueva ? nil : n;
        q->ident = f->ident;
        [e mas:q];
    }
    return s;
}

- (void)renovar {
    KVVisor *v = self.visor;
    KVFichero *f = v.fichero;
    KVEdicion *e = [KVEdicion new];
    NSString *a = [self aspectoDe:e];
    if (_preparando || !f || [a isEqual:_aspecto]) return;
    if (!a.length) {
        _aspecto = a;
        [v dibujarCon:f];
        return;
    }
    _preparando = YES;
    NSUInteger t = _turno;
    __weak KVNotas *yo = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSURL *u = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingString:@".pdf"]];
        kv_err err = [f guardar:e en:u];
        KVFichero *copia = err == KV_OK ? [KVFichero abrir:u como:f error:&err] : nil;
        [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo preparada:copia aspecto:a turno:t error:err]; });
    });
}

- (void)preparada:(KVFichero *)copia aspecto:(NSString *)a turno:(NSUInteger)t error:(kv_err)err {
    KVVisor *v = self.visor;
    _preparando = NO;
    if (t == _turno && [a isEqual:[self aspectoDe:nil]]) {
        _aspecto = a;
        if (copia) [v dibujarCon:copia];
        else [v.delegado visor:v aviso:err == KV_E_LETRA ? L(@"Algún texto lleva caracteres que no se pueden escribir en este documento.")
                                                        : L(@"El documento está dañado en alguna parte y no se han podido aplicar los cambios.")];
    }
    [self renovar]; /* si entre tanto ha cambiado algo más */
}

/* ---------- dibujo encima de la página ---------- */

/* De puntos de la página a los de su hoja. NO si no está a la vista. */
- (BOOL)matriz:(CGAffineTransform *)m pagina:(int)p hoja:(const KVHoja **)de {
    KVVisor *v = self.visor;
    for (int i = 0; i < v.nHojas; i++) {
        const KVHoja *h = &v.hojas[i];
        if (h->pagina != p) continue;
        CGPoint o = [v puntoX:0 y:0 enHoja:h], a = [v puntoX:100 y:0 enHoja:h], b = [v puntoX:0 y:100 enHoja:h];
        *m = CGAffineTransformMake((a.x - o.x) / 100, (a.y - o.y) / 100, (b.x - o.x) / 100, (b.y - o.y) / 100, o.x - h->caja.origin.x, o.y - h->caja.origin.y);
        *de = h;
        return YES;
    }
    return NO;
}

- (void)colocar {
    KVVisor *v = self.visor;
    if (_tramo) [self pintarTramo];
    if (!v.vista || (!_hayEncima && !_hojas.count)) return;
    int giro = kv_vista_giro_actual(v.vista);
    NSMutableSet *sobran = [NSMutableSet setWithArray:_hojas.allKeys];
    for (int i = 0; i < v.nHojas; i++) {
        CGAffineTransform m;
        const KVHoja *h;
        NSNumber *k = @(v.hojas[i].pagina);
        KVHojaNotas *s = _hojas[k];
        [sobran removeObject:k];
        if (s && s->version == _version && s->giro == giro && s->tema == v.tema && CGSizeEqualToSize(s->caja.size, v.hojas[i].caja.size)) {
            if (!CGRectEqualToRect(s->caja, v.hojas[i].caja)) for (CALayer *c in s->capas) c.frame = v.hojas[i].caja;
            s->caja = v.hojas[i].caja;
            continue;
        }
        if (!s) _hojas[k] = s = [KVHojaNotas new];
        [s->capas makeObjectsPerformSelector:@selector(removeFromSuperlayer)];
        s->capas = [NSMutableArray new];
        s->version = _version;
        s->giro = giro;
        s->tema = v.tema;
        s->caja = v.hojas[i].caja;
        if (!_hayEncima || ![self matriz:&m pagina:k.intValue hoja:&h]) continue;
        NSMutableArray<KVNota *> *notas = [NSMutableArray new];
        for (KVNota *n in _recientes) if (n->pagina == h->pagina) [notas addObject:n];
        for (KVFicha *f in _fichas) if (f.nueva && f->ahora->pagina == h->pagina) [notas addObject:f->ahora];
        for (KVNota *n in notas)
            for (CAShapeLayer *c in capasDe(n, m, v.tema)) {
                c.frame = h->caja;
                c.contentsScale = v.escala;
                [_lienzo.layer addSublayer:c];
                [s->capas addObject:c];
            }
    }
    for (NSNumber *k in sobran) {
        [_hojas[k]->capas makeObjectsPerformSelector:@selector(removeFromSuperlayer)];
        [_hojas removeObjectForKey:k];
    }
}

/* ---------- a mano ---------- */

+ (void)goma:(BOOL)si { goma = si; }

- (BOOL)aPagina:(NSPoint)p punto:(kv_punto *)q {
    CGAffineTransform m;
    const KVHoja *h;
    float w, a;
    if (![self matriz:&m pagina:_pagina hoja:&h]) return NO;
    CGPoint r = CGPointApplyAffineTransform(CGPointMake(p.x - h->caja.origin.x, p.y - h->caja.origin.y), CGAffineTransformInvert(m));
    kv_doc_tam(self.visor.fichero.doc, _pagina, &w, &a);
    *q = (kv_punto){(float)fmin(fmax(r.x, 0), w), (float)fmin(fmax(r.y, 0), a)}; /* fuera de la página no se dibuja */
    return YES;
}

- (void)punto:(NSPoint)p fin:(BOOL)fin {
    kv_punto q;
    double zoom = kv_vista_zoom_actual(self.visor.vista);
    if (![self aPagina:p punto:&q]) return;
    if (_borra) {
        KVNota *n = [self en:_pagina x:q.x y:q.y margen:6 / zoom vale:^BOOL(KVNota *x) { return x->clase == KV_NOTA_TRAZO && x->puntos && [self fichaExiste:x]; }];
        KVFicha *f = n ? [self fichaDe:n] : nil;
        if (f) [self borrar:f];
        return;
    }
    _ultimo = q;
    const kv_punto *v = _tramo.bytes;
    size_t n = _tramo.length / sizeof(q);
    /* los que están demasiado cerca se juntan: de ahí sale una curva suave */
    double d = n ? hypot(q.x - v[n - 1].x, q.y - v[n - 1].y) : INFINITY;
    if (d >= 2.5 / zoom || (fin && d > 0)) [_tramo appendBytes:&q length:sizeof(q)];
}

- (void)pintarTramo {
    CGAffineTransform m;
    const KVHoja *h;
    if (![self matriz:&m pagina:_pagina hoja:&h]) return;
    NSMutableData *v = [_tramo mutableCopy];
    [v appendBytes:&_ultimo length:sizeof(_ultimo)]; /* hasta donde está la punta */
    CGMutablePathRef s = CGPathCreateMutable();
    curva(s, v.bytes, (int)(v.length / sizeof(kv_punto)));
    CAShapeLayer *c = capa(s, m, -1, (int)kv_tema_color(self.visor.tema, (uint32_t)_color), GROSOR);
    CGPathRelease(s);
    c.frame = h->caja;
    c.contentsScale = self.visor.escala;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [_tinta removeFromSuperlayer];
    [_lienzo.layer addSublayer:_tinta = c];
    [CATransaction commit];
}

- (void)soltarTramo {
    if (_pulsado) NSEvent.mouseCoalescingEnabled = YES;
    _pulsado = NO;
    _tramo = nil;
    [_tinta removeFromSuperlayer];
    _tinta = nil;
}

/* Los trazos seguidos, del mismo color y en la misma página son una sola anotación, pero se deshacen de uno en uno. */
- (void)trazar:(NSData *)v {
    KVFicha *f = _dibujo;
    KVNota *n = !f || f->antes ? nil : f->ahora;
    BOOL sigue = n && n->pagina == _pagina && n->color == _color;
    [self paso:L(@"Dibujar") hacer:^{
        if (sigue) [self poner:[n conTramo:v] en:f];
        else self->_dibujo = [self anadir:[KVNota trazo:self->_pagina color:self->_color tramo:v]];
    }];
}

- (BOOL)raton:(NSEvent *)e {
    KVVisor *v = self.visor;
    if (e.type == NSEventTypeLeftMouseDown) [self cerrarFicha];
    if (!self.activo) return NO;
    NSPoint p = [_lienzo convertPoint:e.locationInWindow fromView:nil];
    float x, y;
    if (_modo == ModoPoner) {
        int pag;
        if (e.type == NSEventTypeLeftMouseUp && [v punto:p enPagina:&pag x:&x y:&y]) [self notaEn:pag x:x y:y];
        return YES;
    }
    if (e.type == NSEventTypeLeftMouseDown) {
        [self soltarTramo];
        if (![v punto:p enPagina:&_pagina x:&x y:&y]) return YES;
        NSEvent.mouseCoalescingEnabled = NO; /* todos los puntos que dé el ratón o la tableta */
        _pulsado = YES;
        if (e.subtype == NSEventSubtypeTabletProximity) goma = e.pointingDeviceType == NSPointingDeviceTypeEraser;
        _borra = goma;
        if (!_borra) _tramo = [NSMutableData new];
    }
    if (!_pulsado) return YES;
    BOOL fin = e.type == NSEventTypeLeftMouseUp;
    [self punto:p fin:fin];
    if (!fin) {
        if (_tramo) [self pintarTramo];
        return YES;
    }
    NSData *t = _tramo;
    if (t.length) [self trazar:t];
    [CATransaction begin]; /* el trazo hecho sustituye al que se estaba haciendo en el mismo fotograma */
    [CATransaction setDisableActions:YES];
    [self soltarTramo];
    _hayEncima |= t.length > 0;
    [self colocar];
    [CATransaction commit];
    return YES;
}

- (BOOL)tecla:(NSEvent *)e {
    if (!self.activo) return NO;
    unichar c = KVTecla(e);
    if (c == 27) { [self modo:ModoLeer]; return YES; }
    if (c != 13 || _modo != ModoPoner) return NO;
    /* sin ratón: en el centro de lo que se ve */
    int pag;
    float x, y;
    NSRect r = _lienzo.visibleRect;
    if ([self.visor punto:NSMakePoint(NSMidX(r), NSMidY(r)) enPagina:&pag x:&x y:&y]) [self notaEn:pag x:x y:y];
    return YES;
}

- (BOOL)cursorEn:(NSPoint)p {
    if (!self.activo) return NO;
    if (NSPointInRect([_barra.superview convertPoint:p fromView:_lienzo], _barra.frame)) [NSCursor.arrowCursor set];
    else [NSCursor.crosshairCursor set];
    return YES;
}

/* ---------- modos y su barra ---------- */

- (void)modo:(KVModo)m {
    if (m == _modo) return;
    [self soltarTramo];
    [_barra removeFromSuperview];
    _barra = nil;
    _deshacer = _rehacer = nil;
    _dibujo = nil;
    _modo = m;
    [NSNotificationCenter.defaultCenter removeObserver:self];
    if (m == ModoLeer) { [NSCursor.arrowCursor set]; return; }
    [self cerrarFicha];
    [_lienzo quitarSeleccion];
    [_lienzo.window makeFirstResponder:_lienzo];
    [NSCursor.crosshairCursor set];

    static dispatch_once_t una;
    dispatch_once(&una, ^{ /* acercar el lápiz o su goma a la tableta */
        [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskTabletProximity handler:^NSEvent *(NSEvent *e) {
            goma = e.enteringProximity && e.pointingDeviceType == NSPointingDeviceTypeEraser;
            return e;
        }];
    });
    __weak KVNotas *yo = self;
    NSStackView *b;
    NSImage *(^simbolo)(NSString *) = ^(NSString *s) { return [NSImage imageWithSystemSymbolName:s accessibilityDescription:nil]; };
    if (m == ModoLapiz) {
        b = colores(VIVOS, _color, ^(int c) { [yo color:c]; });
        [b setCustomSpacing:16 afterView:b.arrangedSubviews.lastObject];
        [b addArrangedSubview:_deshacer = [KVPulsador titulo:L(@"Deshacer") imagen:simbolo(@"arrow.uturn.backward") al:^{ [yo.lienzo undo:nil]; }]];
        [b addArrangedSubview:_rehacer = [KVPulsador titulo:L(@"Rehacer") imagen:simbolo(@"arrow.uturn.forward") al:^{ [yo.lienzo redo:nil]; }]];
        [b setCustomSpacing:14 afterView:_rehacer];
        [b addArrangedSubview:[KVPulsador titulo:L(@"Hecho") imagen:nil al:^{ [yo modo:ModoLeer]; }]];
        for (NSNotificationName n in @[NSUndoManagerDidCloseUndoGroupNotification, NSUndoManagerDidUndoChangeNotification, NSUndoManagerDidRedoChangeNotification])
            [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(refrescar) name:n object:_lienzo.undoManager];
        [self refrescar];
    } else {
        b = [NSStackView stackViewWithViews:@[[NSTextField labelWithString:L(@"Pulsa donde quieras la nota")], [KVPulsador titulo:L(@"Cancelar") imagen:nil al:^{ [yo modo:ModoLeer]; }]]];
        b.spacing = 12;
        KVAnunciar(L(@"Pulsa donde quieras la nota"));
    }
    b.edgeInsets = NSEdgeInsetsMake(6, 12, 6, 10);
    NSView *en = self.visor.superview;
    _barra = KVCristal(b, 20);
    [en addSubview:_barra];
    [NSLayoutConstraint activateConstraints:@[
        [b.heightAnchor constraintEqualToConstant:40],
        [_barra.centerXAnchor constraintEqualToAnchor:en.centerXAnchor],
        [_barra.bottomAnchor constraintEqualToAnchor:en.bottomAnchor constant:-62]]]; /* encima del indicador de página */
}

- (KVLienzo *)lienzo { return _lienzo; }
- (void)color:(int)c { _color = c; }
- (void)refrescar {
    _deshacer.enabled = _lienzo.undoManager.canUndo;
    _rehacer.enabled = _lienzo.undoManager.canRedo;
}

/* ---------- escribir ---------- */

/* Lo escrito, recortado por los lados. Un clic fuera no tira lo escrito. */
- (void)escribir:(NSString *)titulo texto:(NSString *)texto listo:(void (^)(NSString *))listo {
    NSScrollView *s = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 300, 110)];
    KVEscrito *t = [[KVEscrito alloc] initWithFrame:NSMakeRect(0, 0, 300, 110)];
    s.borderType = NSBezelBorder;
    s.hasVerticalScroller = YES;
    s.documentView = t;
    t.autoresizingMask = NSViewWidthSizable;
    t.verticallyResizable = YES;
    t.richText = NO;
    t.allowsUndo = YES;
    t.font = [NSFont systemFontOfSize:13];
    t.textContainerInset = NSMakeSize(2, 5);
    t.string = texto ?: @"";
    t.accessibilityLabel = titulo;
    t.accessibilityPlaceholderValue = L(@"Escribe aquí");
    NSAlert *a = [NSAlert new];
    a.icon = [NSImage imageWithSystemSymbolName:@"note.text" accessibilityDescription:nil];
    a.messageText = titulo;
    a.accessoryView = s;
    t->hecho = [a addButtonWithTitle:L(@"Hecho")];
    t->cancelar = [a addButtonWithTitle:L(@"Cancelar")];
    t->cancelar.keyEquivalent = @"\033";
    a.window.initialFirstResponder = t;
    [a beginSheetModalForWindow:_lienzo.window completionHandler:^(NSModalResponse r) {
        if (r == NSAlertFirstButtonReturn) listo([t.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]);
    }];
}

- (void)notaEn:(int)pag x:(float)x y:(float)y {
    float w, h;
    kv_doc_tam(self.visor.fichero.doc, pag, &w, &h);
    [self modo:ModoLeer];
    [self escribir:L(@"Nota") texto:nil listo:^(NSString *t) {
        if (t.length) [self paso:L(@"Añadir una nota") hacer:^{ [self anadir:[KVNota icono:pag x:x y:y ancho:w alto:h texto:t]]; }];
    }];
}

/* ---------- la ficha de una ---------- */

- (void)cerrarFicha {
    [_globo close];
    _globo = nil;
}

- (void)pulsar:(NSPoint)p {
    KVNota *n = [self notaEn:p];
    if (n) [self abrir:n];
}

- (void)abrir:(KVNota *)n {
    KVVisor *v = self.visor;
    KVFicha *f = [self fichaDe:n];
    CGAffineTransform m;
    const KVHoja *h;
    [self cerrarFicha];
    if (![self matriz:&m pagina:n->pagina hoja:&h]) { /* se llega con VoiceOver a una que no se ve */
        [v mostrarPagina:n->pagina caja:n->caja tapa:NSZeroRect];
        if (![self matriz:&m pagina:n->pagina hoja:&h]) return;
    }
    enum { ANCHO = 260, ALTO = 240 };
    NSStackView *l = [NSStackView new];
    l.orientation = NSUserInterfaceLayoutOrientationVertical;
    l.alignment = NSLayoutAttributeLeading;
    l.spacing = 4;
    l.edgeInsets = NSEdgeInsetsMake(14, 16, 14, 16);
    NSTextField *t = [NSTextField wrappingLabelWithString:n.nombre];
    t.font = [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold];
    t.selectable = NO;
    t.preferredMaxLayoutWidth = ANCHO;
    [l addArrangedSubview:t];
    NSDateFormatter *lee = [NSDateFormatter new];
    lee.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    lee.dateFormat = @"yyyy-MM-dd";
    NSDate *dia = n->fecha.length >= 10 ? [lee dateFromString:[n->fecha substringToIndex:10]] : nil;
    if (dia) {
        t = [NSTextField labelWithString:[NSDateFormatter localizedStringFromDate:dia dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterNoStyle]];
        t.font = [NSFont systemFontOfSize:11];
        t.textColor = NSColor.secondaryLabelColor;
        [l addArrangedSubview:t];
    }
    if (n->texto.length) {
        t = [NSTextField wrappingLabelWithString:n->texto];
        t.font = [NSFont systemFontOfSize:13];
        t.preferredMaxLayoutWidth = ANCHO;
        [l setCustomSpacing:10 afterView:l.arrangedSubviews.lastObject];
        NSSize tam = [t sizeThatFits:NSMakeSize(ANCHO, 1e5)];
        [t.widthAnchor constraintEqualToConstant:ceil(tam.width)].active = tam.height <= ALTO;
        if (tam.height > ALTO) {
            NSScrollView *s = [NSScrollView new];
            t.frame = NSMakeRect(0, 0, ANCHO, tam.height);
            t.translatesAutoresizingMaskIntoConstraints = YES;
            s.documentView = t;
            s.hasVerticalScroller = YES;
            s.drawsBackground = NO;
            [l addArrangedSubview:s];
            [NSLayoutConstraint activateConstraints:@[[s.widthAnchor constraintEqualToConstant:ANCHO], [s.heightAnchor constraintEqualToConstant:ALTO]]];
        } else {
            [l addArrangedSubview:t];
        }
    }
    __weak KVNotas *yo = self;
    if (f) {
        BOOL claro = n->clase == KV_NOTA_RESALTADO || n->clase == KV_NOTA_ICONO;
        int c[4];
        memcpy(c, claro ? CLAROS : VIVOS, sizeof(c));
        if (n->clase == KV_NOTA_ICONO) c[0] = AMARILLA;
        if (n->clase == KV_NOTA_SUBRAYADO || n->clase == KV_NOTA_TACHADO) c[0] = SUBRAYAR;
        [l setCustomSpacing:12 afterView:l.arrangedSubviews.lastObject];
        if (n->recolorea) {
            [l addArrangedSubview:colores(c, n->color, ^(int k) {
                [yo cerrarFicha];
                [yo cambiar:f color:k texto:f->ahora->texto nombre:L(@"Color")];
            })];
            [l setCustomSpacing:12 afterView:l.arrangedSubviews.lastObject];
        }
        KVPulsador *borrar = [KVPulsador titulo:L(@"Borrar") imagen:nil al:^{
            [yo cerrarFicha];
            [yo borrar:f];
        }];
        KVPulsador *editar = [KVPulsador titulo:n->texto.length ? L(@"Editar") : L(@"Comentar") imagen:nil al:^{ [yo editar:f]; }];
        [l addArrangedSubview:[NSStackView stackViewWithViews:@[borrar, editar]]];
    }
    NSViewController *c = [NSViewController new];
    c.view = l;
    for (NSView *x in l.arrangedSubviews) [x.trailingAnchor constraintLessThanOrEqualToAnchor:l.trailingAnchor constant:-16].active = YES;
    l.frame = (NSRect){.size = l.fittingSize};
    _globo = [NSPopover new];
    _globo.contentViewController = c;
    _globo.contentSize = l.frame.size;
    _globo.behavior = KVEnPrueba() ? NSPopoverBehaviorApplicationDefined : NSPopoverBehaviorTransient;
    _globo.animates = !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    CGRect r = CGRectApplyAffineTransform(CGRectMake(n->caja.x0, n->caja.y0, n->caja.x1 - n->caja.x0, n->caja.y1 - n->caja.y0), m);
    r = CGRectIntersection(CGRectOffset(r, h->caja.origin.x, h->caja.origin.y), _lienzo.visibleRect);
    if (CGRectIsNull(r)) r = CGRectMake(NSMidX(_lienzo.visibleRect), NSMidY(_lienzo.visibleRect), 1, 1);
    [_globo showRelativeToRect:r ofView:_lienzo preferredEdge:NSMaxYEdge];
}

- (void)editar:(KVFicha *)f {
    KVNota *n = f->ahora;
    [self cerrarFicha];
    if (!n) return;
    BOOL escrito = n->clase == KV_NOTA_TEXTO;
    [self escribir:escrito ? L(@"Texto añadido") : L(@"Comentario") texto:n->texto listo:^(NSString *t) {
        if (!f->ahora) return;
        if (!t.length && escrito) [self borrar:f]; /* no queda nada que ver */
        else [self cambiar:f color:f->ahora->color texto:t nombre:n->texto.length ? L(@"Editar") : L(@"Comentar")];
    }];
}

/* ---------- órdenes ---------- */

- (void)marcar:(kv_nota_clase)k color:(int)rgb nombre:(NSString *)nombre {
    if (!_lienzo.haySeleccion || ![self sePuede]) return;
    [_lienzo cuadrosSeleccionados:^(NSDictionary *d) {
        [self->_lienzo quitarSeleccion];
        [self marcar:k color:rgb cuadros:d texto:nil nombre:nombre];
    }];
}

- (void)resaltar:(id)s {
    NSInteger i = [s respondsToSelector:@selector(tag)] ? [s tag] : 0;
    [self marcar:KV_NOTA_RESALTADO color:CLAROS[i & 3] nombre:L(@"Resaltar")];
}
- (void)subrayar:(id)s { [self marcar:KV_NOTA_SUBRAYADO color:SUBRAYAR nombre:L(@"Subrayar")]; }
- (void)tachar:(id)s { [self marcar:KV_NOTA_TACHADO color:TACHAR nombre:L(@"Tachar")]; }

- (void)comentar:(id)s {
    if (_modo == ModoPoner) { [self modo:ModoLeer]; return; }
    if (![self sePuede]) return;
    if (!_lienzo.haySeleccion) { [self modo:ModoPoner]; return; }
    [_lienzo cuadrosSeleccionados:^(NSDictionary *d) {
        [self->_lienzo quitarSeleccion];
        if (!d.count) { NSBeep(); return; }
        [self escribir:L(@"Comentario") texto:nil listo:^(NSString *t) {
            if (t.length) [self marcar:KV_NOTA_RESALTADO color:CLAROS[0] cuadros:d texto:t nombre:L(@"Comentar")];
        }];
    }];
}

- (void)dibujar:(id)s {
    if (_modo == ModoLapiz) [self modo:ModoLeer];
    else if ([self sePuede]) [self modo:ModoLapiz];
}

- (BOOL)validateMenuItem:(NSMenuItem *)i {
    BOOL hay = _lienzo.haySeleccion;
    if (i.action == @selector(comentar:)) i.title = hay ? L(@"Comentar") : L(@"Añadir una nota");
    if (i.action == @selector(dibujar:)) i.state = _modo == ModoLapiz;
    if (!self.visor.fichero.editable || _lienzo.window.attachedSheet) return NO;
    return hay || i.action == @selector(comentar:) || i.action == @selector(dibujar:);
}

- (void)alMenu:(NSMenu *)m {
    BOOL si = self.visor.fichero.editable;
    [m addItem:NSMenuItem.separatorItem];
    if (@available(macOS 14.0, *)) { /* los cuatro círculos en una fila */
        NSMutableArray *c = [NSMutableArray new], *t = [NSMutableArray new];
        for (int i = 0; i < 4; i++) {
            [c addObject:KVColor((uint32_t)CLAROS[i])];
            [t addObject:[NSString stringWithFormat:L(@"Resaltar en %@"), nombreColor(CLAROS[i])]];
        }
        __weak KVNotas *yo = self;
        NSMenu *p = [NSMenu paletteMenuWithColors:c titles:t selectionHandler:^(NSMenu *q) {
            NSUInteger i = q.selectedItems.count ? [q.itemArray indexOfObject:q.selectedItems[0]] : NSNotFound;
            if (i < 4) [yo marcar:KV_NOTA_RESALTADO color:CLAROS[i] nombre:L(@"Resaltar")];
        }];
        p.selectionMode = NSMenuSelectionModeSelectOne;
        NSMenuItem *x = [m addItemWithTitle:L(@"Resaltar") action:NULL keyEquivalent:@""];
        x.submenu = p;
        x.enabled = si;
        if (!si) for (NSMenuItem *k in p.itemArray) k.enabled = NO;
    } else {
        KVNotasColores(m, @"");
    }
    [m addItemWithTitle:L(@"Subrayar") action:@selector(subrayar:) keyEquivalent:@""];
    [m addItemWithTitle:L(@"Tachar") action:@selector(tachar:) keyEquivalent:@""];
    [m addItemWithTitle:L(@"Comentar") action:@selector(comentar:) keyEquivalent:@""];
    for (NSMenuItem *x in m.itemArray)
        if (x.action == @selector(resaltar:) || x.action == @selector(subrayar:) || x.action == @selector(tachar:) || x.action == @selector(comentar:)) x.target = self;
    [m addItem:NSMenuItem.separatorItem];
}

@end
