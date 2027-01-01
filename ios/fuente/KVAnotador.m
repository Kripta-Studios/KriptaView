/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVAnotador.h"
#import <objc/runtime.h>

/* ==================== Escribir un comentario ==================== */

/* Un toque de más no tira lo escrito: solo se cierra con sus botones. */
@interface KVEscribir : UIViewController <KVAcabable>
@property (nonatomic, copy) void (^alCambiar)(NSString *_Nullable s); /* nil: se ha cerrado */
- (instancetype)initCon:(NSString *)titulo texto:(nullable NSString *)t al:(void (^)(NSString *s))al;
@end
@implementation KVEscribir {
    UITextView *_t;
    UILabel *_hueco;
    void (^_al)(NSString *);
    NSString *_inicial;
}
- (instancetype)initCon:(NSString *)titulo texto:(NSString *)t al:(void (^)(NSString *))al {
    if (!(self = [super init])) return nil;
    self.title = titulo;
    _inicial = t;
    _al = [al copy];
    self.modalPresentationStyle = UIModalPresentationFormSheet;
    self.modalInPresentation = YES;
    self.preferredContentSize = CGSizeMake(420, 280);
    /* en el iPad, la media es media tarjeta: una línea para escribir */
    UISheetPresentationControllerDetent *media = [UISheetPresentationControllerDetent mediumDetent], *entera = [UISheetPresentationControllerDetent largeDetent];
    self.sheetPresentationController.detents = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone ? @[media, entera] : @[entera];
    self.sheetPresentationController.preferredCornerRadius = 28;
    return self;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = KVPintura(KVPlano);
    UILabel *n = KVRotulo(18, KVTexto, YES);
    n.text = self.title;
    n.accessibilityTraits = UIAccessibilityTraitHeader;
    _t = [UITextView new];
    _t.font = KVLetraDe(17, NO);
    _t.adjustsFontForContentSizeCategory = YES;
    _t.textColor = KVPintura(KVTexto);
    _t.backgroundColor = KVPintura(KVPlanoAlto);
    _t.layer.cornerRadius = 16;
    _t.textContainerInset = UIEdgeInsetsMake(12, 10, 12, 10);
    _t.text = _inicial;
    _t.accessibilityLabel = self.title;
    _hueco = KVRotulo(17, KVTextoSuave, NO);
    _hueco.text = L(@"escribe_aqui");
    _hueco.isAccessibilityElement = NO;
    __weak KVEscribir *yo = self;
    UIButton *no = KVBoton(L(@"cancelar"), NO, ^(UIButton *b) { (void)b; [yo cancelarTecla]; });
    UIButton *si = KVBoton(L(@"hecho"), YES, ^(UIButton *b) { (void)b; [yo hecho]; });
    UIStackView *pie = KVFila(@[[UIView new], no, si]);
    pie.spacing = 8;
    UIStackView *c = KVColumna(@[n, _t, pie]);
    c.spacing = 12;
    c.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:c];
    _hueco.translatesAutoresizingMaskIntoConstraints = NO;
    [_t addSubview:_hueco];
    UILayoutGuide *g = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[[c.topAnchor constraintEqualToAnchor:g.topAnchor constant:24], [c.leadingAnchor constraintEqualToAnchor:g.leadingAnchor constant:24],
        [c.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-24], [c.bottomAnchor constraintEqualToAnchor:self.view.keyboardLayoutGuide.topAnchor constant:-12],
        [_hueco.topAnchor constraintEqualToAnchor:_t.topAnchor constant:12], [_hueco.leadingAnchor constraintEqualToAnchor:_t.leadingAnchor constant:15]]];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(cambia) name:UITextViewTextDidChangeNotification object:_t];
    _hueco.hidden = _t.hasText;
}
- (void)cambia {
    _hueco.hidden = _t.hasText;
    if (_alCambiar) _alCambiar(self.escrito);
}
- (NSString *)escrito { return [_t.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]; }
- (void)viewDidAppear:(BOOL)a {
    [super viewDidAppear:a];
    [_t becomeFirstResponder];
}
- (NSArray<UIKeyCommand *> *)keyCommands {
    return @[[UIKeyCommand keyCommandWithInput:@"\r" modifierFlags:UIKeyModifierCommand action:@selector(hecho)],
             [UIKeyCommand keyCommandWithInput:UIKeyInputEscape modifierFlags:0 action:@selector(cancelarTecla)]];
}
- (void)acabarYa { [self hecho]; }
- (void)cancelarTecla {
    if (_alCambiar) _alCambiar(nil);
    [self dismissViewControllerAnimated:YES completion:nil];
}
- (void)hecho {
    NSString *s = self.isViewLoaded ? self.escrito : _inicial ?: @"";
    void (^al)(NSString *) = _al;
    if (_alCambiar) _alCambiar(nil);
    [self dismissViewControllerAnimated:YES completion:nil];
    al(s);
}
@end

/* ==================== Anotador ==================== */

NSString *KVNombreNota(KVNota *n) {
    NSArray *t = @[@"anotacion", @"n_resaltado", @"n_subrayado", @"n_tachado", @"n_icono", @"n_texto", @"n_trazo"];
    NSString *s = L(n.clase < t.count ? t[n.clase] : @"anotacion");
    return n.autor.length ? LF(@"nota_de", s, n.autor) : s;
}

@implementation KVAnotador {
    __weak KVPagina *_vista;
    __weak id<KVSitio> _sitio;
    UIStackView *_fila;
    KVMano _modo;
    int _color;
    UIButton *_des, *_re, *_goma;
}
- (instancetype)initCon:(KVPagina *)p sitio:(id<KVSitio>)s {
    if (!(self = [super init])) return nil;
    _vista = p;
    _sitio = s;
    _color = KV_VIVOS[0];
    _fila = KVFila(@[]);
    _fila.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(4, 4, 4, 4);
    _barra = [UIView new];
    _barra.backgroundColor = KVPintura(KVPlanoAlto);
    _barra.layer.cornerRadius = 28;
    _barra.hidden = YES;
    KVPegar(_fila, _barra, UIEdgeInsetsZero);
    return self;
}
- (BOOL)sePuede {
    if (!_vista.listo) return NO;
    if (!_vista.doc.guardable) [_sitio avisar:L(@"no_rellenable")];
    return _vista.doc.guardable;
}

/* ---------- el texto seleccionado ---------- */

- (void)marcar:(kv_nota_clase)clase color:(int)color {
    NSData *q = _vista.cuadrosSeleccion;
    if (!q || !self.sePuede) return;
    [_vista.notas anadir:[KVNota marca:clase pagina:_vista.seleccion.pagina color:color cuadros:q texto:nil]];
    [[UISelectionFeedbackGenerator new] selectionChanged];
    [_vista quitarSeleccion];
    [_sitio alCambiarNotas];
}
- (void)comentar {
    if (!self.sePuede) return;
    NSData *q = _vista.cuadrosSeleccion;
    if (!q) {
        [self poner:KVPonerNota];
        return;
    }
    int p = _vista.seleccion.pagina;
    KVAnotaciones *notas = _vista.notas;
    [_vista quitarSeleccion];
    KVNota *(^con)(NSString *) = ^(NSString *s) { return s.length ? [KVNota marca:KV_NOTA_RESALTADO pagina:p color:KV_CLAROS[0] cuadros:q texto:s] : nil; };
    [self escribir:L(@"comentario") de:nil con:con al:^(NSString *s) {
        if (s.length) [notas anadir:con(s)];
    }];
}
- (void)ponerNota:(int)p punto:(kv_punto)x {
    [self acabar];
    float w, h;
    kv_doc_tam(_vista.doc.d, p, &w, &h);
    KVAnotaciones *notas = _vista.notas;
    KVNota *(^con)(NSString *) = ^(NSString *s) { return s.length ? [KVNota iconoEn:p punto:x ancho:w alto:h texto:s] : nil; };
    [self escribir:L(@"n_icono") de:nil con:con al:^(NSString *s) {
        if (s.length) [notas anadir:con(s)];
    }];
}
/* Lo escrito se recorta por los lados; vacío: nada. `con`: la nota tal como quedaría, para no perderla si la aplicación se
 * cierra a medio escribir. */
- (void)escribir:(NSString *)titulo de:(KVFicha *)f con:(KVNota *(^)(NSString *))con al:(void (^)(NSString *))al {
    __weak id<KVSitio> sitio = _sitio;
    KVAnotaciones *notas = _vista.notas;
    KVEscribir *e = [[KVEscribir alloc] initCon:titulo texto:f.ahora.texto al:^(NSString *s) {
        al(s);
        [sitio alCambiarNotas];
    }];
    NSString *clave = NSUUID.UUID.UUIDString;
    e.alCambiar = ^(NSString *s) {
        [notas borrador:s ? con(s) : nil de:f clave:clave];
        [sitio alEscribirNota];
    };
    [_sitio ensenar:e];
}

/* ---------- una que ya está ---------- */

- (void)ver:(KVFicha *)f {
    KVNota *n = f.ahora;
    if (!n) return;
    UILabel *t = KVRotulo(18, KVTexto, YES);
    t.text = KVNombreNota(n);
    t.numberOfLines = 0;
    t.accessibilityTraits = UIAccessibilityTraitHeader;
    UIStackView *l = KVColumna(@[t]);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(4, 24, 12, 24);
    NSDate *d = n.fecha.length >= 10 ? KVFecha(n.fecha) : nil;
    if (d) {
        UILabel *q = KVRotulo(13, KVTextoSuave, NO);
        q.text = [NSDateFormatter localizedStringFromDate:d dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterNoStyle];
        [l addArrangedSubview:q];
    }
    if (n.conTexto) {
        UITextView *q = [UITextView new];
        q.editable = NO;
        q.scrollEnabled = NO;
        q.backgroundColor = UIColor.clearColor;
        q.textContainerInset = UIEdgeInsetsMake(12, 0, 0, 0);
        q.textContainer.lineFragmentPadding = 0;
        q.font = KVLetraDe(16, NO);
        q.textColor = KVPintura(KVTexto);
        q.text = n.texto;
        [l addArrangedSubview:q];
    }
    __weak KVAnotador *yo = self;
    KVAnotaciones *notas = _vista.notas;
    if (_vista.doc.guardable && n.cambiable) {
        if (n.recolorea) {
            UIStackView *fila = KVFila([self colores:[KVNota coloresDe:n.clase] puesto:n.color ancho:48 al:^(int k) {
                [yo cambiar:^{ [notas cambiar:f color:k texto:f.ahora.texto]; }];
            }]);
            [fila addArrangedSubview:[UIView new]];
            fila.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(8, 0, 0, 0);
            [l addArrangedSubview:fila];
        }
        UIButton *b = KVBoton(L(@"borrar"), NO, ^(UIButton *x) { (void)x; [yo cambiar:^{ [notas borrar:f]; }]; });
        UIButton *e = KVBoton(L(n.conTexto ? @"editar" : @"comentar"), NO, ^(UIButton *x) { (void)x; [yo editar:f]; });
        UIStackView *pie = KVFila(@[[UIView new], b, e]);
        [l addArrangedSubview:pie];
    }
    CGRect r = [_vista cajaDe:n.caja en:n.pagina];
    [_sitio abrirHoja:L(@"anotacion") contenido:l junto:CGRectIntersection(r, _vista.bounds)];
}
- (void)editar:(KVFicha *)f {
    KVAnotaciones *notas = _vista.notas;
    BOOL suelto = f.ahora.clase == KV_NOTA_TEXTO;
    __weak KVAnotador *yo = self;
    [_sitio cerrarHojaY:^{
        [yo escribir:L(suelto ? @"n_texto" : @"comentario") de:f con:^(NSString *s) { return [f.ahora conColor:f.ahora.color texto:s.length ? s : nil]; } al:^(NSString *s) {
            if (!f.ahora) return;
            if (!s.length && suelto) [notas borrar:f]; /* no queda nada que ver */
            else [notas cambiar:f color:f.ahora.color texto:s.length ? s : nil];
        }];
    }];
}
- (void)cambiar:(dispatch_block_t)b {
    [_sitio cerrarHojaY:nil];
    b();
    [_sitio alCambiarNotas];
}

- (NSArray<UIView *> *)colores:(NSArray<NSNumber *> *)v puesto:(int)puesto ancho:(CGFloat)w al:(void (^)(int))al {
    NSMutableArray<UIButton *> *r = [NSMutableArray new];
    __weak NSMutableArray<UIButton *> *todos = r;
    for (NSNumber *k in v) {
        int c = k.intValue;
        UIButton *b = KVBotonIcono(@"", KVNombreColor(c), nil);
        for (NSLayoutConstraint *x in b.constraints) if (x.firstAttribute == NSLayoutAttributeWidth && x.firstItem == b) x.constant = w;
        void (^pintar)(UIButton *, BOOL) = ^(UIButton *x, BOOL si) {
            UIButtonConfiguration *q = x.configuration;
            q.image = KVCirculo(c, 26, si);
            x.configuration = q;
            x.accessibilityTraits = UIAccessibilityTraitButton | (si ? UIAccessibilityTraitSelected : 0);
        };
        pintar(b, c == puesto);
        [b addAction:[UIAction actionWithHandler:^(UIAction *a) {
            (void)a;
            NSUInteger i = 0;
            for (UIButton *x in todos) {
                int cual = v[i++].intValue;
                UIButtonConfiguration *q = x.configuration;
                q.image = KVCirculo(cual, 26, cual == c);
                x.configuration = q;
                x.accessibilityTraits = UIAccessibilityTraitButton | (cual == c ? UIAccessibilityTraitSelected : 0);
            }
            al(c);
        }] forControlEvents:UIControlEventTouchUpInside];
        [r addObject:b];
    }
    objc_setAssociatedObject(r.firstObject, @selector(colores:puesto:ancho:al:), r, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return r;
}

/* ---------- modos ---------- */

- (BOOL)activo { return _modo != KVLeer; }
- (void)dibujar {
    if (_modo == KVLapiz) [self acabar];
    else if (self.sePuede) [self poner:KVLapiz];
}
- (void)acabar {
    if (self.activo) [self poner:KVLeer];
}
- (void)poner:(KVMano)m {
    _modo = m;
    [_vista mano:m color:_color];
    if (m != KVLeer) for (UIView *v in _fila.arrangedSubviews) [v removeFromSuperview];
    _des = _re = _goma = nil;
    __weak KVAnotador *yo = self;
    if (m == KVLapiz) {
        NSMutableArray *vivos = [NSMutableArray new];
        for (int i = 0; i < 4; i++) [vivos addObject:@(KV_VIVOS[i])];
        for (UIView *v in [self colores:vivos puesto:_color ancho:40 al:^(int k) { [yo color:k]; }]) [_fila addArrangedSubview:v];
        _goma = KVBotonIcono(@"", L(@"goma"), ^(UIButton *b) { (void)b; [yo alternarGoma]; });
        [_fila addArrangedSubview:_goma];
        [_fila addArrangedSubview:_des = KVBotonIcono(@"ic_deshacer", L(@"deshacer"), ^(UIButton *b) { (void)b; [yo deshacer:NO]; })];
        [_fila addArrangedSubview:_re = KVBotonIcono(@"ic_rehacer", L(@"rehacer"), ^(UIButton *b) { (void)b; [yo deshacer:YES]; })];
        [_fila addArrangedSubview:KVBotonIcono(@"ic_hecho", L(@"hecho"), ^(UIButton *b) { (void)b; [yo acabar]; })];
        [self alUsarLapiz];
    } else if (m == KVPonerNota) {
        UILabel *t = KVRotulo(15, KVTexto, YES);
        t.text = L(@"toca_nota");
        t.adjustsFontSizeToFitWidth = YES;
        UIStackView *c = KVFila(@[t]);
        c.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 16, 0, 8);
        [_fila addArrangedSubview:c];
        [_fila addArrangedSubview:KVBotonIcono(@"ic_cerrar", L(@"cancelar"), ^(UIButton *b) { (void)b; [yo acabar]; })];
        UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, t.text);
    }
    [self refrescar];
    [_sitio alCambiarModo];
}
- (void)color:(int)k {
    _color = k;
    [_vista mano:_modo color:k];
    [self alUsarLapiz];
}
/* El Apple Pencil no lleva goma: se alterna con su doble toque o con este botón, que sale al usarlo por primera vez. */
- (void)alternarGoma {
    _vista.goma = !_vista.goma;
    [self alUsarLapiz];
}
- (void)alUsarLapiz {
    if (!_goma) return;
    _goma.hidden = !_vista.conLapiz;
    UIButtonConfiguration *c = _goma.configuration;
    c.image = [UIImage systemImageNamed:_vista.goma ? @"eraser.fill" : @"eraser" withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:18]];
    c.baseForegroundColor = KVPintura(_vista.goma ? KVAcento : KVTexto);
    _goma.configuration = c;
    _goma.accessibilityTraits = UIAccessibilityTraitButton | (_vista.goma ? UIAccessibilityTraitSelected : 0);
}
- (void)refrescar {
    _des.enabled = _vista.notas.puedeDeshacer;
    _re.enabled = _vista.notas.puedeRehacer;
}
- (void)deshacer:(BOOL)alReves {
    if (!_vista.listo) return;
    int p = alReves ? [_vista.notas rehacer] : [_vista.notas deshacer];
    if (p >= 0 && ![_vista seVe:p]) [_vista irPagina:p]; /* que se vea qué ha cambiado */
    [_sitio alCambiarNotas];
}
@end

/* ==================== Escribir en un campo ==================== */

@interface KVEditorCampo () <UITextViewDelegate>
@end
@implementation KVEditorCampo {
    UILabel *_rotulo;
    UITextView *_t;
    NSLayoutConstraint *_alto;
    BOOL _poniendo;
}
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    self.backgroundColor = KVPintura(KVPlanoAlto);
    _rotulo = KVRotulo(12, KVTextoSuave, YES);
    _t = [UITextView new];
    _t.font = KVLetraDe(17, NO);
    _t.adjustsFontForContentSizeCategory = YES;
    _t.textColor = KVPintura(KVTexto);
    _t.backgroundColor = UIColor.clearColor;
    _t.textContainerInset = UIEdgeInsetsMake(12, 0, 12, 0);
    _t.textContainer.lineFragmentPadding = 0;
    _t.delegate = self;
    __weak KVEditorCampo *yo = self;
    UIStackView *f = KVFila(@[_t, KVBotonIcono(@"ic_subir", L(@"campo_anterior"), ^(UIButton *b) { (void)b; yo.alSeguir(-1); }),
        KVBotonIcono(@"ic_bajar", L(@"campo_siguiente"), ^(UIButton *b) { (void)b; yo.alSeguir(1); }), KVBotonIcono(@"ic_hecho", L(@"hecho"), ^(UIButton *b) { (void)b; yo.alSeguir(0); })]);
    UIStackView *c = KVColumna(@[_rotulo, f]);
    c.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(8, 20, 0, 4);
    c.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:c];
    _alto = [_t.heightAnchor constraintEqualToConstant:48];
    UILayoutGuide *g = self.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[_alto, [c.topAnchor constraintEqualToAnchor:self.topAnchor], [c.bottomAnchor constraintEqualToAnchor:g.bottomAnchor],
        [c.leadingAnchor constraintEqualToAnchor:g.leadingAnchor], [c.trailingAnchor constraintEqualToAnchor:g.trailingAnchor]]];
    return self;
}
- (void)abrir:(KVCampo *)c valor:(NSString *)v haySiguiente:(BOOL)si {
    _campo = c;
    _poniendo = YES;
    NSString *r = c.etiqueta;
    if (c.c->marcas & KV_CAMPO_OBLIGATORIO) r = LF(@"obligatorio", r);
    _rotulo.text = r;
    _rotulo.hidden = !r.length;
    _rotulo.isAccessibilityElement = NO;
    _t.accessibilityLabel = r;
    UIReturnKeyType k = c.variasLineas ? UIReturnKeyDefault : si ? UIReturnKeyNext : UIReturnKeyDone;
    BOOL otra = k != _t.returnKeyType;
    _t.returnKeyType = k;
    _t.autocapitalizationType = c.variasLineas ? UITextAutocapitalizationTypeSentences : UITextAutocapitalizationTypeNone;
    _t.autocorrectionType = c.variasLineas ? UITextAutocorrectionTypeDefault : UITextAutocorrectionTypeNo;
    _t.smartQuotesType = UITextSmartQuotesTypeNo;   /* comillas y guiones, como se escriben */
    _t.smartDashesType = UITextSmartDashesTypeNo;
    _t.text = v;
    _t.selectedRange = NSMakeRange(v.length, 0);
    _poniendo = NO;
    self.hidden = NO;
    [self medir];
    [_t becomeFirstResponder];
    if (otra) [_t reloadInputViews];
}
- (void)medir {
    CGFloat linea = _t.font.lineHeight, h = _campo.variasLineas ? [_t sizeThatFits:CGSizeMake(MAX(80, _t.bounds.size.width), CGFLOAT_MAX)].height : 0;
    _alto.constant = MAX(48, MIN(h, linea * 4 + 24));
    _t.scrollEnabled = YES;
}
- (void)cerrar {
    if (!_campo) return;
    _campo = nil;
    [_t resignFirstResponder];
    self.hidden = YES;
}
static NSUInteger caracteres(NSString *s) { return [s lengthOfBytesUsingEncoding:NSUTF32StringEncoding] / 4; }
- (BOOL)textView:(UITextView *)t shouldChangeTextInRange:(NSRange)r replacementText:(NSString *)s {
    if (!_campo) return NO;
    if (!_campo.variasLineas && [s isEqualToString:@"\n"]) {
        _alSeguir(t.returnKeyType == UIReturnKeyDone ? 0 : 1);
        return NO;
    }
    NSString *q = _campo.variasLineas ? s : [[s componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
    /* el tope del campo cuenta caracteres Unicode, y uno puede ser dos de los de aquí */
    int tope = _campo.c->largo;
    if (tope > 0 && !t.markedTextRange) {
        NSUInteger quedan = caracteres(t.text) - caracteres([t.text substringWithRange:r]);
        NSUInteger caben = quedan >= (NSUInteger)tope ? 0 : (NSUInteger)tope - quedan;
        while (caracteres(q) > caben) q = [q substringToIndex:[q rangeOfComposedCharacterSequenceAtIndex:q.length - 1].location];
    }
    if ([q isEqualToString:s]) return YES;
    if (q.length) {
        UITextPosition *a = [t positionFromPosition:t.beginningOfDocument offset:(NSInteger)r.location], *b = [t positionFromPosition:a offset:(NSInteger)r.length];
        [t replaceRange:[t textRangeFromPosition:a toPosition:b] withText:q];
    }
    return NO;
}
- (void)textViewDidChange:(UITextView *)t {
    if (_poniendo || !_campo) return;
    NSString *s = t.text;
    int tope = _campo.c->largo;
    if (tope > 0 && !t.markedTextRange && caracteres(s) > (NSUInteger)tope) { /* lo que se estaba componiendo (chino, japonés) no cabía */
        while (caracteres(s) > (NSUInteger)tope) s = [s substringToIndex:[s rangeOfComposedCharacterSequenceAtIndex:s.length - 1].location];
        t.text = s;
    }
    [self medir];
    _alEscribir(_campo, s);
}
- (NSArray<UIKeyCommand *> *)keyCommands {
    UIKeyCommand *a = [UIKeyCommand keyCommandWithInput:@"\t" modifierFlags:0 action:@selector(tabulador)];
    UIKeyCommand *b = [UIKeyCommand keyCommandWithInput:@"\t" modifierFlags:UIKeyModifierShift action:@selector(tabuladorAtras)];
    a.wantsPriorityOverSystemBehavior = b.wantsPriorityOverSystemBehavior = YES;
    return @[a, b];
}
- (void)tabulador { _alSeguir(1); }
- (void)tabuladorAtras { _alSeguir(-1); }
@end

/* ==================== Tirador ==================== */

@implementation KVTirador {
    CGFloat _a, _b, _x, _agarre;
    UIView *_fondo;
    UIImageView *_flechas;
}
enum { ANCHO = 48, ALTO = 64 };
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:CGRectMake(r.origin.x, r.origin.y, ANCHO, ALTO)])) return nil;
    _fondo = [[UIView alloc] initWithFrame:CGRectMake(ANCHO - 26, 8, 46, ALTO - 16)];
    _fondo.layer.cornerRadius = 20;
    _fondo.userInteractionEnabled = NO;
    [self addSubview:_fondo];
    _flechas = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"chevron.up.chevron.down" withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:14 weight:UIImageSymbolWeightMedium]]];
    _flechas.center = CGPointMake(ANCHO - 12, ALTO / 2);
    [self addSubview:_flechas];
    self.clipsToBounds = YES;
    self.hidden = YES;
    UILongPressGestureRecognizer *g = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(mueve:)];
    g.minimumPressDuration = 0;
    [self addGestureRecognizer:g];
    self.accessibilityElementsHidden = YES; /* VoiceOver tiene el desplazamiento y «ir a la página» */
    [self pintar];
    return self;
}
- (void)pintar {
    _fondo.backgroundColor = KVPintura(_arrastrando ? KVAcento : KVPlanoMasAlto);
    _flechas.tintColor = KVPintura(_arrastrando ? KVPlanoMasAlto : KVTextoSuave);
}
- (void)pista:(CGFloat)a abajo:(CGFloat)b derecha:(CGFloat)x {
    _a = a;
    _b = MAX(a + 1, b - ALTO);
    _x = x;
}
- (void)poner:(double)f { self.frame = CGRectMake(_x - ANCHO, _a + (_b - _a) * MAX(0, MIN(1, f)), ANCHO, ALTO); }
- (void)mueve:(UILongPressGestureRecognizer *)g {
    CGFloat y = [g locationInView:self.superview].y;
    if (g.state == UIGestureRecognizerStateBegan) {
        _arrastrando = YES;
        _agarre = y - self.frame.origin.y;
        [self pintar];
    } else if (g.state == UIGestureRecognizerStateChanged) {
        _alArrastrar(MAX(0, MIN(1, (y - _agarre - _a) / (_b - _a))), NO);
    } else {
        _arrastrando = NO;
        [self pintar];
        _alArrastrar(-1, YES);
    }
}
@end
