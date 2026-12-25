/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVDatos.h"

#include <math.h>

NSString *KVCadena(char *s) {
    if (!s) return nil;
    /* lo que da el núcleo es UTF-8; si algo se colara, que no se pierda el texto entero */
    NSString *r = @(s) ?: [[NSString alloc] initWithCString:s encoding:NSISOLatin1StringEncoding];
    free(s);
    return r;
}
static NSString *copia(const char *s) { return s ? KVCadena(strdup(s)) : nil; }
static const char *utf8(NSString *s) { return s.UTF8String ?: ""; }

@implementation KVCaja
- (float)distanciaA:(kv_punto)p {
    kv_rect c = _caja;
    return fmaxf(0, fmaxf(fmaxf(c.x0 - p.x, p.x - c.x1), fmaxf(c.y0 - p.y, p.y - c.y1)));
}
+ (id)en:(NSArray *)v punto:(kv_punto)p margen:(float)margen vale:(BOOL (^)(id))vale {
    id mejor = nil;
    for (KVCaja *c in v) {
        float q = [c distanciaA:p];
        if (q > margen || (vale && !vale(c))) continue;
        mejor = c;
        margen = q;
    }
    return mejor;
}
@end

/* ==================== Formato ==================== */

static int numero(NSString *s, NSUInteger p, NSUInteger n) {
    if (p + n > s.length) return -1;
    int x = 0;
    for (NSUInteger i = p; i < p + n; i++) {
        unichar c = [s characterAtIndex:i];
        if (c < '0' || c > '9') return -1;
        x = x * 10 + c - '0';
    }
    return x;
}

NSDate *KVFecha(NSString *s) {
    s = [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if ([s hasPrefix:@"D:"]) s = [s substringFromIndex:2];
    if (!s.length) return nil;
    NSUInteger hora = [s rangeOfString:@"T"].location, z = s.length;
    BOOL iso = hora != NSNotFound || (z > 4 && [s characterAtIndex:4] == '-');
    for (NSUInteger i = !iso ? 0 : hora == NSNotFound ? z : hora; i < z; i++) {
        unichar c = [s characterAtIndex:i];
        if (c == 'Z' || c == '+' || c == '-') z = i;
    }
    NSString *zona = [[[s substringFromIndex:z] stringByReplacingOccurrencesOfString:@":" withString:@""]
        stringByReplacingOccurrencesOfString:@"'" withString:@""];
    s = [s substringToIndex:z];
    if (iso) s = [[s componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"-:T"]] componentsJoinedByString:@""];
    int v[6] = {0, 1, 1, 0, 0, 0};
    NSUInteger p = 0;
    for (int i = 0; i < 6; i++) {
        NSUInteger largo = i ? 2 : 4;
        int x = numero(s, p, largo);
        if (x < 0) {
            if (i == 0) return nil;
            break;
        }
        v[i] = x;
        p += largo;
    }
    if (v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > 31 || v[3] > 23 || v[4] > 59 || v[5] > 60) return nil;
    NSTimeZone *t = NSTimeZone.defaultTimeZone;
    if ([zona hasPrefix:@"Z"]) {
        t = [NSTimeZone timeZoneForSecondsFromGMT:0];
    } else if (zona.length) {
        int h = numero(zona, 1, 2), m = numero(zona, 3, 2);
        if (h >= 0 && h < 24) t = [NSTimeZone timeZoneForSecondsFromGMT:([zona hasPrefix:@"-"] ? -60 : 60) * (h * 60 + (m >= 0 && m < 60 ? m : 0))] ?: t;
    }
    NSCalendar *c = [[NSCalendar alloc] initWithCalendarIdentifier:NSCalendarIdentifierGregorian];
    c.timeZone = t;
    NSDateComponents *d = [NSDateComponents new];
    d.year = v[0]; d.month = v[1]; d.day = v[2]; d.hour = v[3]; d.minute = v[4]; d.second = v[5];
    return [c dateFromComponents:d];
}

int KVPaginaPedida(NSString *s, int paginas, NSArray *etiquetas) {
    s = [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    for (NSUInteger i = 0; i < etiquetas.count; i++)
        if ([etiquetas[i] isKindOfClass:NSString.class] && [s caseInsensitiveCompare:etiquetas[i]] == NSOrderedSame) return (int)i;
    if (!s.length || s.length > 9) return -1;
    int p = numero(s, 0, s.length);
    return p >= 1 && p <= paginas ? p - 1 : -1;
}

BOOL KVEnlaceSeguro(NSString *uri) {
    NSString *u = [uri stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].lowercaseString;
    for (NSString *e in @[@"https://", @"http://", @"ftp://", @"mailto:", @"tel:"]) if ([u hasPrefix:e]) return YES;
    return NO;
}

NSString *KVTextoParaCopiar(NSString *s) {
    s = [s stringByReplacingOccurrencesOfString:@"\0" withString:@" "];
    s = [s stringByReplacingOccurrencesOfString:@"\u00ad\n" withString:@""];
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

NSString *KVReunir(NSString *s) {
    NSMutableString *r = [NSMutableString new];
    NSUInteger antes = 0;
    NSRegularExpression *punto = [NSRegularExpression regularExpressionWithPattern:@"^(-|\\*|\\d+\\.|[a-z]\\)|\\(c\\)) " options:0 error:NULL];
    for (NSString *l in [[s stringByReplacingOccurrencesOfString:@"\r" withString:@""] componentsSeparatedByString:@"\n"]) {
        NSString *t = [l stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        BOOL sigue = antes >= 55 && t.length && ![punto firstMatchInString:t options:0 range:NSMakeRange(0, t.length)];
        [r appendString:sigue ? @" " : r.length ? @"\n" : @""];
        [r appendString:sigue ? t : l];
        antes = t.length;
    }
    return r;
}

int KVPrimera(int n, int actual, int tope) { return MAX(0, MIN(actual - tope / 2, n - tope)); }

/* ==================== Enlaces, adjuntos, índice y capas ==================== */

@implementation KVEnlace @end

@implementation KVAdjunto
+ (NSArray<KVAdjunto *> *)leer:(kv_doc *)d pagina:(int)p {
    kv_adjunto *v = NULL;
    int n = kv_doc_adjuntos(d, p, &v);
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < n; i++) {
        KVAdjunto *a = [self new];
        a.num = v[i].id;
        a.nombre = copia(v[i].nombre) ?: @"";
        a.descripcion = copia(v[i].descripcion);
        a.largo = v[i].tam;
        a.caja = v[i].caja;
        [r addObject:a];
    }
    if (n > 0) kv_adjuntos_liberar(v, n);
    return r;
}
@end

@implementation KVEntrada
+ (NSArray<KVEntrada *> *)leer:(kv_doc *)d {
    kv_entrada *v = NULL;
    int n = kv_doc_indice(d, &v);
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < n; i++) {
        KVEntrada *e = [self new];
        e.titulo = copia(v[i].titulo) ?: @"";
        e.nivel = v[i].nivel;
        e.abierta = v[i].abierta;
        e.conHijas = i + 1 < n && v[i + 1].nivel > v[i].nivel;
        e.destino = v[i].destino;
        e.uri = copia(v[i].uri);
        [r addObject:e];
    }
    if (n > 0) kv_indice_liberar(v, n);
    return r;
}
@end

@implementation KVCapa
+ (NSArray<KVCapa *> *)leer:(kv_doc *)d {
    kv_capa *v = NULL;
    int n = kv_doc_capas(d, &v);
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < n; i++) {
        KVCapa *c = [self new];
        c.num = v[i].id;
        c.nivel = v[i].nivel;
        c.grupo = v[i].grupo;
        c.encendida = v[i].encendida;
        c.bloqueada = v[i].bloqueada;
        c.aparte = v[i].aparte;
        c.nombre = copia(v[i].nombre) ?: @"";
        [r addObject:c];
    }
    if (n > 0) kv_capas_liberar(v, n);
    return r;
}
+ (void)llevarDe:(kv_doc *)de a:(kv_doc *)a {
    NSArray<KVCapa *> *v = [self leer:de];
    /* encender una apaga las de su grupo: las apagadas, después */
    for (KVCapa *c in v) if (c.num && c.encendida && !c.bloqueada) kv_doc_capa_poner(a, c.num, true);
    for (KVCapa *c in v) if (c.num && !c.encendida && !c.bloqueada) kv_doc_capa_poner(a, c.num, false);
}
@end

/* ==================== Letra de los campos ==================== */

@implementation KVRenglon @end

/* A cuerpo 1. Una pareja suplente es un solo carácter: cuenta la primera. */
static float milesimas(unichar c, bool fija) { return CFStringIsSurrogateLowCharacter(c) ? 0 : (float)kv_letra_ancho(c, fija) / 1000; }
static float anchura(NSString *s, bool fija) {
    float w = 0;
    for (NSUInteger i = 0; i < s.length; i++) w += milesimas([s characterAtIndex:i], fija);
    return w;
}

static NSArray<NSString *> *partir(NSString *s, float tope, bool fija) {
    NSMutableArray *v = [NSMutableArray new];
    NSUInteger n = s.length, i = 0;
    do {
        NSUInteger j = i, corte = 0;
        float w = 0;
        while (j < n && [s characterAtIndex:j] != '\n') {
            w += milesimas([s characterAtIndex:j], fija);
            if (w > tope && j > i) break;
            if ([s characterAtIndex:j] == ' ') corte = j + 1;
            j++;
        }
        NSUInteger fin = j;
        if (j < n && [s characterAtIndex:j] != '\n' && corte > i) fin = j = corte;
        while (fin > i && [s characterAtIndex:fin - 1] == ' ') fin--;
        [v addObject:[s substringWithRange:NSMakeRange(i, fin - i)]];
        BOOL salto = j < n && [s characterAtIndex:j] == '\n';
        i = salto ? j + 1 : j;
        if (salto && i == n) [v addObject:@""];
    } while (i < n);
    return v;
}

@implementation KVLetra
- (instancetype)init {
    if ((self = [super init])) {
        _elegida = -1;
        _renglones = [NSMutableArray new];
    }
    return self;
}
- (void)renglon:(NSString *)s x:(float)x base:(float)y ancho:(float)a {
    KVRenglon *r = [KVRenglon new];
    r.texto = s;
    r.x = x;
    r.base = y;
    r.ancho = a;
    [_renglones addObject:r];
}
- (void)renglon:(NSString *)s de:(const kv_campo *)c ancho:(float)w margen:(float)m base:(float)y {
    float a = anchura(s, c->fija) * _cuerpo, sobra = w - 2 * m - a;
    [self renglon:s x:m + (c->alineacion == 0 || sobra < 0 ? 0 : c->alineacion == 1 ? sobra / 2 : sobra) base:y ancho:a];
}
@end

/* ==================== Campos ==================== */

/* La lista del núcleo, viva mientras quede algún campo suyo. */
@interface KVListaCampos : NSObject {
@public
    kv_campo *v;
    int n;
}
@end
@implementation KVListaCampos
- (void)dealloc { if (n > 0) kv_campos_liberar(v, n); }
@end

@implementation KVCampo {
    KVListaCampos *_lista;
    int _i;
}
+ (NSArray<KVCampo *> *)leer:(kv_doc *)d pagina:(int)p {
    KVListaCampos *l = [KVListaCampos new];
    l->n = kv_doc_campos(d, p, &l->v);
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < l->n; i++) {
        KVCampo *c = [self new];
        c->_lista = l;
        c->_i = i;
        c->_pagina = p;
        c->_nombre = copia(l->v[i].nombre) ?: @"";
        c->_valor = copia(l->v[i].valor) ?: @"";
        NSMutableArray *o = [NSMutableArray new];
        for (int k = 0; k < l->v[i].n_opciones; k++) [o addObject:copia(l->v[i].opciones[k]) ?: @""];
        c->_opciones = o;
        c.caja = l->v[i].caja;
        [r addObject:c];
    }
    return r;
}
- (const kv_campo *)c { return &_lista->v[_i]; }
- (BOOL)rellenable { return self.c->id > 0 && self.c->tipo <= KV_CAMPO_LISTA && !(self.c->marcas & (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_CONTRASENA)); }
- (BOOL)marcable { return self.c->tipo == KV_CAMPO_CASILLA || self.c->tipo == KV_CAMPO_RADIO; }
- (BOOL)escribible { return self.c->tipo == KV_CAMPO_TEXTO || (self.c->tipo == KV_CAMPO_DESPLEGABLE && (self.c->marcas & KV_CAMPO_EDITABLE)); }
- (BOOL)variasLineas { return self.c->tipo == KV_CAMPO_TEXTO && (self.c->marcas & KV_CAMPO_VARIAS_LINEAS); }
- (NSString *)clave { return _nombre.length ? _nombre : [NSString stringWithFormat:@"#%d", self.c->id]; }
- (NSString *)etiqueta {
    NSString *r = [copia(self.c->rotulo) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return r.length ? r : [_nombre componentsSeparatedByString:@"."].lastObject;
}
- (float)ancho { return self.c->giro % 180 ? self.caja.y1 - self.caja.y0 : self.caja.x1 - self.caja.x0; }
- (float)alto { return self.c->giro % 180 ? self.caja.x1 - self.caja.x0 : self.caja.y1 - self.caja.y0; }

- (KVLetra *)componer:(NSString *)valor {
    const kv_campo *c = self.c;
    bool rojo = false;
    if (c->formato) valor = KVCadena(kv_campo_visto(c, utf8(valor), &rojo)) ?: valor;
    KVLetra *l = [KVLetra new];
    float z = kv_campo_cuerpo(c, utf8(valor)), w = self.ancho, h = self.alto, m = fmaxf(2 * c->unidad, 2 * c->borde);
    if (!(z > 0)) z = 12;
    l.cuerpo = z;
    l.paso = z * 1.15f;
    l.rojo = rojo;
    if (c->tipo == KV_CAMPO_LISTA) {
        NSUInteger k = [_opciones indexOfObject:valor];
        int e = k == NSNotFound ? -1 : (int)k, caben = (int)fmaxf((h - 2 * c->borde) / l.paso, 1), de = e >= caben ? e - caben + 1 : 0;
        if (e >= 0) l.elegida = c->borde + l.paso * (float)(e - de);
        for (int i = de; i < (int)_opciones.count && i <= de + caben; i++)
            [l renglon:_opciones[(NSUInteger)i] de:c ancho:w margen:m base:c->borde + l.paso * (float)(i - de) + z * 0.9f];
    } else if (self.variasLineas) {
        float y = m + z * 0.8f;
        for (NSString *s in partir(valor, fmaxf(w - 2 * m, c->unidad) / z, c->fija)) {
            if (y >= h + z) break;
            [l renglon:s de:c ancho:w margen:m base:y];
            y += l.paso;
        }
    } else {
        float y = (h + z * 0.7f) / 2;
        if (!(c->marcas & KV_CAMPO_CASILLAS) || c->largo <= 0) {
            [l renglon:valor de:c ancho:w margen:m base:y];
            return l;
        }
        float celda = w / (float)c->largo;
        for (NSUInteger i = 0, k = 0; i < valor.length && k < (NSUInteger)c->largo; k++) {
            NSUInteger t = CFStringIsSurrogateHighCharacter([valor characterAtIndex:i]) && i + 1 < valor.length ? 2 : 1;
            NSString *s = [valor substringWithRange:NSMakeRange(i, t)];
            float a = anchura(s, c->fija) * z;
            [l renglon:s x:((float)k + 0.5f) * celda - a / 2 base:y ancho:a];
            i += t;
        }
    }
    return l;
}
@end

@implementation KVCambio {
@public
    /* Deja el campo como está en el documento abierto. Solo hace falta apuntarlo mientras se guarda otra cosa. */
    BOOL original;
}
- (instancetype)initConNum:(int)n valor:(NSString *)v marcable:(BOOL)m marca:(BOOL)si {
    if ((self = [super init])) {
        _num = n;
        _valor = [v copy] ?: @"";
        _marcable = m;
        _marca = si;
    }
    return self;
}
- (BOOL)igual:(KVCambio *)c { return _num == c.num && _marcable == c.marcable && _marca == c.marca && [_valor isEqualToString:c.valor]; }
@end

NSString *KVDecirCampo(NSString *clave, BOOL marcable, NSString *valor) {
    NSString *n = [clave hasPrefix:@"#"] ? @"" : [clave componentsSeparatedByString:@"."].lastObject; /* «#»: sin nombre */
    return marcable || !valor.length ? n : n.length ? [NSString stringWithFormat:@"%@: %@", n, valor] : valor;
}

@implementation KVFormulario {
    NSMutableDictionary<NSString *, KVCambio *> *_cambios;
    /* Lo que se está escribiendo ahora en el documento nuevo; vacío si no se está guardando. */
    NSDictionary<NSString *, KVCambio *> *_guardandose;
}
- (instancetype)init {
    if ((self = [super init])) {
        _cambios = [NSMutableDictionary new];
        _guardandose = @{};
    }
    return self;
}
- (BOOL)hay { return _cambios.count > 0; }
- (BOOL)marcado:(KVCampo *)c {
    KVCambio *x = _cambios[c.clave];
    if (!x) return c.c->marcado;
    return x.marca && (x.num == c.c->id || (c.c->tipo == KV_CAMPO_CASILLA && x.valor.length && [x.valor isEqualToString:c.valor]));
}
- (NSString *)valor:(KVCampo *)c {
    KVCambio *x = _cambios[c.clave];
    return x ? x.valor : (c.nombre.length ? _calculados[c.nombre] : nil) ?: c.valor;
}
- (BOOL)distinto:(KVCampo *)c {
    if (!_cambios.count) return NO;
    if (c.rellenable && c.marcable) return [self marcado:c] != c.c->marcado;
    if (c.rellenable && _cambios[c.clave]) return YES;
    NSString *s = c.nombre.length && c.c->tipo == KV_CAMPO_TEXTO ? _calculados[c.nombre] : nil;
    return s && ![s isEqualToString:c.valor];
}
- (BOOL)pulsar:(KVCampo *)c de:(NSArray<KVCampo *> *)pagina {
    if (!c.rellenable || !c.marcable) return NO;
    BOOL si = ![self marcado:c];
    if (!si && c.c->tipo == KV_CAMPO_RADIO) return NO; /* de un grupo de radios siempre queda uno */
    BOOL habia = NO;
    for (KVCampo *o in pagina) habia |= o.c->marcado && [o.clave isEqualToString:c.clave];
    [self poner:[[KVCambio alloc] initConNum:c.c->id valor:c.valor marcable:YES marca:si] en:c original:si ? c.c->marcado : !habia && !c.c->marcado];
    return YES;
}
- (void)escribir:(NSString *)s en:(KVCampo *)c {
    if (!c.rellenable || c.marcable || [s isEqualToString:[self valor:c]]) return;
    [self poner:[[KVCambio alloc] initConNum:c.c->id valor:s marcable:NO marca:NO] en:c original:[s isEqualToString:c.valor]];
}
/* `original`: vuelve a estar como en el documento, y no hay nada que guardar... salvo que se esté guardando otra cosa. */
- (void)poner:(KVCambio *)x en:(KVCampo *)c original:(BOOL)si {
    /* un total que se calcula solo, puesto a mano al valor de antes, sí es un cambio */
    if (c.nombre.length && _calculados[c.nombre] && !c.marcable) si = NO;
    x->original = si;
    if (si && !_guardandose[c.clave]) [_cambios removeObjectForKey:c.clave];
    else _cambios[c.clave] = x;
}
- (NSArray<KVCambio *> *)cambios { return _cambios.allValues; }
- (NSArray<KVCambio *> *)foto {
    _guardandose = [_cambios copy];
    return _cambios.allValues;
}
- (void)guardados {
    [_guardandose enumerateKeysAndObjectsUsingBlock:^(NSString *k, KVCambio *x, BOOL *b) {
        (void)b;
        if ([self->_cambios[k] igual:x]) [self->_cambios removeObjectForKey:k];
    }];
    for (KVCambio *c in _cambios.allValues) c->original = NO;
    _guardandose = @{};
}
- (void)noGuardados {
    for (NSString *k in _cambios.allKeys) if (_cambios[k]->original) [_cambios removeObjectForKey:k];
    _guardandose = @{};
}
- (NSArray *)aLista {
    NSMutableArray *v = [NSMutableArray new];
    [_cambios enumerateKeysAndObjectsUsingBlock:^(NSString *k, KVCambio *c, BOOL *b) {
        (void)b;
        [v addObject:@[k, @(c.num), @(c.marcable), @(c.marca), c.valor]];
    }];
    return v;
}
- (NSArray<NSString *> *)deLista:(NSArray *)v {
    NSMutableArray *otros = [NSMutableArray new];
    for (NSArray *x in v) {
        if (![x isKindOfClass:NSArray.class] || x.count != 5 || ![x[0] isKindOfClass:NSString.class] || ![x[4] isKindOfClass:NSString.class]) continue;
        KVCambio *c = [[KVCambio alloc] initConNum:[x[1] intValue] valor:x[4] marcable:[x[2] boolValue] marca:[x[3] boolValue]], *ya = _cambios[x[0]];
        if (!ya) _cambios[x[0]] = c;
        else if (ya.marca != c.marca || ![ya.valor isEqualToString:c.valor]) [otros addObject:KVDecirCampo(x[0], c.marcable, c.valor)];
    }
    return otros;
}
@end

/* ==================== Anotaciones ==================== */

const int KV_CLAROS[4] = {0xffdc38, 0x7ed87e, 0x7cc0ff, 0xff8fbc}, KV_VIVOS[4] = {0x245fbb, 0xc43830, 0x2a8a4a, 0x202020};
static const float LADO_ICONO = 24;

static BOOL iguales(id a, id b) { return a == b || [a isEqual:b]; }
static int cuantos(NSData *d, size_t tam) { return (int)(d.length / tam); }

@implementation KVNota {
    BOOL _leida;
}
+ (KVNota *)nueva:(kv_nota_clase)k pagina:(int)p color:(int)color texto:(NSString *)s {
    KVNota *n = [self new];
    n->_clase = k;
    n->_pagina = p;
    n->_color = color;
    n->_texto = [s copy];
    n->_opacidad = 1;
    n->_recolorea = YES;
    return n;
}
+ (instancetype)marca:(kv_nota_clase)k pagina:(int)p color:(int)color cuadros:(NSData *)q texto:(NSString *)s {
    KVNota *n = [self nueva:k pagina:p color:color texto:s];
    if (k == KV_NOTA_RESALTADO) n->_opacidad = 0.45f;
    n->_cuadros = [q copy];
    [n medir:0];
    return n;
}
+ (instancetype)iconoEn:(int)p punto:(kv_punto)x ancho:(float)w alto:(float)h texto:(NSString *)s {
    KVNota *n = [self nueva:KV_NOTA_ICONO pagina:p color:KV_AMARILLA texto:s];
    float a = fmaxf(0, fminf(x.x - LADO_ICONO / 4, w - LADO_ICONO)), b = fmaxf(0, fminf(x.y - LADO_ICONO, h - LADO_ICONO));
    n.caja = (kv_rect){a, b, a + LADO_ICONO, b + LADO_ICONO};
    return n;
}
+ (instancetype)trazoEn:(int)p color:(int)color grosor:(float)g puntos:(NSData *)v {
    KVNota *n = [self nueva:KV_NOTA_TRAZO pagina:p color:color texto:nil];
    int c = cuantos(v, sizeof(kv_punto));
    n->_grosor = g;
    n->_puntos = [v copy];
    n->_tramos = [NSData dataWithBytes:&c length:sizeof(c)];
    [n medir:g / 2];
    return n;
}
- (KVNota *)conTramo:(NSData *)v {
    KVNota *n = [self conColor:_color texto:_texto];
    int c = cuantos(v, sizeof(kv_punto));
    NSMutableData *p = [_puntos mutableCopy], *t = [_tramos mutableCopy];
    [p appendData:v];
    [t appendBytes:&c length:sizeof(c)];
    n->_puntos = p;
    n->_tramos = t;
    [n medir:_grosor / 2];
    return n;
}
- (KVNota *)conColor:(int)color texto:(NSString *)s {
    KVNota *n = [KVNota nueva:_clase pagina:_pagina color:color texto:s];
    n->_num = _num;
    n->_opacidad = _opacidad;
    n->_grosor = _grosor;
    n->_autor = _autor;
    n->_fecha = _fecha;
    n->_cuadros = _cuadros;
    n->_puntos = _puntos;
    n->_tramos = _tramos;
    n->_recolorea = _recolorea;
    n.caja = self.caja;
    return n;
}
- (void)medir:(float)m {
    kv_rect r = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    const kv_cuad *q = _cuadros.bytes;
    for (int i = 0; i < cuantos(_cuadros, sizeof(*q)); i++)
        for (int k = 0; k < 4; k++) r = (kv_rect){fminf(r.x0, q[i].x[k]), fminf(r.y0, q[i].y[k]), fmaxf(r.x1, q[i].x[k]), fmaxf(r.y1, q[i].y[k])};
    const kv_punto *p = _puntos.bytes;
    for (int i = 0; i < cuantos(_puntos, sizeof(*p)); i++)
        r = (kv_rect){fminf(r.x0, p[i].x - m), fminf(r.y0, p[i].y - m), fmaxf(r.x1, p[i].x + m), fmaxf(r.y1, p[i].y + m)};
    self.caja = r;
}
- (BOOL)marca { return _clase >= KV_NOTA_RESALTADO && _clase <= KV_NOTA_TACHADO; }
- (BOOL)completa { return _color >= 0 && (_clase == KV_NOTA_ICONO || _cuadros || _puntos); } /* se sabe todo para volver a crearla */
- (BOOL)conTexto { return _texto.length > 0; }
/* Las del documento sin número están bloqueadas. */
- (BOOL)cambiable { return _num > 0 || (!_leida && _clase != KV_NOTA_OTRA && self.completa); }
- (BOOL)tocable:(BOOL)si { return (self.conTexto || (si && self.cambiable)) && self.caja.x1 > self.caja.x0 && self.caja.y1 > self.caja.y0; }
+ (NSArray<NSNumber *> *)coloresDe:(kv_nota_clase)k {
    const int *v = k == KV_NOTA_RESALTADO || k == KV_NOTA_ICONO ? KV_CLAROS : KV_VIVOS;
    int uno = k == KV_NOTA_ICONO ? KV_AMARILLA : k == KV_NOTA_SUBRAYADO || k == KV_NOTA_TACHADO ? KV_SUBRAYAR : v[0];
    return @[@(uno), @(v[1]), @(v[2]), @(v[3])];
}
- (BOOL)mismoDibujo:(KVNota *)n { return iguales(_cuadros, n->_cuadros) && iguales(_puntos, n->_puntos) && iguales(_tramos, n->_tramos); }
+ (BOOL)igual:(KVNota *)a a:(KVNota *)b {
    return a == b || (a && b && a.color == b.color && [a mismoDibujo:b] && iguales(a.conTexto ? a.texto : nil, b.conTexto ? b.texto : nil));
}
/* De una marca de varios renglones o de un trazo, lo dibujado y no la caja entera. */
- (float)distanciaA:(kv_punto)z {
    float mejor = INFINITY;
    const kv_cuad *q = _cuadros.bytes;
    for (int i = 0; i < cuantos(_cuadros, sizeof(*q)); i++) {
        KVCaja *c = [KVCaja new];
        c.caja = (kv_rect){fminf(fminf(q[i].x[0], q[i].x[1]), fminf(q[i].x[2], q[i].x[3])), fminf(fminf(q[i].y[0], q[i].y[1]), fminf(q[i].y[2], q[i].y[3])),
                           fmaxf(fmaxf(q[i].x[0], q[i].x[1]), fmaxf(q[i].x[2], q[i].x[3])), fmaxf(fmaxf(q[i].y[0], q[i].y[1]), fmaxf(q[i].y[2], q[i].y[3]))};
        mejor = fminf(mejor, [c distanciaA:z]);
    }
    const kv_punto *p = _puntos.bytes;
    const int *t = _tramos.bytes;
    for (int k = 0, a = 0; k < cuantos(_tramos, sizeof(int)); a += t[k++]) {
        for (int i = a; i < a + t[k]; i++) {
            kv_punto u = p[i], w = p[MIN(i + 1, a + t[k] - 1)];
            float vx = w.x - u.x, vy = w.y - u.y, l = vx * vx + vy * vy;
            float e = l == 0 ? 0 : fmaxf(0, fminf(1, ((z.x - u.x) * vx + (z.y - u.y) * vy) / l));
            mejor = fminf(mejor, fmaxf(0, hypotf(u.x + e * vx - z.x, u.y + e * vy - z.y) - _grosor / 2));
        }
    }
    return isfinite(mejor) ? mejor : [super distanciaA:z];
}
+ (NSArray<KVNota *> *)leer:(kv_doc *)d pagina:(int)p {
    kv_nota *v = NULL;
    int n = kv_doc_notas(d, p, &v);
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < n; i++) {
        const kv_nota *q = &v[i];
        KVNota *x = [self nueva:q->clase pagina:p color:q->color texto:copia(q->texto)];
        x->_num = q->id;
        x->_leida = YES;
        x->_opacidad = q->opacidad;
        x->_grosor = q->grosor;
        x->_autor = copia(q->autor);
        x->_fecha = copia(q->fecha);
        x->_recolorea = q->recolorea;
        if (q->cuadros && q->n_cuadros > 0) x->_cuadros = [NSData dataWithBytes:q->cuadros length:(size_t)q->n_cuadros * sizeof(kv_cuad)];
        if (q->puntos && q->tramos && q->n_puntos > 0) {
            x->_puntos = [NSData dataWithBytes:q->puntos length:(size_t)q->n_puntos * sizeof(kv_punto)];
            x->_tramos = [NSData dataWithBytes:q->tramos length:(size_t)q->n_tramos * sizeof(int)];
        }
        x.caja = q->caja;
        [r addObject:x];
    }
    if (n > 0) kv_notas_liberar(v, n);
    return r;
}
- (NSDictionary *)aLista {
    NSMutableDictionary *d = [@{@"pagina": @(_pagina), @"clase": @(_clase), @"num": @(_num), @"color": @(_color), @"opacidad": @(_opacidad),
        @"grosor": @(_grosor), @"recolorea": @(_recolorea), @"caja": @[@(self.caja.x0), @(self.caja.y0), @(self.caja.x1), @(self.caja.y1)]} mutableCopy];
    d[@"autor"] = _autor;
    d[@"texto"] = _texto;
    d[@"fecha"] = _fecha;
    d[@"cuadros"] = _cuadros;
    d[@"puntos"] = _puntos;
    d[@"tramos"] = _tramos;
    return d;
}
+ (KVNota *)deLista:(id)x {
    NSDictionary *d = x;
    if (![d isKindOfClass:NSDictionary.class]) return nil;
    NSArray *c = d[@"caja"];
    NSData *q = d[@"cuadros"], *p = d[@"puntos"], *t = d[@"tramos"];
    if (![c isKindOfClass:NSArray.class] || c.count != 4 || q.length % sizeof(kv_cuad) || p.length % sizeof(kv_punto) || t.length % sizeof(int)) return nil;
    int suma = 0;
    for (int i = 0; i < cuantos(t, sizeof(int)); i++) suma += MAX(0, ((const int *)t.bytes)[i]);
    if (suma != cuantos(p, sizeof(kv_punto))) return nil;
    KVNota *n = [self nueva:(kv_nota_clase)[d[@"clase"] intValue] pagina:[d[@"pagina"] intValue] color:[d[@"color"] intValue] texto:d[@"texto"]];
    n->_num = [d[@"num"] intValue];
    n->_opacidad = [d[@"opacidad"] floatValue];
    n->_grosor = [d[@"grosor"] floatValue];
    n->_recolorea = [d[@"recolorea"] boolValue];
    n->_autor = d[@"autor"];
    n->_fecha = d[@"fecha"];
    n->_cuadros = q;
    n->_puntos = p;
    n->_tramos = t;
    n.caja = (kv_rect){[c[0] floatValue], [c[1] floatValue], [c[2] floatValue], [c[3] floatValue]};
    return n;
}
@end

@implementation KVFicha {
@public
    KVNota *guardandose;
    BOOL enMarcha;
    int num;
}
- (instancetype)init {
    if ((self = [super init])) _clave = NSUUID.UUID.UUIDString;
    return self;
}
- (void)ponerClave:(NSString *)s { _clave = [s copy]; }
- (void)ponerAntes:(KVNota *)a { _antes = a; }
- (void)ponerAhora:(KVNota *)a { _ahora = a; }
- (BOOL)pendiente { return ![KVNota igual:_antes a:_ahora]; }
- (int)pagina { return (_ahora ?: _antes).pagina; }
/* ¿Puede quedar así? Una que solo estaba en el fichero no se puede volver a crear una vez borrada. */
- (BOOL)posible:(KVNota *)n { return !n || _antes || n.completa; }
@end

@interface KVPaso : NSObject {
@public
    KVFicha *f;
    KVNota *de, *a;
}
@end
@implementation KVPaso @end

@implementation KVAnotaciones {
    NSMutableArray<KVFicha *> *_fichas;
    NSMutableArray<KVPaso *> *_pasos;
    NSUInteger _hechos;
    KVFicha *_dibujo;   /* la del último trazo, mientras se sigue dibujando */
    KVNota *_borrador;
    KVFicha *_deBorrador;
    NSString *_claveBorrador;
}
enum { TOPE_PASOS = 200 };

- (instancetype)init {
    if ((self = [super init])) {
        _fichas = [NSMutableArray new];
        _pasos = [NSMutableArray new];
    }
    return self;
}
- (NSArray<KVFicha *> *)fichas { return _fichas; }
- (BOOL)hay {
    for (KVFicha *f in _fichas) if (f.pendiente) return YES;
    return NO;
}
- (KVFicha *)conocida:(KVNota *)n {
    for (KVFicha *f in _fichas) if (f.antes && (f.antes == n || (n.num > 0 && f->num == n.num && f.antes.pagina == n.pagina))) return f;
    return nil;
}
- (KVFicha *)ficha:(KVNota *)n {
    KVFicha *f = [self conocida:n];
    if (f) return f;
    f = [KVFicha new];
    [f ponerAntes:n];
    [f ponerAhora:n];
    f->num = n.num;
    [_fichas addObject:f];
    return f;
}
- (KVNota *)ahora:(KVNota *)n {
    KVFicha *f = [self conocida:n];
    return f ? f.ahora : n;
}
- (KVFicha *)en:(int)pagina notas:(NSArray<KVNota *> *)delDocumento seGuarda:(BOOL)si punto:(kv_punto)p margen:(float)m {
    NSMutableArray<KVNota *> *v = [NSMutableArray new];
    for (KVNota *n in delDocumento) if ([[self ahora:n] tocable:si]) [v addObject:n];
    NSArray<KVFicha *> *nuevas = [self nuevas:pagina];
    for (KVFicha *f in nuevas) [v addObject:f.ahora];
    KVNota *n = [KVCaja en:v punto:p margen:m vale:nil];
    if (!n) return nil;
    for (KVFicha *f in nuevas) if (f.ahora == n) return f;
    return [self ficha:n];
}
- (NSArray<KVFicha *> *)nuevas:(int)pagina {
    NSMutableArray *v = [NSMutableArray new];
    for (KVFicha *f in _fichas) if (!f.antes && f.ahora.pagina == pagina && f.ahora) [v addObject:f];
    return v;
}
- (void)poner:(KVNota *)n en:(KVFicha *)f {
    [_pasos removeObjectsInRange:NSMakeRange(_hechos, _pasos.count - _hechos)];
    KVPaso *p = [KVPaso new];
    p->f = f;
    p->de = f.ahora;
    p->a = n;
    [_pasos addObject:p];
    if (_pasos.count > TOPE_PASOS) [_pasos removeObjectAtIndex:0];
    _hechos = _pasos.count;
    [f ponerAhora:n];
    _version++;
}
- (KVFicha *)anadir:(KVNota *)n {
    _dibujo = nil;
    KVFicha *f = [KVFicha new];
    [_fichas addObject:f];
    [self poner:n en:f];
    return f;
}
- (void)cambiar:(KVFicha *)f color:(int)color texto:(NSString *)s {
    _dibujo = nil;
    if (f.ahora && (color != f.ahora.color || ![s ?: @"" isEqualToString:f.ahora.texto ?: @""])) [self poner:[f.ahora conColor:color texto:s] en:f];
}
- (void)borrar:(KVFicha *)f {
    _dibujo = nil;
    if (f.ahora) [self poner:nil en:f];
}
- (void)trazar:(int)pagina color:(int)color grosor:(float)g puntos:(NSData *)v {
    KVFicha *f = _dibujo;
    KVNota *n = !f || f.antes || f->enMarcha ? nil : f.ahora;
    if (n && n.pagina == pagina && n.color == color && n.grosor == g) {
        [self poner:[n conTramo:v] en:f];
        return;
    }
    _dibujo = [self anadir:[KVNota trazoEn:pagina color:color grosor:g puntos:v]];
}
- (void)acabarDibujo { _dibujo = nil; }
- (BOOL)puedeDeshacer { return _hechos > 0; }
- (BOOL)puedeRehacer { return _hechos < _pasos.count; }
- (int)deshacer {
    while (_hechos > 0) {
        KVPaso *p = _pasos[--_hechos];
        if (![p->f posible:p->de]) continue;
        [p->f ponerAhora:p->de];
        _version++;
        return (p->de ?: p->a).pagina;
    }
    return -1;
}
- (int)rehacer {
    while (_hechos < _pasos.count) {
        KVPaso *p = _pasos[_hechos++];
        if (![p->f posible:p->a]) continue;
        [p->f ponerAhora:p->a];
        _version++;
        return (p->a ?: p->de).pagina;
    }
    return -1;
}
- (void)guardadas:(const int *)nuevos {
    int k = 0;
    for (KVFicha *f in _fichas) {
        if (!f->enMarcha) continue;
        KVNota *n = f->guardandose;
        if (!n) f->num = 0;
        else if (!f.antes || ![f.antes mismoDibujo:n]) f->num = nuevos[k++];
        [f ponerAntes:n];
    }
    [self noGuardadas];
}
- (void)noGuardadas {
    for (KVFicha *f in _fichas) {
        f->enMarcha = NO;
        f->guardandose = nil;
    }
    _version++;
}
- (void)borrador:(KVNota *)n de:(KVFicha *)f clave:(NSString *)clave {
    _borrador = n;
    _deBorrador = n ? f : nil;
    _claveBorrador = [clave copy];
}
- (NSArray *)aLista {
    NSMutableArray *v = [NSMutableArray new];
    for (KVFicha *f in _fichas) {
        BOOL medio = f == _deBorrador;
        if (medio || f.pendiente) [v addObject:@[@(f->num), [f.antes aLista] ?: @NO, [medio ? _borrador : f.ahora aLista] ?: @NO, f.clave]];
    }
    if (_borrador && !_deBorrador) [v addObject:@[@0, @NO, [_borrador aLista], _claveBorrador ?: @""]];
    return v;
}
- (NSArray<NSString *> *)deLista:(NSArray *)v paginas:(int)n {
    NSMutableArray *otros = [NSMutableArray new];
    for (NSArray *x in v) {
        if (![x isKindOfClass:NSArray.class] || x.count != 4 || ![x[3] isKindOfClass:NSString.class]) continue;
        KVFicha *f = [KVFicha new], *ya = nil;
        f->num = [x[0] intValue];
        [f ponerClave:x[3]];
        [f ponerAntes:[KVNota deLista:x[1]]];
        [f ponerAhora:[KVNota deLista:x[2]]];
        int p = (f.ahora ?: f.antes).pagina;
        if ((!f.antes && !f.ahora) || p < 0 || p >= n) continue;
        for (KVFicha *o in _fichas) if ([o.clave isEqualToString:f.clave] || (f.antes && o.antes && f->num > 0 && o->num == f->num && o.antes.pagina == f.antes.pagina)) ya = o;
        if (!ya || !ya.pendiente) {
            if (ya) [_fichas removeObjectIdenticalTo:ya]; /* solo se había mirado */
            [_fichas addObject:f];
        } else if (f.ahora.conTexto && ![f.ahora.texto isEqualToString:ya.ahora.texto ?: @""]) {
            [otros addObject:f.ahora.texto];
        }
    }
    _version++;
    return otros;
}
@end

/* ==================== Guardar ==================== */

@implementation KVEdicion {
    KVFormulario *_f;
    KVAnotaciones *_a;
    NSArray<KVCambio *> *_campos;
    NSMutableArray<KVNota *> *_nuevas;
    NSMutableArray<NSDictionary *> *_cambios;
    NSMutableData *_ids;
}
- (instancetype)initConFormulario:(KVFormulario *)f notas:(KVAnotaciones *)a {
    if (!(self = [super init])) return nil;
    _f = f;
    _a = a;
    _campos = [f foto];
    _nuevas = [NSMutableArray new];
    _cambios = [NSMutableArray new];
    for (KVFicha *x in a.fichas) {
        x->enMarcha = x.pendiente;
        x->guardandose = x.ahora;
        if (!x->enMarcha) continue;
        KVNota *v = x.antes, *n = x.ahora;
        if (n && (!v || ![v mismoDibujo:n])) [_nuevas addObject:n];
        if (!v) continue;
        if (!n || ![v mismoDibujo:n]) [_cambios addObject:@{@"pagina": @(v.pagina), @"num": @(x->num), @"borrar": @YES}];
        else {
            NSMutableDictionary *d = [@{@"pagina": @(v.pagina), @"num": @(x->num), @"color": @(n.color == v.color ? -1 : n.color)} mutableCopy];
            d[@"texto"] = !n.conTexto ? v.conTexto ? @"" : nil : [n.texto isEqualToString:v.texto ?: @""] ? nil : n.texto;
            [_cambios addObject:d];
        }
    }
    _ids = [NSMutableData dataWithLength:(_nuevas.count + 1) * sizeof(int)];
    return self;
}
- (BOOL)vacia { return !_campos.count && !_nuevas.count && !_cambios.count; }
- (kv_err)escribir:(kv_doc *)d en:(NSString *)ruta {
    size_t nc = _campos.count, nn = _nuevas.count, nm = _cambios.count;
    kv_cambio *c = calloc(nc + 1, sizeof(*c));
    kv_nota_nueva *v = calloc(nn + 1, sizeof(*v));
    kv_nota_cambio *m = calloc(nm + 1, sizeof(*m));
    kv_err e = KV_E_MEMORIA;
    @autoreleasepool { /* los UTF8String viven hasta aquí */
        if (c && v && m) {
            for (size_t i = 0; i < nc; i++) c[i] = (kv_cambio){_campos[i].num, !_campos[i].marcable ? utf8(_campos[i].valor) : _campos[i].marca ? "1" : ""};
            for (size_t i = 0; i < nn; i++) {
                KVNota *n = _nuevas[i];
                v[i] = (kv_nota_nueva){.pagina = n.pagina, .clase = n.clase, .color = n.color, .opacidad = n.opacidad, .grosor = n.grosor, .caja = n.caja,
                    .texto = n.conTexto ? utf8(n.texto) : NULL, .cuadros = n.cuadros.bytes, .n_cuadros = cuantos(n.cuadros, sizeof(kv_cuad)),
                    .puntos = n.puntos.bytes, .n_puntos = cuantos(n.puntos, sizeof(kv_punto)), .tramos = n.tramos.bytes, .n_tramos = cuantos(n.tramos, sizeof(int))};
            }
            for (size_t i = 0; i < nm; i++) {
                NSDictionary *q = _cambios[i];
                NSString *t = q[@"texto"];
                m[i] = (kv_nota_cambio){.pagina = [q[@"pagina"] intValue], .id = [q[@"num"] intValue], .borrar = [q[@"borrar"] boolValue],
                                        .color = q[@"color"] ? [q[@"color"] intValue] : -1, .texto = t ? utf8(t) : NULL};
            }
            kv_edicion x = {.campos = c, .n_campos = (int)nc, .nuevas = v, .n_nuevas = (int)nn, .notas = m, .n_notas = (int)nm, .ids = _ids.mutableBytes};
            e = kv_doc_guardar(d, &x, ruta.fileSystemRepresentation, -1);
        }
    }
    free(c);
    free(v);
    free(m);
    return e;
}
- (void)guardada {
    [_f guardados];
    [_a guardadas:_ids.bytes];
}
@end
