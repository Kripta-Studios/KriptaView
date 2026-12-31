/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVPaneles.h"
#include <objc/runtime.h>

/* ==================== Hoja ==================== */

@interface KVHoja () <UIPopoverPresentationControllerDelegate>
@end
@implementation KVHoja {
    UIView *_contenido;
    BOOL _alta, _avisado;
    UIScrollView *_rueda;
}
- (instancetype)initCon:(UIView *)c nombre:(NSString *)n alta:(BOOL)alta {
    if (!(self = [super init])) return nil;
    _contenido = c;
    _alta = alta;
    self.title = n;
    self.modalPresentationStyle = UIModalPresentationPopover;
#ifdef KV_GUION
    if (getenv("KV_HOJAS")) self.modalPresentationStyle = UIModalPresentationPageSheet; /* como en el iPhone */
#endif
    return self;
}
/* La que sale en el iPhone, o en el iPad con la ventana estrecha. */
- (UISheetPresentationController *)laHoja {
#ifdef KV_GUION
    if (getenv("KV_HOJAS")) return self.sheetPresentationController;
#endif
    return self.popoverPresentationController.adaptiveSheetPresentationController;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = KVPintura(KVPlano);
    self.view.accessibilityViewIsModal = YES;
    UILayoutGuide *g = self.view.safeAreaLayoutGuide;
    UIView *v = _contenido;
    if (!_alta) {
        _rueda = [UIScrollView new];
        _rueda.alwaysBounceVertical = NO;
        _rueda.keyboardDismissMode = UIScrollViewKeyboardDismissModeInteractive;
        KVPegar(_contenido, _rueda, UIEdgeInsetsZero);
        [_contenido.widthAnchor constraintEqualToAnchor:_rueda.widthAnchor].active = YES;
        v = _rueda;
    }
    v.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:v];
    [NSLayoutConstraint activateConstraints:@[[v.topAnchor constraintEqualToAnchor:g.topAnchor constant:22], [v.leadingAnchor constraintEqualToAnchor:g.leadingAnchor],
        [v.trailingAnchor constraintEqualToAnchor:g.trailingAnchor], [v.bottomAnchor constraintEqualToAnchor:_alta ? self.view.bottomAnchor : g.bottomAnchor]]];
}
- (CGFloat)altoCon:(CGFloat)ancho {
    CGSize t = [_contenido systemLayoutSizeFittingSize:CGSizeMake(ancho, 0) withHorizontalFittingPriority:UILayoutPriorityRequired verticalFittingPriority:UILayoutPriorityFittingSizeLevel];
    return ceil(t.height) + 22;
}
- (void)salirDe:(UIView *)o caja:(CGRect)c detras:(BOOL)detras {
    UIPopoverPresentationController *p = self.modalPresentationStyle == UIModalPresentationPopover ? self.popoverPresentationController : nil;
    p.sourceView = o;
    p.sourceRect = CGRectIsNull(c) ? o.bounds : c;
    p.backgroundColor = KVPintura(KVPlano);
    p.delegate = self;
    self.preferredContentSize = CGSizeMake(400, _alta ? 640 : [self altoCon:400]);
    UISheetPresentationController *s = self.laHoja;
    s.prefersGrabberVisible = YES;
    s.prefersEdgeAttachedInCompactHeight = YES;
    s.widthFollowsPreferredContentSizeWhenEdgeAttached = YES;
    s.preferredCornerRadius = 28;
    if (_alta) {
        s.detents = @[[UISheetPresentationControllerDetent mediumDetent], [UISheetPresentationControllerDetent largeDetent]];
        s.selectedDetentIdentifier = UISheetPresentationControllerDetentIdentifierLarge;
    } else {
        __weak KVHoja *yo = self;
        UISheetPresentationControllerDetent *d = [UISheetPresentationControllerDetent customDetentWithIdentifier:@"justa" resolver:^CGFloat(id<UISheetPresentationControllerDetentResolutionContext> x) {
            CGFloat w = yo.viewIfLoaded.bounds.size.width;
            return MIN([yo altoCon:w > 0 ? w : 375], x.maximumDetentValue * (detras ? 0.62 : 1));
        }];
        s.detents = detras ? @[d, [UISheetPresentationControllerDetent largeDetent]] : @[d];
        if (detras) s.largestUndimmedDetentIdentifier = @"justa";
    }
}
/* Lo de dentro mide otra cosa (los deslizadores del color, las capas): la hoja le sigue. */
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    if (_alta) return;
    CGFloat w = self.view.bounds.size.width, h = [self altoCon:w];
    if (fabs(h - self.preferredContentSize.height) < 1) return;
    self.preferredContentSize = CGSizeMake(400, h);
    UISheetPresentationController *s = self.laHoja;
    dispatch_async(dispatch_get_main_queue(), ^{ [s animateChanges:^{ [s invalidateDetents]; }]; });
}
- (void)viewDidDisappear:(BOOL)a {
    [super viewDidDisappear:a];
    if (_avisado || !(self.isBeingDismissed || !self.presentingViewController)) return;
    _avisado = YES;
    if (_alCerrar) _alCerrar();
}
- (BOOL)accessibilityPerformEscape {
    [self dismissViewControllerAnimated:YES completion:nil];
    return YES;
}
@end

/* ==================== Páginas, índice y marcadores ==================== */

@interface KVCeldaPagina : UICollectionViewCell
@property (nonatomic) BOOL pintada;
@end
@implementation KVCeldaPagina {
    CALayer *_hoja;
    UILabel *_numero;
    UIImageView *_cinta;
    IOSurfaceRef _s;
    KVDoc *_doc;
    int _pagina;
    BOOL _actual;
}
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    _hoja = [CALayer layer];
    _hoja.backgroundColor = UIColor.whiteColor.CGColor;
    _hoja.cornerRadius = 2;
    _hoja.masksToBounds = YES;
    _hoja.actions = @{@"contents": NSNull.null, @"bounds": NSNull.null, @"position": NSNull.null};
    [self.contentView.layer addSublayer:_hoja];
    _numero = KVRotulo(12, KVTextoSuave, NO);
    _numero.textAlignment = NSTextAlignmentCenter;
    _numero.adjustsFontSizeToFitWidth = YES;
    [self.contentView addSubview:_numero];
    _cinta = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"bookmark.fill" withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:15]]];
    _cinta.tintColor = KVPintura(KVAcento);
    _cinta.contentMode = UIViewContentModeCenter;
    [self.contentView addSubview:_cinta];
    self.isAccessibilityElement = YES;
    return self;
}
/* Mientras se enseña, que nadie vuelva a pintar en su memoria. */
- (void)tomar:(IOSurfaceRef)s {
    if (s == _s) return;
    if (s) {
        CFRetain(s);
        IOSurfaceIncrementUseCount(s);
    }
    _hoja.contents = (__bridge id)s;
    if (_s) {
        IOSurfaceDecrementUseCount(_s);
        CFRelease(_s);
    }
    _s = s;
}
- (void)dealloc { [self tomar:NULL]; }
- (void)prepareForReuse {
    [super prepareForReuse];
    [self tomar:NULL];
    _pintada = NO;
}
- (void)poner:(int)p de:(KVDoc *)d etiqueta:(NSString *)e actual:(BOOL)si marcada:(BOOL)marcada {
    _doc = d;
    _pagina = p;
    _actual = si;
    _numero.text = e;
    _numero.textColor = KVPintura(si ? KVAcento : KVTextoSuave);
    _cinta.hidden = !marcada;
    self.accessibilityLabel = LF(marcada ? @"pagina_marcada" : @"pagina_n", e);
    self.accessibilityTraits = UIAccessibilityTraitButton | (si ? UIAccessibilityTraitSelected : 0);
    [self setNeedsLayout];
    [self pintar];
}
- (void)layoutSubviews {
    [super layoutSubviews];
    CGSize t = self.contentView.bounds.size;
    CGFloat pie = ceil(_numero.font.lineHeight) + 2, w = t.width - 16, h = t.height - pie - 16;
    float a = 1, b = 1;
    if (_doc) kv_doc_tam(_doc.d, _pagina, &a, &b);
    CGFloat k = MIN(w / a, h / b), pw = MAX(4, a * k), ph = MAX(4, b * k);
    _hoja.frame = CGRectMake((t.width - pw) / 2, 8 + (h - ph) / 2, pw, ph);
    _hoja.borderWidth = _actual ? 3 : 1 / self.traitCollection.displayScale;
    _hoja.borderColor = [KVPintura(_actual ? KVAcento : KVContorno) resolvedColorWithTraitCollection:self.traitCollection].CGColor;
    _numero.frame = CGRectMake(0, t.height - pie, t.width, pie);
    _cinta.frame = CGRectMake(CGRectGetMaxX(_hoja.frame) - 24, _hoja.frame.origin.y - 3, 18, 20);
}
- (void)pintar {
    if (!_doc) return;
    int w = 0, h = 0;
    void *t = kv_teselas_miniatura(_doc.teselas, _pagina, (int)(104 * MIN(2, self.traitCollection.displayScale)), &w, &h);
    if (!t) return;
    [self tomar:KVSuperficie(t)];
    _pintada = YES;
}
- (void)setHighlighted:(BOOL)si {
    [super setHighlighted:si];
    self.contentView.alpha = si ? 0.6 : 1;
}
@end

@interface KVPanelPaginas () <UICollectionViewDataSource, UICollectionViewDelegate, UITableViewDataSource, UITableViewDelegate>
@end
@implementation KVPanelPaginas {
    KVDoc *_doc;
    int _actual;
    NSArray *_etiquetas;
    KVMarcas *_marcas;
    NSArray<KVEntrada *> *_entradas;
    NSMutableArray<NSNumber *> *_visibles;
    NSInteger _cual;                    /* la fila del índice en la que se está */
    UICollectionView *_rejilla;
    UITableView *_indice, *_lista;
    UILabel *_sinIndice, *_sinMarcas;
    UIActivityIndicatorView *_espera;
    BOOL _colocada;
    KVSelector *_pestanas;
    NSArray<NSNumber *> *_filas;        /* lo que enseña _lista: los marcadores pueden cambiar en otra ventana */
    BOOL _quitando;
}
- (instancetype)initCon:(KVDoc *)d actual:(int)p etiquetas:(NSArray *)e indice:(NSArray<KVEntrada *> *)i marcas:(KVMarcas *)m pestana:(NSInteger)cual
                 alLeer:(void (^)(NSArray<KVEntrada *> *))leido {
    if (!(self = [super initWithFrame:CGRectZero])) return nil;
    _doc = d;
    _actual = p;
    _etiquetas = e;
    _marcas = m;
    _filas = self.marcadas;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(otrasMarcas) name:KVMarcasHanCambiado object:m];
    __weak KVPanelPaginas *yo = self;
    KVSelector *s = [[KVSelector alloc] initCon:@[L(@"paginas"), L(@"indice"), L(@"marcadores")] iconos:nil elegido:cual al:^(NSInteger k) { [yo ensenar:k]; }];
    s.translatesAutoresizingMaskIntoConstraints = NO;
    _pestanas = s;
    [self addSubview:s];

    CGFloat alto = 128 + 16 + ceil(KVLetraDe(12, NO).lineHeight) + 2;
    UICollectionViewCompositionalLayout *f = [[UICollectionViewCompositionalLayout alloc] initWithSectionProvider:^NSCollectionLayoutSection *(NSInteger k, id<NSCollectionLayoutEnvironment> t) {
        (void)k;
        NSInteger n = MAX(1, (NSInteger)((t.container.effectiveContentSize.width - 32 + 8) / 108));
        NSCollectionLayoutItem *x = [NSCollectionLayoutItem itemWithLayoutSize:[NSCollectionLayoutSize sizeWithWidthDimension:[NSCollectionLayoutDimension fractionalWidthDimension:1.0 / n]
            heightDimension:[NSCollectionLayoutDimension fractionalHeightDimension:1]]];
        NSCollectionLayoutGroup *g = [NSCollectionLayoutGroup horizontalGroupWithLayoutSize:[NSCollectionLayoutSize sizeWithWidthDimension:[NSCollectionLayoutDimension fractionalWidthDimension:1]
            heightDimension:[NSCollectionLayoutDimension absoluteDimension:alto]] repeatingSubitem:x count:n];
        g.interItemSpacing = [NSCollectionLayoutSpacing fixedSpacing:8];
        NSCollectionLayoutSection *z = [NSCollectionLayoutSection sectionWithGroup:g];
        z.interGroupSpacing = 8;
        z.contentInsets = NSDirectionalEdgeInsetsMake(0, 16, 16, 16);
        return z;
    }];
    _rejilla = [[UICollectionView alloc] initWithFrame:CGRectZero collectionViewLayout:f];
    _rejilla.backgroundColor = UIColor.clearColor;
    [_rejilla registerClass:KVCeldaPagina.class forCellWithReuseIdentifier:@"p"];
    _rejilla.dataSource = self;
    _rejilla.delegate = self;
    _indice = [self tabla];
    _lista = [self tabla];
    _sinIndice = [self nada:@"sin_indice"];
    _sinMarcas = [self nada:@"sin_marcadores"];
    _espera = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleLarge];
    _espera.accessibilityLabel = L(@"cargando");
    for (UIView *v in @[_rejilla, _indice, _lista]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:v];
        [NSLayoutConstraint activateConstraints:@[[v.topAnchor constraintEqualToAnchor:s.bottomAnchor constant:12], [v.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
            [v.leadingAnchor constraintEqualToAnchor:self.leadingAnchor], [v.trailingAnchor constraintEqualToAnchor:self.trailingAnchor]]];
    }
    [NSLayoutConstraint activateConstraints:@[[s.topAnchor constraintEqualToAnchor:self.topAnchor], [s.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:24],
        [s.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-24]]];
    [self ensenar:cual];
    if (i) {
        [self ponerIndice:i];
    } else {
        _indice.backgroundView = _espera;
        [_espera startAnimating];
        dispatch_async(KVFondo(), ^{
            NSArray *v = [KVEntrada leer:d.d];
            dispatch_async(dispatch_get_main_queue(), ^{
                leido(v);
                [yo ponerIndice:v];
            });
        });
    }
    [self mirarMarcas];
    return self;
}
- (UITableView *)tabla {
    UITableView *t = [[UITableView alloc] initWithFrame:CGRectZero style:UITableViewStylePlain];
    t.separatorStyle = UITableViewCellSeparatorStyleNone;
    t.backgroundColor = UIColor.clearColor;
    t.estimatedRowHeight = 52;
    t.dataSource = self;
    t.delegate = self;
    return t;
}
- (UILabel *)nada:(NSString *)k {
    UILabel *t = KVRotulo(15, KVTextoSuave, NO);
    t.text = L(k);
    t.numberOfLines = 0;
    t.textAlignment = NSTextAlignmentCenter;
    return t;
}
static UIView *centrado(UILabel *t) {
    UIView *v = [UIView new];
    t.translatesAutoresizingMaskIntoConstraints = NO;
    [v addSubview:t];
    [NSLayoutConstraint activateConstraints:@[[t.centerYAnchor constraintEqualToAnchor:v.centerYAnchor], [t.leadingAnchor constraintEqualToAnchor:v.leadingAnchor constant:32],
        [t.trailingAnchor constraintEqualToAnchor:v.trailingAnchor constant:-32]]];
    return v;
}
- (void)ensenar:(NSInteger)i {
    BOOL otra = i != _pestana;
    _pestana = i;
    _rejilla.hidden = i != 0;
    _indice.hidden = i != 1;
    _lista.hidden = i != 2;
    if (!otra || !_colocada) return;
    if (i == 0) {
        [self asomarPagina:NO];
        [self repintar];
    } else if (i == 1) [self aLaVista];
}
- (void)sinPestanas {
    [_pestanas removeFromSuperview];
    _pestanas = nil;
    for (UIView *v in @[_rejilla, _indice, _lista]) [v.topAnchor constraintEqualToAnchor:self.topAnchor].active = YES;
}
- (void)actual:(int)p {
    if (p == _actual) return;
    int antes = _actual;
    _actual = p;
    for (KVCeldaPagina *c in _rejilla.visibleCells) {
        int k = (int)[_rejilla indexPathForCell:c].item;
        if (k == antes || k == p) [c poner:k de:_doc etiqueta:[self etiqueta:k] actual:k == p marcada:[self conCinta:k]];
    }
    if (_colocada && !_rejilla.hidden && !_rejilla.isDragging && !_rejilla.isDecelerating) [self asomarPagina:YES];
    if (_entradas) [self apartadoActual];
    if (_filas.count) [_lista reloadData];
}
/* La página actual, a la vista; si ya lo está entera, nada se mueve. */
- (void)asomarPagina:(BOOL)animar {
    NSIndexPath *i = [NSIndexPath indexPathForItem:_actual inSection:0];
    CGRect r = [_rejilla layoutAttributesForItemAtIndexPath:i].frame, v = _rejilla.bounds;
    if (r.size.height > 0 && r.origin.y >= v.origin.y && CGRectGetMaxY(r) <= CGRectGetMaxY(v)) return;
    BOOL cerca = fabs(CGRectGetMidY(r) - CGRectGetMidY(v)) < 2 * v.size.height;
    [_rejilla scrollToItemAtIndexPath:i atScrollPosition:UICollectionViewScrollPositionCenteredVertically animated:animar && cerca && !UIAccessibilityIsReduceMotionEnabled()];
}
- (void)layoutSubviews {
    [super layoutSubviews];
    if (_colocada || _rejilla.bounds.size.height < 1) return;
    _colocada = YES;
    [_rejilla layoutIfNeeded];
    [_rejilla scrollToItemAtIndexPath:[NSIndexPath indexPathForItem:_actual inSection:0] atScrollPosition:UICollectionViewScrollPositionCenteredVertically animated:NO];
    [self aLaVista];
}
/* En el panel del iPad, como en macOS, las páginas marcadas llevan su cinta. */
- (BOOL)conCinta:(int)p { return !_pestanas && [_marcas hayDe:p a:p + 1]; }
- (void)repintar {
    if (_rejilla.hidden) return;
    for (KVCeldaPagina *c in _rejilla.visibleCells) if (!c.pintada) [c pintar];
}
- (NSString *)etiqueta:(int)p {
    id e = p < (int)_etiquetas.count ? _etiquetas[(NSUInteger)p] : nil;
    return [e isKindOfClass:NSString.class] ? e : [NSString stringWithFormat:@"%d", p + 1];
}

/* ---------- índice ---------- */

- (void)ponerIndice:(NSArray<KVEntrada *> *)v {
    _entradas = v;
    [_espera stopAnimating];
    _indice.backgroundView = v.count ? nil : centrado(_sinIndice);
    [self desplegar];
    _cual = self.filaActual;
    [_indice reloadData];
    [_lista reloadData]; /* ya se puede decir en qué apartado está cada uno */
    [self aLaVista];
}
/* La última entrada a la vista que no pasa de la página. */
- (NSInteger)filaActual {
    NSInteger r = -1;
    for (NSNumber *i in _visibles) {
        int p = _entradas[i.unsignedIntegerValue].destino.pagina;
        if (p >= 0 && p <= _actual) r = i.integerValue;
    }
    return r;
}
- (void)apartadoActual {
    NSInteger k = self.filaActual;
    if (k == _cual) return;
    _cual = k;
    [_indice reloadData];
    if (!_indice.hidden && !_indice.isDragging && !_indice.isDecelerating) [self aLaVista];
}
- (void)aLaVista {
    NSUInteger i = [_visibles indexOfObject:@(_cual)];
    if (!_colocada || _cual < 0 || i == NSNotFound) return;
    [_indice layoutIfNeeded]; /* hasta entonces no se entera de las filas nuevas */
    if ((NSInteger)i < [_indice numberOfRowsInSection:0]) [_indice scrollToRowAtIndexPath:[NSIndexPath indexPathForRow:(NSInteger)i inSection:0] atScrollPosition:UITableViewScrollPositionMiddle animated:NO];
}
- (void)desplegar {
    _visibles = [NSMutableArray new];
    int cerrado = INT_MAX;
    for (NSUInteger i = 0; i < _entradas.count; i++) {
        KVEntrada *e = _entradas[i];
        if (e.nivel > cerrado) continue;
        [_visibles addObject:@(i)];
        cerrado = e.conHijas && !e.abierta ? e.nivel : INT_MAX;
    }
}
- (void)alternar:(NSUInteger)i {
    NSArray *antes = _visibles;
    _entradas[i].abierta = !_entradas[i].abierta;
    [self desplegar];
    NSSet *a = [NSSet setWithArray:antes], *b = [NSSet setWithArray:_visibles];
    NSMutableArray *quita = [NSMutableArray new], *pone = [NSMutableArray new];
    [antes enumerateObjectsUsingBlock:^(id x, NSUInteger k, BOOL *s) { (void)s; if (![b containsObject:x]) [quita addObject:[NSIndexPath indexPathForRow:(NSInteger)k inSection:0]]; }];
    [_visibles enumerateObjectsUsingBlock:^(id x, NSUInteger k, BOOL *s) { (void)s; if (![a containsObject:x]) [pone addObject:[NSIndexPath indexPathForRow:(NSInteger)k inSection:0]]; }];
    [_indice performBatchUpdates:^{
        [self->_indice deleteRowsAtIndexPaths:quita withRowAnimation:UITableViewRowAnimationFade];
        [self->_indice insertRowsAtIndexPaths:pone withRowAnimation:UITableViewRowAnimationFade];
    } completion:nil];
}
/* El último título del índice que no pasa de la página. */
- (NSString *)apartado:(int)p {
    NSString *s = @"";
    int de = -1;
    for (KVEntrada *e in _entradas) {
        if (e.destino.pagina > p || e.destino.pagina < de) continue;
        s = e.titulo;
        de = e.destino.pagina;
    }
    return s;
}

/* ---------- marcadores ---------- */

- (NSArray<NSNumber *> *)marcadas {
    NSMutableArray *v = [NSMutableArray new];
    int n = _doc.paginas;
    [_marcas.paginas enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *s) { (void)s; if ((int)i < n) [v addObject:@(i)]; }];
    return v;
}
- (void)otrasMarcas {
    if (_quitando) return;
    _filas = self.marcadas;
    [_lista reloadData];
    [self mirarMarcas];
}
- (void)mirarMarcas {
    _lista.backgroundView = _filas.count ? nil : centrado(_sinMarcas);
    for (KVCeldaPagina *c in _rejilla.visibleCells) {
        int k = (int)[_rejilla indexPathForCell:c].item;
        [c poner:k de:_doc etiqueta:[self etiqueta:k] actual:k == _actual marcada:[self conCinta:k]];
    }
}
- (void)quitar:(int)p {
    NSUInteger i = [_filas indexOfObject:@(p)];
    if (i == NSNotFound) return;
    _quitando = YES;
    _alQuitarMarca(p);
    _quitando = NO;
    NSMutableArray *v = [_filas mutableCopy];
    [v removeObjectAtIndex:i];
    _filas = v;
    [_lista deleteRowsAtIndexPaths:@[[NSIndexPath indexPathForRow:(NSInteger)i inSection:0]] withRowAnimation:UITableViewRowAnimationAutomatic];
    [self mirarMarcas];
}

/* ---------- listas ---------- */

- (NSInteger)collectionView:(UICollectionView *)c numberOfItemsInSection:(NSInteger)s { (void)c; (void)s; return _doc.paginas; }
- (UICollectionViewCell *)collectionView:(UICollectionView *)c cellForItemAtIndexPath:(NSIndexPath *)i {
    KVCeldaPagina *x = [c dequeueReusableCellWithReuseIdentifier:@"p" forIndexPath:i];
    int p = (int)i.item;
    [x poner:p de:_doc etiqueta:[self etiqueta:p] actual:p == _actual marcada:[self conCinta:p]];
    return x;
}
- (void)collectionView:(UICollectionView *)c didSelectItemAtIndexPath:(NSIndexPath *)i { (void)c; _alPagina((int)i.item); }

- (NSInteger)tableView:(UITableView *)t numberOfRowsInSection:(NSInteger)s {
    (void)s;
    return (NSInteger)(t == _indice ? _visibles.count : _filas.count);
}
- (UITableViewCell *)tableView:(UITableView *)t cellForRowAtIndexPath:(NSIndexPath *)i {
    UITableViewCell *c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    c.backgroundColor = UIColor.clearColor;
    c.selectedBackgroundView = [UIView new];
    c.selectedBackgroundView.backgroundColor = KVPintura(KVPlanoMasAlto);
    __weak KVPanelPaginas *yo = self;
    UIStackView *f;
    if (t == _indice) {
        NSUInteger k = _visibles[(NSUInteger)i.row].unsignedIntegerValue;
        KVEntrada *e = _entradas[k];
        int p = e.destino.pagina;
        UIButton *b = KVBotonIcono(@"ic_expandir", e.titulo, ^(UIButton *x) {
            [yo alternar:k];
            [UIView animateWithDuration:0.2 animations:^{ x.imageView.transform = CGAffineTransformMakeRotation(e.abierta ? M_PI_2 : 0); }];
            x.accessibilityValue = nil;
        });
        [b layoutIfNeeded];
        b.imageView.transform = CGAffineTransformMakeRotation(e.abierta ? (self.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft ? -M_PI_2 : M_PI_2) : 0);
        b.alpha = e.conHijas ? 1 : 0;
        if (!e.conHijas) b.configurationUpdateHandler = nil;
        b.userInteractionEnabled = e.conHijas;
        b.accessibilityElementsHidden = !e.conHijas;
        UILabel *a = KVRotulo(15, (NSInteger)k == _cual ? KVAcento : KVTexto, NO), *n = KVRotulo(13, KVTextoSuave, NO);
        a.text = e.titulo.length ? e.titulo : @"—";
        a.numberOfLines = 3;
        n.text = p >= 0 && p < _doc.paginas ? [self etiqueta:p] : @"";
        [n setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
        [n setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
        f = KVFila(@[b, a, n]);
        f.spacing = 4;
        f.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(4, 8 + 16 * MIN(e.nivel, 6), 4, 24);
        c.accessibilityLabel = n.text.length ? [NSString stringWithFormat:@"%@, %@", a.text, LF(@"pagina_n", n.text)] : a.text;
        if (e.conHijas) c.accessibilityCustomActions = @[[[UIAccessibilityCustomAction alloc] initWithName:L(e.abierta ? @"plegar" : @"desplegar") actionHandler:^BOOL(UIAccessibilityCustomAction *x) {
            (void)x;
            [yo alternar:k];
            return YES;
        }]];
    } else {
        int p = _filas[(NSUInteger)i.row].intValue;
        UILabel *a = KVRotulo(15, p == _actual ? KVAcento : KVTexto, NO), *b = KVRotulo(13, KVTextoSuave, NO);
        a.text = LF(@"pagina_n", [self etiqueta:p]);
        b.text = [self apartado:p];
        b.hidden = !b.text.length;
        UIButton *q = KVBotonIcono(@"ic_quitar", [NSString stringWithFormat:@"%@: %@", L(@"desmarcar"), a.text], ^(UIButton *x) { (void)x; [yo quitar:p]; });
        f = KVFila(@[KVColumna(@[a, b]), q]);
        f.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(4, 24, 4, 12);
        c.accessibilityLabel = b.text.length ? [NSString stringWithFormat:@"%@, %@", a.text, b.text] : a.text;
        c.accessibilityCustomActions = @[[[UIAccessibilityCustomAction alloc] initWithName:L(@"desmarcar") actionHandler:^BOOL(UIAccessibilityCustomAction *x) {
            (void)x;
            [yo quitar:p];
            return YES;
        }]];
    }
    KVPegar(f, c.contentView, UIEdgeInsetsZero);
    c.isAccessibilityElement = YES;
    c.accessibilityTraits = UIAccessibilityTraitButton;
    return c;
}
- (void)tableView:(UITableView *)t didSelectRowAtIndexPath:(NSIndexPath *)i {
    [t deselectRowAtIndexPath:i animated:YES];
    if (t == _indice) _alEntrada(_entradas[_visibles[(NSUInteger)i.row].unsignedIntegerValue]);
    else _alPagina(_filas[(NSUInteger)i.row].intValue);
}
- (BOOL)tableView:(UITableView *)t canEditRowAtIndexPath:(NSIndexPath *)i { (void)i; return t == _lista; }
- (void)tableView:(UITableView *)t commitEditingStyle:(UITableViewCellEditingStyle)e forRowAtIndexPath:(NSIndexPath *)i {
    if (t == _lista && e == UITableViewCellEditingStyleDelete) [self quitar:_filas[(NSUInteger)i.row].intValue];
}
- (NSString *)tableView:(UITableView *)t titleForDeleteConfirmationButtonForRowAtIndexPath:(NSIndexPath *)i { (void)t; (void)i; return L(@"desmarcar"); }
@end

/* ==================== Ajustes de lectura ==================== */

/* Los colores con que se ve la página: los suyos, tres ya hechos o el fondo que se quiera. */
@interface KVPanelColor : UIStackView
@end
@implementation KVPanelColor {
    void (^_al)(int);
    UIStackView *_propio;
    UILabel *_muestra;
    CGFloat _tono[3];
}
- (instancetype)initCon:(void (^)(int))al {
    if (!(self = [super initWithFrame:CGRectZero])) return nil;
    self.axis = UILayoutConstraintAxisVertical;
    _al = [al copy];
    int tema = KVAjustes.tema;
    [KVDeRGB(KVAjustes.colorPropio, 1) getHue:&_tono[0] saturation:&_tono[1] brightness:&_tono[2] alpha:NULL];
    BOOL suyo = tema > KV_INVERTIR;
    __weak KVPanelColor *yo = self;
    [self addArrangedSubview:[[KVSelector alloc] initCon:@[L(@"color_original"), L(@"color_sepia"), L(@"color_gris"), L(@"color_invertido"), L(@"color_otro")] iconos:nil
                                                 elegido:suyo ? 4 : tema al:^(NSInteger i) { [yo elegir:i]; }]];
    _muestra = KVRotulo(15, KVTexto, NO);
    _muestra.text = L(@"color_muestra");
    _muestra.textAlignment = NSTextAlignmentCenter;
    _muestra.layer.cornerRadius = 12;
    _muestra.layer.borderWidth = 1;
    _muestra.clipsToBounds = YES;
    [_muestra.heightAnchor constraintGreaterThanOrEqualToConstant:56].active = YES;
    _propio = KVColumna(@[_muestra, [self barra:@"color_tono" cual:0], [self barra:@"color_saturacion" cual:1], [self barra:@"color_brillo" cual:2]]);
    _propio.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(12, 0, 0, 0);
    _propio.hidden = !suyo;
    [self addArrangedSubview:_propio];
    [self probar];
    return self;
}
- (void)elegir:(NSInteger)i {
    _propio.hidden = i != 4;
    _al(i == 4 ? [self probar] : (int)i);
}
/* Enseña el fondo elegido en la muestra. Devuelve el tema. */
- (int)probar {
    CGFloat r, g, b;
    [[UIColor colorWithHue:_tono[0] saturation:_tono[1] brightness:_tono[2] alpha:1] getRed:&r green:&g blue:&b alpha:NULL];
    uint32_t c = (uint32_t)lround(r * 255) << 16 | (uint32_t)lround(g * 255) << 8 | (uint32_t)lround(b * 255);
    kv_tema t = kv_tema_fondo_propio(c);
    _muestra.backgroundColor = KVDeRGB(kv_tema_color(t, 0xffffff), 1);
    _muestra.textColor = KVDeRGB(kv_tema_color(t, 0), 1);
    _muestra.layer.borderColor = [KVPintura(KVContorno) resolvedColorWithTraitCollection:self.traitCollection].CGColor;
    if (!_propio.hidden) KVAjustes.colorPropio = c;
    return (int)t;
}
- (UIView *)barra:(NSString *)nombre cual:(int)k {
    UILabel *t = KVRotulo(15, KVTexto, NO);
    t.text = L(nombre);
    t.isAccessibilityElement = NO;
    UISlider *s = [UISlider new];
    s.value = (float)_tono[k];
    s.minimumTrackTintColor = KVPintura(KVAcento);
    s.accessibilityLabel = t.text;
    __weak KVPanelColor *yo = self;
    __weak UISlider *el = s;
    [s addAction:[UIAction actionWithHandler:^(UIAction *a) {
        (void)a;
        [yo mover:k a:el.value];
    }] forControlEvents:UIControlEventValueChanged];
    [s.heightAnchor constraintEqualToConstant:48].active = YES;
    UIStackView *f = KVFila(@[t, s]);
    [s.widthAnchor constraintEqualToAnchor:f.widthAnchor multiplier:0.66].active = YES;
    f.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 4, 0, 0);
    return f;
}
/* Se ve en la página mientras se arrastra: detrás de la hoja no hay velo. */
- (void)mover:(int)k a:(float)v {
    _tono[k] = v;
    _al([self probar]);
}
@end

static UIView *interruptor(NSString *texto, BOOL puesto, void (^al)(BOOL)) {
    UILabel *t = KVRotulo(15, KVTexto, NO);
    t.text = L(texto);
    t.numberOfLines = 0;
    t.isAccessibilityElement = NO;
    UISwitch *s = [UISwitch new];
    s.on = puesto;
    s.onTintColor = KVPintura(KVAcento);
    s.accessibilityLabel = t.text;
    __weak UISwitch *el = s;
    [s addAction:[UIAction actionWithHandler:^(UIAction *a) { (void)a; al(el.isOn); }] forControlEvents:UIControlEventValueChanged];
    [s setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    [s setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    UIStackView *f = KVFila(@[t, s]);
    f.spacing = 12;
    f.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(4, 4, 4, 4);
    [f.heightAnchor constraintGreaterThanOrEqualToConstant:56].active = YES;
    return f;
}

/* Una fila que se pulsa, de lado a lado. */
static UIButton *renglon(NSString *texto, NSString *detalle, NSString *icono, BOOL puesta, void (^al)(void)) {
    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.title = texto;
    c.subtitle = detalle.length ? detalle : nil;
    c.titleAlignment = UIButtonConfigurationTitleAlignmentLeading;
    c.baseForegroundColor = KVPintura(puesta ? KVSobreAcentoSuave : KVTexto);
    c.contentInsets = NSDirectionalEdgeInsetsMake(8, 16, 8, 16);
    c.cornerStyle = UIButtonConfigurationCornerStyleFixed;
    if (icono) {
        c.image = KVIconoDe(icono);
        c.imagePlacement = NSDirectionalRectEdgeTrailing;
        c.imagePadding = 12;
    }
    c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraDe(16, puesta);
        return m;
    };
    c.subtitleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraDe(13, NO);
        m[NSForegroundColorAttributeName] = KVPintura(KVTextoSuave);
        return m;
    };
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) { (void)a; al(); }]];
    KVFondoPulsable(b, puesta ? KVAcentoSuave : KVTransparente, 16);
    b.contentHorizontalAlignment = icono ? UIControlContentHorizontalAlignmentFill : UIControlContentHorizontalAlignmentLeading;
    b.selected = NO;
    if (puesta) b.accessibilityTraits |= UIAccessibilityTraitSelected;
    [b.heightAnchor constraintGreaterThanOrEqualToConstant:52].active = YES;
    return b;
}

UIView *KVPanelAjustes(void (^alTema)(int), void (^alModo)(void), void (^alGirar)(void)) {
    UIStackView *l = KVColumna(@[]);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 24, 16, 24);
    [l addArrangedSubview:KVApartado(L(@"color_pagina"))];
    [l addArrangedSubview:[[KVPanelColor alloc] initCon:^(int t) {
        KVAjustes.tema = t;
        alTema(t);
    }]];
    [l addArrangedSubview:KVApartado(L(@"aspecto"))];
    [l addArrangedSubview:[[KVSelector alloc] initCon:@[L(@"aspecto_sistema"), L(@"aspecto_claro"), L(@"aspecto_oscuro")] iconos:nil elegido:KVAjustes.aspecto
                                                   al:^(NSInteger i) { KVAjustes.aspecto = i; }]];
    [l addArrangedSubview:KVApartado(L(@"modo"))];
    UIView *modo = [[KVSelector alloc] initCon:@[L(@"continua"), L(@"una_pagina"), L(@"doble")] iconos:@[@"ic_continua", @"ic_pagina", @"ic_doble"] elegido:KVAjustes.modo
                                                   al:^(NSInteger i) {
        KVAjustes.modo = i;
        alModo();
    }];
    [l addArrangedSubview:modo];
    [l setCustomSpacing:12 afterView:modo];
    BOOL iPad = UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone;
    [l addArrangedSubview:interruptor(iPad ? @"doble_girar_ipad" : @"doble_girar", KVAjustes.dobleGirar, ^(BOOL si) {
        KVAjustes.dobleGirar = si;
        alModo();
    })];
    [l addArrangedSubview:interruptor(@"portada", KVAjustes.portada, ^(BOOL si) {
        KVAjustes.portada = si;
        alModo();
    })];
    UIButton *g = renglon(L(@"girar"), nil, @"ic_girar", NO, alGirar);
    UIButtonConfiguration *c = g.configuration;
    c.contentInsets = NSDirectionalEdgeInsetsMake(8, 4, 8, 12);
    g.configuration = c;
    [l addArrangedSubview:g];
    return l;
}

/* ==================== Capas ==================== */

@interface KVListaCapas : UIStackView
@property (nonatomic, strong) KVDoc *doc;
@property (nonatomic, copy) void (^alCambiar)(void);
@end
@implementation KVListaCapas
- (void)rehacer {
    for (UIView *v in self.arrangedSubviews) [v removeFromSuperview];
    __weak KVListaCapas *yo = self;
    for (KVCapa *x in [KVCapa leer:_doc.d]) {
        NSString *n = x.nombre.length ? x.nombre : L(@"capa_sin_nombre");
        CGFloat de = 24 + 20 * MIN(x.nivel, 6);
        if (!x.num) {
            UIView *t = KVApartado(n);
            ((UIStackView *)t).directionalLayoutMargins = NSDirectionalEdgeInsetsMake(12, de, 4, 24);
            [self addArrangedSubview:t];
            continue;
        }
        UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
        c.title = n;
        c.image = [UIImage systemImageNamed:x.encendida ? @"checkmark.square.fill" : @"square"];
        c.preferredSymbolConfigurationForImage = [UIImageSymbolConfiguration configurationWithTextStyle:UIFontTextStyleTitle3];
        c.imagePadding = 12;
        c.imageColorTransformer = ^(UIColor *y) { (void)y; return KVPintura(x.encendida ? KVAcento : KVTextoSuave); };
        c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
            NSMutableDictionary *m = [a mutableCopy];
            m[NSFontAttributeName] = KVLetraDe(15, NO);
            return m;
        };
        c.baseForegroundColor = KVPintura(KVTexto);
        c.titleLineBreakMode = NSLineBreakByTruncatingTail;
        c.contentInsets = NSDirectionalEdgeInsetsMake(4, de, 4, 24);
        UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) {
            (void)a;
            kv_doc_capa_poner(yo.doc.d, x.num, !x.encendida);
            [yo rehacer]; /* encender una puede apagar otras */
            yo.alCambiar();
        }]];
        b.contentHorizontalAlignment = UIControlContentHorizontalAlignmentLeading;
        b.titleLabel.numberOfLines = 3;
        b.enabled = !x.bloqueada;
        b.accessibilityTraits = UIAccessibilityTraitButton | (x.encendida ? UIAccessibilityTraitSelected : 0) | (x.bloqueada ? UIAccessibilityTraitNotEnabled : 0);
        if (@available(iOS 17.0, *)) b.accessibilityTraits |= UIAccessibilityTraitToggleButton;
        [b.heightAnchor constraintGreaterThanOrEqualToConstant:52].active = YES;
        [self addArrangedSubview:b];
    }
    UIStackView *pie = KVFila(@[[UIView new], KVBoton(L(@"capas_reponer"), NO, ^(UIButton *b) {
        (void)b;
        kv_doc_capas_reponer(yo.doc.d);
        [yo rehacer];
        yo.alCambiar();
    })]);
    pie.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 0, 8, 12);
    [self addArrangedSubview:pie];
}
@end
UIView *KVPanelCapas(KVDoc *d, void (^al)(void)) {
    KVListaCapas *l = [KVListaCapas new];
    l.axis = UILayoutConstraintAxisVertical;
    l.doc = d;
    l.alCambiar = al;
    [l rehacer];
    return l;
}

/* ==================== Adjuntos, propiedades y opciones ==================== */

UIView *KVPanelAdjuntos(NSArray<KVAdjunto *> *v, void (^al)(KVAdjunto *)) {
    UIStackView *t = (UIStackView *)KVApartado(L(@"adjuntos_guardar")), *l = KVColumna(@[t]);
    t.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(12, 16, 8, 16);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 8, 16, 8);
    for (KVAdjunto *a in v) {
        NSMutableArray *d = [NSMutableArray new];
        if (a.descripcion.length) [d addObject:a.descripcion];
        if (a.largo >= 0) [d addObject:KVTamano(a.largo)];
        [l addArrangedSubview:renglon(a.nombre, [d componentsJoinedByString:@" · "], nil, NO, ^{ al(a); })];
    }
    return l;
}

static void datos(UIStackView *l, NSArray<NSArray<NSString *> *> *v) {
    for (NSArray<NSString *> *x in v) {
        UILabel *a = KVRotulo(12, KVTextoSuave, YES);
        a.text = x[0];
        UITextView *b = [UITextView new]; /* se puede seleccionar */
        b.editable = NO;
        b.scrollEnabled = NO;
        b.backgroundColor = UIColor.clearColor;
        b.textContainerInset = UIEdgeInsetsMake(2, 0, 12, 0);
        b.textContainer.lineFragmentPadding = 0;
        b.font = KVLetraDe(15, NO);
        b.adjustsFontForContentSizeCategory = YES;
        b.textColor = KVPintura(KVTexto);
        b.text = x[1];
        [l addArrangedSubview:a];
        [l addArrangedSubview:b];
    }
}
UIView *KVPanelPropiedades(NSArray<NSArray<NSString *> *> *v) {
    UIStackView *l = KVColumna(@[]);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(8, 24, 16, 24);
    datos(l, v);
    return l;
}
UIView *KVPanelFirmas(NSArray<KVFirma *> *v, void (^alPagina)(int)) {
    UIStackView *l = KVColumna(@[]);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(8, 24, 16, 24);
    for (KVFirma *f in v) {
        UILabel *c = KVRotulo(12, KVTextoSuave, YES), *t = KVRotulo(17, f.estado == KV_FIRMA_NO_CUADRA ? KVError : KVTexto, YES), *x = KVRotulo(15, KVTexto, NO);
        c.text = v.count > 1 ? [NSString stringWithFormat:@"%d / %d · %@", (int)[v indexOfObjectIdenticalTo:f] + 1, (int)v.count, f.clase] : f.clase;
        t.text = f.titulo;
        t.accessibilityTraits = UIAccessibilityTraitHeader;
        x.text = f.texto;
        t.numberOfLines = x.numberOfLines = 0;
        for (UIView *y in @[c, t, x]) [l addArrangedSubview:y];
        [l setCustomSpacing:4 afterView:c];
        [l setCustomSpacing:4 afterView:t];
        [l setCustomSpacing:16 afterView:x];
        datos(l, f.datos);
        if (f.pagina >= 0) {
            UIStackView *b = KVFila(@[KVBoton(L(@"f_ir"), NO, ^(UIButton *q) { (void)q; alPagina(f.pagina); }), [UIView new]]);
            [l addArrangedSubview:b];
            [l setCustomSpacing:24 afterView:b];
        }
    }
    return l;
}

UIView *KVPanelOpciones(NSString *titulo, NSArray<NSString *> *v, NSString *puesta, BOOL escribir, void (^al)(NSString *)) {
    UIStackView *l = KVColumna(@[]);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 8, 16, 8);
    if (titulo.length) {
        UIStackView *t = (UIStackView *)KVApartado(titulo);
        t.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(12, 16, 8, 16);
        [l addArrangedSubview:t];
    }
    if (escribir) [l addArrangedSubview:renglon(L(@"escribir_otro"), nil, nil, NO, ^{ al(nil); })];
    for (NSString *s in v) [l addArrangedSubview:renglon(s, nil, nil, [s isEqualToString:puesta], ^{ al(s); })];
    return l;
}

/* ==================== Colores ==================== */

UIImage *KVCirculo(int color, CGFloat lado, BOOL puesto) {
    UIImage *(^de)(UIUserInterfaceStyle) = ^(UIUserInterfaceStyle e) {
        UITraitCollection *t = [UITraitCollection traitCollectionWithUserInterfaceStyle:e];
        return [[[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(lado, lado)] imageWithActions:^(UIGraphicsImageRendererContext *c) {
            (void)c;
            CGFloat g = puesto ? 3 : 1;
            UIBezierPath *p = [UIBezierPath bezierPathWithOvalInRect:CGRectInset(CGRectMake(0, 0, lado, lado), g / 2, g / 2)];
            [KVDeRGB((uint32_t)color, 1) setFill];
            [[KVPintura(puesto ? KVTexto : KVContorno) resolvedColorWithTraitCollection:t] setStroke];
            p.lineWidth = g;
            [p fill];
            [p stroke];
        }];
    };
    UIImageAsset *a = [UIImageAsset new];
    for (int i = 0; i < 2; i++) {
        UIUserInterfaceStyle e = i ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
        UIImage *m = de(e); /* con su escala: sin ella, en una pantalla de 3x sale el triple de grande */
        [a registerImage:m withTraitCollection:[UITraitCollection traitCollectionWithTraitsFromCollections:@[[UITraitCollection traitCollectionWithUserInterfaceStyle:e], [UITraitCollection traitCollectionWithDisplayScale:m.scale]]]];
    }
    return [[a imageWithTraitCollection:UITraitCollection.currentTraitCollection] imageWithRenderingMode:UIImageRenderingModeAlwaysOriginal];
}
NSString *KVNombreColor(int c) {
    if (c == KV_CLAROS[0] || c == KV_AMARILLA) return L(@"amarillo");
    if (c == KV_CLAROS[1] || c == KV_VIVOS[2]) return L(@"verde");
    if (c == KV_CLAROS[3]) return L(@"rosa");
    if (c == KV_VIVOS[1]) return L(@"rojo");
    return c == KV_VIVOS[3] ? L(@"negro") : L(@"azul");
}

/* ==================== El panel lateral del iPad ==================== */

@implementation KVLateral {
    UISegmentedControl *_elige;
    NSArray<NSNumber *> *_cuales;       /* la pestaña de cada botón */
    UIView *_dentro, *_asa;
    NSLayoutConstraint *_y, *_x;
    CGFloat _de;
}
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    self.backgroundColor = KVPintura(KVPlano);
    self.accessibilityLabel = L(@"paginas_indice");
    self.shouldGroupAccessibilityChildren = YES;
    _cuales = @[];
    _elige = [UISegmentedControl new];
    [_elige addTarget:self action:@selector(elegida) forControlEvents:UIControlEventValueChanged];
    _elige.translatesAutoresizingMaskIntoConstraints = NO;
    UIView *raya = [UIView new];
    raya.backgroundColor = KVPintura(KVContorno);
    raya.translatesAutoresizingMaskIntoConstraints = NO;
    _asa = [UIView new];
    _asa.translatesAutoresizingMaskIntoConstraints = NO;
    for (UIView *v in @[_elige, raya, _asa]) [self addSubview:v];
    [_asa addGestureRecognizer:[[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(tira:)]];
    [_asa addInteraction:[[UIPointerInteraction alloc] initWithDelegate:(id<UIPointerInteractionDelegate>)self]];
    _y = [_elige.topAnchor constraintEqualToAnchor:self.topAnchor];
    _x = [_elige.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:16];
    [NSLayoutConstraint activateConstraints:@[_y, _x, [_elige.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-16], [_elige.heightAnchor constraintEqualToConstant:36],
        [raya.trailingAnchor constraintEqualToAnchor:self.trailingAnchor], [raya.widthAnchor constraintEqualToConstant:0.5], [raya.topAnchor constraintEqualToAnchor:self.topAnchor],
        [raya.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [_asa.trailingAnchor constraintEqualToAnchor:self.trailingAnchor], [_asa.widthAnchor constraintEqualToConstant:14], [_asa.topAnchor constraintEqualToAnchor:_elige.bottomAnchor],
        [_asa.bottomAnchor constraintEqualToAnchor:self.bottomAnchor]]];
    return self;
}
- (void)arriba:(CGFloat)y izquierda:(CGFloat)x {
    _y.constant = y;
    _x.constant = x + 16;
}
- (BOOL)hay:(NSInteger)i { return [_cuales containsObject:@(i)]; }
- (void)poner:(KVPanelPaginas *)p capas:(BOOL)capas adjuntos:(BOOL)adjuntos {
    [_dentro removeFromSuperview];
    _dentro = nil;
    _paginas = p;
    [p sinPestanas];
    NSMutableArray *v = [@[@0, @1, @2] mutableCopy];
    if (capas) [v addObject:@3];
    if (adjuntos) [v addObject:@4];
    _cuales = v;
    [_elige removeAllSegments];
    NSArray *t = @[@"paginas", @"indice", @"marcadores", @"capas", @"adjuntos"];
    UIImageSymbolConfiguration *c = [UIImageSymbolConfiguration configurationWithPointSize:15 weight:UIImageSymbolWeightRegular];
    NSArray *im = @[KVIconoGrande(@"ic_paginas", 20), KVIconoGrande(@"ic_indice", 20), KVIconoGrande(@"ic_marcador", 20),
        [UIImage systemImageNamed:@"square.3.layers.3d" withConfiguration:c] ?: [UIImage new], [UIImage systemImageNamed:@"paperclip" withConfiguration:c] ?: [UIImage new]];
    for (NSNumber *i in v) {
        UIImage *x = im[i.unsignedIntegerValue];
        x.accessibilityLabel = L(t[i.unsignedIntegerValue]);
        [_elige insertSegmentWithImage:x atIndex:_elige.numberOfSegments animated:NO];
    }
    [self ensenar:[self hay:_pestana] ? _pestana : 0];
}
- (void)elegida {
    if (_elige.selectedSegmentIndex < 0) return;
    [self ensenar:_cuales[(NSUInteger)_elige.selectedSegmentIndex].integerValue];
    if (_alPestana) _alPestana(_pestana);
}
- (void)ensenar:(NSInteger)i {
    NSUInteger k = [_cuales indexOfObject:@(i)];
    if (k == NSNotFound) return;
    _pestana = i;
    _elige.selectedSegmentIndex = (NSInteger)k;
    if (i < 3) [_paginas ensenar:i];
    UIView *v = _paginas;
    if (i >= 3) {
        UIView *d = _contenido ? _contenido(i) : nil;
        UIScrollView *s = [UIScrollView new];
        if (d) {
            KVPegar(d, s, UIEdgeInsetsZero);
            [d.widthAnchor constraintEqualToAnchor:s.widthAnchor].active = YES;
        }
        v = s;
    }
    if (!v || v == _dentro) return;
    [_dentro removeFromSuperview];
    _dentro = v;
    v.translatesAutoresizingMaskIntoConstraints = NO;
    [self insertSubview:v atIndex:0];
    [NSLayoutConstraint activateConstraints:@[[v.topAnchor constraintEqualToAnchor:_elige.bottomAnchor constant:12], [v.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [v.leadingAnchor constraintEqualToAnchor:_elige.leadingAnchor constant:-16], [v.trailingAnchor constraintEqualToAnchor:self.trailingAnchor]]];
}
- (void)tira:(UIPanGestureRecognizer *)g {
    if (g.state == UIGestureRecognizerStateBegan) _de = self.bounds.size.width - _x.constant + 16;
    if (_alAncho) _alAncho(_de + [g translationInView:self.superview].x, g.state == UIGestureRecognizerStateEnded || g.state == UIGestureRecognizerStateCancelled);
}
- (UIPointerStyle *)pointerInteraction:(UIPointerInteraction *)i styleForRegion:(UIPointerRegion *)r {
    return [UIPointerStyle styleWithShape:[UIPointerShape shapeWithRoundedRect:CGRectMake(-2, -12, 4, 24) cornerRadius:2] constrainedAxes:UIAxisHorizontal];
}
@end

/* ==================== Atajos ==================== */

UIView *KVPanelAtajos(NSArray<NSArray<NSString *> *> *v) {
    UIStackView *l = KVColumna(@[]);
    l.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(0, 24, 16, 24);
    for (NSArray<NSString *> *g in v) {
        [l addArrangedSubview:KVApartado(g[0])];
        for (NSUInteger i = 1; i + 1 < g.count; i += 2) {
            UILabel *a = KVRotulo(15, KVTexto, NO), *t = KVRotulo(15, KVTextoSuave, YES);
            a.text = g[i + 1];
            a.numberOfLines = 0;
            t.text = g[i];
            t.textAlignment = NSTextAlignmentRight;
            [t setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
            UIStackView *f = KVFila(@[a, t]);
            f.spacing = 12;
            f.isAccessibilityElement = YES;
            f.accessibilityLabel = [NSString stringWithFormat:@"%@, %@", a.text, t.text];
            [f.heightAnchor constraintGreaterThanOrEqualToConstant:34].active = YES;
            [l addArrangedSubview:f];
        }
    }
    return l;
}
