/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que lee VoiceOver: un elemento por párrafo, enlace, nota y campo de las páginas a la vista. */
#import "KVPagina.h"
#import "KVComun.h"
#import "KVAnotador.h"
#import <objc/runtime.h>
#include "encuadre.h"

enum { PARRAFO = 1000, PARRAFOS = 1000 };

@interface KVElemento : UIAccessibilityElement
@property (nonatomic) int pagina;
@property (nonatomic) kv_rect caja;
@property (nonatomic, strong) id cosa;                  /* enlace, campo o nota */
@end
@implementation KVElemento
- (KVPagina *)vista { return self.accessibilityContainer; }
- (CGRect)accessibilityFrame {
    KVPagina *v = self.vista;
    CGRect r = CGRectIntersection([v cajaDe:_caja en:_pagina], v.bounds);
    return CGRectIsNull(r) ? CGRectZero : UIAccessibilityConvertFrameToScreenCoordinates(r, v);
}
- (BOOL)accessibilityActivate {
    if (!_cosa) return NO;
    [self.vista pulsar:_cosa];
    return YES;
}
/* Al recorrerlos de uno en uno, la página acompaña. */
- (void)accessibilityElementDidBecomeFocused {
    KVPagina *v = self.vista;
    CGRect r = [v cajaDe:_caja en:_pagina];
    if (CGRectGetMinY(r) < 0 || CGRectGetMaxY(r) > v.bounds.size.height) [v desplazarSuave:CGRectGetMinY(r) - v.bounds.size.height / 3];
}
@end

static const void *CLAVE = &CLAVE;

@implementation KVPagina (Accesible)

/* Los elementos hechos, y para qué páginas. */
- (NSMutableDictionary *)hechos { return objc_getAssociatedObject(self, CLAVE); }
- (void)accesibleReiniciar {
    objc_setAssociatedObject(self, CLAVE, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (UIAccessibilityIsVoiceOverRunning()) UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, nil);
}
- (void)accesibleMovida {
    if (!self.hechos) return;
    int v[64], n = [self visibles:v tope:64];
    NSMutableArray *k = [NSMutableArray new];
    for (int i = 0; i < n; i++) [k addObject:@(v[i])];
    if (![self.hechos[@"paginas"] isEqual:k]) objc_setAssociatedObject(self, CLAVE, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

- (BOOL)isAccessibilityElement { return NO; }
- (UIAccessibilityContainerType)accessibilityContainerType { return UIAccessibilityContainerTypeSemanticGroup; }
- (NSString *)accessibilityLabel { return L(@"documento"); }

- (KVElemento *)elemento:(NSString *)s en:(int)p caja:(kv_rect)c rasgos:(UIAccessibilityTraits)t cosa:(id)x {
    KVElemento *e = [[KVElemento alloc] initWithAccessibilityContainer:self];
    e.pagina = p;
    e.caja = c;
    e.cosa = x;
    e.accessibilityLabel = s;
    e.accessibilityTraits = t;
    return e;
}
- (void)elementosDe:(int)p en:(NSMutableArray *)r {
    KVPaginaLeida *t = [self.textos pagina:p];
    float w, h;
    kv_doc_tam(self.doc.d, p, &w, &h);
    NSString *numero = [NSString stringWithFormat:@"%d", p + 1];
    NSUInteger antes = r.count;
    int fin[PARRAFOS], n = t.texto ? kva_parrafos(t.texto, PARRAFO, fin, PARRAFOS) : 0;
    for (int i = 0; i < n; i++) {
        int de = i ? fin[i - 1] : 0, m = kv_texto_cajas(t.texto, de, fin[i], NULL, 0);
        NSString *s = KVCadena(kv_texto_utf8(t.texto, de, fin[i]));
        s = s ? [KVTextoParaCopiar(s) stringByReplacingOccurrencesOfString:@"\n" withString:@" "] : @"";
        if (!m || ![s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length) continue;
        kv_cuad *q = calloc((size_t)m, sizeof(*q));
        if (!q) break;
        kv_texto_cajas(t.texto, de, fin[i], q, m);
        kv_rect c = {INFINITY, INFINITY, -INFINITY, -INFINITY};
        for (int k = 0; k < m * 4; k++) {
            float x = q[k / 4].x[k % 4], y = q[k / 4].y[k % 4];
            c = (kv_rect){MIN(c.x0, x), MIN(c.y0, y), MAX(c.x1, x), MAX(c.y1, y)};
        }
        free(q);
        [r addObject:[self elemento:s en:p caja:c rasgos:UIAccessibilityTraitStaticText cosa:nil]];
    }
    for (KVEnlace *e in t.enlaces) {
        NSString *s = e.adjunto ? LF(@"adjunto_n", e.adjunto.nombre) : e.uri.length ? LF(@"enlace_a", e.uri) : LF(@"enlace_pagina", e.destino.pagina + 1);
        [r addObject:[self elemento:s en:p caja:e.caja rasgos:UIAccessibilityTraitLink cosa:e]];
    }
    NSMutableArray<KVNota *> *notas = [NSMutableArray new];
    for (KVNota *x in t.notas) {
        KVNota *y = self.notas ? [self.notas ahora:x] : x;
        if (y) [notas addObject:y];
    }
    for (KVFicha *f in [self.notas nuevas:p]) if (f.ahora) [notas addObject:(KVNota *)f.ahora];
    for (KVNota *x in notas) {
        NSString *s = KVNombreNota(x);
        if (x.conTexto) s = [NSString stringWithFormat:@"%@: %@", s, x.texto];
        [r addObject:[self elemento:s en:p caja:x.caja rasgos:UIAccessibilityTraitButton cosa:x]];
    }
    for (KVCampo *c in t.campos) {
        BOOL marca = c.marcable && [self.formulario marcado:c];
        KVElemento *e = [self elemento:c.etiqueta en:p caja:c.caja rasgos:UIAccessibilityTraitButton | (marca ? UIAccessibilityTraitSelected : 0)
            | (c.rellenable ? 0 : UIAccessibilityTraitNotEnabled) cosa:c.rellenable ? c : nil];
        if (@available(iOS 17.0, *)) if (c.marcable) e.accessibilityTraits |= UIAccessibilityTraitToggleButton;
        if (c.marcable) e.accessibilityValue = marca ? @"1" : @"0";
        else if (c.c->tipo <= KV_CAMPO_LISTA) e.accessibilityValue = [self.formulario valor:c];
        [r addObject:e];
    }
    if (r.count == antes) {
        [r addObject:[self elemento:LF(t ? @"pagina_sin_texto" : @"pagina_leyendo", numero) en:p caja:(kv_rect){0, 0, w, h} rasgos:UIAccessibilityTraitStaticText cosa:nil]];
        if (!t) [self.textos pedir:p]; /* con muchas a la vista no se piden todas */
    }
}
- (NSArray *)accessibilityElements {
    if (!self.listo) return @[];
    NSMutableDictionary *ya = self.hechos;
    if (!ya) {
        int v[64], n = [self visibles:v tope:64];
        NSMutableArray *r = [NSMutableArray new], *k = [NSMutableArray new];
        for (int i = 0; i < n; i++) {
            [k addObject:@(v[i])];
            [self elementosDe:v[i] en:r];
        }
        ya = [@{@"paginas": k, @"elementos": r} mutableCopy];
        objc_setAssociatedObject(self, CLAVE, ya, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    /* solo los que se ven */
    return [ya[@"elementos"] filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(KVElemento *e, NSDictionary *d) {
        (void)d;
        CGRect c = CGRectIntersection([self cajaDe:e.caja en:e.pagina], self.bounds);
        return !CGRectIsNull(c) && c.size.height > 1;
    }]];
}
- (BOOL)accessibilityScroll:(UIAccessibilityScrollDirection)d {
    if (!self.listo) return NO;
    /* el sentido es el de los dedos: hacia arriba o hacia la izquierda, se avanza */
    BOOL mas = d == UIAccessibilityScrollDirectionUp || d == UIAccessibilityScrollDirectionLeft || d == UIAccessibilityScrollDirectionNext;
    [self avanzar:mas ? 1 : -1];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        UIAccessibilityPostNotification(UIAccessibilityPageScrolledNotification, LF(@"pagina_de", self.pagina + 1, self.doc.paginas));
    });
    return YES;
}
@end
