/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVInicio.h"
#import "KVLector.h"

NSString *const KVHanCambiadoRecientes = @"KVHanCambiadoRecientes";
NSString *const KVActividadDocumento = @"com.kriptastudios.kriptaview.documento";

/* ==================== Un reciente ==================== */

@interface KVCeldaReciente : UICollectionViewCell
@property (nonatomic, strong) KVReciente *x;
@property (nonatomic, readonly) UIImageView *imagen;
@property (nonatomic, readonly) UIButton *mas;
@end

@implementation KVCeldaReciente {
    UILabel *_nombre, *_detalle;
    UIProgressView *_avance;
}
- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    _imagen = [UIImageView new];
    _imagen.contentMode = UIViewContentModeScaleAspectFill;
    _imagen.backgroundColor = KVPintura(KVPlanoMasAlto);
    _imagen.layer.cornerRadius = 8;
    _imagen.clipsToBounds = YES;
    _imagen.accessibilityIgnoresInvertColors = YES;
    [NSLayoutConstraint activateConstraints:@[[_imagen.widthAnchor constraintEqualToConstant:56], [_imagen.heightAnchor constraintEqualToConstant:74]]];
    _nombre = KVRotulo(16, KVTexto, NO);
    _nombre.numberOfLines = 2;
    _nombre.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _detalle = KVRotulo(13, KVTextoSuave, NO);
    _detalle.numberOfLines = 0;
    _avance = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
    _avance.progressTintColor = KVPintura(KVAcento);
    _avance.trackTintColor = KVPintura(KVPlanoMasAlto);
    [_avance.heightAnchor constraintEqualToConstant:3].active = YES;
    UIStackView *t = KVColumna(@[_nombre, _detalle, _avance]);
    t.spacing = 2;
    [t setCustomSpacing:8 afterView:_detalle];
    _mas = KVBotonIcono(@"ic_mas", L(@"mas"), nil);
    _mas.showsMenuAsPrimaryAction = YES;
    [_mas setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    UIStackView *f = KVFila(@[_imagen, t, _mas]);
    [f setCustomSpacing:16 afterView:_imagen];
    KVPegar(f, self.contentView, UIEdgeInsetsMake(10, 16, 10, 4));
    self.isAccessibilityElement = YES;
    self.accessibilityTraits = UIAccessibilityTraitButton;
    return self;
}
- (void)setX:(KVReciente *)x {
    _x = x;
    _nombre.text = x.nombre;
    NSTimeInterval hace = NSDate.date.timeIntervalSince1970 - x.fecha;
    static NSRelativeDateTimeFormatter *f;
    static dispatch_once_t una;
    dispatch_once(&una, ^{ f = [NSRelativeDateTimeFormatter new]; });
    _detalle.text = [NSString stringWithFormat:@"%@ · %@", LF(@"pagina_de", x.leida + 1, x.paginas),
        fabs(hace) < 60 ? L(@"ahora") : [f localizedStringForDate:[NSDate dateWithTimeIntervalSince1970:x.fecha] relativeToDate:NSDate.date]];
    _avance.progress = x.avance;
    self.accessibilityLabel = x.nombre;
    self.accessibilityValue = _detalle.text;
}
- (void)updateConfigurationUsingState:(UICellConfigurationState *)e {
    UIBackgroundConfiguration *b = UIBackgroundConfiguration.clearConfiguration;
    b.cornerRadius = 20;
    if (e.isHighlighted || e.isFocused) b.backgroundColor = KVPintura(KVPlanoMasAlto);
    self.backgroundConfiguration = b;
}
@end

/* ==================== Inicio ==================== */

@interface KVInicio () <UICollectionViewDataSource, UICollectionViewDelegate>
@end

@implementation KVInicio {
    NSArray<KVReciente *> *_lista;
    NSCache<NSString *, UIImage *> *_miniaturas;
    UICollectionView *_rejilla;
    UIView *_vacio;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    UIView *r = self.view;
    r.backgroundColor = KVPintura(KVPlano);
    _lista = @[];
    _miniaturas = [NSCache new];
    _miniaturas.countLimit = 40;
    __weak KVInicio *yo = self;

    UILabel *titulo = KVRotulo(32, KVTexto, NO);
    titulo.text = L(@"nombre");
    titulo.accessibilityTraits = UIAccessibilityTraitHeader;
    titulo.adjustsFontSizeToFitWidth = YES;
    titulo.minimumScaleFactor = 0.5;
    [titulo setContentHuggingPriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    [titulo setContentCompressionResistancePriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    UIButton *aspecto = KVBotonIcono(@"ic_ajustes", L(@"aspecto"), nil);
    aspecto.showsMenuAsPrimaryAction = YES;
    aspecto.menu = [UIMenu menuWithChildren:@[[UIDeferredMenuElement elementWithUncachedProvider:^(void (^dar)(NSArray<UIMenuElement *> *)) { dar([yo aspectos]); }]]];
    UIStackView *arriba = KVFila(@[titulo, aspecto, KVBotonIcono(@"ic_info", L(@"acerca"), ^(UIButton *b) { (void)b; [yo.navigationController pushViewController:[KVAcerca new] animated:YES]; })]);

    UICollectionViewCompositionalLayout *como = [[UICollectionViewCompositionalLayout alloc] initWithSectionProvider:^NSCollectionLayoutSection *(NSInteger k, id<NSCollectionLayoutEnvironment> e) {
        (void)k;
        CGFloat ancho = e.container.effectiveContentSize.width - 16;
        NSInteger n = MAX(1, (NSInteger)(ancho / 320));
        NSCollectionLayoutDimension *alto = [NSCollectionLayoutDimension estimatedDimension:94];
        NSCollectionLayoutItem *x = [NSCollectionLayoutItem itemWithLayoutSize:[NSCollectionLayoutSize sizeWithWidthDimension:[NSCollectionLayoutDimension fractionalWidthDimension:1.0 / n] heightDimension:alto]];
        NSCollectionLayoutGroup *g = [NSCollectionLayoutGroup horizontalGroupWithLayoutSize:[NSCollectionLayoutSize sizeWithWidthDimension:[NSCollectionLayoutDimension fractionalWidthDimension:1] heightDimension:alto]
                                                                         repeatingSubitem:x count:n];
        NSCollectionLayoutSection *s = [NSCollectionLayoutSection sectionWithGroup:g];
        s.interGroupSpacing = 4;
        s.contentInsets = NSDirectionalEdgeInsetsMake(0, 8, 96, 8);
        return s;
    }];
    _rejilla = [[UICollectionView alloc] initWithFrame:r.bounds collectionViewLayout:como];
    _rejilla.backgroundColor = UIColor.clearColor;
    _rejilla.dataSource = self;
    _rejilla.delegate = self;
    _rejilla.alwaysBounceVertical = YES;
    _rejilla.allowsFocus = _rejilla.remembersLastFocusedIndexPath = YES;
    [_rejilla registerClass:KVCeldaReciente.class forCellWithReuseIdentifier:@"r"];

    UIImageView *dibujo = [[UIImageView alloc] initWithImage:KVIconoGrande(@"icono_mono", 160)];
    dibujo.tintColor = KVPintura(KVContorno);
    UILabel *t = KVRotulo(20, KVTexto, NO), *s = KVRotulo(15, KVTextoSuave, NO);
    t.text = L(@"vacio_titulo");
    s.text = L(@"vacio_texto");
    t.numberOfLines = s.numberOfLines = 0;
    t.textAlignment = s.textAlignment = NSTextAlignmentCenter;
    UIStackView *v = KVColumna(@[dibujo, t, s]);
    v.alignment = UIStackViewAlignmentCenter;
    v.spacing = 8;
    [v setCustomSpacing:0 afterView:dibujo];
    [s.widthAnchor constraintLessThanOrEqualToConstant:300].active = YES;
    _vacio = v;
    _vacio.hidden = YES;

    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.title = L(@"abrir");
    c.image = KVIconoDe(@"ic_abrir");
    c.imagePadding = 12;
    c.contentInsets = NSDirectionalEdgeInsetsMake(8, 18, 8, 22);
    c.baseForegroundColor = KVPintura(KVSobreAcentoSuave);
    c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraDe(16, YES);
        return m;
    };
    UIButton *abrir = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) { (void)a; [yo elegirOtro]; }]];
    KVFondoPulsable(abrir, KVAcentoSuave, 16);
    abrir.layer.shadowColor = UIColor.blackColor.CGColor;
    abrir.layer.shadowOpacity = 0.2f;
    abrir.layer.shadowRadius = 5;
    abrir.layer.shadowOffset = CGSizeMake(0, 2);

    UILayoutGuide *g = r.safeAreaLayoutGuide;
    for (UIView *x in @[_rejilla, arriba, _vacio, abrir]) {
        x.translatesAutoresizingMaskIntoConstraints = NO;
        [r addSubview:x];
    }
    [NSLayoutConstraint activateConstraints:@[
        [arriba.topAnchor constraintEqualToAnchor:g.topAnchor constant:20], [arriba.leadingAnchor constraintEqualToAnchor:g.leadingAnchor constant:24],
        [arriba.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-12],
        [_rejilla.topAnchor constraintEqualToAnchor:arriba.bottomAnchor constant:12], [_rejilla.leadingAnchor constraintEqualToAnchor:g.leadingAnchor],
        [_rejilla.trailingAnchor constraintEqualToAnchor:g.trailingAnchor], [_rejilla.bottomAnchor constraintEqualToAnchor:r.bottomAnchor],
        [_vacio.centerXAnchor constraintEqualToAnchor:g.centerXAnchor], [_vacio.centerYAnchor constraintEqualToAnchor:g.centerYAnchor],
        [_vacio.widthAnchor constraintLessThanOrEqualToAnchor:g.widthAnchor constant:-32],
        [abrir.heightAnchor constraintGreaterThanOrEqualToConstant:56], [abrir.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-20],
        [abrir.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-20]]];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(leer) name:KVHanCambiadoRecientes object:nil];
}
- (void)viewWillAppear:(BOOL)a {
    [super viewWillAppear:a];
    [self leer]; /* también por el «hace 5 minutos» */
}
- (void)viewDidAppear:(BOOL)a {
    [super viewDidAppear:a];
    [self becomeFirstResponder];
}
- (BOOL)canBecomeFirstResponder { return YES; } /* para las teclas */
- (UIView *)inputView { return KVSinTeclado(self); }
/* Con teclado, las flechas eligen un reciente e Intro lo abre; Supr lo quita de la lista. */
- (NSArray<UIKeyCommand *> *)keyCommands {
    return self.presentedViewController || !self.elegido ? @[] : @[[UIKeyCommand keyCommandWithInput:UIKeyInputDelete modifierFlags:0 action:@selector(quitarElegido)], [UIKeyCommand keyCommandWithInput:@"\b" modifierFlags:0 action:@selector(quitarElegido)]];
}
- (KVReciente *)elegido {
    id f = [UIFocusSystem focusSystemForEnvironment:self].focusedItem;
    return [f isKindOfClass:KVCeldaReciente.class] ? ((KVCeldaReciente *)f).x : nil;
}
- (void)quitarElegido {
    KVReciente *x = self.elegido;
    if (x) [self quitar:x];
}
- (void)didReceiveMemoryWarning {
    [super didReceiveMemoryWarning];
    [_miniaturas removeAllObjects];
}
- (void)leer {
    __weak KVInicio *yo = self;
    dispatch_async(KVFicheros(), ^{
        NSArray *v = [KVAlmacen.comun visibles];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo leida:v]; });
    });
}
- (void)leida:(NSArray<KVReciente *> *)v {
    _lista = v;
    [_rejilla reloadData];
    _vacio.hidden = v.count > 0;
    _rejilla.hidden = !v.count;
}
- (void)elegirOtro {
    __weak KVInicio *yo = self;
    KVElegir(self, ^(NSURL *u) { if (yo.alAbrir) yo.alAbrir(u); });
}
- (NSArray<UIMenuElement *> *)aspectos {
    NSArray *n = @[@"aspecto_sistema", @"aspecto_claro", @"aspecto_oscuro"];
    NSMutableArray *r = [NSMutableArray new];
    for (NSUInteger i = 0; i < n.count; i++) {
        UIAction *a = [UIAction actionWithTitle:L(n[i]) image:nil identifier:nil handler:^(UIAction *b) { (void)b; KVAjustes.aspecto = (NSInteger)i; }];
        a.state = KVAjustes.aspecto == (NSInteger)i ? UIMenuElementStateOn : UIMenuElementStateOff;
        [r addObject:a];
    }
    return r;
}

/* ---------- la rejilla ---------- */

- (NSInteger)collectionView:(UICollectionView *)c numberOfItemsInSection:(NSInteger)s { (void)c; (void)s; return (NSInteger)_lista.count; }
- (UICollectionViewCell *)collectionView:(UICollectionView *)c cellForItemAtIndexPath:(NSIndexPath *)i {
    KVCeldaReciente *f = [c dequeueReusableCellWithReuseIdentifier:@"r" forIndexPath:i];
    KVReciente *x = _lista[(NSUInteger)i.item];
    f.x = x;
    f.mas.menu = [self menuDe:x junto:f.mas];
    __weak KVInicio *yo = self;
    __weak KVCeldaReciente *ella = f;
    f.accessibilityCustomActions = @[
        [[UIAccessibilityCustomAction alloc] initWithName:L(@"compartir") actionHandler:^BOOL(UIAccessibilityCustomAction *a) { (void)a; [yo compartir:x junto:ella]; return YES; }],
        [[UIAccessibilityCustomAction alloc] initWithName:L(@"quitar_recientes") actionHandler:^BOOL(UIAccessibilityCustomAction *a) { (void)a; [yo quitar:x]; return YES; }]];
    NSString *k = [NSString stringWithFormat:@"%@ %.0f", x.clave, x.fecha];
    f.imagen.image = [_miniaturas objectForKey:k];
    if (f.imagen.image) return f;
    dispatch_async(KVFondo(), ^{
        UIImage *im = [[UIImage imageWithContentsOfFile:[KVAlmacen.comun miniaturaDe:x].path] imageByPreparingForDisplay];
        if (im) dispatch_async(dispatch_get_main_queue(), ^{
            KVInicio *y = yo;
            if (!y) return;
            [y->_miniaturas setObject:im forKey:k];
            if (ella.x == x) ella.imagen.image = im;
        });
    });
    return f;
}
- (void)collectionView:(UICollectionView *)c didSelectItemAtIndexPath:(NSIndexPath *)i {
    [c deselectItemAtIndexPath:i animated:NO];
    KVReciente *x = _lista[(NSUInteger)i.item];
    [self con:x al:^(KVInicio *y, NSURL *u) { if (y.alAbrir) y.alAbrir(u); }];
}
- (UIContextMenuConfiguration *)collectionView:(UICollectionView *)c contextMenuConfigurationForItemsAtIndexPaths:(NSArray<NSIndexPath *> *)v point:(CGPoint)p {
    (void)p;
    if (!v.count) return nil;
    KVReciente *x = _lista[(NSUInteger)v.firstObject.item];
    UIView *f = [c cellForItemAtIndexPath:v.firstObject] ?: c;
    __weak KVInicio *yo = self;
    return [UIContextMenuConfiguration configurationWithIdentifier:nil previewProvider:nil actionProvider:^UIMenu *(NSArray<UIMenuElement *> *s) { (void)s; return [yo menuDe:x junto:f]; }];
}
/* Da con el fichero, que puede tardar si lo guarda otra aplicación. */
- (void)con:(KVReciente *)x al:(void (^)(KVInicio *y, NSURL *u))al {
    __weak KVInicio *yo = self;
    dispatch_async(KVFondo(), ^{
        NSURL *u = [x url];
        dispatch_async(dispatch_get_main_queue(), ^{
            KVInicio *y = yo;
            if (!y) return;
            if (u) al(y, u);
            else KVAviso(y.view, L(@"err_fichero"));
        });
    });
}
- (UIMenu *)menuDe:(KVReciente *)x junto:(UIView *)v {
    __weak KVInicio *yo = self;
    __weak UIView *o = v;
    NSMutableArray *r = [NSMutableArray new];
    if (UIApplication.sharedApplication.supportsMultipleScenes && x.permiso) {
        [r addObject:[UIWindowSceneActivationAction actionWithIdentifier:nil alternateAction:nil configurationProvider:^UIWindowSceneActivationConfiguration *(UIWindowSceneActivationAction *a) {
            (void)a;
            NSUserActivity *q = [[NSUserActivity alloc] initWithActivityType:KVActividadDocumento];
            q.userInfo = @{@"permiso": x.permiso};
            return [[UIWindowSceneActivationConfiguration alloc] initWithUserActivity:q];
        }]];
        ((UIAction *)r[0]).title = L(@"otra_ventana");
    }
    [r addObject:[UIAction actionWithTitle:L(@"compartir") image:nil identifier:nil handler:^(UIAction *a) { (void)a; [yo compartir:x junto:o]; }]];
    [r addObject:[UIAction actionWithTitle:L(@"quitar_recientes") image:nil identifier:nil handler:^(UIAction *a) { (void)a; [yo quitar:x]; }]];
    return [UIMenu menuWithChildren:r];
}
- (void)compartir:(KVReciente *)x junto:(UIView *)v {
    [self con:x al:^(KVInicio *y, NSURL *u) {
        BOOL si = [u startAccessingSecurityScopedResource]; /* mientras dure */
        if (![u checkResourceIsReachableAndReturnError:NULL]) {
            if (si) [u stopAccessingSecurityScopedResource];
            KVAviso(y.view, L(@"no_compartir"));
            return;
        }
        UIActivityViewController *c = [[UIActivityViewController alloc] initWithActivityItems:@[u] applicationActivities:nil];
        c.completionWithItemsHandler = ^(UIActivityType t, BOOL bien, NSArray *d, NSError *e) {
            (void)t;
            (void)d;
            (void)e;
            (void)bien;
            if (si) [u stopAccessingSecurityScopedResource];
        };
        UIView *o = v.window ? v : y.view;
        c.popoverPresentationController.sourceView = o;
        c.popoverPresentationController.sourceRect = o.bounds;
        [y presentViewController:c animated:YES completion:nil];
    }];
}
- (void)quitar:(KVReciente *)x {
    [KVAlmacen.comun quitar:x];
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, L(@"quitado"));
}
@end

/* ==================== Acerca de ==================== */

NSString *const KVCodigo = @"https://github.com/Kripta-Studios/KriptaView";

@implementation KVAcerca {
    NSURL *_aviso;
}
/* compilar.sh los numera para ordenarlos: «2_LICENSE.txt». */
static NSString *nombreDe(NSURL *u) {
    NSString *s = u.URLByDeletingPathExtension.lastPathComponent;
    NSRange r = [s rangeOfString:@"_"];
    return [(r.location == NSNotFound ? s : [s substringFromIndex:NSMaxRange(r)]) stringByReplacingOccurrencesOfString:@"_" withString:@" "];
}
static UILabel *parrafo(CGFloat p, KVColor c, NSString *s) {
    UILabel *t = KVRotulo(p, c, NO);
    t.numberOfLines = 0;
    t.text = s;
    return t;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    UIView *r = self.view;
    r.backgroundColor = KVPintura(KVPlano);
    __weak KVAcerca *yo = self;
    UILabel *titulo = KVRotulo(20, KVTexto, NO);
    titulo.text = _aviso ? nombreDe(_aviso) : L(@"acerca");
    titulo.accessibilityTraits = UIAccessibilityTraitHeader;
    [titulo setContentHuggingPriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    [titulo setContentCompressionResistancePriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    UIStackView *barra = KVFila(@[KVBotonIcono(@"ic_atras", L(@"atras"), ^(UIButton *b) { (void)b; [yo volver]; }), titulo]);
    barra.spacing = 8;
    UIView *cuerpo = _aviso ? [self texto] : [self resumen];
    UILayoutGuide *g = r.safeAreaLayoutGuide;
    for (UIView *x in @[cuerpo, barra]) {
        x.translatesAutoresizingMaskIntoConstraints = NO;
        [r addSubview:x];
    }
    [NSLayoutConstraint activateConstraints:@[
        [barra.topAnchor constraintEqualToAnchor:g.topAnchor constant:4], [barra.leadingAnchor constraintEqualToAnchor:g.leadingAnchor constant:4],
        [barra.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-12], [cuerpo.topAnchor constraintEqualToAnchor:barra.bottomAnchor constant:4],
        [cuerpo.leadingAnchor constraintEqualToAnchor:g.leadingAnchor], [cuerpo.trailingAnchor constraintEqualToAnchor:g.trailingAnchor],
        [cuerpo.bottomAnchor constraintEqualToAnchor:r.bottomAnchor]]];
}
- (void)viewDidAppear:(BOOL)a {
    [super viewDidAppear:a];
    [self becomeFirstResponder];
}
- (BOOL)canBecomeFirstResponder { return YES; } /* para las teclas */
- (UIView *)inputView { return KVSinTeclado(self); }
- (void)volver { [self.navigationController popViewControllerAnimated:YES]; }
- (BOOL)accessibilityPerformEscape {
    [self volver];
    return YES;
}
- (NSArray<UIKeyCommand *> *)keyCommands { return @[[UIKeyCommand keyCommandWithInput:UIKeyInputEscape modifierFlags:0 action:@selector(volver)]]; }
/* En un UITextView, que solo coloca lo que se ve: hay licencias largas. */
- (UIView *)texto {
    UITextView *t = [UITextView new];
    t.editable = NO;
    t.backgroundColor = UIColor.clearColor;
    t.textColor = KVPintura(KVTexto);
    t.font = KVLetraDe(13, NO);
    t.adjustsFontForContentSizeCategory = YES;
    t.textContainerInset = UIEdgeInsetsMake(8, 20, 24, 20);
    t.text = KVReunir([NSString stringWithContentsOfURL:_aviso encoding:NSUTF8StringEncoding error:NULL] ?: @"");
    return t;
}
- (UIView *)resumen {
    __weak KVAcerca *yo = self;
    UIButton *b = KVBoton(L(@"codigo_fuente"), NO, ^(UIButton *x) { (void)x; [UIApplication.sharedApplication openURL:[NSURL URLWithString:KVCodigo] options:@{} completionHandler:nil]; });
    NSMutableArray *v = [@[parrafo(24, KVTexto, L(@"nombre")), parrafo(15, KVTextoSuave, LF(@"version_n", [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"])),
        parrafo(15, KVTexto, L(@"licencia_texto")), parrafo(13, KVTextoSuave, L(@"nombres_texto")), KVFila(@[b, [UIView new]]), parrafo(13, KVTextoSuave, L(@"avisos"))] mutableCopy];
    NSArray<NSURL *> *f = [NSFileManager.defaultManager contentsOfDirectoryAtURL:[NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"avisos"] includingPropertiesForKeys:nil options:NSDirectoryEnumerationSkipsHiddenFiles error:NULL];
    for (NSURL *u in [f sortedArrayUsingComparator:^NSComparisonResult(NSURL *x, NSURL *y) { return [x.lastPathComponent compare:y.lastPathComponent options:NSNumericSearch]; }]) {
        UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
        c.title = nombreDe(u);
        c.baseForegroundColor = KVPintura(KVTexto);
        c.contentInsets = NSDirectionalEdgeInsetsMake(8, 4, 8, 4);
        c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
            NSMutableDictionary *m = [a mutableCopy];
            m[NSFontAttributeName] = KVLetraDe(16, NO);
            return m;
        };
        UIButton *t = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) {
            (void)a;
            KVAcerca *otra = [KVAcerca new];
            otra->_aviso = u;
            [yo.navigationController pushViewController:otra animated:YES];
        }]];
        t.contentHorizontalAlignment = UIControlContentHorizontalAlignmentLeading;
        KVFondoPulsable(t, KVTransparente, 16);
        [t.heightAnchor constraintGreaterThanOrEqualToConstant:52].active = YES;
        [v addObject:t];
    }
    UIStackView *l = KVColumna(v);
    l.spacing = 8;
    [l setCustomSpacing:0 afterView:v[4]];
    UIScrollView *s = [UIScrollView new];
    s.alwaysBounceVertical = YES;
    KVPegar(l, s, UIEdgeInsetsMake(8, 24, 24, 24));
    [l.widthAnchor constraintEqualToAnchor:s.widthAnchor constant:-48].active = YES;
    return s;
}
@end
