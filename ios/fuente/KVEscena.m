/* SPDX-License-Identifier: AGPL-3.0-only */
/* El arranque, las ventanas (una en el iPhone; las que se quieran en el iPad) y los menús del teclado. */
#import "KVInicio.h"
#import "KVLector.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

/* Lo que aplica un menú lo hace quien esté delante: el lector o el inicio. */
@protocol KVOrdenes
- (void)elegirOtro;
- (void)salir;
- (void)teclaGuardar;
- (void)guardarCopia;
- (void)imprimir;
- (void)propiedades;
- (void)teclaBuscar;
- (void)teclaSiguiente;
- (void)teclaAnterior;
- (void)teclaAbajo;
- (void)teclaArriba;
- (void)teclaInicio;
- (void)teclaFin;
- (void)pedirPagina;
- (void)alternarMarca;
- (void)volverSalto;
- (void)teclaAcercar;
- (void)teclaAlejar;
- (void)teclaAjustar;
- (void)teclaCompleta;
- (void)teclaResaltar;
- (void)teclaSubrayar;
- (void)teclaTachar;
- (void)teclaComentar;
- (void)teclaDibujar;
@end

#ifdef KV_GUION
void KVGuionEmpezar(UIWindow *w); /* pruebas/guion.m */
#endif

/* ==================== Una ventana ==================== */

@interface KVEscena : UIResponder <UIWindowSceneDelegate, UIGestureRecognizerDelegate, UIDropInteractionDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation KVEscena {
    UINavigationController *_nav;
}
- (KVLector *)lector { return [_nav.topViewController isKindOfClass:KVLector.class] ? (KVLector *)_nav.topViewController : nil; }

- (void)scene:(UIScene *)s willConnectToSession:(UISceneSession *)q options:(UISceneConnectionOptions *)o {
    if (![s isKindOfClass:UIWindowScene.class]) return;
    __weak KVEscena *yo = self;
    KVInicio *i = [KVInicio new];
    i.alAbrir = ^(NSURL *u) { [yo abrir:u]; };
    _nav = [[UINavigationController alloc] initWithRootViewController:i];
    _nav.navigationBarHidden = YES;
    _nav.interactivePopGestureRecognizer.delegate = self;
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
        NSString *n = a.userInfo ? [KVLector conCambios:a.userInfo] : nil;
        if (n) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo.lector avisar:LF(@"quedan_cambios", n)]; });
    } else if (a.userInfo) [self poner:[[KVLector alloc] initConSesion:a.userInfo] animar:NO];
#ifdef KV_GUION
    KVGuionEmpezar(_window);
#endif
}
/* Versiones que se quedaron a medio guardar en un fichero que luego ha cambiado: están en la carpeta de la aplicación. */
- (void)decirRescatados {
    __weak KVEscena *yo = self;
    dispatch_async(KVFondo(), ^{
        NSArray *v = KVRescatados();
        if (v.count) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 800 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo rescatados:v]; });
    });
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
        NSURL *d = [c URLByAppendingPathComponent:i == 1 ? u.lastPathComponent : [[NSString stringWithFormat:@"%@ %d", n, i] stringByAppendingPathExtension:e] ?: n];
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
    if (l && [l.url.URLByStandardizingPath isEqual:u.URLByStandardizingPath] && [l pagina]) return; /* ya está delante */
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
    [_nav setViewControllers:@[_nav.viewControllers.firstObject, l] animated:si && !UIAccessibilityIsReduceMotionEnabled()];
}
- (void)volver { [_nav popToRootViewControllerAnimated:!UIAccessibilityIsReduceMotionEnabled()]; }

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

@implementation KVAplicacion
- (BOOL)application:(UIApplication *)a didFinishLaunchingWithOptions:(NSDictionary *)o {
    (void)a;
    (void)o;
    KVPrepararMotor([NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"fuentes"]);
    KVAlmacen.comun.alCambiar = ^{ [NSNotificationCenter.defaultCenter postNotificationName:KVHanCambiadoRecientes object:nil]; };
    dispatch_async(KVFondo(), ^{ KVAcabarAntes(); });
    dispatch_async(KVFicheros(), ^{ limpiar(); });
    return YES;
}
/* Los cambios sin guardar de ventanas que ya no volverán. */
static void limpiar(void) {
    NSFileManager *f = NSFileManager.defaultManager;
    NSURL *c = [[f URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"sesiones"];
    for (NSURL *u in [f contentsOfDirectoryAtURL:c includingPropertiesForKeys:@[NSURLContentModificationDateKey] options:0 error:NULL]) {
        NSDate *d = nil;
        if ([u getResourceValue:&d forKey:NSURLContentModificationDateKey error:NULL] && d.timeIntervalSinceNow < -30 * 86400) [f removeItemAtURL:u error:NULL];
    }
    /* y las copias para compartir, imprimir o guardar que se quedaron al cerrarse la aplicación en medio */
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
/* ---------- menús: los atajos de docs/ATAJOS.md para Mac ---------- */

static UIKeyCommand *orden(NSString *t, SEL s, NSString *k, UIKeyModifierFlags m) {
    UIKeyCommand *c = [UIKeyCommand commandWithTitle:L(t) image:nil action:s input:k modifierFlags:m propertyList:nil];
    c.wantsPriorityOverSystemBehavior = YES;
    return c;
}
static UIMenu *grupo(NSString *t, NSArray *v) {
    return [UIMenu menuWithTitle:L(t) image:nil identifier:[@"com.kriptastudios.kriptaview." stringByAppendingString:t] options:0 children:v];
}
- (void)buildMenuWithBuilder:(id<UIMenuBuilder>)b {
    [super buildMenuWithBuilder:b];
    if (b.system != UIMenuSystem.mainSystem) return;
    const UIKeyModifierFlags C = UIKeyModifierCommand, M = UIKeyModifierShift, A = UIKeyModifierAlternate;
    /* los del sistema que usan las mismas teclas para otra cosa */
    for (UIMenuIdentifier i in @[UIMenuFile, UIMenuFind, UIMenuFormat, UIMenuView]) [b removeMenuForIdentifier:i];
    [b insertSiblingMenu:grupo(@"grupo_documento", @[
        orden(@"abrir", @selector(elegirOtro), @"o", C), orden(@"cerrar", @selector(salir), @"w", C), orden(@"guardar", @selector(teclaGuardar), @"s", C),
        orden(@"guardar_copia", @selector(guardarCopia), @"s", C | M), orden(@"imprimir", @selector(imprimir), @"p", C), orden(@"propiedades", @selector(propiedades), @"i", C),
        orden(@"buscar", @selector(teclaBuscar), @"f", C), orden(@"siguiente", @selector(teclaSiguiente), @"g", C), orden(@"anterior", @selector(teclaAnterior), @"g", C | M)])
        beforeMenuForIdentifier:UIMenuEdit];
    [b insertSiblingMenu:grupo(@"grupo_ver", @[
        orden(@"t_acercar", @selector(teclaAcercar), @"+", C), orden(@"t_alejar", @selector(teclaAlejar), @"-", C), orden(@"t_ajustar", @selector(teclaAjustar), @"0", C),
        orden(@"pantalla_completa", @selector(teclaCompleta), @"f", C | UIKeyModifierControl)]) afterMenuForIdentifier:UIMenuEdit];
    [b insertSiblingMenu:grupo(@"grupo_mover", @[
        orden(@"t_pagina_sig", @selector(teclaAbajo), UIKeyInputPageDown, 0), orden(@"t_pagina_ant", @selector(teclaArriba), UIKeyInputPageUp, 0),
        orden(@"t_inicio", @selector(teclaInicio), UIKeyInputHome, 0), orden(@"t_fin", @selector(teclaFin), UIKeyInputEnd, 0),
        orden(@"ir_a_pagina", @selector(pedirPagina), @"g", C | A), orden(@"atras", @selector(volverSalto), @"[", C), orden(@"t_marcador", @selector(alternarMarca), @"d", C)])
        afterMenuForIdentifier:@"com.kriptastudios.kriptaview.grupo_ver"];
    [b insertSiblingMenu:grupo(@"grupo_anotar", @[
        orden(@"resaltar", @selector(teclaResaltar), @"h", C | M), orden(@"subrayar", @selector(teclaSubrayar), @"u", C), orden(@"tachar", @selector(teclaTachar), @"x", C | M),
        orden(@"t_comentar", @selector(teclaComentar), @"m", C | M), orden(@"dibujar", @selector(teclaDibujar), @"p", C | A)])
        afterMenuForIdentifier:@"com.kriptastudios.kriptaview.grupo_mover"];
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
    @autoreleasepool {
        return UIApplicationMain(n, v, nil, NSStringFromClass(KVAplicacion.class));
    }
}
