/* SPDX-License-Identifier: AGPL-3.0-only */
/* El arranque, las ventanas (una en el iPhone; las que se quieran en el iPad) y los menús del teclado. */
#import "KVInicio.h"
#import "KVLector.h"
#import "KVLetras.h"
#import "KVPaneles.h"
#import "KVSesion.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

/* Lo que aplica un menú lo hace quien esté delante: el lector o el inicio y, si no, su ventana. */
@protocol KVOrdenes
- (void)elegirOtro;
- (void)salir;
- (void)aInicio;
- (void)teclaGuardar;
- (void)guardarCopia;
- (void)revertir;
- (void)compartirDocumento;
- (void)imprimir;
- (void)propiedades;
- (void)teclaBuscar;
- (void)teclaSiguiente;
- (void)teclaAnterior;
- (void)teclaUsarSeleccion;
- (void)teclaPagSiguiente;
- (void)teclaPagAnterior;
- (void)teclaInicio;
- (void)teclaFin;
- (void)pedirPagina;
- (void)alternarMarca;
- (void)volverSalto;
- (void)irAdelante;
- (void)teclaAcercar;
- (void)teclaAlejar;
- (void)teclaReal;
- (void)teclaAncho;
- (void)teclaPagina;
- (void)teclaContinua;
- (void)teclaPaginas;
- (void)teclaDoble;
- (void)teclaPortada;
- (void)teclaAjustes;
- (void)teclaGirarDerecha;
- (void)teclaGirarIzquierda;
- (void)teclaLateral;
- (void)verPestana:(UICommand *)c;
- (void)ponerTema:(UICommand *)c;
- (void)otroFondo;
- (void)presentar;
- (void)teclaCompleta;
- (void)teclaResaltar;
- (void)resaltarEn:(UICommand *)c;
- (void)teclaSubrayar;
- (void)teclaTachar;
- (void)teclaComentar;
- (void)teclaDibujar;
@end

#ifdef KV_GUION
void KVGuionEmpezar(UIWindow *w); /* pruebas/guion.m */
#endif

/* ==================== Lo de los menús que vale siempre ==================== */

@interface KVNavegador : UINavigationController
@property (nonatomic, copy) void (^alAbrir)(NSURL *u);
@end
@implementation KVNavegador
- (void)ponerAspecto:(UICommand *)c { KVAjustes.aspecto = [c.propertyList integerValue]; }
- (void)validateCommand:(UICommand *)c {
    if (c.action == @selector(ponerAspecto:)) c.state = [c.propertyList integerValue] == KVAjustes.aspecto ? UIMenuElementStateOn : UIMenuElementStateOff;
    else [super validateCommand:c];
}
- (void)abrirReciente:(UICommand *)c {
    NSString *k = c.propertyList;
    __weak KVNavegador *yo = self;
    dispatch_async(KVFicheros(), ^{
        NSURL *u = nil;
        for (KVReciente *x in [KVAlmacen.comun visibles]) if ([x.clave isEqualToString:k]) u = [x url];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (u) yo.alAbrir(u);
            else if (yo) KVAviso(yo.view, L(@"err_fichero"));
        });
    });
}
- (void)vaciarRecientes { dispatch_async(KVFicheros(), ^{ for (KVReciente *x in [KVAlmacen.comun visibles]) [KVAlmacen.comun quitar:x]; }); }
- (void)ayuda { [UIApplication.sharedApplication openURL:[NSURL URLWithString:KVCodigo] options:@{} completionHandler:nil]; }
- (void)atajos {
    if (self.presentedViewController) return;
    NSString *(^t)(NSString *) = ^(NSString *k) { return L(k); };
    NSArray *v = @[
        @[t(@"grupo_mover"), @"↑ ↓  j k", t(@"a_desplazar"), @"␣  ⇧␣", t(@"a_pantalla"), @"← →  p n", t(@"a_pagina"), @"⌘↑ ⌘↓  gg G", t(@"a_extremos"), @"⌥⌘G", t(@"ir_a_pagina"), @"⌘[  ⌘]", t(@"a_historial")],
        @[t(@"grupo_ver"), @"⌘+  ⌘−", t(@"a_zoom"), @"⌘0", t(@"tam_real"), @"⌘9  ⌘8", t(@"a_ajustes"), @"⌘1  ⌘2  ⌘3", t(@"a_modos"), @"⌘L  ⌘R", t(@"girar"), @"i", t(@"menu_colores"), @"⌥⌘S", t(@"lateral"), @"⇧⌘P",
            t(@"presentacion"), @"⌃⌘F", t(@"pantalla_completa")],
        @[t(@"grupo_documento"), @"⌘O", t(@"abrir"), @"⌥⌘0", t(@"menu_inicio"), @"⌘S  ⇧⌘S", t(@"a_guardar"), @"⌘P", t(@"imprimir"), @"⌘I", t(@"propiedades"), @"⌘D", t(@"t_marcador"), @"⌘F  /", t(@"buscar"),
            @"⌘G  ⇧⌘G", t(@"a_resultados"), @"⌘E", t(@"usar_seleccion")],
        @[t(@"grupo_anotar"), @"⇧⌘H", t(@"resaltar"), @"⌘U", t(@"subrayar"), @"⇧⌘X", t(@"tachar"), @"⇧⌘M", t(@"t_comentar"), @"⌥⌘P", t(@"dibujar"), @"⌘Z  ⇧⌘Z", t(@"a_deshacer")]];
    KVHoja *h = [[KVHoja alloc] initCon:KVPanelAtajos(v) nombre:L(@"atajos") alta:NO];
    CGRect b = self.view.bounds;
    [h salirDe:self.view caja:CGRectMake(CGRectGetMidX(b), CGRectGetMidY(b), 1, 1) detras:NO];
    h.popoverPresentationController.permittedArrowDirections = 0;
    [self presentViewController:h animated:YES completion:nil];
}
@end

/* ==================== Una ventana ==================== */

@interface KVEscena : UIResponder <UIWindowSceneDelegate, UIGestureRecognizerDelegate, UIDropInteractionDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation KVEscena {
    KVNavegador *_nav;
}
- (KVLector *)lector { return [_nav.topViewController isKindOfClass:KVLector.class] ? (KVLector *)_nav.topViewController : nil; }

- (void)scene:(UIScene *)s willConnectToSession:(UISceneSession *)q options:(UISceneConnectionOptions *)o {
    if (![s isKindOfClass:UIWindowScene.class]) return;
    __weak KVEscena *yo = self;
    KVInicio *i = [KVInicio new];
    i.alAbrir = ^(NSURL *u) { [yo abrir:u]; };
    _nav = [[KVNavegador alloc] initWithRootViewController:i];
    _nav.alAbrir = ^(NSURL *u) { [yo abrir:u]; };
    _nav.navigationBarHidden = YES;
    _nav.interactivePopGestureRecognizer.delegate = self;
    /* solo desde el borde: por el medio, el dedo mueve la página */
    if (@available(iOS 26.0, *)) _nav.interactiveContentPopGestureRecognizer.enabled = NO;
    _window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)s];
    _window.tintColor = KVPintura(KVAcento);
    _window.rootViewController = _nav;
    [_nav.view addInteraction:[[UIDropInteraction alloc] initWithDelegate:self]];
    [KVAjustes aplicarAspecto:_window];
#if TARGET_OS_MACCATALYST
    ((UIWindowScene *)s).titlebar.titleVisibility = UITitlebarTitleVisibilityHidden;
#endif
    NSUserActivity *a = nil;
    for (NSUserActivity *x in o.userActivities) if ([x.activityType isEqualToString:KVActividadDocumento]) a = x;
    if (!a) a = q.stateRestorationActivity;
    [_window makeKeyAndVisible];
    [self decirRescatados];
    if (o.URLContexts.count) {
        [self scene:s openURLContexts:o.URLContexts];
        /* se abre el que se pide, pero lo que quedó sin guardar en el de antes no se calla */
        id f = a.userInfo[@"fichero"];
        NSString *n = KVSesionNombre(f);
        for (UIOpenURLContext *c in o.URLContexts) if ([KVCompuesta(c.URL.path) isEqual:KVSesionRuta(f)]) n = nil; /* es ese mismo: al abrirse se recuperan */
        if (n) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo.lector avisar:LF(@"quedan_cambios", n)]; });
    } else if (a.userInfo) [self poner:[[KVLector alloc] initConSesion:a.userInfo] animar:NO];
#ifdef KV_GUION
    KVGuionEmpezar(_window);
#endif
}
/* Versiones que se quedaron a medio guardar en un fichero que luego ha cambiado: están en la carpeta de la aplicación. */
- (void)decirRescatados {
    __weak KVEscena *yo = self;
    KVRescatados(^(NSArray *v) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 800 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo rescatados:v]; }); });
}
- (void)rescatados:(NSArray<NSString *> *)v {
    UIAlertController *a = [UIAlertController alertControllerWithTitle:L(@"rescatado_titulo") message:LF(@"rescatado_texto", [v componentsJoinedByString:@"\n"]) preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:KVAccion(L(@"aceptar"), UIAlertActionStyleDefault, nil)];
    UIViewController *c = _nav;
    while (c.presentedViewController && !c.presentedViewController.isBeingDismissed) c = c.presentedViewController;
    [c presentViewController:a animated:YES completion:nil];
}
- (NSUserActivity *)stateRestorationActivityForScene:(UIScene *)s {
    (void)s;
    NSDictionary *d = [self.lector sesion];
    if (!d) return nil;
    NSUserActivity *a = [[NSUserActivity alloc] initWithActivityType:KVActividadDocumento];
    a.userInfo = d;
    return a;
}
- (void)sceneDidEnterBackground:(UIScene *)s {
    (void)s;
    [self.lector aSegundoPlano];
}
- (void)sceneWillEnterForeground:(UIScene *)s {
    (void)s;
    [self.lector aPrimerPlano];
}
/* Lo que llega de «Abrir en», de Archivos o de compartir. */
- (void)scene:(UIScene *)s openURLContexts:(NSSet<UIOpenURLContext *> *)v {
    (void)s;
    UIOpenURLContext *c = v.anyObject;
    if (!c.URL.isFileURL) return;
    [self deFuera:c.options.openInPlace ? c.URL : deBuzon(c.URL)];
}
- (void)deFuera:(NSURL *)u {
    if (!self.lector && _nav.presentedViewController && !_nav.presentedViewController.isBeingDismissed) [_nav dismissViewControllerAnimated:NO completion:^{ [self abrir:u]; }];
    else [self abrir:u];
}
/* A la carpeta que se ve en Archivos, sin pisar nada. nil si no se puede. */
static NSURL *aDocumentos(NSURL *u, BOOL copia) {
    NSFileManager *f = NSFileManager.defaultManager;
    NSURL *c = [f URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    NSString *n = u.URLByDeletingPathExtension.lastPathComponent, *e = u.pathExtension;
    for (int i = 1; i < 1000; i++) {
        NSURL *d = [c URLByAppendingPathComponent:i == 1 ? u.lastPathComponent : KVNombreCon(n, [NSString stringWithFormat:e.length ? @" %d.%@" : @" %d", i, e])];
        if ([f fileExistsAtPath:d.path]) continue;
        if (copia ? [f copyItemAtURL:u toURL:d error:NULL] : [f moveItemAtURL:u toURL:d error:NULL]) return d;
        break;
    }
    return nil;
}
/* Una copia para nosotros, que el sistema deja en Documents/Inbox. */
static NSURL *deBuzon(NSURL *u) {
    return [u.URLByDeletingLastPathComponent.lastPathComponent isEqualToString:@"Inbox"] ? aDocumentos(u, NO) ?: u : u;
}

/* ---------- soltar un PDF en la ventana ---------- */

- (void)avisar:(NSString *)s { KVAviso(_nav.view, s); } /* en la ventana misma no hay guía del teclado y quedaría fuera */

- (BOOL)dropInteraction:(UIDropInteraction *)i canHandleSession:(id<UIDropSession>)s {
    return !s.localDragSession && [s hasItemsConformingToTypeIdentifiers:@[UTTypePDF.identifier]];
}
- (UIDropProposal *)dropInteraction:(UIDropInteraction *)i sessionDidUpdate:(id<UIDropSession>)s {
    return [[UIDropProposal alloc] initWithDropOperation:UIDropOperationCopy];
}
- (void)dropInteraction:(UIDropInteraction *)i performDrop:(id<UIDropSession>)s {
    for (UIDragItem *x in s.items) if ([x.itemProvider hasItemConformingToTypeIdentifier:UTTypePDF.identifier]) {
        [self soltar:x.itemProvider];
        return;
    }
}
/* El propio fichero, si quien lo da lo permite; si no, la copia que pasa, que solo dura lo que esta llamada. */
- (void)soltar:(NSItemProvider *)p {
    __weak KVEscena *yo = self;
    [p loadInPlaceFileRepresentationForTypeIdentifier:UTTypePDF.identifier completionHandler:^(NSURL *u, BOOL propio, NSError *e) {
        NSURL *z = !u || propio ? u : aDocumentos(u, YES);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (z) [yo deFuera:z];
            else [yo avisar:L(@"soltar_no")];
        });
    }];
}
- (void)abrir:(NSURL *)u {
    KVLector *l = self.lector;
    if (l && !l.fallido && [KVCompuesta(l.url.URLByStandardizingPath.path) isEqual:KVCompuesta(u.URLByStandardizingPath.path)]) return; /* ya está delante */
    __weak KVEscena *yo = self;
    if (!l) {
        [self poner:[[KVLector alloc] initCon:u] animar:YES];
        return;
    }
    __weak KVLector *este = l;
    [l despejarY:^{ [este conCambios:L(@"descartar") seguir:^{ [yo poner:[[KVLector alloc] initCon:u] animar:NO]; }]; }];
}
- (void)poner:(KVLector *)l animar:(BOOL)si {
    if (!l) return;
    __weak KVEscena *yo = self;
    l.alSalir = ^{ [yo volver]; };
    l.alAbrirOtro = ^(NSURL *u) { [yo abrir:u]; };
    l.alReabrir = ^(NSURL *u) { [yo poner:[[KVLector alloc] initCon:u] animar:NO]; };
    [_nav setViewControllers:@[_nav.viewControllers.firstObject, l] animated:si && !UIAccessibilityIsReduceMotionEnabled()];
    KVTraza(@"lector puesto: %@, %@", l, _nav.viewControllers);
}
- (void)volver {
    KVTraza(@"volver");
    [_nav popToRootViewControllerAnimated:!UIAccessibilityIsReduceMotionEnabled()];
}

/* El gesto desde el borde; con la barra de navegación escondida hay que decir cuándo vale. */
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)g {
    (void)g;
    if (_nav.viewControllers.count < 2 || _nav.transitionCoordinator) return NO;
    KVLector *l = self.lector;
    return !l || l.dejaVolver;
}
@end

/* ==================== Aplicación ==================== */

@interface KVAplicacion : UIResponder <UIApplicationDelegate>
@end

@implementation KVAplicacion {
    NSArray<KVReciente *> *_recientes;  /* los del menú */
}
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(NSDictionary *)o {
    (void)o;
    KVPrepararMotor([NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"fuentes"]);
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(leerRecientes) name:KVHanCambiadoRecientes object:nil];
    [self leerRecientes];
    KVAlmacen.comun.alCambiar = ^{ [NSNotificationCenter.defaultCenter postNotificationName:KVHanCambiadoRecientes object:nil]; };
    KVAcabarAntes();
    NSMutableSet *vuelven = [NSMutableSet new]; /* ventanas de antes, que se pueden volver a abrir cuando sea */
    for (UISceneSession *q in a.openSessions) {
        id n = q.stateRestorationActivity.userInfo[@"fichero"];
        if ([n isKindOfClass:NSString.class]) [vuelven addObject:n];
    }
    dispatch_async(KVColaSesiones(), ^{ KVSesionesLimpiar(vuelven); });
    dispatch_async(KVFicheros(), ^{ limpiar(); });
    return YES;
}
/* Las copias para compartir, imprimir o guardar que se quedaron al cerrarse la aplicación en medio. */
static void limpiar(void) {
    NSFileManager *f = NSFileManager.defaultManager;
    NSURL *t = [NSURL fileURLWithPath:NSTemporaryDirectory()];
    for (NSURL *u in [f contentsOfDirectoryAtURL:t includingPropertiesForKeys:@[NSURLContentModificationDateKey] options:0 error:NULL]) {
        NSString *n = u.lastPathComponent;
        NSDate *d = nil;
        if (([n hasPrefix:@"copia-"] || [n hasPrefix:@"adjunto-"] || [n hasPrefix:@"guardado-"])
            && [u getResourceValue:&d forKey:NSURLContentModificationDateKey error:NULL] && d.timeIntervalSinceNow < -3600) [f removeItemAtURL:u error:NULL];
    }
}
- (UISceneConfiguration *)application:(UIApplication *)a configurationForConnectingSceneSession:(UISceneSession *)s options:(UISceneConnectionOptions *)o {
    (void)a;
    (void)o;
    UISceneConfiguration *c = [UISceneConfiguration configurationWithName:nil sessionRole:s.role];
    c.delegateClass = KVEscena.class;
    return c;
}
/* ---------- menús: los de macOS, en su orden y con sus atajos (docs/ATAJOS.md) ---------- */

- (void)leerRecientes {
    if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone) return;
    dispatch_async(KVFicheros(), ^{
        NSArray<KVReciente *> *v = [KVAlmacen.comun visibles];
        if (v.count > 15) v = [v subarrayWithRange:NSMakeRange(0, 15)];
        dispatch_async(dispatch_get_main_queue(), ^{
            if ([[v valueForKey:@"clave"] isEqual:[self->_recientes valueForKey:@"clave"]]) return; /* solo cambia por dónde va */
            self->_recientes = v;
            [UIMenuSystem.mainSystem setNeedsRebuild];
        });
    });
}
static UICommand *orden(NSString *t, SEL s, NSString *k, UIKeyModifierFlags m) {
    if (!k) return [UICommand commandWithTitle:L(t) image:nil action:s propertyList:nil];
    UIKeyCommand *c = [UIKeyCommand commandWithTitle:L(t) image:nil action:s input:k modifierFlags:m propertyList:nil];
    c.wantsPriorityOverSystemBehavior = YES;
    return c;
}
/* Una de varias: en `propertyList`, cuál. */
static UICommand *una(NSString *t, SEL s, id cual) { return [UICommand commandWithTitle:t image:nil action:s propertyList:cual]; }
static UIMenu *parte(NSArray *v) { return [UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:v]; }
static UIMenu *grupo(NSString *t, NSArray *v) {
    return [UIMenu menuWithTitle:L(t) image:nil identifier:[@"com.kriptastudios.kriptaview." stringByAppendingString:t] options:0 children:v];
}
- (void)buildMenuWithBuilder:(id<UIMenuBuilder>)b {
    [super buildMenuWithBuilder:b];
    if (b.system != UIMenuSystem.mainSystem) return;
    const UIKeyModifierFlags C = UIKeyModifierCommand, M = UIKeyModifierShift, A = UIKeyModifierAlternate;
    /* los del sistema que usan las mismas teclas para otra cosa */
    for (UIMenuIdentifier i in @[UIMenuFile, UIMenuFind, UIMenuFormat, UIMenuView]) [b removeMenuForIdentifier:i];
    NSMutableArray *rec = [NSMutableArray new], *temas = [NSMutableArray new], *aspectos = [NSMutableArray new];
    for (KVReciente *x in _recientes) [rec addObject:una(x.nombre, @selector(abrirReciente:), x.clave)];
    if (rec.count) rec = [@[parte(rec), orden(@"vaciar_recientes", @selector(vaciarRecientes), nil, 0)] mutableCopy];
    NSArray *t = @[@"color_original", @"color_sepia", @"color_gris", @"color_invertido"], *q = @[@"aspecto_sistema", @"aspecto_claro", @"aspecto_oscuro"];
    for (NSUInteger i = 0; i < t.count; i++) [temas addObject:una(L(t[i]), @selector(ponerTema:), @(i))];
    [temas addObject:una([L(@"color_otro") stringByAppendingString:@"…"], @selector(otroFondo), nil)];
    for (NSUInteger i = 0; i < q.count; i++) [aspectos addObject:una(L(q[i]), @selector(ponerAspecto:), @(i))];
    NSMutableArray *pestanas = [@[orden(@"lateral", @selector(teclaLateral), @"s", C | A)] mutableCopy];
    NSArray *p = @[@"paginas", @"indice", @"marcadores", @"capas", @"adjuntos"];
    for (NSUInteger i = 0; i < p.count; i++)
        [pestanas addObject:[UIKeyCommand commandWithTitle:L(p[i]) image:nil action:@selector(verPestana:) input:[NSString stringWithFormat:@"%d", (int)i + 2] modifierFlags:C | A propertyList:@(i)]];

    [b insertSiblingMenu:grupo(@"menu_archivo", @[
        parte(@[orden(@"menu_inicio", @selector(aInicio), @"0", C | A), orden(@"abrir", @selector(elegirOtro), @"o", C), grupo(@"abrir_recientes", rec)]),
        parte(@[orden(@"cerrar", @selector(salir), @"w", C), orden(@"guardar", @selector(teclaGuardar), @"s", C), orden(@"guardar_copia", @selector(guardarCopia), @"s", C | M), orden(@"revertir", @selector(revertir), nil, 0)]),
        parte(@[orden(@"compartir", @selector(compartirDocumento), nil, 0), orden(@"propiedades", @selector(propiedades), @"i", C)]),
        parte(@[orden(@"imprimir", @selector(imprimir), @"p", C)])]) beforeMenuForIdentifier:UIMenuEdit];
    [b insertChildMenu:parte(@[orden(@"buscar", @selector(teclaBuscar), @"f", C), orden(@"siguiente", @selector(teclaSiguiente), @"g", C), orden(@"anterior", @selector(teclaAnterior), @"g", C | M),
        orden(@"usar_seleccion", @selector(teclaUsarSeleccion), @"e", C)]) atEndOfMenuForIdentifier:UIMenuEdit];
    [b insertSiblingMenu:grupo(@"menu_ver", @[
        parte(@[orden(@"t_acercar", @selector(teclaAcercar), @"+", C), orden(@"t_alejar", @selector(teclaAlejar), @"-", C), orden(@"tam_real", @selector(teclaReal), @"0", C),
            orden(@"t_ajustar", @selector(teclaAncho), @"9", C), orden(@"ajustar_pagina", @selector(teclaPagina), @"8", C)]),
        parte(@[orden(@"continua", @selector(teclaContinua), @"1", C), orden(@"una_pagina", @selector(teclaPaginas), @"2", C), orden(@"doble", @selector(teclaDoble), @"3", C), orden(@"portada", @selector(teclaPortada), nil, 0), orden(@"vista", @selector(teclaAjustes), nil, 0)]),
        parte(@[grupo(@"menu_colores", temas), grupo(@"aspecto", aspectos)]),
        parte(@[orden(@"girar_izquierda", @selector(teclaGirarIzquierda), @"l", C), orden(@"girar_derecha", @selector(teclaGirarDerecha), @"r", C)]),
        parte(pestanas),
        parte(@[orden(@"presentacion", @selector(presentar), @"p", C | M), orden(@"pantalla_completa", @selector(teclaCompleta), @"f", C | UIKeyModifierControl)])]) afterMenuForIdentifier:UIMenuEdit];
    [b insertSiblingMenu:grupo(@"menu_ir", @[
        parte(@[orden(@"t_pagina_ant", @selector(teclaPagAnterior), UIKeyInputUpArrow, C | A), orden(@"t_pagina_sig", @selector(teclaPagSiguiente), UIKeyInputDownArrow, C | A),
            orden(@"t_inicio", @selector(teclaInicio), UIKeyInputUpArrow, C), orden(@"t_fin", @selector(teclaFin), UIKeyInputDownArrow, C), orden(@"ir_a_pagina", @selector(pedirPagina), @"g", C | A)]),
        parte(@[orden(@"atras", @selector(volverSalto), @"[", C), orden(@"adelante", @selector(irAdelante), @"]", C)]),
        parte(@[orden(@"marcar", @selector(alternarMarca), @"d", C)])]) afterMenuForIdentifier:@"com.kriptastudios.kriptaview.menu_ver"];
    NSMutableArray *resaltados = [NSMutableArray new];
    for (NSUInteger i = 0; i < 4; i++) {
        NSString *s = LF(@"resaltar_en", KVNombreColor(KV_CLAROS[i]));
        UIImage *im = KVCirculo(KV_CLAROS[i], 18, NO);
        [resaltados addObject:i ? [UICommand commandWithTitle:s image:im action:@selector(resaltarEn:) propertyList:@(i)]
                                : [UIKeyCommand commandWithTitle:s image:im action:@selector(teclaResaltar) input:@"h" modifierFlags:C | M propertyList:nil]];
    }
    [b insertSiblingMenu:grupo(@"grupo_anotar", @[
        parte(resaltados), parte(@[orden(@"subrayar", @selector(teclaSubrayar), @"u", C), orden(@"tachar", @selector(teclaTachar), @"x", C | M),
            orden(@"t_comentar", @selector(teclaComentar), @"m", C | M)]),
        parte(@[orden(@"dibujar", @selector(teclaDibujar), @"p", C | A)])]) afterMenuForIdentifier:@"com.kriptastudios.kriptaview.menu_ir"];
    NSArray *ayuda = @[orden(@"atajos", @selector(atajos), @"/", C), orden(@"ayuda", @selector(ayuda), @"?", C)];
    if ([b menuForIdentifier:UIMenuHelp]) [b replaceChildrenOfMenuForIdentifier:UIMenuHelp fromChildrenBlock:^NSArray<UIMenuElement *> *(NSArray<UIMenuElement *> *v) { return ayuda; }];
    else [b insertSiblingMenu:grupo(@"menu_ayuda", ayuda) afterMenuForIdentifier:@"com.kriptastudios.kriptaview.grupo_anotar"];
}
@end

int main(int n, char **v) {
#if TARGET_OS_MACCATALYST
    /* En el Mac solo se prueba, y con una carpeta de usuario aparte: aquí no hay nada que separe sus ficheros de los demás. */
    if (!getenv("CFFIXED_USER_HOME")) {
        fputs("KriptaView de iOS en el Mac: es solo para pruebas; ábrela con ios/compilar.sh abrir\n", stderr);
        return 1;
    }
#endif
    KVLetrasDelSistema(); /* las de los PDF chinos, japoneses y coreanos que no llevan las suyas */
    @autoreleasepool {
        return UIApplicationMain(n, v, nil, NSStringFromClass(KVAplicacion.class));
    }
}
