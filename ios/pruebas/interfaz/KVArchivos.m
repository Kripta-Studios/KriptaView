/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir con el selector de Archivos, como lo haría alguien. Espera que archivos.pdf esté ya en la carpeta de la aplicación: lo
 * deja ahí simulador.sh. El selector es de otro proceso y va en el idioma del sistema, no en el de la aplicación. */
#import <XCTest/XCTest.h>

/* Como en KVPantallas.m: se espera a ver algo. Arrancar el selector por primera vez le ha costado al sistema más de 20 segundos. */
static const double PLAZO = 90;

@interface KVArchivos : XCTestCase
@end
@implementation KVArchivos {
    XCUIApplication *_app;
}
- (void)setUp {
    self.continueAfterFailure = NO;
    _app = [XCUIApplication new];
    _app.launchArguments = @[@"-AppleLanguages", @"(es)", @"-AppleLocale", @"es_ES"];
}
- (void)foto:(NSString *)n {
    XCTAttachment *a = [XCTAttachment attachmentWithScreenshot:XCUIScreen.mainScreen.screenshot];
    a.name = n;
    a.lifetime = XCTAttachmentLifetimeKeepAlways;
    [self addAttachment:a];
}
- (XCUIElement *)una:(XCUIElementQuery *)q de:(NSArray<NSString *> *)nombres {
    NSMutableArray *v = [NSMutableArray new];
    for (NSString *n in nombres) [v addObject:[NSPredicate predicateWithFormat:@"label BEGINSWITH[c] %@ OR identifier BEGINSWITH[c] %@", n, n]];
    return [q matchingPredicate:[NSCompoundPredicate orPredicateWithSubpredicates:v]].firstMatch;
}
- (BOOL)hasta:(BOOL (^)(void))b {
    for (NSDate *fin = [NSDate dateWithTimeIntervalSinceNow:PLAZO]; !b(); [NSThread sleepForTimeInterval:0.25])
        if (fin.timeIntervalSinceNow < 0) return NO;
    return YES;
}
/* Si no se cumple, lo que hay en pantalla, para saber por qué. */
- (void)espera:(BOOL (^)(void))b o:(NSString *)mal {
    if ([self hasta:b]) return;
    [self foto:@"FALLO"];
    NSLog(@"%@", _app.debugDescription);
    XCTFail(@"%@", mal);
}
- (void)tocar:(XCUIElement *)e o:(NSString *)mal {
    [self espera:^BOOL { return e.exists && e.hittable; } o:mal];
    [e tap];
}
/* En el selector, que es de otro proceso: XCTest no espera a que se quede quieto ni sabe siempre si algo se puede tocar. */
- (void)enSelector:(XCUIElement *)e alto:(double)y o:(NSString *)mal {
    __block CGRect antes = CGRectNull;
    [self espera:^BOOL {
        CGRect r = e.exists ? e.frame : CGRectNull;
        BOOL quieto = !CGRectIsEmpty(r) && CGRectEqualToRect(r, antes);
        antes = r;
        return quieto;
    } o:mal];
    [[e coordinateWithNormalizedOffset:CGVectorMake(0.5, y)] tap];
}
- (XCUIElement *)atras { return [self una:_app.buttons de:@[@"Atrás"]]; }
/* Al inicio: si quedó un documento abierto, la aplicación vuelve a él. */
- (void)arrancar {
    [_app launch];
    XCUIElement *inicio = [self una:_app.buttons de:@[@"Abrir PDF"]], *atras = self.atras;
    [self espera:^BOOL { return inicio.exists || atras.exists; } o:@"no arranca"];
    if (!inicio.exists) [self tocar:atras o:@"no hay cómo volver"];
    [self espera:^BOOL { return inicio.exists && inicio.hittable; } o:@"no sale el inicio"];
}
/* Del inicio al documento, por el selector. */
- (void)abrirArchivos {
    [self arrancar];
    [self foto:@"archivos-1-inicio"];
    [self tocar:[self una:_app.buttons de:@[@"Abrir PDF"]] o:@"no está «Abrir PDF»"];
    /* dentro del selector, y no en los recientes de la aplicación, que quedan detrás */
    XCUIElement *carpeta = _app.collectionViews[@"File View"], *explorar = [self una:_app.tabBars.buttons de:@[@"Explorar", @"Browse"]];
    XCUIElement *doc = [self una:carpeta.cells de:@[@"archivos"]];
    XCUIElement *aqui = [self una:carpeta.cells de:@[@"KriptaView"]], *sitio = [self una:_app.cells de:@[@"En mi i", @"On My i", @"DOC.sidebar.item.On My", @"DOC.sidebar.item.En mi"]];
    [self espera:^BOOL { return doc.exists || explorar.exists || sitio.exists; } o:@"no sale el selector"];
    [self foto:@"archivos-2-selector"];
    if (!doc.exists && explorar.exists) [self enSelector:explorar alto:0.5 o:@"no está «Explorar»"]; /* en iPhone sale en «Recientes» */
    /* suele caer en la carpeta de la aplicación; si no, hasta ella */
    [self espera:^BOOL { return doc.exists || aqui.exists || sitio.exists; } o:@"el selector no enseña nada"];
    if (!doc.exists && !aqui.exists) {
        [self enSelector:sitio alto:0.5 o:@"no está «En mi iPhone»"];
        [self espera:^BOOL { return aqui.exists; } o:@"no está la carpeta de la aplicación"];
    }
    if (aqui.exists) [self enSelector:aqui alto:0.25 o:@"no está la carpeta de la aplicación"];
    [self espera:^BOOL { return doc.exists; } o:@"archivos.pdf no está en el selector"];
    [self foto:@"archivos-3-carpeta"];
    [self enSelector:doc alto:0.25 o:@"archivos.pdf no está en el selector"]; /* en la miniatura */
    /* se mira el título: «Atrás» también hay en el selector */
    XCUIElement *titulo = [self una:_app.staticTexts de:@[@"archivos.pdf"]];
    [self espera:^BOOL { return titulo.exists && !carpeta.exists; } o:@"no se abre"];
    [self foto:@"archivos-4-abierto"];
}
- (void)testAbrirDesdeArchivos {
    [self abrirArchivos];
    XCUIElement *atras = self.atras, *titulo = [self una:_app.staticTexts de:@[@"archivos.pdf"]];
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    /* así XCTest se entera del cambio: mirando «state» en un bucle, no */
    [self espera:^BOOL { return [self->_app waitForState:XCUIApplicationStateRunningBackground timeout:1] || self->_app.state == XCUIApplicationStateRunningBackgroundSuspended; } o:@"no pasa a segundo plano"];
    [_app activate];
    [self espera:^BOOL { return atras.exists && titulo.exists; } o:@"al volver de segundo plano no está"];
    [self foto:@"archivos-5-vuelta"];
    [self tocar:atras o:@"no hay cómo volver"];
    XCUIElement *reciente = [self una:_app.cells de:@[@"archivos.pdf"]];
    [self espera:^BOOL { return reciente.exists; } o:@"no queda en recientes"];
    [self foto:@"archivos-6-recientes"];
}
/* «Guardar una copia» lleva lo escrito al sitio que se elige, y se sigue en la copia sin nada por guardar. */
- (void)testGuardarCopia {
    [self abrirArchivos];
    XCUIElement *mas = [self una:_app.buttons de:@[@"Más opciones"]], *nota = [self una:_app.buttons de:@[@"Añadir una nota"]];
    [self tocar:mas o:@"no está «Más opciones»"];
    [self tocar:nota o:@"no está «Añadir una nota»"];
    XCUIElement *pide = [self una:_app.staticTexts de:@[@"Toca donde quieras la nota"]];
    [self espera:^BOOL { return pide.exists && !nota.exists; } o:@"no pide dónde va la nota"];
    [[_app coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.3)] tap];
    XCUIElement *t = _app.textViews.firstMatch;
    [self espera:^BOOL { return t.exists; } o:@"no sale la nota"];
    [t typeText:@"Para la copia"];
    [self tocar:[self una:_app.buttons de:@[@"Hecho"]] o:@"no está «Hecho»"];
    XCUIElement *guardar = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label == 'Guardar'"]].firstMatch;
    [self espera:^BOOL { return guardar.exists && !t.exists; } o:@"no hay nada por guardar"];
    [self tocar:mas o:@"no está «Más opciones»"];
    [self tocar:[self una:_app.buttons de:@[@"Guardar una copia"]] o:@"no está «Guardar una copia»"];
    XCUIElement *selector = _app.collectionViews[@"File View"];
    [self espera:^BOOL { return selector.exists; } o:@"no sale el selector"];
    [self foto:@"copia-1-selector"];
    /* el botón del selector: el del lector, debajo, se llama igual */
    [self enSelector:[self una:_app.navigationBars.buttons de:@[@"Guardar", @"Save", @"Mover", @"Move"]] alto:0.5 o:@"el selector no deja guardar"];
    /* en esa carpeta ya hay uno con ese nombre */
    XCUIElement *ambos = [self una:_app.buttons de:@[@"Conservar ambos", @"Mantener ambos", @"Keep Both"]];
    [self espera:^BOOL { return ambos.exists; } o:@"no pregunta qué hacer con el que ya estaba"];
    [self foto:@"copia-1b-repetido"];
    [self enSelector:ambos alto:0.5 o:@"no deja conservar los dos"];
    XCUIElement *atras = self.atras;
    [self espera:^BOOL { return !selector.exists && !guardar.exists && atras.exists; } o:@"no se guarda la copia"];
    [self foto:@"copia-2-guardada"];
    [self tocar:atras o:@"no hay cómo volver"];
    XCUIElement *otro = [[_app.cells matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'archivos'"]] elementBoundByIndex:1];
    [self espera:^BOOL { return otro.exists; } o:@"la copia no queda en recientes"]; /* el de antes y la copia */
    [self foto:@"copia-3-recientes"];
}
/* Un menú no saca el teclado: pasaba desde iOS 26. */
- (void)testMenuSinTeclado {
    [self arrancar];
    [self tocar:[self una:_app.buttons de:@[@"Aspecto"]] o:@"no está «Aspecto»"];
    XCUIElement *oscuro = [self una:_app.buttons de:@[@"Oscuro"]];
    [self espera:^BOOL { return oscuro.exists; } o:@"no sale el menú"];
    [NSThread sleepForTimeInterval:1.5]; /* el teclado, si saliera, sale después */
    [self foto:@"menu-sin-teclado"];
    XCTAssertFalse(_app.keyboards.firstMatch.exists, @"sale el teclado");
}
- (void)testArranque {
    [self measureWithMetrics:@[[XCTApplicationLaunchMetric new]] block:^{ [[XCUIApplication new] launch]; }];
}
@end
