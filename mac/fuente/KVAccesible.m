/* SPDX-License-Identifier: AGPL-3.0-only */
/* VoiceOver: el documento es un grupo con un texto por página. */
#import "KVFormulario.h"
#import "KVNotas.h"

#import <objc/runtime.h>

@interface KVPaginaAccesible : NSAccessibilityElement <NSAccessibilityStaticText> {
@public
    __weak KVLienzo *lienzo;
    int pagina;
    KVDatos *_de;
    NSString *_s;
    NSMutableData *_mapa; /* de cada carácter del núcleo a su posición en _s; uno más al final */
    KVDatos *_deCosas;
    NSArray *_deNotas;
    NSArray *_cosas;
}
- (KVHoja)hoja;
- (NSRect)enPantalla:(CGRect)r;
@end

@interface KVPaginaAccesible (Cosas)
- (NSArray *)cosas;
@end

@implementation KVPaginaAccesible

/* El texto con saltos de línea, y la correspondencia con los caracteres del núcleo. */
- (NSString *)texto {
    KVDatos *d = [lienzo datos:pagina];
    if (!d) {
        [lienzo datos:pagina listos:nil];
        return @"";
    }
    if (d == _de) return _s;
    _de = d;
    int n = kv_texto_n(d.texto);
    const kv_car *c = kv_texto_cars(d.texto);
    NSMutableString *s = [NSMutableString stringWithCapacity:(NSUInteger)n + 64];
    _mapa = [NSMutableData dataWithLength:((size_t)n + 1) * sizeof(int)];
    int *m = _mapa.mutableBytes;
    for (int i = 0; i < n; i++) {
        m[i] = (int)s.length;
        UTF32Char u = c[i].u;
        unichar par[2];
        if (CFStringGetSurrogatePairForLongCharacter(u, par)) [s appendString:[NSString stringWithCharacters:par length:2]];
        else { unichar x = (unichar)u; [s appendString:[NSString stringWithCharacters:&x length:1]]; }
        if (c[i].marcas & KV_CAR_FIN_LINEA) [s appendString:@"\n"];
    }
    m[n] = (int)s.length;
    return _s = s;
}

- (int)caracter:(NSUInteger)pos { /* el del núcleo que contiene esa posición */
    if (!_mapa) return 0;
    const int *m = _mapa.bytes;
    int lo = 0, hi = (int)(_mapa.length / sizeof(int)) - 1;
    while (lo < hi) { int c = (lo + hi + 1) / 2; if (m[c] <= (int)pos) lo = c; else hi = c - 1; }
    return lo;
}

- (NSRange)rango:(int)a :(int)b { const int *m = _mapa.bytes; return NSMakeRange((NSUInteger)m[a], (NSUInteger)(m[b] - m[a])); }

- (NSRect)enPantalla:(CGRect)r {
    KVLienzo *l = lienzo;
    return l.window ? [l.window convertRectToScreen:[l convertRect:r toView:nil]] : NSZeroRect;
}

- (KVHoja)hoja { /* también si no está a la vista */
    KVVisor *v = lienzo.visor;
    KVHoja h = {pagina, CGRectZero};
    if (!v.vista) return h;
    float w, a;
    double x0, y0, x1, y1, ex, ey;
    kv_doc_tam(v.fichero.doc, pagina, &w, &a);
    kv_vista_a_pantalla(v.vista, pagina, 0, 0, &x0, &y0);
    kv_vista_a_pantalla(v.vista, pagina, w, a, &x1, &y1);
    ex = v.contentView.bounds.origin.x;
    ey = v.contentView.bounds.origin.y + v.contentInsets.top;
    h.caja = CGRectMake(ex + fmin(x0, x1) / v.escala, ey + fmin(y0, y1) / v.escala, fabs(x1 - x0) / v.escala, fabs(y1 - y0) / v.escala);
    return h;
}

- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityStaticTextRole; }
- (id)accessibilityParent { return lienzo; }
- (id)accessibilityWindow { return lienzo.window; }
- (id)accessibilityTopLevelUIElement { return lienzo.window; }
- (NSString *)accessibilityLabel {
    return [NSString stringWithFormat:L(@"Página %d de %d"), pagina + 1, lienzo.visor.fichero.paginas];
}
- (NSRect)accessibilityFrame { return [self enPantalla:self.hoja.caja]; }
- (id)accessibilityValue { return self.texto; }
- (NSInteger)accessibilityNumberOfCharacters { return (NSInteger)self.texto.length; }
- (NSRange)accessibilityVisibleCharacterRange { return NSMakeRange(0, self.texto.length); }
- (NSString *)accessibilityStringForRange:(NSRange)r {
    NSString *s = self.texto;
    return NSMaxRange(r) <= s.length ? [s substringWithRange:r] : nil;
}
- (NSAttributedString *)accessibilityAttributedStringForRange:(NSRange)r {
    NSString *s = [self accessibilityStringForRange:r];
    return s ? [[NSAttributedString alloc] initWithString:s] : nil;
}
- (NSRange)accessibilitySelectedTextRange {
    int a, b;
    (void)self.texto;
    if (_mapa && [lienzo seleccionEn:pagina de:(int)(_mapa.length / sizeof(int)) - 1 desde:&a hasta:&b]) return [self rango:a :b];
    return NSMakeRange(0, 0);
}
- (NSString *)accessibilitySelectedText { return [self accessibilityStringForRange:self.accessibilitySelectedTextRange]; }
- (NSRect)accessibilityFrameForRange:(NSRange)r {
    (void)self.texto;
    if (!_de) return NSZeroRect;
    kv_cuad v[64];
    KVHoja h = self.hoja;
    int n = MIN(kv_texto_cajas(_de.texto, [self caracter:r.location], [self caracter:NSMaxRange(r)], v, 64), 64);
    CGRect u = CGRectNull;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 4; k++) {
            CGPoint p = [lienzo.visor puntoX:v[i].x[k] y:v[i].y[k] enHoja:&h];
            u = CGRectUnion(u, CGRectMake(p.x, p.y, 0.01, 0.01));
        }
    return CGRectIsNull(u) ? NSZeroRect : [self enPantalla:u];
}
- (NSInteger)accessibilityLineForIndex:(NSInteger)i {
    NSString *s = self.texto;
    NSInteger l = 0;
    for (NSInteger k = 0; k < i && k < (NSInteger)s.length; k++) l += [s characterAtIndex:(NSUInteger)k] == '\n';
    return l;
}
- (NSRange)accessibilityRangeForLine:(NSInteger)linea {
    NSString *s = self.texto;
    NSUInteger a = 0;
    for (; linea > 0; linea--) {
        NSRange r = [s rangeOfString:@"\n" options:0 range:NSMakeRange(a, s.length - a)];
        if (r.location == NSNotFound) return NSMakeRange(NSNotFound, 0);
        a = NSMaxRange(r);
    }
    NSRange r = [s rangeOfString:@"\n" options:0 range:NSMakeRange(a, s.length - a)];
    return NSMakeRange(a, (r.location == NSNotFound ? s.length : NSMaxRange(r)) - a);
}
- (NSRange)accessibilityRangeForPosition:(NSPoint)p {
    (void)self.texto;
    KVLienzo *l = lienzo;
    int pag, i = -1;
    float x, y;
    if (_de && [l.visor punto:[l convertPoint:[l.window convertPointFromScreen:p] fromView:nil] enPagina:&pag x:&x y:&y] && pag == pagina)
        i = kv_texto_en_punto(_de.texto, x, y, 20);
    if (i < 0) return NSMakeRange(NSNotFound, 0);
    int n = kv_texto_n(_de.texto);
    return [self rango:MIN(i, n) :MIN(i + 1, n)];
}
/* VoiceOver llega a una página que no se ve. */
- (void)setAccessibilityFocused:(BOOL)f {
    KVVisor *v = lienzo.visor;
    if (f && v.pagina != pagina) [v irAPagina:pagina];
}
- (BOOL)accessibilityPerformShowMenu { return NO; }

@end

/* Un enlace o una nota de la página: VoiceOver los recorre detrás de su texto. */
@interface KVCosaAccesible : NSAccessibilityElement <NSAccessibilityButton> {
@public
    __weak KVPaginaAccesible *en;
    KVDatos *datos; /* dueño de lo que se señala */
    const kv_enlace *enlace;
    KVNota *nota;
    KVAdjunto *adjunto;
}
@end

/* Lo que está escrito dentro de una caja: el nombre de un enlace. */
static NSString *textoEn(const kv_texto *t, kv_rect r) {
    const kv_car *c = kv_texto_cars(t);
    int n = t ? kv_texto_n(t) : 0, a = -1, b = -1;
    for (int i = 0; i < n; i++) {
        float x = (c[i].caja.x[0] + c[i].caja.x[2]) / 2, y = (c[i].caja.y[0] + c[i].caja.y[2]) / 2;
        if (x < r.x0 || x > r.x1 || y < r.y0 || y > r.y1) { if (a >= 0) break; continue; }
        if (a < 0) a = i;
        b = i + 1;
    }
    NSString *s = a < 0 ? nil : KVTexto(kv_texto_utf8(t, a, b));
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

@implementation KVCosaAccesible
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return adjunto ? NSAccessibilityButtonRole : enlace ? NSAccessibilityLinkRole : NSAccessibilityStaticTextRole; }
- (id)accessibilityParent { return en->lienzo; }
- (id)accessibilityWindow { return en->lienzo.window; }
- (id)accessibilityTopLevelUIElement { return en->lienzo.window; }
- (NSString *)accessibilityLabel {
    if (adjunto) return [NSString stringWithFormat:L(@"Adjunto: %@"), adjunto.nombre];
    if (nota) return nota.nombre;
    NSString *s = textoEn(datos.texto, enlace->caja);
    if (s.length) return s;
    return enlace->uri ? @(enlace->uri) : [NSString stringWithFormat:L(@"Ir a la página %@"), @(enlace->destino.pagina + 1)];
}
/* sin comentario, lo que marca */
- (id)accessibilityValue { return !nota ? nil : nota->texto.length ? nota->texto : nota->cuadros && datos ? textoEn(datos.texto, nota->caja) ?: @"" : @""; }
- (NSString *)accessibilityHelp {
    if (adjunto) return L(@"Guardar el adjunto…");
    if (!enlace) return nil;
    return enlace->uri ? @(enlace->uri) : [NSString stringWithFormat:L(@"Ir a la página %@"), @(enlace->destino.pagina + 1)];
}
- (NSRect)accessibilityFrame {
    KVPaginaAccesible *p = en;
    KVVisor *v = p->lienzo.visor;
    kv_rect c = adjunto ? adjunto.caja : enlace ? enlace->caja : nota->caja;
    if (!v.vista) return NSZeroRect;
    KVHoja h = p.hoja;
    CGPoint a = [v puntoX:c.x0 y:c.y0 enHoja:&h], b = [v puntoX:c.x1 y:c.y1 enHoja:&h];
    return [p enPantalla:CGRectMake(fmin(a.x, b.x), fmin(a.y, b.y), fabs(a.x - b.x), fabs(a.y - b.y))];
}
- (BOOL)accessibilityPerformPress {
    if (adjunto) [en->lienzo guardarAdjunto:adjunto];
    else if (enlace) [en->lienzo seguirEnlace:enlace];
    else [en->lienzo.notas abrir:nota];
    return YES;
}
- (void)setAccessibilityFocused:(BOOL)f { [en setAccessibilityFocused:f]; }
@end

@implementation KVPaginaAccesible (Cosas)
- (NSArray *)cosas {
    KVDatos *d = [lienzo datos:pagina];
    NSArray<KVNota *> *notas = [lienzo.notas de:pagina];
    if (d == _deCosas && notas == _deNotas) return _cosas;
    _deCosas = d;
    _deNotas = notas;
    NSMutableArray *v = [NSMutableArray new];
    for (int i = 0; i < d.nEnlaces + (int)notas.count; i++) {
        KVCosaAccesible *c = [KVCosaAccesible new];
        c->en = self;
        c->datos = d;
        if (i < d.nEnlaces) c->enlace = &d.enlaces[i];
        else c->nota = notas[(NSUInteger)(i - d.nEnlaces)];
        [v addObject:c];
    }
    for (KVAdjunto *a in d.adjuntos) {
        KVCosaAccesible *c = [KVCosaAccesible new];
        c->en = self;
        c->datos = d;
        c->adjunto = a;
        [v addObject:c];
    }
    return _cosas = v;
}
@end

static char claveElementos;

@implementation KVLienzo (Accesible)

- (NSMutableDictionary<NSNumber *, KVPaginaAccesible *> *)elementos {
    NSMutableDictionary *d = objc_getAssociatedObject(self, &claveElementos);
    if (!d) objc_setAssociatedObject(self, &claveElementos, d = [NSMutableDictionary new], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return d;
}

- (KVPaginaAccesible *)elemento:(int)p {
    NSMutableDictionary *d = self.elementos;
    KVPaginaAccesible *e = d[@(p)];
    if (!e) {
        e = [KVPaginaAccesible new];
        e->lienzo = self;
        e->pagina = p;
        d[@(p)] = e;
    }
    return e;
}

- (void)accesibleCambio {
    if (!objc_getAssociatedObject(self, &claveElementos)) return; /* nadie ha preguntado: no hay lector de pantalla */
    [self.elementos removeAllObjects];
    NSAccessibilityPostNotification(self, NSAccessibilityLayoutChangedNotification);
}

- (void)accesibleTexto:(int)p {
    NSMutableDictionary *d = objc_getAssociatedObject(self, &claveElementos);
    if (d[@(p)]) NSAccessibilityPostNotification(d[@(p)], NSAccessibilityValueChangedNotification);
}

- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSString *)accessibilityLabel { return L(@"Documento"); }

- (NSArray *)accessibilityChildren {
    int n = self.visor.fichero.paginas, a = 0, b = n;
    if (n > 400) { /* las cercanas: crear cientos de miles no serviría de nada */
        int p = self.visor.pagina;
        a = MAX(0, p - 30);
        b = MIN(n, p + 31);
    }
    NSMutableArray *v = [NSMutableArray new];
    for (int p = a; p < b; p++) {
        KVPaginaAccesible *e = [self elemento:p];
        [v addObject:e];
        [v addObjectsFromArray:e.cosas];
        [v addObjectsFromArray:[self.formulario camposDe:p]];
    }
    return NSAccessibilityUnignoredChildren(v);
}

- (id)accessibilityHitTest:(NSPoint)p {
    int pag;
    float x, y;
    NSPoint q = [self convertPoint:[self.window convertPointFromScreen:p] fromView:nil];
    BOOL dentro = [self.visor punto:q enPagina:&pag x:&x y:&y];
    if ([self.formulario campoEn:q escribir:NULL rotulo:NULL])
        for (NSView *v in [self.formulario camposDe:pag])
            if (NSPointInRect(q, [self convertRect:v.bounds fromView:v])) return [v accessibilityHitTest:p];
    if (dentro)
        for (KVCosaAccesible *c in [self elemento:pag].cosas) if (NSPointInRect(p, c.accessibilityFrame)) return c;
    if (dentro) return [self elemento:pag];
    return self;
}

- (id)accessibilityFocusedUIElement { return self.visor.fichero ? [self elemento:self.visor.pagina] : self; }

@end
