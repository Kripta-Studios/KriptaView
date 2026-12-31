/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVBuscador.h"
#import "KVLienzo.h"
#import "KVVentana.h"

#include <stdatomic.h>

/* Lo que ve el hilo de búsqueda. */
@interface KVAvisoBusqueda : NSObject { @public __weak KVBuscador *de; atomic_bool avisado; } @end
@implementation KVAvisoBusqueda @end

@implementation KVBuscador {
    __weak KVVisor *_visor;
    NSSearchField *_campo;
    NSTextField *_cuenta;
    NSButton *_antes, *_despues;
    unsigned _opciones;

    kv_busqueda *_b;
    KVFichero *_f;               /* vivo mientras dure la búsqueda */
    KVAvisoBusqueda *_ctx;
    NSString *_buscado;
    NSMutableData *_v;
    int _n, _actual;
    kv_hallazgo _este;           /* el actual, para encontrarlo cuando llegan otros por delante */
    int _desde;                  /* página en la que se empezó */
    BOOL _terminada, _saltar;
    NSUInteger _turno;
}

- (instancetype)initConVisor:(KVVisor *)v {
    if (!(self = [super init])) return nil;
    _visor = v;
    _actual = -1;
    _campo = [NSSearchField new];
    _campo.placeholderString = L(@"Buscar en el documento");
    _campo.delegate = self;
    _campo.controlSize = NSControlSizeLarge;
    _campo.focusRingType = NSFocusRingTypeNone;
    _campo.accessibilityLabel = L(@"Buscar en el documento");
    _campo.searchMenuTemplate = [self menuOpciones];
    _cuenta = [NSTextField labelWithString:@""];
    _cuenta.font = [NSFont monospacedDigitSystemFontOfSize:11.5 weight:NSFontWeightRegular];
    _cuenta.textColor = NSColor.secondaryLabelColor;
    _cuenta.alignment = NSTextAlignmentRight;
    _antes = [self boton:@"chevron.up" texto:L(@"Resultado anterior") accion:@selector(anterior:)];
    _despues = [self boton:@"chevron.down" texto:L(@"Resultado siguiente") accion:@selector(siguiente:)];
    NSButton *x = [self boton:@"xmark" texto:L(@"Cerrar") accion:@selector(cerrarBoton:)];
    NSStackView *p = [NSStackView stackViewWithViews:@[_campo, _cuenta, _antes, _despues, x]];
    p.edgeInsets = NSEdgeInsetsMake(0, 7, 0, 9);
    [p.heightAnchor constraintEqualToConstant:40].active = YES;
    p.spacing = 4;
    [p setCustomSpacing:8 afterView:_campo];
    [p setCustomSpacing:8 afterView:_cuenta];
    NSLayoutConstraint *a = [_campo.widthAnchor constraintEqualToConstant:230];
    a.priority = 700;
    a.active = YES;
    [_campo.widthAnchor constraintGreaterThanOrEqualToConstant:110].active = YES;
    [_cuenta.widthAnchor constraintGreaterThanOrEqualToConstant:62].active = YES;
    _vista = KVCristal(p, 20);
    _vista.alphaValue = 0;
    _vista.hidden = YES;
    return self;
}

- (void)dealloc { [self parar]; }

- (NSButton *)boton:(NSString *)s texto:(NSString *)t accion:(SEL)a {
    NSButton *b = [NSButton buttonWithImage:[[NSImage imageWithSystemSymbolName:s accessibilityDescription:t]
        imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:12 weight:NSFontWeightMedium]] target:self action:a];
    b.bordered = NO;
    b.toolTip = t;
    b.accessibilityLabel = t;
    [b.widthAnchor constraintEqualToConstant:24].active = YES;
    [b.heightAnchor constraintEqualToConstant:24].active = YES;
    return b;
}

- (NSMenu *)menuOpciones {
    NSMenu *m = [NSMenu new];
    NSArray *t = @[L(@"Distinguir mayúsculas"), L(@"Distinguir acentos"), L(@"Palabras enteras")];
    for (NSUInteger i = 0; i < 3; i++) {
        NSMenuItem *x = [m addItemWithTitle:t[i] action:@selector(opcion:) keyEquivalent:@""];
        x.target = self;
        x.tag = 1 << i; /* KV_BUSCAR_MAYUSCULAS, _ACENTOS y _PALABRA */
        x.state = (_opciones & (1u << i)) != 0;
    }
    return m;
}

- (void)opcion:(NSMenuItem *)i {
    _opciones ^= (unsigned)i.tag;
    _campo.searchMenuTemplate = [self menuOpciones];
    [self buscar:_campo.stringValue otra:YES];
}

/* ---------- abrir y cerrar ---------- */

static BOOL sinMovimiento(void) { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }

- (void)abrir:(NSString *)s {
    if (!s && !_campo.stringValue.length && !KVEnPrueba()) s = [[NSPasteboard pasteboardWithName:NSPasteboardNameFind] stringForType:NSPasteboardTypeString];
    if (s.length && s.length < 200) _campo.stringValue = s;
    if (!_abierto) {
        _abierto = YES;
        _vista.hidden = NO;
        _arriba.constant = ARRIBA;
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
            c.duration = sinMovimiento() ? 0 : 0.16;
            self->_vista.animator.alphaValue = 1;
        }];
    }
    [_vista.window makeFirstResponder:_campo]; /* deja el texto seleccionado */
    if (_campo.stringValue.length) [self buscar:_campo.stringValue otra:NO];
}

- (void)cerrar {
    if (!_abierto) return;
    _abierto = NO;
    [self parar];
    _buscado = nil;
    _n = 0;
    _actual = -1;
    [_visor.lienzo hallazgos:NULL n:0 actual:-1];
    [_vista.window makeFirstResponder:_visor.lienzo];
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = sinMovimiento() ? 0 : 0.12;
        self->_vista.animator.alphaValue = 0;
    } completionHandler:^{ if (!self->_abierto) self->_vista.hidden = YES; }];
}

- (void)cerrarBoton:(id)s { (void)s; [self cerrar]; }
- (void)siguiente:(id)s { (void)s; [self saltar:1]; }
- (void)anterior:(id)s { (void)s; [self saltar:-1]; }

/* ---------- búsqueda ---------- */

static void alAvisar(void *ctx) {
    KVAvisoBusqueda *c = (__bridge KVAvisoBusqueda *)ctx;
    if (atomic_exchange(&c->avisado, true)) return;
    /* en documentos largos llegan muchos seguidos: con verlos veinte veces por segundo basta */
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        atomic_store(&c->avisado, false);
        KVBuscador *b = c->de;
        if (b && b->_ctx == c) [b leer];
    });
}

- (void)parar {
    if (!_b) return;
    kv_busqueda *b = _b;
    KVFichero *f = _f;
    KVAvisoBusqueda *c = _ctx;
    _b = NULL;
    _f = nil;
    _ctx = nil;
    dispatch_async(KVFondo(), ^{ /* espera a su hilo */
        kv_busqueda_cerrar(b);
        (void)f;
        (void)c;
    });
}

- (void)buscar:(NSString *)s otra:(BOOL)otra {
    if (!otra && [s isEqualToString:_buscado]) return;
    [self parar];
    _buscado = [s copy];
    _n = 0;
    _actual = -1;
    _terminada = NO;
    _saltar = YES;
    if (!s.length || !_visor.fichero) {
        _buscado = nil;
        _cuenta.stringValue = @"";
        [_visor.lienzo hallazgos:NULL n:0 actual:-1];
        [self botones];
        return;
    }
    if (!KVEnPrueba()) {
        NSPasteboard *p = [NSPasteboard pasteboardWithName:NSPasteboardNameFind];
        [p clearContents];
        [p setString:s forType:NSPasteboardTypeString];
    }
    _desde = _visor.pagina;
    _f = _visor.fichero;
    _ctx = [KVAvisoBusqueda new];
    _ctx->de = self;
    _b = kv_busqueda_nueva(_f.doc, s.UTF8String, _opciones, _desde, alAvisar, (__bridge void *)_ctx);
    [self leer];
}

- (void)repetir {
    if (!_abierto || !_buscado) return;
    [self buscar:_buscado otra:YES];
    _saltar = NO; /* el documento se ha recargado: no hay que mover lo que se está leyendo */
}

static int orden(const kv_hallazgo *a, const kv_hallazgo *b) {
    return a->pagina != b->pagina ? (a->pagina < b->pagina ? -1 : 1) : a->desde < b->desde ? -1 : a->desde > b->desde;
}

- (void)leer {
    if (!_b) return;
    int n = 0, vistas;
    bool fin = false;
    kv_busqueda_estado(_b, &n, &vistas, &fin);
    if (n != _n) {
        if (!_v) _v = [NSMutableData new];
        _v.length = (size_t)n * sizeof(kv_hallazgo);
        _n = n > 0 ? kv_busqueda_leer(_b, 0, _v.mutableBytes, n) : 0;
    }
    _terminada = fin;
    const kv_hallazgo *v = _v.bytes;
    if (_actual >= 0) { /* el mismo, aunque hayan llegado otros antes */
        int lo = 0, hi = _n;
        while (lo < hi) { int c = (lo + hi) / 2; if (orden(&v[c], &_este) < 0) lo = c + 1; else hi = c; }
        _actual = lo < _n ? lo : _n - 1;
    } else if (_n > 0) {
        int i = 0;
        while (i < _n && v[i].pagina < _desde) i++;
        if (i == _n) i = 0;
        [self poner:i mostrar:_saltar];
    }
    [_visor.lienzo hallazgos:v n:_n actual:_actual];
    [self botones];
}

- (NSString *)resumen {
    if (!_buscado) return @"";
    if (_n == 0) return !_terminada ? L(@"Buscando…") : kv_busqueda_sin_leer(_b) ? L(@"Búsqueda incompleta") : L(@"Sin resultados");
    NSString *s = [NSString stringWithFormat:_terminada ? L(@"%d de %d") : L(@"%d de %d…"), _actual + 1, _n];
    return _terminada && kv_busqueda_sin_leer(_b) ? [s stringByAppendingString:@"+"] : s;
}

- (void)botones {
    NSString *s = [self resumen];
    if (![s isEqualToString:_cuenta.stringValue]) {
        _cuenta.stringValue = s;
        if (_terminada && _n > 0 && kv_busqueda_sin_leer(_b)) s = [NSString stringWithFormat:@"%@. %@", s, L(@"Búsqueda incompleta")];
        if (_terminada) NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification,
            @{NSAccessibilityAnnouncementKey: s, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityMedium)});
    }
    _antes.enabled = _despues.enabled = _n > 0;
}

- (void)poner:(int)i mostrar:(BOOL)si {
    _actual = i;
    _este = ((const kv_hallazgo *)_v.bytes)[i];
    if (!si) return;
    kv_hallazgo h = _este;
    __weak KVBuscador *yo = self;
    [_visor.lienzo datos:h.pagina listos:^(KVDatos *d) {
        KVBuscador *b = yo;
        kv_cuad c;
        if (!b || orden(&b->_este, &h) != 0 || !d.texto || kv_texto_cajas(d.texto, h.desde, h.hasta, &c, 1) < 1) return;
        kv_rect r = {c.x[0], c.y[0], c.x[0], c.y[0]};
        for (int k = 1; k < 4; k++) {
            r.x0 = fminf(r.x0, c.x[k]); r.x1 = fmaxf(r.x1, c.x[k]);
            r.y0 = fminf(r.y0, c.y[k]); r.y1 = fmaxf(r.y1, c.y[k]);
        }
        [b mostrarCaja:r pagina:h.pagina];
    }];
}

enum { ARRIBA = 10, AIRE = 8 };

- (void)mostrarCaja:(kv_rect)r pagina:(int)p {
    [_vista.superview layoutSubtreeIfNeeded];
    NSRect mia = _vista.frame, tapa = NSMakeRect(mia.origin.x - AIRE, 0, mia.size.width + 2 * AIRE, ARRIBA + mia.size.height + AIRE);
    NSRect d = [_visor mostrarPagina:p caja:r tapa:tapa];
    /* al principio del documento no se puede subir más: se aparta la barra */
    double y = NSIntersectsRect(d, tapa) ? NSMaxY(d) + AIRE : ARRIBA;
    if (_arriba.constant == y) return;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = sinMovimiento() ? 0 : 0.16;
        self->_arriba.animator.constant = y;
    }];
}

- (void)saltar:(int)n {
    if (!_buscado) { [self abrir:nil]; return; }
    if (_n == 0 && _terminada && kv_busqueda_sin_leer(_b)) { [self buscar:_buscado otra:YES]; return; } /* puede que ahora sí haya memoria */
    if (_n == 0) { if (_terminada) NSBeep(); return; }
    [self poner:((_actual + n) % _n + _n) % _n mostrar:YES];
    [_visor.lienzo hallazgos:_v.bytes n:_n actual:_actual];
    [self botones];
}

/* ---------- campo ---------- */

- (void)controlTextDidChange:(NSNotification *)n {
    (void)n;
    NSUInteger t = ++_turno;
    NSString *s = _campo.stringValue;
    __weak KVBuscador *yo = self;
    /* con una o dos letras saldrían miles: se da tiempo a escribir la siguiente */
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (s.length < 3 ? 250 : 60) * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        KVBuscador *b = yo;
        if (b && b->_turno == t && b->_abierto) [b buscar:s otra:NO];
    });
}

- (BOOL)control:(NSControl *)c textView:(NSTextView *)t doCommandBySelector:(SEL)a {
    (void)c; (void)t;
    if (a == @selector(insertNewline:)) {
        if (![_campo.stringValue isEqualToString:_buscado ?: @""]) [self buscar:_campo.stringValue otra:NO];
        else [self saltar:NSApp.currentEvent.modifierFlags & NSEventModifierFlagShift ? -1 : 1];
        return YES;
    }
    if (a == @selector(cancelOperation:)) { [self cerrar]; return YES; }
    if (a == @selector(moveDown:)) { [self saltar:1]; return YES; }
    if (a == @selector(moveUp:)) { [self saltar:-1]; return YES; }
    return NO;
}

@end
