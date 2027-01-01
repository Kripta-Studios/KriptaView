/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVLector.h"
#import "KVAnotador.h"
#import "KVImprimir.h"
#import "KVPaneles.h"
#import "KVSesion.h"
#import <SafariServices/SafariServices.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <objc/runtime.h>
#include <fcntl.h>
#include <unistd.h>

static const NSTimeInterval DESPIERTA = 10 * 60, APUNTAR = 2;
static NSString *const SECUNDARIO = @"secundario"; /* el menú del otro botón del ratón */

/* ==================== Elegir ficheros ==================== */

@interface KVSelectorFichero : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, copy) void (^al)(NSURL *_Nullable u); /* se llama siempre, una sola vez */
+ (nullable instancetype)de:(UIViewController *)p;
- (void)dar:(nullable NSURL *)u;
@end
static const char SUYO;
@implementation KVSelectorFichero
+ (void)sacar:(UIDocumentPickerViewController *)p desde:(UIViewController *)v al:(void (^)(NSURL *))al {
    KVSelectorFichero *y = [self new];
    y.al = al;
    p.delegate = y;
    p.shouldShowFileExtensions = YES;
    objc_setAssociatedObject(p, &SUYO, y, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    /* no se mira aquí si ha salido: es de otro proceso y puede tardar. Si no sale nunca, dealloc avisa */
    [v presentViewController:p animated:YES completion:nil];
    KVTraza(@"selector: sale %d", p.presentingViewController != nil);
}
+ (instancetype)de:(UIViewController *)p { return objc_getAssociatedObject(p, &SUYO); }
- (void)dealloc {
    void (^b)(NSURL *) = _al;
    if (b) dispatch_async(dispatch_get_main_queue(), ^{ b(nil); });
}
- (void)dar:(NSURL *)u {
    void (^b)(NSURL *) = _al;
    _al = nil;
    if (b) b(u);
}
- (void)documentPicker:(UIDocumentPickerViewController *)p didPickDocumentsAtURLs:(NSArray<NSURL *> *)v {
    (void)p;
    KVTraza(@"selector: %@, se espera %d, cerrándose %d", v, _al != nil, p.isBeingDismissed);
    [self dar:v.firstObject];
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)p {
    (void)p;
    KVTraza(@"selector: cancelado");
    [self dar:nil];
}
@end

void KVElegir(UIViewController *desde, void (^al)(NSURL *)) {
    UIDocumentPickerViewController *p = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypePDF] asCopy:NO];
    [KVSelectorFichero sacar:p desde:desde al:^(NSURL *u) { if (u) al(u); }];
}
static void llevar(NSURL *u, UIViewController *desde, void (^al)(NSURL *)) {
    UIDocumentPickerViewController *p = [[UIDocumentPickerViewController alloc] initForExportingURLs:@[u] asCopy:NO];
    [KVSelectorFichero sacar:p desde:desde al:al];
}

/* ==================== Etiquetas que flotan ==================== */

@interface KVPildora : UIView
@property (nonatomic, readonly) UILabel *texto;
@end
@implementation KVPildora
+ (instancetype)con:(CGFloat)letra fondo:(KVColor)f color:(KVColor)c radio:(CGFloat)r aire:(UIEdgeInsets)a {
    KVPildora *p = [self new];
    p->_texto = [UILabel new];
    p->_texto.font = KVLetraFija(letra, YES);
    p->_texto.adjustsFontForContentSizeCategory = YES;
    p->_texto.textColor = KVPintura(c);
    p.backgroundColor = KVPintura(f);
    p.layer.cornerRadius = r;
    p.hidden = YES;
    p.userInteractionEnabled = NO;
    KVPegar(p->_texto, p, a);
    return p;
}
@end

static void sombra(UIView *v) {
    v.layer.shadowColor = UIColor.blackColor.CGColor;
    v.layer.shadowOpacity = 0.16f;
    v.layer.shadowRadius = 6;
    v.layer.shadowOffset = CGSizeMake(0, 2);
}

/* ==================== Lector ==================== */

@interface KVLector () <KVPaginaOyente, KVSitio, UITextFieldDelegate, UIEditMenuInteractionDelegate>
@end

@implementation KVLector {
    KVApertura *_ap;
    KVTextos *_textos;
    KVGuardado *_guardado;
    NSArray *_etiquetas;                /* NSNull donde no hay; nil: las de siempre */
    NSArray<KVEntrada *> *_indice;
    BOOL _conCapas, _firmado, _firmaAceptada, _conPiezas;
    NSArray<KVAdjunto *> *_adjuntos;
    double _duraVolver;                 /* segundos que se ofrece «Volver a la página»; lo cambian las pruebas */
    int _saltos, _vueltas;              /* cuántas veces se puede ir atrás y adelante */

    KVPagina *_vista;
    KVTirador *_tirador;
    KVPildora *_burbuja, *_pildora;
    UIButton *_volverA, *_guardar, *_marca, *_lupa, *_numero, *_mas;
    UIView *_barraSup, *_barraInf, *_barraBuscar;
    UILabel *_titulo, *_cuenta;
    UITextField *_campo;
    UIView *_mensaje;
    KVEditorCampo *_editor;
    KVAnotador *_anotador;
    NSArray<NSLayoutConstraint *> *_altos;  /* lo que tapa el sistema por arriba */
    CGFloat _margenSup;
    CGSize _tamano;
    BOOL _conBarras, _marcada, _vistaUnaVez;
    int _paginaMostrada;

    KVHoja *_hoja;
    KVPanelPaginas *_panel;
    UIEditMenuInteraction *_menuTexto;
    double _escEn;
    BOOL _menuFuera;

    KVHallazgos *_hallazgos;
    unsigned _opciones;
    BOOL _mostrarPendiente;

    dispatch_block_t _trasGuardar;      /* si se guarda */
    dispatch_block_t _alAcabar;         /* se guarde o no: lo que ha llegado mientras */
    dispatch_block_t _finGuardar, _trasPiezas;
    NSMutableArray<KVRecuperable *> *_deAntes; /* cambios de antes de que se cerrase la aplicación, sin recuperar aún */
    NSString *_ficheroSesion;           /* los de ahora */
    __weak UIAlertController *_pregunta;
    NSString *_suelta;                  /* esa misma, si no se ha podido abrir */
    NSString *_propia;                  /* los de esta misma ventana antes de cerrarse, hasta abrir el documento */
    NSDictionary *_sesion;              /* de la que se viene, hasta dar con el fichero */
    BOOL _soltado, _delante, _preguntado, _apuntada, _cambioDicho;

    /* en un iPad con sitio */
    KVLateral *_lateral;
    BOOL _lateralAbierto;
    UILayoutGuide *_zona;               /* lo que queda para la página */
    NSLayoutConstraint *_zonaDe;
    UIButton *_zoom, *_ajustes;
    NSArray<UIView *> *_mandosZoom;
    BOOL _presentando;
    float _zoomAntes, _yAntes;
    int _paginaAntes;
    NSTimeInterval _g;                  /* la primera «g» de «gg» */
    KVEnlace *_secundario;              /* el del menú del otro botón */
}

- (instancetype)initCon:(NSURL *)u {
    if (!(self = [super init])) return nil;
    _url = u;
    _ap = [[KVApertura alloc] initCon:u];
    [self empezar];
    return self;
}
- (void)empezar {
    _paginaMostrada = -1;
    _conBarras = YES;
    _lateralAbierto = KVAjustes.lateral;
    _ficheroSesion = NSUUID.UUID.UUIDString;
    _deAntes = [NSMutableArray new];
    [enUso() addObject:_ficheroSesion];
}
- (void)dealloc {
    if (_ficheroSesion) [enUso() removeObject:_ficheroSesion];
    if (_propia) [enUso() removeObject:_propia];
    for (KVRecuperable *r in _deAntes) [enUso() removeObject:r.fichero];
}
- (id)pagina { return _vista; }
- (BOOL)abierto { return _ap.doc != nil && _textos != nil; }

/* ==================== Sesión ==================== */

static NSMutableSet<NSString *> *enUso(void) { /* las de las ventanas abiertas */
    static NSMutableSet *s;
    static dispatch_once_t una;
    dispatch_once(&una, ^{ s = [NSMutableSet new]; });
    return s;
}
- (instancetype)initConSesion:(NSDictionary *)d {
    if (![d[@"permiso"] isKindOfClass:NSData.class] || !(self = [super init])) return nil;
    NSString *n = d[@"fichero"];
    _sesion = d;
    [self empezar];
    if ([n isKindOfClass:NSString.class] && n.length && ![enUso() containsObject:n.lastPathComponent]) {
        _propia = n.lastPathComponent;
        [enUso() addObject:_propia];
    }
    return self;
}
- (NSDictionary *)sesion {
    if (_sesion && !_soltado) return _sesion;
    if (!_ap.url) return nil;
    NSData *permiso = _ap.entrada.permiso ?: [_ap.url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:NULL];
    if (!permiso) return nil;
    [self apuntarYa];
    return @{@"permiso": permiso, @"fichero": _propia ?: _suelta ?: _ficheroSesion, @"nombre": _ap.nombre};
}
/* A los pocos segundos de cada cambio: la aplicación puede cerrarse sin haber pasado a segundo plano. */
- (void)apuntarSesion {
    if (_apuntada || !self.abierto) return;
    _apuntada = YES;
    [self performSelector:@selector(apuntarYa) withObject:nil afterDelay:APUNTAR];
}
- (void)apuntarYa {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(apuntarYa) object:nil];
    _apuntada = NO;
    if (self.abierto) KVSesionEscribir(_ficheroSesion, KVSesionDe(_ap, _guardado));
}
- (void)olvidarSesion { KVSesionEscribir(_ficheroSesion, nil); }

- (void)aSegundoPlano {
    _delante = NO;
    [self despertar];
    dispatch_block_t fin = KVSinCortar();
    [self guardarPosicion:YES];
    [self apuntarYa];
    dispatch_async(KVFicheros(), ^{ dispatch_async(KVColaSesiones(), ^{ dispatch_async(dispatch_get_main_queue(), fin); }); });
    [_ap.doc tope:0];
    [_textos recortar:4];
    KVDoc *d = _ap.doc;
    if (d) dispatch_async(KVFondo(), ^{ kv_doc_soltar_memoria(d.d); });
}
- (void)aPrimerPlano {
    _delante = YES;
    [_ap.doc tope:KVTopeTexturas()];
    [_vista repintar];
    [self pintarMarca]; /* puede haber cambiado en otra ventana */
    [self despertar];
}
- (void)didReceiveMemoryWarning {
    [super didReceiveMemoryWarning];
    [self apuntarYa]; /* lo siguiente puede ser que se cierre */
    [_textos recortar:4];
    KVDoc *d = _ap.doc;
    if (!d) return;
    [d tope:KVTopeTexturas() / 2];
    dispatch_async(KVFondo(), ^{ kv_doc_soltar_memoria(d.d); });
}
/* Leyendo a pantalla completa, la pantalla aguanta encendida hasta DESPIERTA después del último toque. */
- (void)despertar {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(dormir) object:nil];
    BOOL si = _delante && !_conBarras && self.abierto;
    UIApplication.sharedApplication.idleTimerDisabled = si;
    if (si && !_presentando) [self performSelector:@selector(dormir) withObject:nil afterDelay:DESPIERTA];
}
- (void)dormir { UIApplication.sharedApplication.idleTimerDisabled = NO; }

- (void)guardarPosicion:(BOOL)escribir {
    KVReciente *x = _ap.entrada;
    if (!x || !_vista.listo) return;
    float y = 0;
    x.pagina = [_vista altura:&y];
    x.leida = _vista.pagina;
    x.y = y;
    x.zoom = _vista.zoomRelativo;
    x.giro = _vista.giro;
    x.fecha = NSDate.date.timeIntervalSince1970;
    if (escribir) [KVAlmacen.comun apuntar:x];
}

/* ==================== Montaje ==================== */

- (void)viewDidLoad {
    [super viewDidLoad];
    _duraVolver = 6;
    UIView *r = self.view;
    r.backgroundColor = KVPintura(KVMesa);
    __weak KVLector *yo = self;
    _guardado = [KVGuardado new];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(marcasDeOtra:) name:KVMarcasHanCambiado object:nil];
    _hallazgos = [KVHallazgos new];
    _hallazgos.alEncontrar = ^{ [yo leerHallazgos]; };
    _vista = [[KVPagina alloc] initWithFrame:r.bounds];
    _vista.oyente = self;
    [r addSubview:_vista];
    _tirador = [KVTirador new];
    _tirador.alArrastrar = ^(CGFloat f, BOOL fin) { [yo arrastrarTirador:f fin:fin]; };
    [r addSubview:_tirador];
    _burbuja = [KVPildora con:18 fondo:KVAcento color:KVSobreAcento radio:22 aire:UIEdgeInsetsMake(10, 20, 10, 20)];
    [r addSubview:_burbuja];
    _pildora = [KVPildora con:13 fondo:KVPlanoAlto color:KVTexto radio:16 aire:UIEdgeInsetsMake(7, 14, 7, 14)];
    [r addSubview:_pildora];
    sombra(_pildora);

    _volverA = [self capsula];
    [r addSubview:_volverA];

    /* arriba */
    _titulo = KVRotulo(17, KVTexto, YES);
    _titulo.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _titulo.text = _ap.nombre ?: _sesion[@"nombre"];
    _titulo.accessibilityTraits = UIAccessibilityTraitHeader;
    [_titulo setContentCompressionResistancePriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    [_titulo setContentHuggingPriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    _guardar = KVBoton(L(@"guardar"), NO, ^(UIButton *b) { (void)b; [yo pedirGuardar]; });
    UIButtonConfiguration *cg = _guardar.configuration;
    cg.contentInsets = NSDirectionalEdgeInsetsMake(8, 12, 8, 12);
    cg.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraBarra(15, NO);
        return m;
    };
    _guardar.configuration = cg;
    [_guardar setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    [_guardar setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    _guardar.hidden = YES;
    _marca = KVBotonIcono(@"ic_marcador", L(@"marcar"), ^(UIButton *b) { (void)b; [yo alternarMarca]; });
    _mas = KVBotonIcono(@"ic_mas", L(@"mas"), nil);
    _mas.showsMenuAsPrimaryAction = YES;
    _mas.menu = [UIMenu menuWithChildren:@[[UIDeferredMenuElement elementWithUncachedProvider:^(void (^dar)(NSArray<UIMenuElement *> *)) { dar([yo opciones]); }]]];
    _lupa = KVBotonIcono(@"ic_buscar", L(@"buscar"), ^(UIButton *b) { (void)b; [yo abrirBusqueda:nil]; });
    UIView *hueco = [UIView new];
    [hueco.widthAnchor constraintEqualToConstant:8].active = YES;
    _barraSup = [self barra:@[KVBotonIcono(@"ic_atras", L(@"atras"), ^(UIButton *b) { (void)b; [yo salir]; }), hueco, _titulo, _guardar, _marca,
        _lupa, _mas]];

    /* buscar */
    _campo = [UITextField new];
    _campo.placeholder = L(@"buscar_en");
    _campo.font = KVLetraDe(17, NO);
    _campo.adjustsFontForContentSizeCategory = YES;
    _campo.textColor = KVPintura(KVTexto);
    _campo.returnKeyType = UIReturnKeySearch;
    _campo.autocorrectionType = UITextAutocorrectionTypeNo;
    _campo.autocapitalizationType = UITextAutocapitalizationTypeNone;
    _campo.spellCheckingType = UITextSpellCheckingTypeNo;
    _campo.smartQuotesType = UITextSmartQuotesTypeNo;
    _campo.smartDashesType = UITextSmartDashesTypeNo;
    _campo.delegate = self;
    [_campo addTarget:self action:@selector(escribeBusqueda) forControlEvents:UIControlEventEditingChanged];
    [_campo setContentHuggingPriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    [_campo setContentCompressionResistancePriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
    [_campo.heightAnchor constraintGreaterThanOrEqualToConstant:48].active = YES;
    _cuenta = KVRotulo(13, KVTextoSuave, NO);
    _cuenta.font = KVLetraFija(13, NO);
    [_cuenta setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    UIButton *mas = KVBotonIcono(@"ic_mas", L(@"mas"), nil);
    mas.showsMenuAsPrimaryAction = YES;
    mas.menu = [UIMenu menuWithChildren:@[[UIDeferredMenuElement elementWithUncachedProvider:^(void (^dar)(NSArray<UIMenuElement *> *)) { dar([yo opcionesBusqueda]); }]]];
    _barraBuscar = [self barra:@[KVBotonIcono(@"ic_atras", L(@"cerrar"), ^(UIButton *b) { (void)b; [yo cerrarBarraBusqueda]; }), _campo, _cuenta,
        KVBotonIcono(@"ic_subir", L(@"anterior"), ^(UIButton *b) { (void)b; [yo irHallazgo:-1]; }), KVBotonIcono(@"ic_bajar", L(@"siguiente"), ^(UIButton *b) { (void)b; [yo irHallazgo:1]; }), mas]];
    _barraBuscar.hidden = YES;

    /* abajo */
    UIButtonConfiguration *cn = UIButtonConfiguration.plainButtonConfiguration;
    cn.baseForegroundColor = KVPintura(KVTexto);
    cn.contentInsets = NSDirectionalEdgeInsetsMake(0, 12, 0, 12);
    cn.cornerStyle = UIButtonConfigurationCornerStyleFixed;
    cn.titleLineBreakMode = NSLineBreakByTruncatingTail;
    cn.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraBarra(15, YES);
        return m;
    };
    _numero = [UIButton buttonWithConfiguration:cn primaryAction:[UIAction actionWithHandler:^(UIAction *a) { (void)a; [yo pedirPagina]; }]];
    KVFondoPulsable(_numero, KVTransparente, 24);
    _numero.titleLabel.numberOfLines = 1;
    [NSLayoutConstraint activateConstraints:@[[_numero.heightAnchor constraintEqualToConstant:48], [_numero.widthAnchor constraintGreaterThanOrEqualToConstant:112]]];
    _ajustes = KVBotonIcono(@"ic_ajustes", L(@"vista"), ^(UIButton *b) { [yo abrirAjustes:b]; });
    /* el zoom, solo donde hay sitio: el porcentaje abre las medidas de siempre */
    cn.contentInsets = NSDirectionalEdgeInsetsMake(0, 4, 0, 4);
    _zoom = [UIButton buttonWithConfiguration:cn primaryAction:nil];
    KVFondoPulsable(_zoom, KVTransparente, 24);
    _zoom.showsMenuAsPrimaryAction = YES;
    _zoom.pointerInteractionEnabled = YES;
    _zoom.menu = [UIMenu menuWithChildren:@[[UIDeferredMenuElement elementWithUncachedProvider:^(void (^dar)(NSArray<UIMenuElement *> *)) { dar([yo medidasZoom]); }]]];
    [NSLayoutConstraint activateConstraints:@[[_zoom.heightAnchor constraintEqualToConstant:48], [_zoom.widthAnchor constraintGreaterThanOrEqualToConstant:72]]];
    _mandosZoom = @[[self simbolo:@"minus" texto:@"t_alejar" al:@selector(teclaAlejar)], _zoom, [self simbolo:@"plus" texto:@"t_acercar" al:@selector(teclaAcercar)]];
    UIStackView *f = KVFila(@[KVBotonIcono(@"ic_paginas", L(@"paginas_indice"), ^(UIButton *b) { [yo abrirPanel:b]; }), _numero, _mandosZoom[0], _mandosZoom[1], _mandosZoom[2], _ajustes]);
    for (UIView *v in _mandosZoom) v.hidden = YES;
    f.directionalLayoutMargins = NSDirectionalEdgeInsetsMake(4, 4, 4, 4);
    _barraInf = [UIView new];
    _barraInf.backgroundColor = KVPintura(KVPlanoAlto);
    _barraInf.layer.cornerRadius = 28;
    sombra(_barraInf);
    KVPegar(f, _barraInf, UIEdgeInsetsZero);
    [r addSubview:_barraInf];

    _editor = [[KVEditorCampo alloc] initWithFrame:CGRectZero];
    _editor.hidden = YES;
    _editor.alEscribir = ^(KVCampo *c, NSString *s) { [yo escribir:s en:c]; };
    _editor.alSeguir = ^(int paso) { [yo seguirCampo:paso]; };
    [r addSubview:_editor];
    _anotador = [[KVAnotador alloc] initCon:_vista sitio:self];
    sombra(_anotador.barra);
    [r addSubview:_anotador.barra];

    /* como las del sistema: a partir de ahí, al dejar pulsado un botón se ve en grande */
    for (UIView *v in @[_barraSup, _barraBuscar, _barraInf, _anotador.barra]) v.maximumContentSizeCategory = UIContentSizeCategoryExtraExtraLarge;
    UILayoutGuide *s = r.safeAreaLayoutGuide, *g = _zona = [UILayoutGuide new];
    [r addLayoutGuide:g];
    _zonaDe = [g.leadingAnchor constraintEqualToAnchor:s.leadingAnchor];
    [NSLayoutConstraint activateConstraints:@[_zonaDe, [g.trailingAnchor constraintEqualToAnchor:s.trailingAnchor], [g.topAnchor constraintEqualToAnchor:s.topAnchor], [g.bottomAnchor constraintEqualToAnchor:s.bottomAnchor]]];
    UIView *b = _anotador.barra;
    for (UIView *v in @[_barraSup, _barraBuscar, _barraInf, _pildora, _burbuja, _volverA, _editor, b]) v.translatesAutoresizingMaskIntoConstraints = NO;
    NSLayoutConstraint *cabe = [_barraInf.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-12], *cabe2 = [b.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-12];
    cabe.priority = cabe2.priority = UILayoutPriorityDefaultHigh;
    r.keyboardLayoutGuide.followsUndockedKeyboard = NO;
    [NSLayoutConstraint activateConstraints:@[
        [_barraInf.centerXAnchor constraintEqualToAnchor:g.centerXAnchor], cabe, [_barraInf.bottomAnchor constraintLessThanOrEqualToAnchor:r.bottomAnchor constant:-12],
        [_barraInf.bottomAnchor constraintLessThanOrEqualToAnchor:r.keyboardLayoutGuide.topAnchor constant:-12],
        [_barraInf.widthAnchor constraintLessThanOrEqualToAnchor:g.widthAnchor constant:-16],
        [b.centerXAnchor constraintEqualToAnchor:g.centerXAnchor], cabe2, [b.bottomAnchor constraintLessThanOrEqualToAnchor:r.bottomAnchor constant:-12],
        [b.widthAnchor constraintLessThanOrEqualToAnchor:g.widthAnchor constant:-8],
        [_pildora.centerXAnchor constraintEqualToAnchor:g.centerXAnchor], [_pildora.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-20],
        [_volverA.centerXAnchor constraintEqualToAnchor:g.centerXAnchor], [_volverA.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-80],
        [_volverA.widthAnchor constraintLessThanOrEqualToAnchor:g.widthAnchor constant:-32],
        [_burbuja.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-72], [_burbuja.centerYAnchor constraintEqualToAnchor:_tirador.centerYAnchor],
        [_editor.leadingAnchor constraintEqualToAnchor:r.leadingAnchor], [_editor.trailingAnchor constraintEqualToAnchor:r.trailingAnchor],
        [_editor.bottomAnchor constraintEqualToAnchor:r.keyboardLayoutGuide.topAnchor]]];
    _menuTexto = [[UIEditMenuInteraction alloc] initWithDelegate:self];
    [_vista addInteraction:_menuTexto];
    [self abrir:nil];
}
/* Una barra de lado a lado, por debajo de lo que tapa el sistema. */
- (UIView *)barra:(NSArray<UIView *> *)v {
    UIView *b = [UIView new], *r = self.view;
    b.backgroundColor = KVPintura(KVPlanoAlto);
    UIStackView *f = KVFila(v);
    f.translatesAutoresizingMaskIntoConstraints = NO;
    b.translatesAutoresizingMaskIntoConstraints = NO;
    [b addSubview:f];
    [r addSubview:b];
    NSLayoutConstraint *alto = [f.topAnchor constraintEqualToAnchor:b.topAnchor constant:4];
    _altos = [_altos ?: @[] arrayByAddingObject:alto];
    [NSLayoutConstraint activateConstraints:@[alto, [f.bottomAnchor constraintEqualToAnchor:b.bottomAnchor constant:-4],
        [f.leadingAnchor constraintEqualToAnchor:r.safeAreaLayoutGuide.leadingAnchor constant:4], [f.trailingAnchor constraintEqualToAnchor:r.safeAreaLayoutGuide.trailingAnchor constant:-4],
        [b.topAnchor constraintEqualToAnchor:r.topAnchor], [b.leadingAnchor constraintEqualToAnchor:r.leadingAnchor], [b.trailingAnchor constraintEqualToAnchor:r.trailingAnchor]]];
    return b;
}
- (UIButton *)capsula {
    UIButtonConfiguration *c = UIButtonConfiguration.plainButtonConfiguration;
    c.image = KVIconoDe(@"ic_volver");
    c.imagePadding = 8;
    c.baseForegroundColor = KVPintura(KVSobreAcentoSuave);
    c.contentInsets = NSDirectionalEdgeInsetsMake(8, 16, 8, 20);
    c.titleTextAttributesTransformer = ^(NSDictionary<NSAttributedStringKey, id> *a) {
        NSMutableDictionary *m = [a mutableCopy];
        m[NSFontAttributeName] = KVLetraFija(14, YES);
        return m;
    };
    __weak KVLector *yo = self;
    UIButton *b = [UIButton buttonWithConfiguration:c primaryAction:[UIAction actionWithHandler:^(UIAction *a) { (void)a; [yo volverSalto]; }]];
    KVFondoPulsable(b, KVAcentoSuave, 24);
    [b.heightAnchor constraintGreaterThanOrEqualToConstant:48].active = YES;
    b.hidden = YES;
    return b;
}

- (void)viewWillLayoutSubviews {
    [super viewWillLayoutSubviews];
    UIView *r = self.view;
    UIEdgeInsets m = r.safeAreaInsets;
    CGSize t = r.bounds.size;
    /* donde al esconder la barra de estado cambia lo de arriba, se guarda lo que había: que nada se mueva */
    if (_conBarras || !CGSizeEqualToSize(t, _tamano)) _margenSup = m.top;
    _tamano = t;
    for (NSLayoutConstraint *c in _altos) c.constant = _margenSup + 4;
    CGFloat lado = [self colocarLateral];
    _vista.frame = CGRectMake(m.left + lado, 0, t.width - m.left - m.right - lado, t.height);
    BOOL ancha = self.ancha;
    for (UIView *v in _mandosZoom) if (v.hidden == ancha) v.hidden = !ancha;
    [self rellenos];
    [_tirador pista:_margenSup + 64 abajo:t.height - m.bottom - 80 derecha:t.width - m.right];
    if (_vista.listo) [self colocarTirador];
}
/* Al principio y al final, el documento puede apartarse también de las barras de la aplicación y del teclado. */
- (void)rellenos {
    UIView *r = self.view;
    CGFloat abajo = _editor.campo ? r.bounds.size.height - r.keyboardLayoutGuide.layoutFrame.origin.y + _editor.bounds.size.height + 16 : MAX(r.safeAreaInsets.bottom, 12) + 68;
    if (_presentando) [_vista rellenosArriba:0 abajo:0 borde:0];
    else [_vista rellenosArriba:_margenSup + 56 abajo:abajo borde:_margenSup];
}
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    if (_editor.campo) [self performSelector:@selector(asomarCampo) withObject:nil afterDelay:0];
}
- (void)viewDidAppear:(BOOL)a {
    [super viewDidAppear:a];
    _delante = YES;
    [self despertar];
    [_vista becomeFirstResponder];
    UIGestureRecognizer *g = self.navigationController.interactivePopGestureRecognizer;
    if (g && !_vistaUnaVez) [_vista gestoAntes:g];
    _vistaUnaVez = YES;
}
- (void)viewDidDisappear:(BOOL)a {
    [super viewDidDisappear:a];
    if (!self.isMovingFromParentViewController) return;
    /* se ha salido del documento */
    _delante = NO;
    [self despertar];
    [self guardarPosicion:YES];
    [self olvidarSesion];
    [self soltarDocumento];
}
- (void)soltarDocumento {
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
    [self cerrarBusqueda];
    [_vista acabarRelevo];
    [_vista poner:nil textos:nil];
    [_textos cerrar];
    [_ap.doc parar];
    _textos = nil;
    _ap = nil;
    _soltado = YES;
}
- (BOOL)prefersStatusBarHidden { return !_conBarras; }
- (UIStatusBarAnimation)preferredStatusBarUpdateAnimation { return UIStatusBarAnimationFade; }
- (BOOL)prefersHomeIndicatorAutoHidden { return !_conBarras; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return _anotador.activo ? UIRectEdgeAll : UIRectEdgeNone; }

/* ==================== Abrir ==================== */

- (void)abrir:(NSMutableData *)clave {
    BOOL conClave = clave != nil;
    _fallido = NO;
    [self performSelector:@selector(esperar) withObject:nil afterDelay:0.25];
    KVApertura *ya = _ap;
    NSData *permiso = _sesion[@"permiso"];
    NSSet *usadas = [enUso() copy];
    NSString *propia = _propia;
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        KVApertura *ap = ya;
        if (!ap) { /* de una sesión: dar con el fichero puede tardar si lo guarda otra aplicación */
            NSURL *u = [NSURL URLByResolvingBookmarkData:permiso options:0 relativeToURL:nil bookmarkDataIsStale:NULL error:NULL];
            ap = u ? [[KVApertura alloc] initCon:u] : nil;
        }
        if (ap) KVAcabarAntesDe(ap.url);
        kv_err e = ap ? [ap abrir:clave almacen:KVAlmacen.comun] : KV_E_FICHERO;
        NSArray *v = e == KV_OK ? [KVRecuperable para:ap propia:propia salvo:usadas] : nil;
        dispatch_async(dispatch_get_main_queue(), ^{ [yo abierta:ap error:e conClave:conClave cambios:v]; });
    });
}
- (void)esperar { [self aviso:nil]; }
- (void)abierta:(KVApertura *)ap error:(kv_err)e conClave:(BOOL)conClave cambios:(NSArray<KVRecuperable *> *)v {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(esperar) object:nil];
    if (_soltado || (_ap && ap != _ap)) return;
    if (ap) {
        _ap = ap;
        _url = ap.url;
        _sesion = nil;
    }
    for (KVRecuperable *r in v) { /* los que dejó una ventana que ya no está pasan a esta */
        if ([enUso() containsObject:r.fichero] && ![r.fichero isEqualToString:_propia]) continue;
        [enUso() addObject:r.fichero];
        [_deAntes addObject:r];
    }
    if (e == KV_OK) {
        [self enlazar];
    } else if (e == KV_E_CONTRASENA) {
        [self pedirClave:conClave];
    } else {
        _fallido = YES;
        if (_propia) [enUso() removeObject:_propia]; /* si se abre de otra manera, sus cambios son para esa */
        _suelta = _propia;
        _propia = nil;
        [self aviso:L(e == KV_E_FORMATO ? @"err_formato" : e == KV_E_MEMORIA ? @"err_memoria" : e == KV_E_PROTECCION ? @"err_proteccion" : @"err_fichero")];
    }
}
/* Recién abierto: a donde estaba. */
- (void)enlazar {
    [_mensaje removeFromSuperview];
    _mensaje = nil;
    KVDoc *d = _ap.doc;
    __weak KVLector *yo = self;
    _textos = [[KVTextos alloc] initCon:d];
    _textos.alLlegar = ^(int p) { [yo llegaTexto:p]; };
    d.alRepintar = ^{ [yo repintar]; };
    _guardado.relevar = ^(KVDoc *nuevo, dispatch_block_t hecho) { [yo relevar:nuevo hecho:hecho]; };
    _guardado.alGuardar = ^(KVGuardar q, kv_err e) { [yo alGuardar:q error:e]; };
    _titulo.text = _ap.nombre;
    [_vista poner:d textos:_textos];
    _vista.formulario = _guardado.formulario;
    _vista.notas = _guardado.notas;
    _vista.tema = KVAjustes.tema;
    BOOL otra = NO;
    NSMutableArray *seguras = [NSMutableArray new];
    for (KVRecuperable *r in _deAntes) if (!r.cambiado) {
        otra |= ![r.fichero isEqualToString:_propia];
        [seguras addObject:r];
    }
    [self recuperar:seguras];
    BOOL queda = NO;
    for (KVRecuperable *r in _deAntes) queda |= [r.fichero isEqualToString:_propia];
    if (_propia && !queda) [enUso() removeObject:_propia];
    _propia = nil;
    if (otra && _guardado.hay) [self avisar:L(@"recuperados")];
    [self alCambiarFormulario];
    KVReciente *x = _ap.entrada;
    [self.view layoutIfNeeded];
    [_vista layoutIfNeeded];
    _vista.giro = x.giro;
    [self aplicarModo];
    [_vista restaurar:x.pagina y:x.y zoom:x.zoom];
    _paginaMostrada = -1;
    [self alMover];
    [self barras:YES animar:NO];
    KVApertura *ap = _ap;
    if (!ap.protegido) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1200 * NSEC_PER_MSEC), KVFondo(), ^{ [KVAlmacen.comun hacerMiniatura:d de:x otra:NO]; });
    x.fecha = NSDate.date.timeIntervalSince1970;
    [KVAlmacen.comun apuntar:x];
    [self leerEtiquetas:d];
    [self leerPiezas:d];
    [self despertar];
    UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, _vista);
    [self preguntarRecuperar];
}
/* Pasan a ser cambios de esta ventana; los que ya se hayan hecho aquí mandan, y después, los más nuevos. */
- (void)recuperar:(NSArray<KVRecuperable *> *)v {
    NSMutableArray<NSString *> *otros = [NSMutableArray new], *perdidos = [NSMutableArray new];
    for (KVRecuperable *r in v) {
        [otros addObjectsFromArray:[_guardado.formulario deLista:r.campos]];
        [otros addObjectsFromArray:[_guardado.notas deLista:r.notas paginas:_ap.doc.paginas]];
        [perdidos addObjectsFromArray:r.perdidos];
        [self olvidar:r pasando:YES];
    }
    if (perdidos.count) [self decir:@"perdidos" lista:perdidos];
    if (otros.count) [self decir:@"dos_versiones" lista:otros];
}
- (void)olvidar:(KVRecuperable *)r pasando:(BOOL)si {
    if (si) KVSesionPasar(_ficheroSesion, KVSesionDe(_ap, _guardado), r.fichero);
    else KVSesionEscribir(r.fichero, nil);
    [enUso() removeObject:r.fichero];
    [_deAntes removeObject:r];
}
/* Cuando no haya nada delante: algo que se quede sin decir puede ser algo que se pierda. */
- (void)cuandoSePueda:(dispatch_block_t)b {
    if (_soltado) return;
    if (self.view.window && !self.presentedViewController && !_hoja && !self.transitionCoordinator) {
        b();
        return;
    }
    __weak KVLector *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo cuandoSePueda:b]; });
}
/* El fichero ya no es el mismo en el que se hicieron: que decida quien los hizo. Mientras no conteste siguen en su fichero,
 * y lo que se haga entre tanto va en otro. */
- (void)preguntarRecuperar {
    if (_preguntado || !_deAntes.count) return;
    _preguntado = YES;
    __weak KVLector *yo = self;
    [self cuandoSePueda:^{ [yo preguntarRecuperarYa]; }];
}
- (void)preguntarRecuperarYa {
    NSArray<KVRecuperable *> *v = [_deAntes copy]; /* una pregunta para todos: no hay cómo distinguirlos */
    if (!v.count) return;
    __weak KVLector *yo = self;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"recuperar_titulo") message:LF(@"recuperar_texto", _ap.nombre) preferredStyle:UIAlertControllerStyleAlert];
    UIAlertAction *si = KVAccion(L(@"recuperar"), UIAlertActionStyleDefault, ^{ [yo recuperarIgual:v]; });
    [a addAction:si];
    [a addAction:KVAccion(L(@"descartar"), UIAlertActionStyleDestructive, ^{ for (KVRecuperable *r in v) [yo olvidar:r pasando:NO]; })];
    a.preferredAction = si;
    _pregunta = a;
    [self ensenar:a];
}
- (void)otraPregunta {
    _preguntado = NO;
    [self preguntarRecuperar];
}
- (void)recuperarIgual:(NSArray<KVRecuperable *> *)v {
    if (!self.abierto) return;
    KVDoc *d = _ap.doc;
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        for (KVRecuperable *r in v) [r ajustar:d.d];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo recuperar:v en:d]; });
    });
}
- (void)recuperar:(NSArray<KVRecuperable *> *)v en:(KVDoc *)d {
    if (!self.abierto) return;
    if (d != _ap.doc) { /* se ha guardado mientras tanto: los números son otros */
        [self recuperarIgual:v];
        return;
    }
    [self recuperar:v];
    [self alCambiarFormulario];
    [_vista repintar];
}
/* Lo que se había escrito y no se ha puesto en el documento: que al menos se pueda copiar. */
- (void)decir:(NSString *)que lista:(NSArray<NSString *> *)v {
    NSString *titulo = L([que stringByAppendingString:@"_titulo"]), *texto = L([que stringByAppendingString:@"_texto"]);
    NSMutableArray *con = [NSMutableArray new];
    for (NSString *t in v) if (t.length) [con addObject:t];
    NSString *s = [con componentsJoinedByString:@"\n"], *corto = s.length > 600 ? [[s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, 600)]] stringByAppendingString:@"…"] : s;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:titulo message:s.length ? [texto stringByAppendingFormat:@"\n\n%@", corto] : texto
                                                        preferredStyle:UIAlertControllerStyleAlert];
    __weak KVLector *yo = self;
    if (s.length) [a addAction:KVAccion(L(@"copiar"), UIAlertActionStyleDefault, ^{ [yo copiar:s]; })];
    [a addAction:KVAccion(L(@"aceptar"), UIAlertActionStyleCancel, nil)];
    [self cuandoSePueda:^{ [yo ensenar:a]; }];
}
/* Si tiene capas, adjuntos y firmas, para ofrecerlos en el menú. */
- (void)leerPiezas:(KVDoc *)d {
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        BOOL firmado = (kv_doc_rasgos(d.d) & KV_DOC_FIRMADO) != 0;
        BOOL capas = [KVCapa leer:d.d].count > 0;
        NSArray *v = [KVAdjunto leer:d.d pagina:-1];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo piezas:capas adjuntos:v firmado:firmado de:d]; });
    });
}
- (void)piezas:(BOOL)capas adjuntos:(NSArray *)v firmado:(BOOL)firmado de:(KVDoc *)d {
    if (d != _ap.doc) return;
    BOOL otras = capas != _conCapas || (v.count > 0) != (_adjuntos.count > 0);
    _conCapas = capas;
    _adjuntos = v;
    if (otras) [self rehacerLateral];
    _firmado = firmado;
    _conPiezas = YES;
    dispatch_block_t b = _trasPiezas;
    _trasPiezas = nil;
    if (b) b();
}
- (void)leerEtiquetas:(KVDoc *)d {
    if (d.paginas > 5000) return;
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        NSMutableArray *v = [NSMutableArray new];
        BOOL hay = NO;
        for (int i = 0; i < d.paginas; i++) {
            NSString *s = KVCadena(kv_doc_etiqueta(d.d, i));
            if (!s.length) s = nil;
            hay |= s && ![s isEqualToString:[NSString stringWithFormat:@"%d", i + 1]];
            if (i == 0 && !s) break; /* sin etiquetas, no las tiene ninguna */
            [v addObject:s ?: (id)NSNull.null];
        }
        if (hay) dispatch_async(dispatch_get_main_queue(), ^{ [yo etiquetas:v de:d]; });
    });
}
- (void)etiquetas:(NSArray *)v de:(KVDoc *)d {
    if (d != _ap.doc) return;
    _etiquetas = v;
    [self rehacerLateral];
    _paginaMostrada = -1;
    [self alMover];
}

/* Lo que ocupa el sitio del documento: el error o, con nil, una rueda de espera. */
- (void)aviso:(NSString *)error {
    [_mensaje removeFromSuperview];
    __weak KVLector *yo = self;
    UIStackView *l;
    if (!error) {
        UIActivityIndicatorView *p = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleLarge];
        p.accessibilityLabel = L(@"cargando");
        [p startAnimating];
        l = KVColumna(@[p]);
    } else {
        UILabel *t = KVRotulo(22, KVTexto, NO), *s = KVRotulo(15, KVTextoSuave, NO);
        t.text = L(@"err_titulo");
        s.text = error;
        t.numberOfLines = s.numberOfLines = 0;
        t.textAlignment = s.textAlignment = NSTextAlignmentCenter;
        l = KVColumna(@[t, s, KVBoton(L(@"abrir_otro"), YES, ^(UIButton *b) { (void)b; [yo elegirOtro]; })]);
        l.spacing = 12;
        l.alignment = UIStackViewAlignmentCenter;
        [l setCustomSpacing:24 afterView:s];
        self.view.backgroundColor = KVPintura(KVPlano);
        _vista.hidden = YES;
        _barraInf.hidden = YES;
        _marca.hidden = _lupa.hidden = YES;
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, t);
    }
    l.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view insertSubview:l aboveSubview:_vista];
    UILayoutGuide *g = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[[l.centerXAnchor constraintEqualToAnchor:g.centerXAnchor], [l.centerYAnchor constraintEqualToAnchor:g.centerYAnchor],
        [l.widthAnchor constraintLessThanOrEqualToConstant:360], [l.widthAnchor constraintLessThanOrEqualToAnchor:g.widthAnchor constant:-64]]];
    _mensaje = l;
}
/* La contraseña solo pasa por el campo y un búfer que se borra: no se guarda en ningún sitio. */
- (void)pedirClave:(BOOL)mala {
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"contrasena_titulo") message:mala ? L(@"contrasena_mal") : LF(@"contrasena_texto", _ap.nombre)
                                                        preferredStyle:UIAlertControllerStyleAlert];
    [a addTextFieldWithConfigurationHandler:^(UITextField *t) {
        t.secureTextEntry = YES;
        t.placeholder = L(@"contrasena");
        t.returnKeyType = UIReturnKeyGo;
    }];
    __weak KVLector *yo = self;
    __weak UIAlertController *el = a;
    [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, ^{ if (yo.alSalir) yo.alSalir(); })];
    UIAlertAction *si = KVAccion(L(@"abrir_corto"), UIAlertActionStyleDefault, ^{
        UITextField *t = el.textFields.firstObject;
        const char *s = t.text.UTF8String ?: "";
        NSMutableData *c = [NSMutableData dataWithBytes:s length:strlen(s) + 1];
        t.text = @"";
        [yo abrir:c];
    });
    [a addAction:si];
    a.preferredAction = si;
    [self ensenar:a];
}
- (void)elegirOtro {
    __weak KVLector *yo = self;
    [self conCambios:L(@"descartar") seguir:^{
        KVLector *y = yo;
        if (y) KVElegir(y, ^(NSURL *u) { if (yo.alAbrirOtro) yo.alAbrirOtro(u); });
    }];
}

/* ==================== Barras ==================== */

- (void)barras:(BOOL)si animar:(BOOL)animar {
    if (_presentando) si = NO;
    BOOL cambia = si != _conBarras, busca = !_barraBuscar.hidden;
    _conBarras = si;
    NSTimeInterval t = animar ? 0.16 : 0;
    KVAparecer(_barraSup, si && !busca, t);
    if (!si && busca) [self cerrarBarraBusqueda];
    KVAparecer(_barraInf, si && self.abierto && !_editor.campo && !_anotador.activo, t);
    KVAparecer(_anotador.barra, _anotador.activo, t);
    if (si) KVAparecer(_pildora, NO, t);
    if (cambia) {
        [UIView animateWithDuration:t animations:^{
            [self setNeedsStatusBarAppearanceUpdate];
            [self setNeedsUpdateOfHomeIndicatorAutoHidden];
        }];
    }
    [self setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
    if (cambia && _lateral && !_lateral.hidden) [UIView animateWithDuration:t animations:^{ [self colocarLateral]; [self->_lateral layoutIfNeeded]; }];
    [self despertar];
}
- (NSString *)nombrePagina:(int)p {
    id e = p < (int)_etiquetas.count ? _etiquetas[(NSUInteger)p] : nil;
    return [e isKindOfClass:NSString.class] ? e : [NSString stringWithFormat:@"%d", p + 1];
}
- (void)esconder {
    if (_tirador.arrastrando) return;
    KVAparecer(_tirador, NO, 0.2);
    KVAparecer(_pildora, NO, 0.2);
}
- (void)colocarTirador {
    double p, t;
    [_vista recorrido:&p total:&t];
    [_tirador poner:t > 0 ? p / t : 0];
}
- (void)arrastrarTirador:(CGFloat)f fin:(BOOL)fin {
    if (!_vista.listo) return;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(esconder) object:nil];
    if (fin) {
        KVAparecer(_burbuja, NO, 0.15);
        [self performSelector:@selector(esconder) withObject:nil afterDelay:1.5];
        return;
    }
    double p, t;
    [_vista recorrido:&p total:&t];
    [_vista ponerRecorrido:f * t];
    _burbuja.texto.text = LF(@"pagina_n", [self nombrePagina:_vista.pagina]);
    KVAparecer(_burbuja, YES, 0.1);
}

/* ==================== Avisos de la página ==================== */

- (void)alCambiarTamano { dispatch_async(dispatch_get_main_queue(), ^{ [self aplicarModo]; }); }
- (void)alTocar {
    if (_editor.campo) [self acabarCampo];
    else if (_hoja) [self cerrarHojaY:nil];
    else [self barras:!_conBarras animar:YES];
}
- (void)alMover {
    if (!self.abierto || !_vista.listo) return;
    [self colocarTirador];
    [self pintarZoom];
    int p = _vista.pagina;
    if (p == _paginaMostrada) return;
    if (_tirador.arrastrando) [[UISelectionFeedbackGenerator new] selectionChanged];
    _paginaMostrada = p;
    if (_lateral && !_lateral.hidden) { /* al parar o ir despacio: moverlo en cada página quitaría fotogramas */
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(seguirLateral) object:nil];
        [self performSelector:@selector(seguirLateral) withObject:nil afterDelay:0.15];
    }
    [self pintarMarca];
    int total = _ap.doc.paginas;
    NSString *n = [self nombrePagina:p], *sola = [NSString stringWithFormat:@"%d", p + 1], *t = LF(@"pagina_corta", n, total);
    if (_etiquetas && ![n isEqualToString:sola]) t = [NSString stringWithFormat:@"%@ · %@", n, LF(@"pagina_corta", sola, total)];
    UIButtonConfiguration *c = _numero.configuration;
    c.title = t;
    _numero.configuration = c;
    _numero.accessibilityLabel = LF(@"pagina_de", p + 1, total);
    _numero.accessibilityHint = L(@"ir_a_pagina");
    _pildora.texto.text = t;
}
- (void)alEmpezarArrastre {
    if (!self.abierto || _presentando) return;
    if (_menuTexto) [_menuTexto dismissMenu];
    if (_ap.doc.paginas > 1) {
        double p, t;
        [_vista recorrido:&p total:&t];
        CGFloat pantalla = _vista.modo == KV_PAGINA ? 1 : self.view.bounds.size.height * self.traitCollection.displayScale;
        if (t > 3 * pantalla) KVAparecer(_tirador, YES, 0.12);
        if (!_conBarras && !_anotador.activo) KVAparecer(_pildora, YES, 0.12);
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(esconder) object:nil];
    [self performSelector:@selector(esconder) withObject:nil afterDelay:1.8];
    if (_conBarras && !self.ancha && _barraBuscar.hidden && !_editor.campo && !UIAccessibilityIsVoiceOverRunning()) [self barras:NO animar:YES];
    [self despertar];
}
- (void)alPulsarEnlace:(KVEnlace *)e {
    if (e.adjunto) [self pedirSitio:e.adjunto];
    else if (!e.uri.length) [_vista ir:e.destino];
    else [self enlaceFuera:e.uri];
}
- (void)enlaceFuera:(NSString *)u {
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"abrir_enlace") message:u preferredStyle:UIAlertControllerStyleAlert];
    __weak KVLector *yo = self;
    if (KVEnlaceSeguro(u)) {
        UIAlertAction *si = KVAccion(L(@"abrir_corto"), UIAlertActionStyleDefault, ^{
            NSURL *x = [NSURL URLWithString:[u stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]];
            if (!x) [yo avisar:L(@"sin_aplicacion")];
            else [UIApplication.sharedApplication openURL:x options:@{} completionHandler:^(BOOL bien) { if (!bien) [yo avisar:L(@"sin_aplicacion")]; }];
        });
        [a addAction:si];
        a.preferredAction = si;
    }
    [a addAction:KVAccion(L(@"copiar_enlace"), UIAlertActionStyleDefault, ^{ [yo copiar:u]; })];
    [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, nil)];
    [self ensenar:a];
}
- (void)alSaltarDesde:(int)p {
    _saltos++;
    _vueltas = 0;
    if (_presentando) return;
    UIButtonConfiguration *c = _volverA.configuration;
    c.title = LF(@"volver_a", [self nombrePagina:p]);
    _volverA.configuration = c;
    KVAparecer(_volverA, YES, 0.16);
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(quitarVolverA) object:nil];
    if (!UIAccessibilityIsVoiceOverRunning()) [self performSelector:@selector(quitarVolverA) withObject:nil afterDelay:_duraVolver];
}
- (void)quitarVolverA { KVAparecer(_volverA, NO, 0.2); }
- (void)volverSalto {
    if (!self.abierto) return;
    if (![_vista volverDelSalto]) _saltos = 0;
    else {
        _saltos = MAX(0, _saltos - 1);
        _vueltas++;
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(quitarVolverA) object:nil];
    [self quitarVolverA];
}
- (void)irAdelante {
    if (!self.abierto) return;
    if (![_vista adelante]) _vueltas = 0;
    else {
        _saltos++;
        _vueltas = MAX(0, _vueltas - 1);
    }
}
- (void)repintar {
    [_vista repintar];
    [_panel repintar];
    [_lateral.paginas repintar];
    if (_cambioDicho || !_ap.doc.cambiado) return;
    _cambioDicho = YES;
    __weak KVLector *yo = self;
    [self cuandoSePueda:^{ [yo avisarCambio]; }];
}
/* Otro programa ha cambiado el fichero: lo que falte sale en blanco hasta volver a abrirlo. */
- (void)avisarCambio {
    if (!self.abierto) return;
    BOOL pierde = _guardado.hay || _guardado.enMarcha; /* al volver a abrirlo */
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"cambiado_titulo") message:L(pierde ? @"cambiado_con_cambios" : @"cambiado_texto") preferredStyle:UIAlertControllerStyleAlert];
    __weak KVLector *yo = self;
    [a addAction:KVAccion(L(pierde ? @"cerrar" : @"cancelar"), UIAlertActionStyleCancel, nil)];
    if (!pierde) {
        UIAlertAction *si = KVAccion(L(@"reabrir"), UIAlertActionStyleDefault, ^{ [yo reabrir]; });
        [a addAction:si];
        a.preferredAction = si;
    }
    [self ensenar:a];
}
- (void)reabrir {
    if (!self.abierto || _guardado.hay || _guardado.enMarcha) return;
    [self guardarPosicion:YES];
    if (_alReabrir) _alReabrir(_ap.url);
}
- (void)alFaltar { [self avisar:L(@"falta_contenido")]; }
- (void)llegaTexto:(int)p {
    [_vista hayTexto:p];
    if (_mostrarPendiente && _hallazgos.actual.pagina == p) [self mostrarActual];
}
- (void)avisar:(NSString *)s { KVAviso(self.presentedViewController && !self.presentedViewController.isBeingDismissed ? self.presentedViewController.view : self.view, s); }

/* Lo que cierra Esc, el gesto de «atrás» del teclado y el de VoiceOver: lo último que se abrió. */
- (void)volver {
    if (_presentando) [self presentar];
    else if (_hoja) [self cerrarHojaY:nil];
    else if (_editor.campo) [self acabarCampo];
    else if (_anotador.activo) [_anotador acabar];
    else if (_vista.seleccion.hay) [_vista quitarSeleccion];
    else if (!_barraBuscar.hidden) [self cerrarBarraBusqueda];
    else if (_saltos > 0) [self volverSalto];
    else [self salir];
}
- (BOOL)accessibilityPerformEscape {
    [self volver];
    return YES;
}

/* ==================== Selección ==================== */

- (void)alSeleccionar:(BOOL)hay {
    if (!hay) {
        [_menuTexto dismissMenu];
        return;
    }
    if (_vista.manejando) {
        [_menuTexto dismissMenu];
        return;
    }
    CGRect r = _vista.cajaSeleccion;
    if (CGRectIsNull(r)) return;
    [_vista becomeFirstResponder];
    UIEditMenuConfiguration *c = [UIEditMenuConfiguration configurationWithIdentifier:nil sourcePoint:CGPointMake(CGRectGetMidX(r), CGRectGetMinY(r))];
    dispatch_async(dispatch_get_main_queue(), ^{ if (self->_vista.seleccion.hay) [self->_menuTexto presentEditMenuWithConfiguration:c]; });
}
- (void)alCambiarCajaSeleccion {
    if (_vista.manejando) [_menuTexto dismissMenu];
    else [_menuTexto updateVisibleMenuPositionAnimated:NO];
}
- (CGRect)editMenuInteraction:(UIEditMenuInteraction *)i targetRectForConfiguration:(UIEditMenuConfiguration *)c {
    (void)i;
    if ([(id)c.identifier isEqual:SECUNDARIO] || !_vista.seleccion.hay) return (CGRect){c.sourcePoint, {1, 1}};
    CGRect r = _vista.cajaSeleccion;
    return CGRectIsNull(r) ? CGRectMake(0, _vista.bounds.size.height / 2, _vista.bounds.size.width, 1) : r;
}
- (UIAction *)accion:(NSString *)s imagen:(UIImage *)im al:(dispatch_block_t)al {
    return [UIAction actionWithTitle:s image:im identifier:nil handler:^(UIAction *a) { (void)a; al(); }];
}
- (UIMenu *)editMenuInteraction:(UIEditMenuInteraction *)i menuForConfiguration:(UIEditMenuConfiguration *)c suggestedActions:(NSArray<UIMenuElement *> *)v {
    (void)i;
    (void)v;
    if ([(id)c.identifier isEqual:SECUNDARIO]) return [self menuSecundario];
    if (!_vista.seleccion.hay) { /* el sistema atiende por su cuenta al otro botón del ratón, antes o después que nosotros */
        if (![self hayMenuSecundario]) return [UIMenu menuWithChildren:@[]];
        _secundario = [_vista senalar:c.sourcePoint];
        if (!_vista.seleccion.hay) return [self menuSecundario];
    }
    __weak KVLector *yo = self;
    KVPagina *p = _vista;
    KVAnotador *an = _anotador;
    NSMutableArray *r = [NSMutableArray new];
    [r addObject:[self accion:L(@"copiar") imagen:nil al:^{
        [yo copiar:p.textoSeleccionado];
        [p quitarSeleccion];
    }]];
    if (_ap.doc.guardable) {
        for (int k = 0; k < 4; k++) {
            int color = KV_CLAROS[k];
            [r addObject:[self accion:LF(@"resaltar_en", KVNombreColor(color)) imagen:KVCirculo(color, 22, NO) al:^{ [an marcar:KV_NOTA_RESALTADO color:color]; }]];
        }
        [r addObject:[self accion:L(@"subrayar") imagen:nil al:^{ [an marcar:KV_NOTA_SUBRAYADO color:KV_SUBRAYAR]; }]];
        [r addObject:[self accion:L(@"tachar") imagen:nil al:^{ [an marcar:KV_NOTA_TACHADO color:KV_TACHAR]; }]];
        [r addObject:[self accion:L(@"comentar") imagen:nil al:^{ [an comentar]; }]];
    }
    [r addObject:[self accion:L(@"buscar_seleccion") imagen:nil al:^{
        NSString *s = p.textoSeleccionado;
        [p quitarSeleccion];
        [yo abrirBusqueda:[s stringByReplacingOccurrencesOfString:@"\n" withString:@" "]];
    }]];
    [r addObject:[self accion:L(@"consultar") imagen:nil al:^{
        NSString *s = p.textoSeleccionado;
        [yo ensenar:[[UIReferenceLibraryViewController alloc] initWithTerm:s.length > 200 ? [s substringToIndex:200] : s]];
    }]];
    [r addObject:[self accion:L(@"compartir") imagen:nil al:^{ [yo compartir:@[p.textoSeleccionado] junto:p.cajaSeleccion en:p despues:nil]; }]];
    [r addObject:[self accion:L(@"seleccionar_todo") imagen:nil al:^{ [p seleccionarPagina]; }]];
    return [UIMenu menuWithChildren:r];
}
- (BOOL)hayMenuSecundario { return self.abierto && !_hoja && !_anotador.activo && !_presentando; }
/* Con el otro botón del ratón donde no hay texto: lo del enlace, o lo de la página. */
- (void)alSecundario:(CGPoint)p enlace:(KVEnlace *)e {
    if (![self hayMenuSecundario]) return;
    _secundario = e;
    [_menuTexto presentEditMenuWithConfiguration:[UIEditMenuConfiguration configurationWithIdentifier:SECUNDARIO sourcePoint:p]];
}
- (UIMenu *)menuSecundario {
    __weak KVLector *yo = self;
    KVPagina *p = _vista;
    KVEnlace *e = _secundario;
    NSMutableArray *r = [NSMutableArray new];
    if (e) {
        [r addObject:[self accion:L(@"abrir_corto") imagen:nil al:^{ [yo alPulsarEnlace:e]; }]];
        if (e.uri.length) [r addObject:[self accion:L(@"copiar_enlace") imagen:nil al:^{ [yo copiar:e.uri]; }]];
        return [UIMenu menuWithChildren:r];
    }
    [r addObject:[self accion:L(@"seleccionar_todo") imagen:nil al:^{ [p seleccionarPagina]; }]];
    if (_saltos > 0) [r addObject:[self accion:L(@"atras") imagen:nil al:^{ [yo volverSalto]; }]];
    if (_vueltas > 0) [r addObject:[self accion:L(@"adelante") imagen:nil al:^{ [yo irAdelante]; }]];
    [r addObject:[self accion:L(@"t_marcador") imagen:nil al:^{ [yo alternarMarca]; }]];
    if (_ap.doc.guardable) [r addObject:[self accion:L(@"anadir_nota") imagen:nil al:^{ [yo teclaComentar]; }]];
    return [UIMenu menuWithChildren:r];
}
- (void)copiar:(NSString *)s {
    if (!s.length) return;
#ifdef KV_GUION /* en el Mac, el general es el de quien lo esté usando */
    [UIPasteboard pasteboardWithName:@"com.kriptastudios.kriptaview.guion" create:YES].string = s;
#else
    UIPasteboard.generalPasteboard.string = s;
#endif
    [self avisar:L(@"copiado")];
}

/* ==================== Búsqueda ==================== */

- (NSArray<UIMenuElement *> *)opcionesBusqueda {
    NSArray *t = @[@"mayusculas", @"acentos", @"palabra"];
    static const unsigned O[] = {KV_BUSCAR_MAYUSCULAS, KV_BUSCAR_ACENTOS, KV_BUSCAR_PALABRA};
    NSMutableArray *r = [NSMutableArray new];
    __weak KVLector *yo = self;
    for (NSUInteger i = 0; i < 3; i++) {
        unsigned o = O[i];
        UIAction *a = [self accion:L(t[i]) imagen:nil al:^{ [yo opcionBusqueda:o]; }];
        a.state = _opciones & o ? UIMenuElementStateOn : UIMenuElementStateOff;
        [r addObject:a];
    }
    return r;
}
- (void)opcionBusqueda:(unsigned)o {
    _opciones ^= o;
    [self empezarBusqueda];
}
- (void)abrirBusqueda:(NSString *)s {
    if (!self.abierto || _hoja) return;
    [self acabarCampo];
    [_barraBuscar.layer removeAllAnimations];
    _barraBuscar.alpha = 1;
    _barraBuscar.hidden = NO;
    _barraBuscar.tag = 0;
    [self barras:YES animar:YES];
    if (s) {
        _campo.text = s;
        [self empezarBusqueda];
        return;
    }
    [_campo becomeFirstResponder];
    [_campo selectAll:nil];
    if (_campo.text.length) [self empezarBusqueda];
}
- (void)cerrarBarraBusqueda {
    [_campo resignFirstResponder];
    [self cerrarBusqueda];
    _barraBuscar.hidden = YES;
    if (_conBarras) KVAparecer(_barraSup, YES, 0.12);
    [_vista becomeFirstResponder];
}
- (void)escribeBusqueda {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(empezarBusqueda) object:nil];
    [self performSelector:@selector(empezarBusqueda) withObject:nil afterDelay:0.2];
}
- (BOOL)textFieldShouldReturn:(UITextField *)t {
    [self irHallazgo:1];
    [t resignFirstResponder];
    [_vista becomeFirstResponder];
    return NO;
}
- (void)empezarBusqueda {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(empezarBusqueda) object:nil];
    [self cerrarBusqueda];
    NSString *q = _campo.text;
    if (!self.abierto || ![q stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length) return;
    [_hallazgos buscar:q opciones:_opciones en:_ap.doc desde:_vista.pagina];
    if (!_hallazgos.buscando) return;
    _vista.hallazgos = _hallazgos;
    _cuenta.text = LF(@"cuenta_buscando", 0);
}
- (void)cerrarBusqueda {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(empezarBusqueda) object:nil];
    _mostrarPendiente = NO;
    [_hallazgos acabar];
    _vista.hallazgos = nil;
    [_vista repintar];
    _cuenta.text = @"";
}
- (void)leerHallazgos {
    if (!_hallazgos.buscando) return;
    if ([_hallazgos leer]) [self mostrarActual];
    BOOL fin = _hallazgos.fin;
    [self escribirCuenta];
    if (fin) UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, _cuenta.accessibilityLabel ?: _cuenta.text);
    [_vista repintar];
}
- (void)escribirCuenta {
    KVHallazgos *h = _hallazgos;
    if (!h.total) _cuenta.text = h.fin ? L(h.incompleta ? @"busqueda_incompleta" : @"sin_resultados") : LF(@"cuenta_buscando", 0);
    else if (h.numero >= 0) _cuenta.text = [LF(@"cuenta", h.numero + 1, h.total) stringByAppendingString:!h.fin ? @"…" : h.incompleta ? @"+" : @""];
    else _cuenta.text = LN(@"n_resultados", h.total);
    _cuenta.accessibilityLabel = h.total && h.fin && h.incompleta ? [NSString stringWithFormat:@"%@. %@", _cuenta.text, L(@"busqueda_incompleta")] : nil;
}
- (void)irHallazgo:(int)paso {
    if (!self.abierto) return;
    /* sin nada y sin haber podido mirar todo: puede que ahora sí haya memoria */
    if (!_hallazgos.buscando || (_hallazgos.fin && !_hallazgos.total && _hallazgos.incompleta)) {
        [self empezarBusqueda];
        return;
    }
    /* si aún falta por mirar alguna página de en medio, se irá al saberlo (leerHallazgos) */
    if ([_hallazgos mover:paso desde:_vista.pagina]) [self mostrarActual];
    [self escribirCuenta];
    [_vista repintar];
}
/* Lleva a la vista el resultado actual; si su página aún no tiene el texto, va a ella y acaba al llegar. */
- (void)mostrarActual {
    kv_hallazgo h = _hallazgos.actual;
    if (h.pagina < 0) return;
    const kv_texto *t = [_textos texto:h.pagina];
    if (!t) {
        _mostrarPendiente = YES;
        [_textos pedir:h.pagina];
        if (_vista.pagina != h.pagina) [_vista irPagina:h.pagina];
        return;
    }
    _mostrarPendiente = NO;
    kv_cuad q[64];
    int n = MIN(64, kv_texto_cajas(t, h.desde, h.hasta, q, 64));
    kv_rect c = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (int i = 0; i < n * 4; i++) {
        float x = q[i / 4].x[i % 4], y = q[i / 4].y[i % 4];
        c = (kv_rect){MIN(c.x0, x), MIN(c.y0, y), MAX(c.x1, x), MAX(c.y1, y)};
    }
    if (n) [_vista mostrar:h.pagina caja:c];
}

/* ==================== Paneles ==================== */

- (void)ensenar:(UIViewController *)c {
    __weak KVLector *yo = self;
    if (_hoja) {
        [self cerrarHojaY:^{ [yo ensenar:c]; }];
        return;
    }
    UIPopoverPresentationController *p = c.popoverPresentationController;
    if (p && !p.sourceView) {
        p.sourceView = _mas;
        p.sourceRect = _mas.bounds;
    }
    [self presentViewController:c animated:YES completion:nil];
}
- (void)despejarY:(dispatch_block_t)seguir {
    __weak KVLector *yo = self;
    if (_hoja) {
        [self cerrarHojaY:^{ [yo despejarY:seguir]; }];
        return;
    }
    UIViewController *c = self.presentedViewController;
    if (!c) {
        seguir();
        return;
    }
    if (c.isBeingDismissed || c.isBeingPresented) { /* a mitad de una animación no se puede ni quitar ni poner otra */
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo despejarY:seguir]; });
        return;
    }
    if ([c conformsToProtocol:@protocol(KVAcabable)]) {
        [(id<KVAcabable>)c acabarYa];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo despejarY:seguir]; });
        return;
    }
    KVSelectorFichero *s = [KVSelectorFichero de:c];
    BOOL eraEsa = c == _pregunta;
    if (!_guardado.enMarcha) _trasGuardar = nil; /* se quita una pregunta sin contestar: lo que esperase a la respuesta ya no vale */
    [self dismissViewControllerAnimated:YES completion:^{
        [s dar:nil];
        [yo despejarY:seguir];
        if (eraEsa) [yo otraPregunta]; /* queda por contestar */
    }];
}
- (void)cerrarHojaY:(dispatch_block_t)despues {
    KVHoja *h = _hoja;
    if (!h) {
        if (despues) despues();
        return;
    }
    _hoja = nil;
    [h dismissViewControllerAnimated:YES completion:despues];
}
- (void)hoja:(UIView *)v nombre:(NSString *)n alta:(BOOL)alta de:(UIView *)o caja:(CGRect)c detras:(BOOL)detras {
    __weak KVLector *yo = self;
    if (_hoja) { /* hasta que no se va una no puede salir otra */
        [self cerrarHojaY:^{ [yo hoja:v nombre:n alta:alta de:o caja:c detras:detras]; }];
        return;
    }
    UIViewController *otro = self.presentedViewController;
    if (otro) { /* una que se está yendo, y se la espera, o un aviso */
        if (otro.isBeingDismissed) [otro.transitionCoordinator animateAlongsideTransition:nil completion:^(id<UIViewControllerTransitionCoordinatorContext> x) { [yo hoja:v nombre:n alta:alta de:o caja:c detras:detras]; }];
        return;
    }
    KVHoja *h = [[KVHoja alloc] initCon:v nombre:n alta:alta];
    __weak KVHoja *esta = h;
    h.alCerrar = ^{ [yo cerrada:esta]; };
    [_vista quitarSeleccion];
    [h salirDe:o caja:c detras:detras];
    _hoja = h;
    [self presentViewController:h animated:YES completion:nil];
}
- (void)cerrada:(KVHoja *)h {
    if (_hoja == h) _hoja = nil;
    if (_panel && [_panel isDescendantOfView:h.view]) {
        KVAjustes.pestana = _panel.pestana;
        _panel = nil;
    }
    [_vista becomeFirstResponder];
}
- (void)abrirHoja:(NSString *)n contenido:(UIView *)v junto:(CGRect)c { [self hoja:v nombre:n alta:NO de:_vista caja:c detras:NO]; }

- (void)abrirPanel:(UIView *)de {
    if (!self.abierto || _guardado.enMarcha) return;
    if (self.ancha) {
        [self teclaLateral];
        return;
    }
    [self acabarCampo];
    KVPanelPaginas *p = [self panelEn:KVAjustes.pestana];
    [self hoja:p nombre:L(@"paginas_indice") alta:YES de:de caja:de.bounds detras:NO];
    _panel = p;
}
- (KVPanelPaginas *)panelEn:(NSInteger)pestana {
    __weak KVLector *yo = self;
    KVPanelPaginas *p = [[KVPanelPaginas alloc] initCon:_ap.doc actual:_vista.pagina etiquetas:_etiquetas indice:_indice marcas:_ap.entrada.marcas pestana:pestana
                                                 alLeer:^(NSArray<KVEntrada *> *v) { [yo indice:v]; }];
    p.alPagina = ^(int k) { [yo saltarA:k]; };
    p.alEntrada = ^(KVEntrada *e) { [yo irEntrada:e]; };
    p.alQuitarMarca = ^(int k) { [yo marcar:k hasta:k + 1]; };
    return p;
}

/* ---------- panel lateral ---------- */

/* Un iPad con la ventana ancha; a media pantalla se queda como en un iPhone. */
- (BOOL)ancha {
    return UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone && self.traitCollection.horizontalSizeClass == UIUserInterfaceSizeClassRegular && self.view.bounds.size.width >= 700;
}
/* Lo pone o lo quita según toque y devuelve lo que le quita a la página. */
- (CGFloat)colocarLateral {
    UIView *r = self.view;
    CGSize t = r.bounds.size;
    CGFloat w = 0, x = r.safeAreaInsets.left;
    if (_lateralAbierto && self.ancha && self.abierto && !_presentando) {
        w = floor(MIN(KVAjustes.anchoLateral, t.width * 0.45));
        BOOL sale = !_lateral || _lateral.hidden;
        if (!_lateral) {
            __weak KVLector *yo = self;
            _lateral = [KVLateral new];
            _lateral.alPestana = ^(NSInteger i) { KVAjustes.pestanaLateral = i; };
            _lateral.contenido = ^UIView *(NSInteger i) { return [yo contenidoLateral:i]; };
            _lateral.alAncho = ^(CGFloat a, BOOL fin) { [yo anchoLateral:a]; };
            [r insertSubview:_lateral aboveSubview:_vista];
        }
        _lateral.hidden = NO;
        _lateral.frame = CGRectMake(0, 0, x + w, t.height);
        [_lateral arriba:_margenSup + (_conBarras || !_barraBuscar.hidden ? 56 : 0) + 8 izquierda:x];
        if (sale) [self rehacerLateral];
    } else if (_lateral && !_lateral.hidden) {
        _lateral.hidden = YES;
        [_lateral poner:nil capas:NO adjuntos:NO];
    }
    if (_zonaDe.constant != w) _zonaDe.constant = w;
    return w;
}
- (void)rehacerLateral {
    if (!_lateral || _lateral.hidden || !self.abierto) return;
    NSInteger i = KVAjustes.pestanaLateral;
    [_lateral poner:[self panelEn:MIN(i, 2)] capas:_conCapas adjuntos:_adjuntos.count > 0];
    [_lateral ensenar:i];
}
- (void)seguirLateral { if (_vista.listo) [_lateral.paginas actual:_vista.pagina]; }
- (UIView *)contenidoLateral:(NSInteger)i {
    __weak KVLector *yo = self;
    if (!self.abierto) return nil;
    return i == 3 ? KVPanelCapas(_ap.doc, ^{ [yo alCambiarCapas]; }) : KVPanelAdjuntos(_adjuntos, ^(KVAdjunto *a) { [yo pedirSitio:a]; });
}
- (void)anchoLateral:(CGFloat)w {
    KVAjustes.anchoLateral = MAX(200, MIN(w, MIN(480, self.view.bounds.size.width * 0.45)));
    [self.view setNeedsLayout];
}
- (void)lateral:(BOOL)si {
    _lateralAbierto = KVAjustes.lateral = si;
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
    UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, si ? _lateral : _vista);
}
- (void)teclaLateral {
    if (!self.ancha) [self abrirPanel:_barraInf];
    else [self lateral:!_lateralAbierto];
}
- (void)verPestana:(UICommand *)c { [self pestana:[c.propertyList integerValue]]; }
- (void)pestana:(NSInteger)i {
    if (self.ancha) {
        KVAjustes.pestanaLateral = i;
        if (_lateralAbierto) [_lateral ensenar:i];
        else [self lateral:YES];
        return;
    }
    if (i == 3) [self abrirCapas];
    else if (i == 4) [self abrirAdjuntos];
    else {
        KVAjustes.pestana = i;
        [self abrirPanel:_barraInf];
    }
}

/* ---------- zoom ---------- */

- (UIButton *)simbolo:(NSString *)s texto:(NSString *)t al:(SEL)al {
    __weak KVLector *yo = self;
    UIButton *b = KVBotonIcono(@"ic_mas", L(t), ^(UIButton *x) { [UIApplication.sharedApplication sendAction:al to:yo from:x forEvent:nil]; });
    UIButtonConfiguration *c = b.configuration;
    c.image = b.largeContentImage = [UIImage systemImageNamed:s withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:16 weight:UIImageSymbolWeightMedium]];
    b.configuration = c;
    return b;
}
- (void)pintarZoom {
    if (((UIView *)_mandosZoom.firstObject).hidden) return;
    NSString *t = [NSString stringWithFormat:@"%.0f %%", _vista.zoom * 100];
    if ([_zoom.configuration.title isEqualToString:t]) return;
    UIButtonConfiguration *c = _zoom.configuration;
    c.title = t;
    _zoom.configuration = c;
    _zoom.accessibilityLabel = [NSString stringWithFormat:@"%@, %@", L(@"zoom"), t];
}
- (NSArray<UIMenuElement *> *)medidasZoom {
    KVPagina *p = _vista;
    NSMutableArray *a = [NSMutableArray new], *b = [NSMutableArray new];
    for (NSNumber *k in @[@(KV_AJUSTE_ANCHO), @(KV_AJUSTE_PAGINA)]) {
        kv_ajuste q = (kv_ajuste)k.intValue;
        UIAction *x = [self accion:L(q == KV_AJUSTE_ANCHO ? @"t_ajustar" : @"ajustar_pagina") imagen:nil al:^{ [p ajustarA:q]; }];
        x.state = p.ajuste == q ? UIMenuElementStateOn : UIMenuElementStateOff;
        [a addObject:x];
    }
    for (NSNumber *z in @[@50, @75, @100, @125, @150, @200, @300, @400]) [b addObject:[self accion:[NSString stringWithFormat:@"%@ %%", z] imagen:nil al:^{ [p zoomA:z.doubleValue / 100]; }]];
    return @[[UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:a], [UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:b]];
}

/* ---------- presentación ---------- */

- (void)presentar {
    if (!self.abierto || !_vista.listo) return;
    __weak KVLector *yo = self;
    if (!_presentando && (_hoja || self.presentedViewController)) {
        [self despejarY:^{ [yo presentar]; }];
        return;
    }
    [self acabarCampo];
    [_vista quitarSeleccion];
    if (!_presentando) {
        if (_anotador.activo) [_anotador acabar];
        if (!_barraBuscar.hidden) [self cerrarBarraBusqueda];
        [self quitarVolverA];
        _zoomAntes = _vista.zoomRelativo;
        _paginaAntes = [_vista altura:&_yAntes];
        [self barras:NO animar:NO];
    }
    _presentando = _vista.presentacion = !_presentando;
    self.view.backgroundColor = _presentando ? UIColor.blackColor : KVPintura(KVMesa);
    int p = _vista.pagina;
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
    [_vista layoutIfNeeded];
    if (_presentando) {
        KVAparecer(_pildora, NO, 0);
        KVAparecer(_tirador, NO, 0);
        [_vista modo:KV_PAGINA columnas:1 portada:NO];
        [_vista restaurar:p y:0 zoom:0];
        [self despertar];
        [self avisar:L(@"presentacion_ayuda")];
        return;
    }
    KVAviso(self.view, nil);
    [self aplicarModo];
    [_vista restaurar:p y:p == _paginaAntes ? _yAntes : 0 zoom:_zoomAntes];
    [self barras:YES animar:YES];
}
- (void)alDejarPresentacion { if (_presentando) [self presentar]; }
- (void)indice:(NSArray<KVEntrada *> *)v { _indice = v; }
- (void)irEntrada:(KVEntrada *)e {
    KVPagina *p = _vista;
    __weak KVLector *yo = self;
    [self cerrarHojaY:^{ if (e.uri.length) [yo enlaceFuera:e.uri]; }];
    if (!e.uri.length && e.destino.pagina >= 0) [p ir:e.destino];
}
- (void)saltarA:(int)p {
    [self cerrarHojaY:nil];
    if (p != _vista.pagina) [_vista ir:(kv_destino){p, NAN, NAN, 0}];
}

/* ---------- marcadores ---------- */

- (void)alternarMarca {
    if (!self.abierto || !_vista.listo) return;
    int p = _vista.pagina, z = _vista.finDeFila;
    [self marcar:p hasta:z];
    NSString *s = LF([_ap.entrada.marcas hayDe:p a:z] ? @"marcada" : @"desmarcada", [self nombrePagina:p]);
    if (_conBarras) UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, s);
    else [self avisar:s];
}
/* Se guarda en el momento: el sistema puede cerrar la aplicación sin avisar. */
- (void)marcar:(int)a hasta:(int)b {
    [_ap.entrada.marcas alternarDe:a a:b];
    [self guardarPosicion:YES];
    [self pintarMarca];
}
- (void)marcasDeOtra:(NSNotification *)n { if (_ap.entrada && n.object == _ap.entrada.marcas) [self pintarMarca]; }
- (void)pintarMarca {
    if (!self.abierto || !_vista.listo) return;
    BOOL si = [_ap.entrada.marcas hayDe:_vista.pagina a:_vista.finDeFila];
    if (si == _marcada) return;
    _marcada = si;
    UIButtonConfiguration *c = _marca.configuration;
    c.image = KVIconoDe(si ? @"ic_marcado" : @"ic_marcador");
    c.baseForegroundColor = KVPintura(si ? KVAcento : KVTexto);
    _marca.configuration = c;
    _marca.accessibilityLabel = _marca.toolTip = L(si ? @"desmarcar" : @"marcar");
}

/* ---------- ajustes ---------- */

- (void)abrirAjustes:(UIView *)de {
    if (!self.abierto) return;
    [self acabarCampo];
    __weak KVLector *yo = self;
    KVPagina *p = _vista;
    UIView *v = KVPanelAjustes(^(int t) { p.tema = t; }, ^{ [yo aplicarModo]; }, ^{ p.giro += 90; });
    [self hoja:v nombre:L(@"vista") alta:NO de:de caja:de.bounds detras:YES];
}
/* Con la doble página si el teléfono está apaisado y así se ha pedido. Media pantalla también puede ser más ancha que
 * alta, pero ahí dos páginas no se leerían. */
- (void)aplicarModo {
    if (!self.abierto || !_vista.listo || _presentando) return;
    NSInteger m = KVAjustes.modo;
    CGSize t = _vista.bounds.size;
    BOOL apaisado = t.width > t.height * 1.2 && t.width >= 560;
    BOOL doble = m == 2 || (apaisado && KVAjustes.dobleGirar && _ap.doc.paginas > 1);
    [_vista modo:m == 1 ? KV_PAGINA : KV_CONTINUO columnas:doble ? 2 : 1 portada:KVAjustes.portada];
    [self pintarMarca];
}

/* ---------- más opciones ---------- */

- (NSArray<UIMenuElement *> *)opciones {
    NSMutableArray *a = [NSMutableArray new], *b = [NSMutableArray new], *c = [NSMutableArray new];
    __weak KVLector *yo = self;
    KVAnotador *an = _anotador;
    KVPagina *p = _vista;
    BOOL iconos = self.ancha; /* los lleva el menú de macOS, no el de Android */
    UIImage *(^de)(NSString *) = ^UIImage *(NSString *n) { return iconos ? [UIImage systemImageNamed:n] : nil; };
    if (self.abierto) {
        if (_ap.doc.guardable) {
            [a addObject:[self accion:L(@"dibujar") imagen:de(@"pencil.tip") al:^{ [an dibujar]; }]];
            [a addObject:[self accion:L(@"anadir_nota") imagen:de(@"note.text") al:^{
                [p quitarSeleccion];
                [an comentar];
            }]];
        }
        [b addObject:[self accion:L(@"compartir") imagen:de(@"square.and.arrow.up") al:^{ [yo compartirDocumento]; }]];
        [b addObject:[self accion:L(@"imprimir") imagen:de(@"printer") al:^{ [yo imprimir]; }]];
        if (_conCapas) [b addObject:[self accion:L(@"capas") imagen:de(@"square.3.layers.3d") al:^{ [yo pestana:3]; }]];
        if (_adjuntos.count) [b addObject:[self accion:L(@"adjuntos") imagen:de(@"paperclip") al:^{ [yo pestana:4]; }]];
        if (_firmado) [b addObject:[self accion:L(@"firmas") imagen:de(@"checkmark.seal") al:^{ [yo abrirFirmas]; }]];
        [b addObject:[self accion:L(@"propiedades") imagen:de(@"info.circle") al:^{ [yo propiedades]; }]];
        [c addObject:[self accion:L(@"pantalla_completa") imagen:de(@"arrow.up.left.and.arrow.down.right") al:^{ [yo barras:NO animar:YES]; }]];
        if (self.ancha) [c addObject:[self accion:L(@"presentacion") imagen:de(@"play.rectangle") al:^{ [yo presentar]; }]];
        if (_guardado.hay && _ap.escribible) [c addObject:[self accion:L(@"guardar_copia") imagen:de(@"square.and.arrow.down") al:^{ [yo guardarCopia]; }]];
    }
    [c addObject:[self accion:L(@"abrir_otro") imagen:de(@"folder.badge.plus") al:^{ [yo elegirOtro]; }]];
    NSMutableArray *r = [NSMutableArray new];
    for (NSArray *g in @[a, b, c]) if (g.count) [r addObject:[UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:g]];
    return r;
}
- (void)compartir:(NSArray *)v junto:(CGRect)r en:(UIView *)o despues:(dispatch_block_t)b {
    UIActivityViewController *c = [[UIActivityViewController alloc] initWithActivityItems:v applicationActivities:nil];
    c.popoverPresentationController.sourceView = o;
    c.popoverPresentationController.sourceRect = CGRectIsNull(r) ? o.bounds : r;
    c.completionWithItemsHandler = ^(UIActivityType t, BOOL si, NSArray *d, NSError *e) {
        (void)t;
        (void)si;
        (void)d;
        (void)e;
        if (b) b();
    };
    [self ensenar:c];
}
- (void)compartirDocumento {
    __weak KVLector *yo = self;
    [self conCambios:L(@"sin_cambios") seguir:^{ [yo compartirYa]; }];
}
- (void)compartirYa {
    if (!self.abierto) return;
    __weak KVLector *yo = self;
    KVCopiaPara(_ap.doc, _ap.nombre, ^(NSURL *u) {
        KVLector *y = yo;
        if (!u) [y avisar:L(@"no_compartir")];
        else if (y) [y compartir:@[u] junto:y->_mas.bounds en:y->_mas despues:^{ KVTirar(u); }];
        else KVTirar(u);
    });
}
- (void)imprimir {
    __weak KVLector *yo = self;
    [self conCambios:L(@"sin_cambios") seguir:^{ [yo imprimirYa]; }];
}
- (void)imprimirYa {
    if (!self.abierto) return;
    __weak KVLector *yo = self;
    KVImprimir(_ap.doc, _ap.nombre, _mas, _mas.bounds, ^{ [yo avisar:L(@"no_imprimir")]; });
}
- (void)propiedades {
    if (!self.abierto) return;
    KVApertura *ap = _ap;
    KVDoc *d = ap.doc;
    int p = _vista.pagina;
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        NSArray *claves = @[@"Title", @"Author", @"Subject", @"Keywords", @"Creator", @"Producer", @"CreationDate", @"ModDate", @"Version"];
        NSArray *n = @[@"p_titulo", @"p_autor", @"p_asunto", @"p_claves", @"p_creador", @"p_productor", @"p_creado", @"p_modificado", @"p_version"];
        float w, h;
        kv_doc_tam(d.d, p, &w, &h);
        NSString *(^mm)(float) = ^(float x) { return [NSString stringWithFormat:@"%ld", lroundf(x * 25.4f / 72)]; };
        NSMutableArray *v = [@[@[L(@"p_fichero"), ap.nombre]] mutableCopy];
        if (ap.tamano > 0) [v addObject:@[L(@"p_tamano"), KVTamano(ap.tamano)]];
        [v addObject:@[L(@"p_paginas"), [NSString stringWithFormat:@"%d", d.paginas]]];
        [v addObject:@[L(@"p_medidas"), LF(@"medidas", mm(w), mm(h))]];
        for (NSUInteger i = 0; i < claves.count; i++) {
            NSString *s = [d meta:claves[i]];
            if (!s) continue;
            NSDate *f = (i == 6 || i == 7) && s.length >= 10 ? KVFecha(s) : nil; /* «2024» se deja como está */
            if (f) s = [NSDateFormatter localizedStringFromDate:f dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterShortStyle];
            [v addObject:@[L(n[i]), s]];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            KVLector *y = yo;
            if (y.abierto) [y hoja:KVPanelPropiedades(v) nombre:L(@"propiedades") alta:NO de:y->_mas caja:y->_mas.bounds detras:NO];
        });
    });
}
/* Puede tardar: hay que leer el fichero entero por cada una. */
- (void)abrirFirmas {
    if (!self.abierto || _guardado.enMarcha) return;
    KVDoc *d = _ap.doc;
    __weak KVLector *yo = self;
    [self performSelector:@selector(mirandoFirmas) withObject:nil afterDelay:0.4];
    dispatch_async(KVFondo(), ^{
        NSArray<KVFirma *> *v = [KVFirma leer:d.d];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo firmas:v de:d]; });
    });
}
- (void)mirandoFirmas { [self avisar:L(@"firmas_mirando")]; }
- (void)firmas:(NSArray<KVFirma *> *)v de:(KVDoc *)d {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(mirandoFirmas) object:nil];
    if (!self.abierto || d != _ap.doc) return;
    if (!v.count) {
        [self avisar:L(@"firmas_no")];
        return;
    }
    __weak KVLector *yo = self;
    [self hoja:KVPanelFirmas(v, ^(int p) { [yo saltarA:p]; }) nombre:L(@"firmas") alta:NO de:_mas caja:_mas.bounds detras:NO];
}
- (void)pedirPagina {
    if (!self.abierto) return;
    int total = _ap.doc.paginas;
    [self pedirPaginaCon:[self nombrePagina:_vista.pagina] aviso:LN(@"n_paginas", total)];
}
- (void)pedirPaginaCon:(NSString *)puesto aviso:(NSString *)m {
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"ir_a_pagina") message:m preferredStyle:UIAlertControllerStyleAlert];
    BOOL letras = _etiquetas != nil; /* iv, A-3 */
    [a addTextFieldWithConfigurationHandler:^(UITextField *t) {
        t.text = puesto;
        t.keyboardType = letras ? UIKeyboardTypeNumbersAndPunctuation : UIKeyboardTypeNumberPad;
        t.autocorrectionType = UITextAutocorrectionTypeNo;
        t.autocapitalizationType = UITextAutocapitalizationTypeNone;
        t.returnKeyType = UIReturnKeyGo;
        dispatch_async(dispatch_get_main_queue(), ^{ [t selectAll:nil]; });
    }];
    __weak KVLector *yo = self;
    __weak UIAlertController *el = a;
    UIAlertAction *si = KVAccion(L(@"ir"), UIAlertActionStyleDefault, ^{ [yo irA:el.textFields.firstObject.text]; });
    [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, nil)];
    [a addAction:si];
    a.preferredAction = si;
    [self ensenar:a];
}
- (void)irA:(NSString *)s {
    if (!self.abierto) return;
    int p = KVPaginaPedida(s, _ap.doc.paginas, _etiquetas);
    if (p >= 0) [self saltarA:p];
    else [self pedirPaginaCon:s aviso:L(@"pagina_no_vale")];
}

/* ==================== Capas y adjuntos ==================== */

- (void)abrirCapas {
    if (!self.abierto || _guardado.enMarcha) return; /* las del documento que releva a este ya están puestas */
    [self acabarCampo];
    __weak KVLector *yo = self;
    [self hoja:KVPanelCapas(_ap.doc, ^{ [yo alCambiarCapas]; }) nombre:L(@"capas") alta:NO de:_mas caja:_mas.bounds detras:YES];
}
/* Con otras capas cambian también el texto, los enlaces y los campos: se vuelve a pedir todo. */
- (void)alCambiarCapas {
    if (!self.abierto) return;
    [_vista quitarSeleccion];
    [_textos vaciar];
    if (_hallazgos.buscando) [self empezarBusqueda];
    [_vista repintar];
}
- (void)abrirAdjuntos {
    if (!self.abierto) return;
    [self acabarCampo];
    __weak KVLector *yo = self;
    [self hoja:KVPanelAdjuntos(_adjuntos, ^(KVAdjunto *a) { [yo cerrarHojaY:^{ [yo pedirSitio:a]; }]; }) nombre:L(@"adjuntos") alta:NO de:_mas caja:_mas.bounds detras:NO];
}
/* Un adjunto solo se guarda, y donde diga el usuario. */
- (void)pedirSitio:(KVAdjunto *)a {
    KVDoc *d = _ap.doc;
    if (!d) return;
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        NSURL *c = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[@"adjunto-" stringByAppendingString:NSUUID.UUID.UUIDString]];
        [NSFileManager.defaultManager createDirectoryAtURL:c withIntermediateDirectories:YES attributes:nil error:NULL];
        NSURL *u = [c URLByAppendingPathComponent:a.nombre];
        int fd = open(u.fileSystemRepresentation, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        int64_t n = 0;
        kv_err e = fd < 0 ? KV_E_FICHERO : kv_doc_adjunto_guardar(d.d, a.num, fd, KV_TOPE_ADJUNTO, &n);
        if (fd >= 0 && close(fd) != 0 && !e) e = KV_E_FICHERO;
        if (e) KVTirar(u);
        NSString *mal = !e ? nil : n >= KV_TOPE_ADJUNTO ? @"adjunto_enorme" : e == KV_E_CAMBIADO ? @"cambiado_texto" : e == KV_E_FORMATO ? @"adjunto_mal" : @"adjunto_no";
        dispatch_async(dispatch_get_main_queue(), ^{
            KVLector *y = yo;
            if (mal || !y) {
                if (!mal) KVTirar(u);
                [y avisar:L(mal ?: @"adjunto_no")];
                return;
            }
            llevar(u, y, ^(NSURL *z) {
                if (z) [yo avisar:L(@"adjunto_guardado")];
                KVTirar(u);
            });
        });
    });
}

/* ==================== Anotaciones ==================== */

- (void)alPulsarNota:(KVFicha *)f {
    if (!self.abierto || _hoja) return;
    [self acabarCampo];
    [_anotador ver:f];
}
- (void)alPonerNota:(int)p punto:(kv_punto)x { [_anotador ponerNota:p punto:x]; }
- (void)alUsarLapiz { [_anotador alUsarLapiz]; }
- (void)alCambiarNotas {
    [_anotador refrescar];
    [_vista accesibleReiniciar]; /* que VoiceOver las lea ya */
    if (self.abierto) [self alCambiarFormulario];
}
- (void)alEscribirNota { [self apuntarSesion]; }
- (void)alCambiarModo {
    if (_anotador.activo) {
        [self acabarCampo];
        [self cerrarHojaY:nil];
        if (!_barraBuscar.hidden) [self cerrarBarraBusqueda];
    }
    [self barras:!_anotador.activo animar:YES];
}

/* ==================== Formularios ==================== */

- (void)alPulsarCampo:(KVCampo *)c {
    if (!self.abierto || _hoja) return;
    if (!_ap.doc.guardable) {
        [self avisar:L(@"no_rellenable")];
        return;
    }
    if (c.marcable) {
        [self acabarCampo];
        KVPaginaLeida *p = [_textos pagina:c.pagina];
        if (!p || ![_guardado.formulario pulsar:c de:p.campos]) return;
        [[UISelectionFeedbackGenerator new] selectionChanged];
        [self alCambiarFormulario];
        [_vista accesibleReiniciar];
        [self calcular];
    } else if (c.c->tipo == KV_CAMPO_TEXTO) {
        [self escribirEn:c];
    } else {
        [self acabarCampo];
        [self elegirOpcion:c];
    }
}
- (void)alCambiarFormulario {
    BOOL hay = _guardado.hay, estaba = !_guardar.hidden;
    UIButtonConfiguration *c = _guardar.configuration;
    c.title = L(_ap.escribible ? @"guardar" : @"guardar_copia");
    _guardar.configuration = c;
    _guardar.hidden = !hay;
    _guardar.enabled = !_guardado.enMarcha;
    if (hay) [_ap.doc asegurar];
    [self apuntarSesion];
    if (hay && !estaba && !_conBarras && !_anotador.activo) [self barras:YES animar:YES];
    [_vista camposCambiados];
}
/* Los totales que salen de lo rellenado, en cuanto se deja de escribir. */
- (void)calcular {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(calcularYa) object:nil];
    [self performSelector:@selector(calcularYa) withObject:nil afterDelay:0.25];
}
- (void)calcularYa {
    if (!self.abierto) return;
    KVDoc *d = _ap.doc;
    KVFormulario *f = _guardado.formulario;
    NSArray<KVCambio *> *v = [f cambios];
    __weak KVLector *yo = self;
    dispatch_async(KVFondo(), ^{
        kv_cambio *q = calloc(MAX(1u, v.count), sizeof(*q));
        kv_calculado *r = NULL;
        int n = 0;
        for (NSUInteger i = 0; q && i < v.count; i++) q[i] = (kv_cambio){v[i].num, v[i].marcable && !v[i].marca ? NULL : v[i].valor.UTF8String};
        if (q) n = kv_doc_calcular(d.d, q, (int)v.count, &r);
        NSMutableDictionary *t = [NSMutableDictionary new];
        for (int i = 0; i < n; i++) t[@(r[i].nombre) ?: @""] = @(r[i].valor) ?: @"";
        kv_calculados_liberar(r, n);
        free(q);
        dispatch_async(dispatch_get_main_queue(), ^{ [yo calculados:t de:d]; });
    });
}
- (void)calculados:(NSDictionary *)t de:(KVDoc *)d {
    if (d != _ap.doc || [t isEqualToDictionary:_guardado.formulario.calculados ?: @{}]) return;
    _guardado.formulario.calculados = t;
    [_vista camposCambiados];
}
- (void)escribirEn:(KVCampo *)c {
    if (!_barraBuscar.hidden) [self cerrarBarraBusqueda];
    [_vista quitarSeleccion];
    [_editor abrir:c valor:[_guardado.formulario valor:c] haySiguiente:[self campoTras:c paso:1] != nil];
    _vista.editado = c;
    KVAparecer(_barraInf, NO, 0.1);
    [self rellenos];
    [self performSelector:@selector(asomarCampo) withObject:nil afterDelay:0];
}
- (void)acabarCampo {
    if (!_editor.campo) return;
    [_editor cerrar];
    _vista.editado = nil;
    [_vista becomeFirstResponder];
    [self rellenos];
    if (_conBarras) KVAparecer(_barraInf, YES, 0.16);
    [_vista accesibleReiniciar];
}
/* El campo que se escribe, entre la barra de arriba y el editor. */
- (void)asomarCampo {
    if (!_editor.campo || !self.abierto) return;
    [self rellenos];
    [_vista asomar:_editor.campo arriba:_margenSup + (_conBarras ? 56 : 0) abajo:_editor.frame.origin.y];
}
/* El campo de texto anterior o siguiente, en su página o en las de al lado que ya estén leídas. */
- (KVCampo *)campoTras:(KVCampo *)c paso:(int)paso {
    for (int p = c.pagina; abs(p - c.pagina) < 4; p += paso) {
        NSArray<KVCampo *> *v = [_textos pagina:p].campos;
        if (!v) return nil;
        NSInteger n = (NSInteger)v.count, i = paso > 0 ? 0 : n - 1;
        if (p == c.pagina) {
            for (i = 0; i < n && v[(NSUInteger)i].c->id != c.c->id; i++) { /* se busca a sí mismo */ }
            i += paso;
        }
        for (; i >= 0 && i < n; i += paso) if (v[(NSUInteger)i].rellenable && v[(NSUInteger)i].c->tipo == KV_CAMPO_TEXTO) return v[(NSUInteger)i];
    }
    return nil;
}
- (void)escribir:(NSString *)s en:(KVCampo *)c {
    if (!self.abierto) return;
    [_guardado.formulario escribir:s en:c];
    [self alCambiarFormulario];
    [self calcular];
}
- (void)seguirCampo:(int)paso {
    KVCampo *c = _editor.campo, *s = paso && c && self.abierto ? [self campoTras:c paso:paso] : nil;
    if (s) [self escribirEn:s];
    else if (paso >= 0) [self acabarCampo];
}
- (void)elegirOpcion:(KVCampo *)c {
    __weak KVLector *yo = self;
    UIView *v = KVPanelOpciones(c.etiqueta, c.opciones, [_guardado.formulario valor:c], c.escribible, ^(NSString *s) {
        [yo cerrarHojaY:^{ if (!s) [yo escribirEn:c]; }];
        if (s) [yo escribir:s en:c];
    });
    [self hoja:v nombre:L(@"elegir_opcion") alta:NO de:_vista caja:[_vista cajaDe:c.caja en:c.pagina] detras:NO];
}

/* ==================== Guardar ==================== */

- (BOOL)dejaVolver { return !_anotador.activo && !_tirador.arrastrando && !_vista.seleccion.hay && !self.presentedViewController && self.puedeSalir; }
- (void)salir {
    __weak KVLector *yo = self;
    [self conCambios:L(@"descartar") seguir:^{ if (yo.alSalir) yo.alSalir(); }];
}
- (BOOL)puedeSalir {
    if (!self.abierto || (!_guardado.enMarcha && !_guardado.hay)) return YES;
    [self salir];
    return NO;
}
/* Hace algo que perdería los cambios, o para lo que harían falta: antes pregunta. */
- (void)conCambios:(NSString *)sinGuardar seguir:(dispatch_block_t)seguir {
    [self acabarCampo];
    __weak KVLector *yo = self;
    if (_guardado.enMarcha) {
        _alAcabar = ^{ [yo conCambios:sinGuardar seguir:seguir]; }; /* si no se guarda, o si hay más desde que empezó */
        return;
    }
    if (!self.abierto || !_guardado.hay) {
        seguir();
        return;
    }
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"guardar_titulo") message:LF(@"guardar_texto", _ap.nombre) preferredStyle:UIAlertControllerStyleAlert];
    UIAlertAction *si = KVAccion(L(_ap.escribible ? @"guardar" : @"guardar_copia"), UIAlertActionStyleDefault, ^{ [yo guardarY:seguir]; });
    BOOL pierde = [sinGuardar isEqualToString:L(@"descartar")];
    [a addAction:si];
    [a addAction:KVAccion(sinGuardar, pierde ? UIAlertActionStyleDestructive : UIAlertActionStyleDefault, seguir)];
    [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, nil)];
    a.preferredAction = si;
    [self ensenar:a];
}
- (void)guardarY:(dispatch_block_t)seguir {
    _trasGuardar = seguir;
    [self pedirGuardar];
}
- (void)pedirGuardar {
    if (!self.abierto || _guardado.enMarcha || !_guardado.hay) return;
    [self acabarCampo];
    if (!_ap.escribible) {
        [self guardarCopia];
        return;
    }
    if (!_conPiezas) { /* aún no se sabe si está firmado */
        __weak KVLector *yo = self;
        _trasPiezas = ^{ [yo pedirGuardar]; };
        return;
    }
    if (_firmado && !_firmaAceptada) {
        [self preguntarPorFirma];
        return;
    }
    [self cerrarHojaY:nil];
    [self guardarAqui:NO];
}
- (void)guardarAqui:(BOOL)aunqueHayaCambiado {
    _finGuardar = KVSinCortar();
    [self apuntarYa];
    NSString *n = _ficheroSesion;
    NSDictionary *s = KVSesionDe(_ap, _guardado);
    _guardado.antesDeColocar = ^(NSURL *nuevo) { KVSesionGuardando(n, s, nuevo); };
    [_guardado guardar:_ap almacen:KVAlmacen.comun aunqueHayaCambiado:aunqueHayaCambiado];
    [self alCambiarFormulario];
}
/* Lo firmado no se pierde, pero deja de ser la última versión del fichero. Una vez por documento. */
- (void)preguntarPorFirma {
    __weak KVLector *yo = self;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"firmado_titulo") message:L(@"firmado_texto") preferredStyle:UIAlertControllerStyleAlert];
    UIAlertAction *copia = KVAccion(L(@"guardar_copia"), UIAlertActionStyleDefault, ^{ [yo guardarCopia]; });
    [a addAction:copia];
    [a addAction:KVAccion(L(@"guardar_igual"), UIAlertActionStyleDefault, ^{ [yo guardarFirmado]; })];
    [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, ^{ [yo olvidarTrasGuardar]; })];
    a.preferredAction = copia;
    [self ensenar:a];
}
- (void)guardarFirmado {
    _firmaAceptada = YES;
    [self pedirGuardar];
}
- (void)olvidarTrasGuardar { _trasGuardar = nil; }
- (void)guardarCopia {
    if (!self.abierto || _guardado.enMarcha) return;
    [self acabarCampo];
    __weak KVLector *yo = self;
    [self despejarY:^{ [yo prepararCopia]; }];
}
- (void)prepararCopia {
    if (!self.abierto || _guardado.enMarcha) return;
    __weak KVLector *yo = self;
    KVGuardado *g = _guardado;
    dispatch_block_t fin = KVSinCortar();
    [_guardado prepararCopia:_ap nombre:_ap.nombre lista:^(NSURL *t) {
        fin();
        KVLector *y = yo;
        if (!t) return;
        if (!y) {
            [g llevada:nil almacen:KVAlmacen.comun];
            return;
        }
        /* mientras se escribía ha podido salir otra cosa. Pase lo que pase hay que acabar con «llevada»: hasta entonces no se puede ni salir */
        [y despejarY:^{ llevar(t, y, ^(NSURL *z) { [y copiaLlevada:z]; }); }];
    }];
    [self alCambiarFormulario];
}
- (void)copiaLlevada:(NSURL *)u {
    if (u) _finGuardar = KVSinCortar();
    [_guardado llevada:u almacen:KVAlmacen.comun];
    [self alCambiarFormulario];
    if (u) return;
    dispatch_block_t espera = _alAcabar; /* cancelada: ni se ha guardado ni ha fallado */
    _trasGuardar = _alAcabar = nil;
    if (espera) espera();
}
- (void)relevar:(KVDoc *)nuevo hecho:(dispatch_block_t)hecho {
    KVTextos *viejos = _textos, *t = [[KVTextos alloc] initCon:nuevo];
    __weak KVLector *yo = self;
    [_vista relevar:nuevo textos:t hecho:^{ [yo relevado:nuevo textos:t viejos:viejos hecho:hecho]; }];
}
- (void)relevado:(KVDoc *)nuevo textos:(KVTextos *)t viejos:(KVTextos *)viejos hecho:(dispatch_block_t)hecho {
    __weak KVLector *yo = self;
    BOOL buscaba = !_barraBuscar.hidden;
    [self acabarCampo]; /* sus campos son de la versión de antes */
    [self cerrarHojaY:nil];
    [self cerrarBusqueda];
    _textos = t;
    t.alLlegar = ^(int p) { [yo llegaTexto:p]; };
    nuevo.alRepintar = ^{ [yo repintar]; };
    [viejos cerrar];
    hecho();
    if (buscaba) [self empezarBusqueda];
    [self rehacerLateral];
    [self leerPiezas:nuevo];
    [self alCambiarFormulario];
}
- (void)alGuardar:(KVGuardar)que error:(kv_err)e {
    dispatch_block_t seguir = _trasGuardar, espera = _alAcabar;
    _trasGuardar = _alAcabar = nil;
    if (_finGuardar) _finGuardar();
    _finGuardar = nil;
    __weak KVLector *yo = self;
    [self alCambiarFormulario];
    if (que != KVGuardadoBien) {
        [self apuntarYa];
        if (que != KVGuardarCortado) KVSesionNoSeGuarda(_ficheroSesion); /* si se ha quedado a medias se acabará al arrancar */
        NSString *m = que == KVGuardarCambiado ? @"cambiado_fuera" : que == KVGuardarSinSitio ? @"no_guardado_sitio" : que == KVGuardarCortado ? @"guardar_cortado" : e == KV_E_CONTRASENA ? @"no_rellenable"
            : e == KV_E_LETRA ? @"no_guardado_letra" : e == KV_E_CAMBIADO ? @"no_guardado_perdido" : e == KV_E_MEMORIA ? @"no_guardado_memoria" : @"no_guardado_campos";
        UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"no_guardado") message:que == KVGuardarCortado ? LF(m, _ap.nombre) : L(m) preferredStyle:UIAlertControllerStyleAlert];
        UIAlertAction *copia = KVAccion(L(@"guardar_copia"), UIAlertActionStyleDefault, ^{ [yo copiaY:espera ?: seguir]; });
        [a addAction:copia];
        if (que == KVGuardarCambiado) [a addAction:KVAccion(L(@"guardar_igual"), UIAlertActionStyleDestructive, ^{ [yo guardarIgualY:espera ?: seguir]; })];
        [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, espera)];
        a.preferredAction = copia;
        [self ensenar:a];
        return;
    }
    _url = _ap.url;
    _titulo.text = _ap.nombre;
    [self apuntarYa]; /* lo que se haya hecho mientras se guardaba; si no hay nada, la borra */
    KVSesionNoSeGuarda(_ficheroSesion);
    [self guardarPosicion:YES];
    KVApertura *ap = _ap;
    KVDoc *d = ap.doc;
    KVReciente *x = ap.entrada;
    if (!ap.protegido && d) dispatch_async(KVFondo(), ^{ [KVAlmacen.comun hacerMiniatura:d de:x otra:YES]; });
    [self avisar:L(@"guardado")];
    if (espera) espera(); /* lo último que se ha pedido; si se sale para abrir otro, también se sale */
    else if (seguir) seguir();
}
- (void)copiaY:(dispatch_block_t)seguir {
    _trasGuardar = seguir;
    [self guardarCopia];
}
- (void)guardarIgualY:(dispatch_block_t)seguir {
    _trasGuardar = seguir;
    [self guardarAqui:YES];
}

/* ==================== Teclado ==================== */

/* Los que no están en los menús (KVEscena.m), que son los que llevan nombre. Los de una letra, como en macOS, y como las
 * flechas y el espacio, solo sin un campo delante. */
- (NSArray<UIKeyCommand *> *)keyCommands {
    if (!self.abierto || self.presentedViewController) return @[];
    static NSArray<UIKeyCommand *> *siempre, *sueltas;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        const UIKeyModifierFlags C = UIKeyModifierCommand, M = UIKeyModifierShift;
        siempre = @[tecla(UIKeyInputEscape, 0, @selector(teclaEsc)), tecla(@".", C, @selector(teclaEsc)), tecla(@"=", C, @selector(teclaAcercar)), tecla(UIKeyInputF3, 0, @selector(teclaSiguiente)), tecla(UIKeyInputF3, M, @selector(teclaAnterior)),
            tecla(UIKeyInputF4, 0, @selector(teclaLateral)), tecla(UIKeyInputF5, 0, @selector(presentar))];
        sueltas = [siempre arrayByAddingObjectsFromArray:@[
            tecla(@" ", 0, @selector(teclaAbajo)), tecla(@" ", M, @selector(teclaArriba)), tecla(UIKeyInputPageDown, 0, @selector(teclaAbajo)), tecla(UIKeyInputPageUp, 0, @selector(teclaArriba)),
            tecla(UIKeyInputHome, 0, @selector(teclaInicio)), tecla(UIKeyInputEnd, 0, @selector(teclaFin)),
            tecla(UIKeyInputDownArrow, 0, @selector(teclaBaja)), tecla(UIKeyInputUpArrow, 0, @selector(teclaSube)), tecla(@"j", 0, @selector(teclaBaja)), tecla(@"k", 0, @selector(teclaSube)),
            tecla(UIKeyInputRightArrow, 0, @selector(teclaDerecha)), tecla(UIKeyInputLeftArrow, 0, @selector(teclaIzquierda)), tecla(@"l", 0, @selector(teclaALaDerecha)), tecla(@"h", 0, @selector(teclaALaIzquierda)),
            tecla(@"n", 0, @selector(teclaPagSiguiente)), tecla(@"p", 0, @selector(teclaPagAnterior)), tecla(@"g", 0, @selector(teclaG)), tecla(@"g", M, @selector(teclaFin)),
            tecla(@"c", 0, @selector(teclaModo)), tecla(@"d", 0, @selector(teclaDos)), tecla(@"i", 0, @selector(teclaTema)), tecla(@"r", 0, @selector(teclaGirarDerecha)), tecla(@"r", M, @selector(teclaGirarIzquierda)),
            tecla(@"+", 0, @selector(teclaAcercar)), tecla(@"=", 0, @selector(teclaAcercar)), tecla(@"-", 0, @selector(teclaAlejar)), tecla(@"a", 0, @selector(teclaPagina)), tecla(@"s", 0, @selector(teclaAncho)),
            tecla(@"/", 0, @selector(teclaBuscar)), tecla(@"/", M, @selector(teclaBuscar)),
            tecla(@"z", C, @selector(undo:)), tecla(@"z", C | M, @selector(redo:))]];
    });
    return _campo.isFirstResponder || _editor.campo ? siempre : sueltas;
}
/* Esc, o ⌘. en los teclados que no lo tienen. En el iPad, Esc puede no llegar como atajo y sí como tecla; si llega de las dos
 * formas, cuenta una vez. */
- (void)teclaEsc {
    double t = CACurrentMediaTime();
    if (t - _escEn < 0.2) return;
    _escEn = t;
    [self volver];
}
- (void)pressesBegan:(NSSet<UIPress *> *)v withEvent:(UIPressesEvent *)e {
    for (UIPress *x in v) if (x.key.keyCode == UIKeyboardHIDUsageKeyboardEscape && self.abierto && !self.presentedViewController) {
        [self teclaEsc];
        return;
    }
    [super pressesBegan:v withEvent:e];
}
static UIKeyCommand *tecla(NSString *k, UIKeyModifierFlags m, SEL s) {
    UIKeyCommand *c = [UIKeyCommand keyCommandWithInput:k modifierFlags:m action:s];
    c.wantsPriorityOverSystemBehavior = YES;
    return c;
}
/* Lo que se puede hacer ahora: lo demás sale apagado en los menús. */
- (BOOL)canPerformAction:(SEL)s withSender:(id)o {
    static NSSet *deDocumento, *deNotas, *deTexto;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        deDocumento = [NSSet setWithArray:@[@"teclaBuscar", @"teclaSiguiente", @"teclaAnterior", @"pedirPagina", @"alternarMarca", @"imprimir", @"propiedades", @"teclaGuardar", @"compartirDocumento", @"revertir",
            @"guardarCopia", @"teclaAcercar", @"teclaAlejar", @"teclaReal", @"teclaAncho", @"teclaPagina", @"teclaCompleta", @"teclaAbajo", @"teclaArriba", @"teclaInicio", @"teclaFin", @"volverSalto",
            @"irAdelante", @"teclaPagSiguiente", @"teclaPagAnterior", @"teclaContinua", @"teclaPaginas", @"teclaDoble", @"teclaPortada", @"teclaGirarDerecha", @"teclaGirarIzquierda", @"teclaLateral", @"verPestana:",
            @"ponerTema:", @"otroFondo", @"teclaAjustes", @"presentar"]];
        deNotas = [NSSet setWithArray:@[@"teclaResaltar", @"resaltarEn:", @"teclaSubrayar", @"teclaTachar", @"teclaComentar", @"teclaDibujar"]];
        deTexto = [NSSet setWithArray:@[@"teclaResaltar", @"resaltarEn:", @"teclaSubrayar", @"teclaTachar", @"copy:", @"teclaUsarSeleccion"]];
    });
    NSString *n = NSStringFromSelector(s);
    BOOL libre = !self.presentedViewController;
    if ([deTexto containsObject:n] && !_vista.seleccion.hay) return NO;
    if ([deNotas containsObject:n]) return libre && self.abierto && _ap.doc.guardable && !_presentando;
    if ((s == @selector(teclaGuardar) || s == @selector(revertir)) && !_guardado.hay) return NO;
    if (s == @selector(irAdelante) && _vueltas <= 0) return NO;
    if (s == @selector(volverSalto) && _saltos <= 0) return NO;
    if (s == @selector(verPestana:) && [o isKindOfClass:UICommand.class]) {
        NSInteger i = [((UICommand *)o).propertyList integerValue];
        if ((i == 3 && !_conCapas) || (i == 4 && !_adjuntos.count)) return NO;
    }
    if ([deDocumento containsObject:n] || s == @selector(copy:) || s == @selector(selectAll:) || s == @selector(teclaUsarSeleccion)) return libre && self.abierto;
    if (s == @selector(undo:) || s == @selector(redo:)) return libre && self.abierto && !_campo.isFirstResponder && !_editor.campo && (s == @selector(undo:) ? _vista.notas.puedeDeshacer : _vista.notas.puedeRehacer);
    if (s == @selector(elegirOtro) || s == @selector(salir) || s == @selector(aInicio)) return libre;
    return [super canPerformAction:s withSender:o];
}
/* Lo que está puesto, con su marca. */
- (void)validateCommand:(UICommand *)c {
    [super validateCommand:c];
    SEL s = c.action;
    NSInteger m = KVAjustes.modo, i = [c.propertyList isKindOfClass:NSNumber.class] ? [c.propertyList integerValue] : -1;
    BOOL si = NO;
    if (s == @selector(teclaContinua)) si = m == 0;
    else if (s == @selector(teclaPaginas)) si = m == 1;
    else if (s == @selector(teclaDoble)) si = m == 2;
    else if (s == @selector(teclaPortada)) si = KVAjustes.portada;
    else if (s == @selector(teclaAncho)) si = _vista.ajuste == KV_AJUSTE_ANCHO;
    else if (s == @selector(teclaPagina)) si = _vista.ajuste == KV_AJUSTE_PAGINA;
    else if (s == @selector(ponerTema:)) si = i == _vista.tema;
    else if (s == @selector(otroFondo)) si = _vista.tema >= KV_FONDO_PROPIO;
    else if (s == @selector(verPestana:)) si = _lateral && !_lateral.hidden && _lateral.pestana == i;
    else if (s == @selector(presentar)) {
        c.title = L(_presentando ? @"presentacion_salir" : @"presentacion");
        return;
    } else if (s == @selector(alternarMarca)) {
        c.title = L(_marcada ? @"desmarcar" : @"marcar");
        return;
    } else return;
    c.state = si ? UIMenuElementStateOn : UIMenuElementStateOff;
}
- (void)copy:(id)o { [self copiar:_vista.textoSeleccionado]; }
- (void)selectAll:(id)o { [_vista seleccionarPagina]; }
- (void)aInicio { [self salir]; }
- (void)teclaBuscar { [self abrirBusqueda:nil]; }
- (void)teclaSiguiente { [self irHallazgo:1]; }
- (void)teclaAnterior { [self irHallazgo:-1]; }
- (void)teclaGuardar { if (_guardado.hay) [self pedirGuardar]; }
- (void)teclaAcercar { [_vista zoomSuave:1.25]; }
- (void)teclaAlejar { [_vista zoomSuave:0.8]; }
- (void)teclaReal { [_vista zoomA:1]; }
- (void)teclaAncho { [_vista ajustarA:KV_AJUSTE_ANCHO]; }
- (void)teclaPagina { [_vista ajustarA:KV_AJUSTE_PAGINA]; }
- (void)ponerModo:(NSInteger)m {
    KVAjustes.modo = m;
    [self aplicarModo];
}
- (void)teclaContinua { [self ponerModo:0]; }
- (void)teclaPaginas { [self ponerModo:1]; }
- (void)teclaDoble { [self ponerModo:2]; }
- (void)teclaModo { [self ponerModo:KVAjustes.modo == 1 ? 0 : 1]; }
- (void)teclaDos { [self ponerModo:KVAjustes.modo == 2 ? 0 : 2]; }
- (void)teclaPortada {
    KVAjustes.portada = !KVAjustes.portada;
    [self aplicarModo];
}
- (void)teclaGirarDerecha { _vista.giro += 90; }
- (void)teclaGirarIzquierda { _vista.giro += 270; }
- (void)tema:(int)t { _vista.tema = KVAjustes.tema = t; }
- (void)teclaTema { [self tema:_vista.tema >= KV_INVERTIR ? KV_CLARO : _vista.tema + 1]; }
- (void)ponerTema:(UICommand *)c { [self tema:[c.propertyList intValue]]; }
- (void)otroFondo { [self abrirAjustes:_ajustes]; }
- (void)teclaAjustes { [self abrirAjustes:_ajustes]; }
- (void)teclaPagSiguiente { [_vista pasarPagina:1]; }
- (void)teclaPagAnterior { [_vista pasarPagina:-1]; }
- (void)teclaALaDerecha { [_vista aUnLado:1 pasando:NO]; }
- (void)teclaALaIzquierda { [_vista aUnLado:-1 pasando:NO]; }
- (void)teclaG { /* dos veces, como en vi */
    NSTimeInterval t = NSProcessInfo.processInfo.systemUptime;
    if (t - _g < 0.6) [_vista alPrincipio];
    _g = t;
}
- (void)teclaUsarSeleccion {
    NSString *t = [_vista.textoSeleccionado stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
    [_vista quitarSeleccion];
    if (t.length) [self abrirBusqueda:t];
}
/* Volver a lo que hay en el fichero: los cambios sin guardar se pierden, y antes se pregunta. */
- (void)revertir {
    if (!self.abierto || !_guardado.hay || _guardado.enMarcha) return;
    __weak KVLector *yo = self;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"revertir_titulo") message:LF(@"revertir_texto", _ap.nombre) preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:KVAccion(L(@"descartar"), UIAlertActionStyleDestructive, ^{ [yo revertirYa]; })];
    [a addAction:KVAccion(L(@"cancelar"), UIAlertActionStyleCancel, nil)];
    [self ensenar:a];
}
- (void)revertirYa {
    if (!self.abierto || _guardado.enMarcha) return;
    [self guardarPosicion:YES];
    if (_alReabrir) _alReabrir(_ap.url);
}
- (void)teclaCompleta { [self barras:!_conBarras animar:YES]; }
- (void)teclaResaltar { [_anotador marcar:KV_NOTA_RESALTADO color:KV_CLAROS[0]]; }
- (void)resaltarEn:(UICommand *)c { [_anotador marcar:KV_NOTA_RESALTADO color:KV_CLAROS[MIN(3u, [c.propertyList unsignedIntegerValue])]]; }
- (void)teclaSubrayar { [_anotador marcar:KV_NOTA_SUBRAYADO color:KV_SUBRAYAR]; }
- (void)teclaTachar { [_anotador marcar:KV_NOTA_TACHADO color:KV_TACHAR]; }
- (void)teclaComentar { [_anotador comentar]; }
- (void)teclaDibujar { [_anotador dibujar]; }
- (void)undo:(id)o { [_anotador deshacer:NO]; } /* los nombres del menú Edición */
- (void)redo:(id)o { [_anotador deshacer:YES]; }
- (void)teclaAbajo { [_vista avanzar:1]; }
- (void)teclaArriba { [_vista avanzar:-1]; }
- (void)teclaInicio { [_vista alPrincipio]; }
- (void)teclaFin { [_vista alFinal]; }
- (void)teclaBaja { [_vista desplazarSuave:72]; }
- (void)teclaSube { [_vista desplazarSuave:-72]; }
- (void)teclaDerecha { [_vista aUnLado:1]; }
- (void)teclaIzquierda { [_vista aUnLado:-1]; }
@end
