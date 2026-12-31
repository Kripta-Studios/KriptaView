/* SPDX-License-Identifier: AGPL-3.0-only */
/* La lógica de la aplicación de iPhone sin pantalla: recientes, formularios, notas, búsqueda y guardar, con los cinco fallos
 * en los que el original tiene que quedar byte a byte como estaba. Se pasa en macOS y con el destino de Catalyst.
 *   logica CIFRADO.pdf [VOLUMEN_PEQUEÑO]     (el volumen, de unos 2 MB: ios/compilar.sh pruebas lo crea) */
#import "KVFichero.h"
#import "KVFirmas.h"
#import "KVSesion.h"
#include "KVFisica.h"
#include "KVLetras.h"
#include "prueba.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <objc/runtime.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <unistd.h>
#import <ImageIO/ImageIO.h>

extern char **environ;
static kv_punto en_punto(float x, float y) { return (kv_punto){x, y}; }
static NSURL *carpeta;
static NSURL *en(NSString *n) { return [carpeta URLByAppendingPathComponent:n]; }

/* Da vueltas al hilo principal hasta que se cumpla. */
static BOOL esperar(BOOL (^c)(void)) {
    for (int i = 0; i < 1000 && !c(); i++) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    return c();
}

/* `otro`: el mismo, rehecho por otra aplicación. Los campos «nombre» y «a» y las dos notas se han cambiado los números, y ya
 * no está «casilla». */
/* Dos páginas: campos (texto, casilla, radio y un total que se calcula), una nota que ya estaba y texto. */
static NSData *documentoDe(int relleno, BOOL otro) {
    static char texto[] = "<< /Length 87 >>\nstream\nBT /F1 12 Tf 20 100 Td (Hola mundo, esto es una prueba de busqueda) Tj 0 -20 Td (hola) Tj ET\nendstream";
    NSMutableData *g = [NSMutableData dataWithLength:(NSUInteger)relleno];
    arc4random_buf(g.mutableBytes, g.length);
    NSMutableData *bulto = [[[NSString stringWithFormat:@"<< /Length %d >>\nstream\n", relleno] dataUsingEncoding:NSASCIIStringEncoding] mutableCopy];
    [bulto appendData:g];
    [bulto appendBytes:"\nendstream" length:10];
    const char *o[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [5 0 R 6 0 R 7 0 R 12 0 R 13 0 R 14 0 R] /DA (/Helv 0 Tf 0 g) /CO [14 0 R] >> >>",
        "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 300 300] /Resources << /Font << /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >> >> >>",
        "<< /Type /Page /Parent 2 0 R /Contents 10 0 R /Annots [5 0 R 6 0 R 8 0 R 9 0 R 11 0 R 12 0 R 13 0 R 14 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /Contents 10 0 R /Annots [16 0 R] >>",
        "<< /Subtype /Widget /FT /Tx /F 4 /T (nombre) /V (Ana) /MaxLen 20 /Rect [10 270 110 290] >>",
        "<< /Subtype /Widget /FT /Btn /T (casilla) /Rect [10 150 30 170] /AS /Off /AP << /N << /Si 15 0 R /Off 15 0 R >> >> >>",
        "<< /FT /Btn /Ff 32768 /T (radio) /V /b /Kids [8 0 R 9 0 R] >>",
        "<< /Subtype /Widget /Parent 7 0 R /Rect [40 150 60 170] /AS /Off /AP << /N << /a 15 0 R >> >> >>",
        "<< /Subtype /Widget /Parent 7 0 R /Rect [70 150 90 170] /AS /b /AP << /N << /Off 15 0 R /b 15 0 R >> >> >>",
        texto,
        "<< /Type /Annot /Subtype /Highlight /Rect [20 95 120 115] /QuadPoints [20 115 120 115 20 95 120 95] /C [1 0.86 0.22] /CA 0.45 /Contents (de antes) >>",
        "<< /Subtype /Widget /FT /Tx /F 4 /T (a) /V (2) /Rect [150 270 200 290] >>",
        "<< /Subtype /Widget /FT /Tx /F 4 /T (b) /V (3) /Rect [150 240 200 260] >>",
        "<< /Subtype /Widget /FT /Tx /F 4 /T (total) /V (5) /Rect [150 210 200 230] /AA << /C << /S /JavaScript /JS (AFSimple_Calculate\\(\"SUM\", new Array\\(\"a\", \"b\"\\)\\);) >> >> >>",
        "<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Length 0 >>\nstream\n\nendstream",
        "<< /Type /Annot /Subtype /Text /F 192 /Rect [250 10 270 30] /C [1 0 0] >>", /* bloqueada */
        NULL,
    };
    if (otro) {
        const char *t = o[4];
        o[4] = o[11], o[11] = t;
        t = o[10], o[10] = o[15], o[15] = t;
        o[2] = "<< /Type /Page /Parent 2 0 R /Contents 10 0 R /Annots [5 0 R 6 0 R 8 0 R 9 0 R 16 0 R 12 0 R 13 0 R 14 0 R] >>";
        o[3] = "<< /Type /Page /Parent 2 0 R /Contents 10 0 R /Annots [11 0 R] >>";
        o[5] = "<< /Subtype /Widget /FT /Btn /T (otra) /Rect [10 150 30 170] /AS /Off /AP << /N << /Si 15 0 R /Off 15 0 R >> >> >>";
    }
    trozo v[17];
    for (int i = 0; i < 17; i++) v[i] = o[i] ? (trozo){(const uint8_t *)o[i], strlen(o[i])} : (trozo){bulto.bytes, bulto.length};
    size_t n;
    uint8_t *b = pdf_trozos(v, 17, "/Root 1 0 R", &n);
    return [NSData dataWithBytesNoCopy:b length:n];
}

static NSData *documento(int relleno) { return documentoDe(relleno, NO); }

static KVDoc *abrirDoc(NSURL *u) {
    kv_err e = KV_OK;
    int fd = open(u.fileSystemRepresentation, O_RDONLY);
    KVDoc *d = [KVDoc abrirFd:fd clave:nil como:nil error:&e];
    close(fd);
    COMPROBAR(d, "abrir: %d", e);
    return d;
}
static KVCampo *campo(NSArray<KVCampo *> *v, NSString *n) {
    for (KVCampo *c in v) if ([c.nombre isEqualToString:n]) return c;
    COMPROBAR(false, "falta el campo %s", n.UTF8String);
    return nil;
}

/* ==================== Datos ==================== */

static void formato(void) {
    COMPROBAR(KVFecha(@"D:20240131123456+01'00'").timeIntervalSince1970 == 1706700896, "fecha de PDF");
    COMPROBAR(KVFecha(@"2024-01-31T12:34:56+01:00").timeIntervalSince1970 == 1706700896, "fecha ISO");
    COMPROBAR(KVFecha(@"2024-01-31T11:34:56Z").timeIntervalSince1970 == 1706700896, "fecha en Z");
    COMPROBAR(KVFecha(@"2024") && !KVFecha(@"ayer") && !KVFecha(@"20241399") && !KVFecha(nil) && !KVFecha(@"D:"), "fechas malas");
    NSArray *e = @[@"i", NSNull.null, @"A-3"];
    COMPROBAR(KVPaginaPedida(@" a-3 ", 3, e) == 2 && KVPaginaPedida(@"2", 3, e) == 1 && KVPaginaPedida(@"4", 3, e) == -1, "página pedida");
    COMPROBAR(KVPaginaPedida(@"99999999999999", 3, nil) == -1 && KVPaginaPedida(@"", 3, nil) == -1 && KVPaginaPedida(@"0", 3, nil) == -1, "página imposible");
    COMPROBAR(KVEnlaceSeguro(@" HTTPS://a.b") && KVEnlaceSeguro(@"mailto:a@b") && !KVEnlaceSeguro(@"file:///etc") && !KVEnlaceSeguro(@"javascript:x"), "enlaces");
    COMPROBAR(KVPrimera(100, 50, 16) == 42 && KVPrimera(4, 3, 16) == 0 && KVPrimera(20, 19, 16) == 4, "primera");
}

static void formulario(KVDoc *d) {
    KVFormulario *f = [KVFormulario new];
    NSArray<KVCampo *> *v = [KVCampo leer:d.d pagina:0];
    KVCampo *nombre = campo(v, @"nombre"), *casilla = campo(v, @"casilla");
    COMPROBAR(v.count == 7 && [nombre.valor isEqualToString:@"Ana"] && nombre.rellenable, "%d campos", (int)v.count);
    [f escribir:@"Eva" en:nombre];
    COMPROBAR(f.hay && [f distinto:nombre] && [[f valor:nombre] isEqualToString:@"Eva"], "escribir");
    [f escribir:@"Ana" en:nombre];
    COMPROBAR(!f.hay && ![f distinto:nombre], "volver a lo que había no es un cambio");
    COMPROBAR([f pulsar:casilla de:v] && [f marcado:casilla] && [f pulsar:casilla de:v] && !f.hay, "casilla de ida y vuelta");
    KVCampo *a = nil, *b = nil;
    for (KVCampo *c in v) if (c.c->tipo == KV_CAMPO_RADIO) { if (c.c->marcado) b = c; else a = c; }
    COMPROBAR(a && b && ![f pulsar:b de:v] && [f pulsar:a de:v] && [f marcado:a] && ![f marcado:b] && [f distinto:b], "radios");
    /* cambiado mientras se guarda: lo nuevo sigue pendiente */
    [f escribir:@"Eva" en:nombre];
    COMPROBAR([f foto].count == 2, "foto");
    [f escribir:@"Ana" en:nombre];
    COMPROBAR(f.hay && [[f valor:nombre] isEqualToString:@"Ana"], "deshecho mientras se guarda");
    [f guardados];
    COMPROBAR(f.hay && f.cambios.count == 1 && [f.cambios[0].valor isEqualToString:@"Ana"], "queda lo de después");
    KVFormulario *g = [KVFormulario new];
    NSData *q = [NSPropertyListSerialization dataWithPropertyList:f.aLista format:NSPropertyListBinaryFormat_v1_0 options:0 error:NULL];
    [g deLista:[NSPropertyListSerialization propertyListWithData:q options:0 format:NULL error:NULL]];
    COMPROBAR([[g valor:nombre] isEqualToString:@"Ana"] && g.cambios.count == 1, "a un fichero y de vuelta");
    [g deLista:@[@1, @[], @[@"x", @1, @NO, @NO, @3]]];
    COMPROBAR(g.cambios.count == 1, "una lista estropeada no añade nada");
    KVLetra *l = [nombre componer:@"Ana"];
    COMPROBAR(l.renglones.count == 1 && l.cuerpo > 5 && l.renglones[0].ancho > 10 && l.renglones[0].ancho < nombre.ancho, "letra del campo");
}

static NSData *puntos(float x) {
    kv_punto p[] = {{x, 50}, {x + 20, 60}, {x + 40, 50}};
    return [NSData dataWithBytes:p length:sizeof(p)];
}

static void notas(KVDoc *d) {
    KVAnotaciones *a = [KVAnotaciones new];
    NSArray<KVNota *> *v = [KVNota leer:d.d pagina:0];
    COMPROBAR(v.count == 1 && v[0].clase == KV_NOTA_RESALTADO && v[0].cuadros.length == sizeof(kv_cuad), "leer");
    KVFicha *f = [a en:0 notas:v seGuarda:YES punto:en_punto(30, 195) margen:2];
    COMPROBAR(f && f.antes == v[0] && !a.hay, "tocar una sin cambiarla no es un cambio");
    COMPROBAR(![a en:0 notas:v seGuarda:YES punto:en_punto(200, 20) margen:2], "fuera");
    NSArray<KVNota *> *w = [KVNota leer:d.d pagina:1];
    COMPROBAR(w.count == 1 && w[0].num <= 0 && !w[0].cambiable && ![w[0] tocable:YES], "una bloqueada no se cambia: %d", w.count ? w[0].num : -9);
    [a cambiar:f color:KV_CLAROS[1] texto:@"otro"];
    COMPROBAR(a.hay && a.puedeDeshacer && [a deshacer] == 0 && !a.hay && [a rehacer] == 0 && a.hay, "deshacer y rehacer");
    [a borrar:f];
    COMPROBAR(![a ahora:v[0]] && ![a en:0 notas:v seGuarda:YES punto:en_punto(30, 195) margen:2], "borrada");
    [a trazar:1 color:KV_VIVOS[0] grosor:2 puntos:puntos(10)];
    [a trazar:1 color:KV_VIVOS[0] grosor:2 puntos:puntos(100)];
    COMPROBAR([a nuevas:1].count == 1 && [a nuevas:1][0].ahora.tramos.length == 2 * sizeof(int), "tramos seguidos, una anotación");
    COMPROBAR([a en:1 notas:@[] seGuarda:YES punto:en_punto(120, 60) margen:1] && ![a en:1 notas:@[] seGuarda:YES punto:en_punto(75, 80) margen:1], "se toca el trazo y no su caja");
    [a acabarDibujo];
    [a trazar:1 color:KV_VIVOS[0] grosor:2 puntos:puntos(200)];
    COMPROBAR([a nuevas:1].count == 2, "otro dibujo");
    KVAnotaciones *b = [KVAnotaciones new];
    NSData *q = [NSPropertyListSerialization dataWithPropertyList:a.aLista format:NSPropertyListBinaryFormat_v1_0 options:0 error:NULL];
    [b deLista:[NSPropertyListSerialization propertyListWithData:q options:0 format:NULL error:NULL] paginas:2];
    COMPROBAR([b nuevas:1].count == 2 && ![b ahora:v[0]], "a un fichero y de vuelta");
    [b deLista:@[@3, @[@1, @{@"caja": @[@1]}, @NO]] paginas:2];
    COMPROBAR(b.fichas.count == 3, "una lista estropeada no añade nada");
    KVAnotaciones *k = [KVAnotaciones new]; /* si el documento tiene ahora una página menos */
    [k deLista:a.aLista paginas:1];
    COMPROBAR(k.fichas.count == 1 && ![k nuevas:1].count, "las de páginas que ya no están no se recuperan: %d", (int)k.fichas.count);
}

static void busqueda(KVDoc *d) {
    KVHallazgos *h = [KVHallazgos new];
    __weak KVHallazgos *w = h;
    __block BOOL hay = NO;
    h.alEncontrar = ^{ hay |= [w leer]; };
    [h buscar:@"hola" opciones:0 en:d desde:1];
    COMPROBAR(esperar(^BOOL { return h.fin; }), "la búsqueda acaba");
    COMPROBAR(hay && h.total == 4 && h.actual.pagina == 1 && h.numero == 2, "%d resultados, en el %d", h.total, h.numero);
    COMPROBAR([h mover:1 desde:0] && h.numero == 3 && [h mover:1 desde:0] && h.numero == 0 && [h mover:-1 desde:0] && h.numero == 3, "da la vuelta");
    [h buscar:@"hola" opciones:KV_BUSCAR_MAYUSCULAS en:d desde:0];
    COMPROBAR(esperar(^BOOL { return h.fin; }) && h.total == 2 && !h.incompleta, "mayúsculas");
    [h acabar];
    COMPROBAR(!h.buscando && h.actual.pagina == -1, "acabar");
}

static void textos(KVDoc *d) {
    KVTextos *t = [[KVTextos alloc] initCon:d];
    __block int llegadas = 0;
    t.alLlegar = ^(int n) { (void)n; llegadas++; };
    const int v[] = {0, 1};
    COMPROBAR(![t pedir:v cuantas:2 actual:0], "al principio no están");
    COMPROBAR(esperar(^BOOL { return llegadas == 2; }) && [t pedir:v cuantas:2 actual:0], "llegan");
    COMPROBAR([t pagina:0].campos.count == 7 && [t pagina:0].notas.count == 1 && kv_texto_n([t texto:1]) > 20, "lo leído");
    COMPROBAR([[t campoEn:0 punto:en_punto(20, 20) margen:1].nombre isEqualToString:@"nombre"], "campo en un punto");
    [t recortar:1];
    COMPROBAR(![t pagina:0] != ![t pagina:1], "recortar");
    [t pedir:0];
    [t cerrar];
    COMPROBAR(![t pagina:0], "cerrar con una a medias");
}

static void recientes(void) {
    NSURL *c = en(@"recientes");
    KVAlmacen *a = [[KVAlmacen alloc] initEn:c];
    for (int i = 0; i < 130; i++) {
        KVReciente *x = [KVReciente new];
        x.ruta = [NSString stringWithFormat:@"/a/%d.pdf", i];
        x.nombre = x.ruta.lastPathComponent;
        x.tamano = 1000 + i;
        x.permiso = [@"p" dataUsingEncoding:NSUTF8StringEncoding];
        x.paginas = 11;
        x.pagina = 4;
        x.leida = 5;
        if (i == 3) [x.marcas alternarDe:7 a:8];
        [a apuntar:x];
    }
    dispatch_sync(KVFicheros(), ^{});
    COMPROBAR(a.visibles.count == 100 && [a.visibles[0].nombre isEqualToString:@"129.pdf"] && a.visibles[0].avance == 0.5f, "los 100 últimos: %d", (int)a.visibles.count);
    KVAlmacen *b = [[KVAlmacen alloc] initEn:c];
    COMPROBAR(b.visibles.count == 100 && [[b buscar:@"/a/3.pdf" nombre:@"" tamano:-1].marcas hayDe:7 a:8] && ![b buscar:@"/a/4.pdf" nombre:@"" tamano:-1], "de los demás, solo los marcadores");
    COMPROBAR(b.visibles[0].pagina == 4 && b.visibles[0].leida == 5, "se vuelve al sitio y se enseña la que se leía");
    COMPROBAR([[b buscar:@"/otro/50.pdf" nombre:@"50.pdf" tamano:1050].ruta isEqualToString:@"/a/50.pdf"], "por nombre y tamaño");
    KVReciente *x = [KVReciente new];
    x.ruta = @"/otro/50.pdf";
    x.nombre = @"50.pdf";
    x.tamano = 1050;
    [x.marcas alternarDe:1 a:2];
    [b apuntar:x];
    dispatch_sync(KVFicheros(), ^{});
    COMPROBAR([[b buscar:@"/a/50.pdf" nombre:@"" tamano:-1].marcas hayDe:1 a:2] && b.visibles.count == 99, "sin permiso no quita al que se puede reabrir");
    [@"basura" writeToURL:[c URLByAppendingPathComponent:@"recientes.plist"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    COMPROBAR([[KVAlmacen alloc] initEn:c].visibles.count == 0, "fichero estropeado");
    KVMarcas *m = [KVMarcas new];
    [m alternarDe:4 a:6];
    COMPROBAR([m hayDe:4 a:5] && ![m hayDe:5 a:6], "marca la primera");
    [m alternarDe:4 a:6];
    COMPROBAR(m.paginas.count == 0, "y la quita");
}

/* ==================== Guardar ==================== */

typedef struct vuelta { KVGuardar que; kv_err error; BOOL aviso; } vuelta;

static KVApertura *abrir(NSURL *u, KVAlmacen *a, const char *clave) {
    KVApertura *ap = [[KVApertura alloc] initCon:u];
    kv_err e = [ap abrir:clave ? [NSMutableData dataWithBytes:clave length:strlen(clave) + 1] : nil almacen:a];
    COMPROBAR(e == KV_OK, "abrir %s: %d", u.lastPathComponent.UTF8String, e);
    return ap;
}
static vuelta guardar(KVGuardado *g, KVApertura *ap, KVAlmacen *a, BOOL forzar) {
    __block vuelta v = {0};
    g.alGuardar = ^(KVGuardar q, kv_err e) { v = (vuelta){q, e, YES}; };
    [g guardar:ap almacen:a aunqueHayaCambiado:forzar];
    COMPROBAR(g.enMarcha, "en marcha");
    COMPROBAR(esperar(^BOOL { return v.aviso; }), "avisa al acabar");
    return v;
}
static KVGuardado *conCambios(KVDoc *d) {
    KVGuardado *g = [KVGuardado new];
    [g.formulario escribir:@"Eva" en:campo([KVCampo leer:d.d pagina:0], @"nombre")];
    [g.notas borrar:[g.notas ficha:[KVNota leer:d.d pagina:0][0]]];
    [g.notas trazar:1 color:KV_VIVOS[1] grosor:2 puntos:puntos(10)];
    return g;
}
static NSUInteger temporales(void) {
    NSString *mio = [NSString stringWithFormat:@"guardado-%d-", getpid()];
    NSUInteger n = 0;
    for (NSString *s in [NSFileManager.defaultManager contentsOfDirectoryAtPath:NSTemporaryDirectory() error:NULL]) n += [s hasPrefix:mio];
    return n;
}

static NSArray<KVNota *> *deTrazo(KVDoc *d) { /* en la segunda página, que trae además una nota bloqueada */
    return [[KVNota leer:d.d pagina:1] filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(KVNota *n, NSDictionary *b) { return n.clase == KV_NOTA_TRAZO; }]];
}
static BOOL esaHuella(KVApertura *ap, NSURL *u) {
    KVHuella h = KVHuellaDe(u);
    return h.tam > 0 && h.tam == ap.huella.tam && h.ns == ap.huella.ns;
}

static void guardarBien(KVAlmacen *a) {
    NSURL *u = en(@"bien.pdf");
    [documento(1000) writeToURL:u atomically:YES];
    KVApertura *ap = abrir(u, a, NULL);
    [ap.entrada.marcas alternarDe:1 a:2];
    COMPROBAR(ap.escribible && ap.doc.guardable && ap.entrada.permiso, "escribible");
    COMPROBAR(esaHuella(ap, u) && !ap.doc.cambiado, "la huella es la del fichero que se ha leído");
    KVGuardado *g = conCambios(ap.doc);
    __block BOOL relevado = NO;
    g.relevar = ^(KVDoc *n, dispatch_block_t hecho) { (void)n; relevado = YES; hecho(); };
    vuelta v = guardar(g, ap, a, NO);
    COMPROBAR(v.que == KVGuardadoBien && relevado && !g.hay && !g.enMarcha, "guardado: %d %d", (int)v.que, v.error);
    COMPROBAR([ap.entrada.marcas hayDe:1 a:2], "los marcadores siguen");
    COMPROBAR(esaHuella(ap, u), "la huella, la de lo guardado");
    KVDoc *d = abrirDoc(u);
    COMPROBAR([campo([KVCampo leer:d.d pagina:0], @"nombre").valor isEqualToString:@"Eva"], "el campo");
    COMPROBAR([KVNota leer:d.d pagina:0].count == 0, "la nota borrada");
    NSArray<KVNota *> *n = deTrazo(ap.doc);
    COMPROBAR(n.count == 1 && n[0].clase == KV_NOTA_TRAZO && n[0].color == KV_VIVOS[1], "el trazo");
    /* seguir con lo mismo: borrar el trazo recién guardado y deshacerlo */
    COMPROBAR([g.notas ahora:n[0]] && [g.notas deshacer] == 1 && g.hay, "deshacer lo guardado");
    COMPROBAR(guardar(g, ap, a, NO).que == KVGuardadoBien && !deTrazo(ap.doc).count, "y volver a guardar");
    COMPROBAR([g.notas deshacer] == 0 && guardar(g, ap, a, NO).que == KVGuardadoBien, "la que traía el documento se puede recuperar");
    n = [KVNota leer:ap.doc.d pagina:0];
    COMPROBAR(n.count == 1 && [n[0].texto isEqualToString:@"de antes"] && n[0].color == 0xffdb38, "igual que estaba: %06x", n.count ? n[0].color : 0);
    /* otro la cambia entre medias */
    [g.notas borrar:[g.notas ficha:n[0]]];
    NSMutableData *mas = [[NSData dataWithContentsOfURL:u] mutableCopy];
    [mas appendBytes:"\n" length:1];
    [mas writeToURL:u atomically:YES];
    COMPROBAR(guardar(g, ap, a, NO).que == KVGuardarCambiado && g.hay && [[NSData dataWithContentsOfURL:u] isEqual:mas], "cambiado por otro: no se pisa");
    COMPROBAR(guardar(g, ap, a, YES).que == KVGuardadoBien && !g.hay, "salvo que se diga");
}

static void copia(KVAlmacen *a) {
    NSURL *u = en(@"origen.pdf"), *z = en(@"copia.pdf");
    NSData *antes = documento(1000);
    [antes writeToURL:u atomically:YES];
    KVApertura *ap = abrir(u, a, NULL);
    [ap.entrada.marcas alternarDe:0 a:1];
    KVGuardado *g = conCambios(ap.doc);
    for (int vez = 0; vez < 2; vez++) {
        __block NSURL *t = nil;
        __block BOOL aviso = NO;
        g.alGuardar = ^(KVGuardar q, kv_err e) { (void)e; aviso = q == KVGuardadoBien; };
        [g prepararCopia:ap nombre:@"copia.pdf" lista:^(NSURL *x) { t = x; }];
        COMPROBAR(esperar(^BOOL { return t != nil; }) && [t.lastPathComponent isEqualToString:@"copia.pdf"], "temporal");
        if (vez == 0) { /* cancelar */
            [g llevada:nil almacen:a];
            COMPROBAR(!g.enMarcha && g.hay && ![NSFileManager.defaultManager fileExistsAtPath:t.path], "cancelar lo deja todo como estaba");
            continue;
        }
        [NSFileManager.defaultManager moveItemAtURL:t toURL:z error:NULL];
        [g llevada:z almacen:a];
        COMPROBAR(esperar(^BOOL { return aviso; }) && !g.hay && [ap.url.path isEqualToString:z.path] && [ap.nombre isEqualToString:@"copia.pdf"], "sigue en la copia");
        COMPROBAR([ap.entrada.marcas hayDe:0 a:1], "con los marcadores");
    }
    COMPROBAR([[NSData dataWithContentsOfURL:u] isEqual:antes], "el original, intacto");
}

static void cifrado(NSString *f, KVAlmacen *a) {
    NSURL *u = en(@"cifrado.pdf");
    [NSFileManager.defaultManager copyItemAtPath:f toPath:u.path error:NULL];
    KVApertura *ap = [[KVApertura alloc] initCon:u];
    COMPROBAR([ap abrir:nil almacen:a] == KV_E_CONTRASENA, "pide la contraseña");
    COMPROBAR([ap abrir:[NSMutableData dataWithBytes:"no" length:3] almacen:a] == KV_E_CONTRASENA, "mala");
    NSMutableData *c = [NSMutableData dataWithBytes:"clavé" length:7];
    COMPROBAR([ap abrir:c almacen:a] == KV_OK && ap.protegido && ((const char *)c.bytes)[0] == 0, "buena, y se borra de la memoria");
    if (!ap.doc) return;
    KVGuardado *g = [KVGuardado new];
    [g.notas anadir:[KVNota iconoEn:0 punto:en_punto(50, 50) ancho:300 alto:300 texto:@"nota"]];
    vuelta v = guardar(g, ap, a, NO);
    COMPROBAR(v.que == KVGuardadoBien && [KVNota leer:ap.doc.d pagina:0].count > 0, "guardar uno protegido, sin volver a preguntar: %d %d", (int)v.que, v.error);
    COMPROBAR([[[KVApertura alloc] initCon:u] abrir:nil almacen:a] == KV_E_CONTRASENA, "sigue protegido");
}

/* Lo que hay en su carpeta, sin la de temporales que el sistema pone en cada volumen. */
static NSArray *alLado(NSURL *u) {
    NSArray *t = [NSFileManager.defaultManager contentsOfDirectoryAtPath:u.path.stringByDeletingLastPathComponent error:NULL];
    return [t filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"SELF != '.TemporaryItems'"]];
}

/* Un fallo: el original byte a byte, sin restos, y los cambios pendientes; y la copia, en otro sitio, sale. */
static void falla(const char *que, NSURL *u, NSData *antes, KVApertura *ap, KVAlmacen *a) {
    NSUInteger t = temporales();
    NSArray *lado = alLado(u);
    KVGuardado *g = conCambios(ap.doc);
    vuelta v = guardar(g, ap, a, NO);
    COMPROBAR(v.que == KVGuardarSinSitio, "%s: tenía que fallar (%d)", que, (int)v.que);
    COMPROBAR([[NSData dataWithContentsOfURL:u] isEqual:antes], "%s: el original ha cambiado", que);
    COMPROBAR(g.hay && !g.enMarcha, "%s: los cambios siguen", que);
    COMPROBAR(temporales() == t, "%s: quedan temporales", que);
    COMPROBAR([alLado(u) isEqual:lado], "%s: quedan restos al lado", que);
    COMPROBAR(![NSFileManager.defaultManager contentsOfDirectoryAtURL:KVDiario() includingPropertiesForKeys:nil options:0 error:NULL].count, "%s: queda el diario", que);
    __block NSURL *x = nil;
    __block BOOL aviso = NO;
    g.alGuardar = ^(KVGuardar q, kv_err e) { (void)e; aviso = q == KVGuardadoBien; };
    [g prepararCopia:ap nombre:@"c.pdf" lista:^(NSURL *y) { x = y; }];
    COMPROBAR(esperar(^BOOL { return x != nil; }), "%s: la copia", que);
    NSURL *z = en([NSString stringWithFormat:@"copia-%s.pdf", que]);
    [NSFileManager.defaultManager moveItemAtURL:x toURL:z error:NULL];
    [g llevada:z almacen:a];
    COMPROBAR(esperar(^BOOL { return aviso; }) && !g.hay && [campo([KVCampo leer:ap.doc.d pagina:0], @"nombre").valor isEqualToString:@"Eva"], "%s: guardada en otro sitio", que);
}

static void fallosAlGuardar(NSURL *volumen, KVAlmacen *a) {
    NSData *antes = documento(200000);
    NSURL *c = en(@"cerrada"), *u = en(@"lectura.pdf");
    /* de solo lectura */
    [antes writeToURL:u atomically:YES];
    chmod(u.fileSystemRepresentation, 0444);
    KVApertura *ap = abrir(u, a, NULL);
    COMPROBAR(!ap.escribible, "de solo lectura no se ofrece guardar encima");
    falla("lectura", u, antes, ap, a);
    /* carpeta sin permiso y fichero sin él */
    [NSFileManager.defaultManager createDirectoryAtURL:c withIntermediateDirectories:YES attributes:nil error:NULL];
    u = [c URLByAppendingPathComponent:@"x.pdf"];
    [antes writeToURL:u atomically:YES];
    ap = abrir(u, a, NULL);
    chmod(u.fileSystemRepresentation, 0444);
    chmod(c.fileSystemRepresentation, 0555);
    falla("carpeta", u, antes, ap, a);
    /* carpeta en la que solo se puede escribir en el fichero: como los sitios de iOS que no dejan poner otro */
    chmod(u.fileSystemRepresentation, 0644);
    ap = abrir(u, a, NULL);
    KVGuardado *g = conCambios(ap.doc);
    vuelta v = guardar(g, ap, a, NO);
    COMPROBAR(v.que == KVGuardadoBien && [campo([KVCampo leer:abrirDoc(u).d pagina:0], @"nombre").valor isEqualToString:@"Eva"], "encima, donde no se puede sustituir: %d", (int)v.que);
    chmod(c.fileSystemRepresentation, 0755);
    /* abierto por otro: lo que tiene abierto no cambia */
    u = en(@"abierto.pdf");
    [antes writeToURL:u atomically:YES];
    NSFileHandle *otro = [NSFileHandle fileHandleForReadingFromURL:u error:NULL];
    ap = abrir(u, a, NULL);
    COMPROBAR(guardar(conCambios(ap.doc), ap, a, NO).que == KVGuardadoBien, "abierto por otro");
    COMPROBAR([[otro readDataToEndOfFile] isEqual:antes], "quien lo tenía abierto sigue viendo el suyo");
    /* disco lleno. Un original de bloques justos, para que lo nuevo no quepa ni escribiéndolo encima */
    antes = documento(200000);
    antes = documento(200000 + 4096 - (int)(antes.length % 4096));
    if (!volumen) {
        printf("sin volumen pequeño: no se prueba el disco lleno\n");
        return;
    }
    u = [volumen URLByAppendingPathComponent:@"lleno.pdf"];
    [antes writeToURL:u atomically:YES];
    ap = abrir(u, a, NULL);
    /* hasta llenarlo, y nunca más de 16 MB. Al cerrar, el sistema devuelve lo que había apartado de más: varias vueltas */
    NSURL *b = [volumen URLByAppendingPathComponent:@"bulto"];
    static uint8_t trozo[4096];
    memset(trozo, 7, sizeof(trozo));
    int k = 0;
    struct statfs sf = {0};
    for (int i = 0; i < 20; i++) {
        int fd = open(b.fileSystemRepresentation, O_CREAT | O_WRONLY | O_APPEND, 0644);
        while (fd >= 0 && k < 4096 && write(fd, trozo, sizeof(trozo)) > 0) k++;
        if (fd >= 0) { fsync(fd); close(fd); }
        statfs(volumen.fileSystemRepresentation, &sf);
    }
    COMPROBAR(antes.length % 4096 == 0 && k > 100 && k < 4096 && sf.f_bavail * sf.f_bsize < 100000, "%s no está lleno: %d, quedan %lld", volumen.path.UTF8String, k, (long long)(sf.f_bavail * sf.f_bsize));
    falla("lleno", u, antes, ap, a);
    /* y aunque el sitio no deje sustituir y haya que escribir encima: se deshace */
    NSURL *n = en(@"nuevo-grande.pdf");
    [documento(700000) writeToURL:n atomically:YES];
    COMPROBAR(KVEscribirEncima(n, u, KVDiario()) == KVGuardarSinSitio && [[NSData dataWithContentsOfURL:u] isEqual:antes], "encima con el disco lleno");
    unlink(b.fileSystemRepresentation);
}

/* Un corte a mitad, en otro proceso: matado al llevar escritos `tras` bytes encima del original. */
/* 7: se ha cortado donde se pedía. Con posix_spawn y no fork: en el hijo de fork, los cerrojos que tuviera otro hilo (los de
 * ASan, por ejemplo) se quedan cerrados. */
static int cortado(const char *yo, NSURL *n, NSURL *u, NSURL *diario, int tras) {
    char t[16];
    snprintf(t, sizeof(t), "%d", tras);
    char *v[] = {(char *)(uintptr_t)yo, "corte", (char *)(uintptr_t)n.fileSystemRepresentation, (char *)(uintptr_t)u.fileSystemRepresentation, (char *)(uintptr_t)diario.fileSystemRepresentation, t, NULL};
    pid_t h;
    int st = 0;
    if (posix_spawn(&h, yo, NULL, NULL, v, environ) != 0 || waitpid(h, &st, 0) != h) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static void cortes(const char *yo) {
    NSURL *u = en(@"corte.pdf"), *n = en(@"corte-nuevo.pdf"), *diario = en(@"diario");
    for (int i = 0; i < 4; i++) {
        NSData *antes = documento(900000), *despues = documento(i % 2 ? 600000 : 1200000);
        [antes writeToURL:u atomically:NO];
        [despues writeToURL:n atomically:YES];
        int c = cortado(yo, n, u, diario, i * 150000);
        COMPROBAR(c == 7, "se corta donde toca: %d", c);
        NSData *hay = [NSData dataWithContentsOfURL:u];
        COMPROBAR(![hay isEqual:antes] && ![hay isEqual:despues], "ha quedado a medias");
        COMPROBAR(KVAcabarPendientes(diario, en(@"rescate"), nil) == 1 && [[NSData dataWithContentsOfURL:u] isEqual:despues], "al arrancar, se acaba");
        COMPROBAR(KVAcabarPendientes(diario, en(@"rescate"), nil) == 0, "y no queda nada pendiente");
    }
}

static NSUInteger apuntados(NSURL *diario) { return [NSFileManager.defaultManager contentsOfDirectoryAtPath:diario.path error:NULL].count; }
/* Lo que pasa entre un corte y el arranque siguiente: que no se pise nada más nuevo ni se pierda lo que se guardaba. */
static void despuesDelCorte(const char *yo) {
    NSFileManager *f = NSFileManager.defaultManager;
    NSURL *u = en(@"d/informe 12:30.pdf"), *n = en(@"d-nuevo.pdf"), *diario = en(@"d-diario"), *rescate = en(@"d-rescate");
    [f createDirectoryAtURL:u.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:NULL];
    NSData *antes = documento(900000), *nuevo = documento(1200000), *otro = documento(1000000);
    NSMutableData *cambiado = [otro mutableCopy];
    for (NSUInteger i = 0; i < cambiado.length; i++) ((uint8_t *)cambiado.mutableBytes)[i] ^= 0x5a;
    NSMutableArray<NSString *> *v = [NSMutableArray new];
    void (^cortar)(void) = ^{
        [antes writeToURL:u atomically:NO];
        [nuevo writeToURL:n atomically:YES];
        int c = cortado(yo, n, u, diario, 300000);
        COMPROBAR(c == 7 && apuntados(diario) == 1, "cortado: %d", c);
    };
    /* otra aplicación lo escribe después */
    cortar();
    [cambiado writeToURL:u atomically:NO];
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && [[NSData dataWithContentsOfURL:u] isEqual:cambiado], "lo que ha escrito otro no se pisa");
    COMPROBAR(v.count == 1 && [[NSData dataWithContentsOfURL:[rescate URLByAppendingPathComponent:v.firstObject ?: @"-"]] isEqual:nuevo] && apuntados(diario) == 0, "y lo que se guardaba está aparte: %s", v.firstObject.UTF8String);
    [v removeAllObjects];
    /* se guarda otra vez y sale bien */
    cortar();
    [otro writeToURL:n atomically:YES];
    COMPROBAR(KVColocar(n, u, NULL, diario) == KVGuardadoBien && apuntados(diario) == 0, "un guardado bueno deja sin efecto el cortado: %d", (int)apuntados(diario));
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && [[NSData dataWithContentsOfURL:u] isEqual:otro] && !v.count, "y el fichero sigue siendo el bueno");
    /* lo mismo, escribiendo encima */
    cortar();
    [otro writeToURL:n atomically:YES];
    COMPROBAR(KVEscribirEncima(n, u, diario) == KVGuardadoBien && apuntados(diario) == 0, "encima, igual");
    /* cortado y sin poder deshacer: se dice, y al arrancar se acaba */
    [antes writeToURL:u atomically:NO];
    [nuevo writeToURL:n atomically:YES];
    KVAlEscribir = ^(int64_t e) { if (e > 200000) truncate(n.fileSystemRepresentation, 100000), chmod(u.fileSystemRepresentation, 0); };
    KVGuardar q = KVEscribirEncima(n, u, diario);
    KVAlEscribir = nil;
    chmod(u.fileSystemRepresentation, 0644);
    COMPROBAR(q == KVGuardarCortado && apuntados(diario) == 1 && KVAcabarPendientes(diario, rescate, v) == 1 && !v.count, "se dice, y al arrancar se acaba: %d", (int)q);
    NSData *hay = [NSData dataWithContentsOfURL:u];
    COMPROBAR([hay isEqual:nuevo] && apuntados(diario) == 0, "con lo que se guardaba: %d bytes", (int)hay.length);
    /* a medias, y el segundo intento falla y se deshace: lo que queda sigue a medias, y no se puede decir que esté como estaba */
    cortar();
    KVAlEscribir = ^(int64_t e) { if (e > 200000) truncate(n.fileSystemRepresentation, 100000); };
    [otro writeToURL:n atomically:YES];
    q = KVEscribirEncima(n, u, diario);
    KVAlEscribir = nil;
    COMPROBAR(q == KVGuardarCortado && KVAcabarPendientes(diario, rescate, v) == 1 && [[NSData dataWithContentsOfURL:u] isEqual:nuevo] && !v.count, "deshecho sobre otro corte: %d", (int)q);
    /* al verlo roto, alguien pone su copia de antes: es suya */
    cortar();
    [antes writeToURL:u atomically:YES];
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && [[NSData dataWithContentsOfURL:u] isEqual:antes] && v.count == 1 && apuntados(diario) == 0, "la copia repuesta no se pisa, y lo que se guardaba va aparte: %d", (int)v.count);
    [v removeAllObjects];
    /* ya no existe: se espera una semana y va aparte */
    cortar();
    [v removeAllObjects];
    [f removeItemAtURL:u error:NULL];
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && apuntados(diario) == 1 && !v.count, "si no está, se espera");
    NSURL *c = [f contentsOfDirectoryAtURL:diario includingPropertiesForKeys:nil options:0 error:NULL].firstObject;
    [[c URLByAppendingPathComponent:@"sitio"] setResourceValue:[NSDate dateWithTimeIntervalSinceNow:-8 * 86400] forKey:NSURLContentModificationDateKey error:NULL];
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && apuntados(diario) == 0 && v.count == 1, "y a la semana va aparte: %d", (int)v.count);
    COMPROBAR([KVNombreFichero(@"Informe 12/30.pdf") isEqualToString:@"Informe 12:30.pdf"], "nombres con dos puntos");
}
/* Con dos del mismo fichero, vale el último; lo que no se puede leer, espera; y un nombre que no cabe se recorta. */
static void diario(const char *yo) {
    NSFileManager *f = NSFileManager.defaultManager;
    NSURL *u = en(@"e.pdf"), *n = en(@"e-nuevo.pdf"), *diario = en(@"e-diario"), *rescate = en(@"e-rescate");
    NSData *antes = documento(900000);
    for (int i = 0; i < 6; i++) { /* el orden en que salen de la carpeta es cualquiera */
        NSData *uno = documento(1000000), *dos = documento(1100000);
        [antes writeToURL:u atomically:NO];
        [uno writeToURL:n atomically:YES];
        int x = cortado(yo, n, u, diario, 300000);
        [dos writeToURL:n atomically:YES];
        int y = cortado(yo, n, u, diario, 500000);
        COMPROBAR(x == 7 && y == 7 && apuntados(diario) == 2, "dos cortados: %d %d", x, y);
        COMPROBAR(KVAcabarPendientes(diario, rescate, nil) == 1 && [[NSData dataWithContentsOfURL:u] isEqual:dos] && apuntados(diario) == 0, "vale el último");
    }
    COMPROBAR(![f fileExistsAtPath:rescate.path], "y no se rescata nada");
    /* un error al leer no es que otro lo haya cambiado */
    NSMutableArray<NSString *> *v = [NSMutableArray new];
    [antes writeToURL:u atomically:NO];
    COMPROBAR(cortado(yo, n, u, diario, 300000) == 7, "cortado");
    NSURL *c = [f contentsOfDirectoryAtURL:diario includingPropertiesForKeys:nil options:0 error:NULL].firstObject, *w = [c URLByAppendingPathComponent:@"antes"], *z = en(@"e-antes");
    if (!c) return; /* ya se ha dicho */
    [f moveItemAtURL:w toURL:z error:NULL];
    [f createDirectoryAtURL:w withIntermediateDirectories:NO attributes:nil error:NULL]; /* se abre, y leerla da error */
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && apuntados(diario) == 1 && !v.count, "si no se puede leer, se espera");
    [f removeItemAtURL:w error:NULL];
    [f moveItemAtURL:z toURL:w error:NULL];
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 1 && [[NSData dataWithContentsOfURL:u] isEqual:[NSData dataWithContentsOfURL:n]], "y luego se acaba");
    /* nombre largo */
    u = en([[@"" stringByPaddingToLength:120 withString:@"ñ" startingAtIndex:0] stringByAppendingString:@"12345678.pdf"]);
    COMPROBAR([antes writeToURL:u atomically:NO] && cortado(yo, n, u, diario, 300000) == 7, "cortado, de nombre largo");
    [documento(5000) writeToURL:u atomically:NO];
    COMPROBAR(KVAcabarPendientes(diario, rescate, v) == 0 && v.count == 1 && strlen(v[0].fileSystemRepresentation) <= 255 && [v[0] hasSuffix:@" (recuperado).pdf"] && apuntados(diario) == 0, "se rescata: %d", (int)v.count);
    COMPROBAR([KVNombreCon(@"a", @".pdf") isEqualToString:@"a.pdf"], "el corto, entero");
    /* escribir encima, sin poder y deshecho: la siguiente vez no se culpa a otro */
    NSURL *k = en(@"e-cerrada");
    [f createDirectoryAtURL:k withIntermediateDirectories:YES attributes:nil error:NULL];
    u = [k URLByAppendingPathComponent:@"x.pdf"];
    [antes writeToURL:u atomically:NO];
    chmod(k.fileSystemRepresentation, 0555);
    KVHuella h = KVHuellaDe(u);
    KVAlEscribir = ^(int64_t e) { if (e > 200000) truncate(n.fileSystemRepresentation, 100000); };
    COMPROBAR(KVColocar(n, u, &h, diario) == KVGuardarSinSitio && [[NSData dataWithContentsOfURL:u] isEqual:antes], "no ha podido, y queda el de antes");
    KVAlEscribir = nil;
    [documento(1000000) writeToURL:n atomically:YES];
    COMPROBAR(KVColocar(n, u, &h, diario) == KVGuardadoBien, "a la segunda, sin preguntar por otro");
    chmod(k.fileSystemRepresentation, 0755);
}

/* ==================== Cambios sin guardar de antes ==================== */

static NSArray<KVRecuperable *> *hay(KVApertura *ap, NSString *propia) { return [KVRecuperable para:ap propia:propia salvo:[NSSet setWithObject:@"abierta"]]; }
static NSUInteger enSesiones(void) {
    dispatch_sync(KVColaSesiones(), ^{});
    return [NSFileManager.defaultManager contentsOfDirectoryAtPath:KVSesiones().path error:NULL].count;
}
static NSArray<KVNota *> *de(KVDoc *d, int p, kv_nota_clase k) {
    NSMutableArray *v = [NSMutableArray new];
    for (KVNota *n in [KVNota leer:d.d pagina:p]) if (n.clase == k) [v addObject:n];
    return v;
}
static void sesiones(KVAlmacen *a) {
    NSURL *u = en(@"sesion.pdf");
    [documento(1000) writeToURL:u atomically:NO];
    KVApertura *ap = abrir(u, a, NULL);
    NSArray<KVCampo *> *c = [KVCampo leer:ap.doc.d pagina:0];
    KVGuardado *g = [KVGuardado new];
    COMPROBAR([KVSesiones().path hasPrefix:carpeta.path] && [KVDiario().path hasPrefix:carpeta.path], "en su carpeta: %s", KVSesiones().path.UTF8String);
    COMPROBAR(!KVSesionDe(ap, g), "sin cambios no hay nada que apuntar");
    [g.formulario escribir:@"Eva" en:campo(c, @"nombre")];
    [g.formulario pulsar:campo(c, @"casilla") de:c];
    KVNota *vieja = [KVNota leer:ap.doc.d pagina:0][0];
    [g.notas cambiar:[g.notas ficha:vieja] color:vieja.color texto:@"cambiada"];
    [g.notas trazar:1 color:KV_VIVOS[1] grosor:2 puntos:puntos(10)];
    KVNota *medio = [KVNota iconoEn:0 punto:en_punto(50, 50) ancho:300 alto:300 texto:@"a medio escribir"];
    [g.notas borrador:medio de:nil clave:@"medio"];
    NSDictionary *s = KVSesionDe(ap, g);
    COMPROBAR([s[@"campos"] count] == 2 && [s[@"notas"] count] == 3, "lo pendiente y lo que se escribe: %d", (int)[s[@"notas"] count]);
    [g.notas borrador:nil de:nil clave:nil];
    COMPROBAR([KVSesionDe(ap, g)[@"notas"] count] == 2, "cancelado, ya no");
    /* el mismo documento: se recupera todo, y una vez */
    KVSesionEscribir(@"uno", s);
    COMPROBAR(enSesiones() == 1 && [KVSesionNombre(@"uno") isEqualToString:@"sesion.pdf"] && [KVSesionRuta(@"uno") isEqualToString:u.path], "apuntada");
    NSArray<KVRecuperable *> *v = hay(ap, nil);
    COMPROBAR(v.count == 1 && !v[0].cambiado, "la hay");
    KVGuardado *o = [KVGuardado new];
    KVCampo *nombre = campo(c, @"nombre");
    [o.formulario escribir:@"Luz" en:nombre];
    for (int i = 0; i < 2; i++) {
        [o.formulario deLista:v[0].campos];
        [o.notas deLista:v[0].notas paginas:2];
    }
    COMPROBAR([[o.formulario deLista:v[0].campos] isEqual:@[@"nombre: Eva"]] && ![o.notas deLista:v[0].notas paginas:2].count, "y se dice lo que no se ha puesto");
    COMPROBAR(o.formulario.cambios.count == 2 && o.notas.fichas.count == 3, "sin repetir: %d", (int)o.notas.fichas.count);
    COMPROBAR([[o.formulario valor:nombre] isEqualToString:@"Luz"], "lo que ya se había escrito aquí manda");
    COMPROBAR([hay(ap, nil) count] == 1 && ![KVRecuperable para:ap propia:nil salvo:[NSSet setWithObject:@"uno"]].count, "la de otra ventana no se toca");
    /* rehecho por otra aplicación: cada cosa a su sitio, y lo que no lo tiene se dice */
    [documentoDe(2000, YES) writeToURL:u atomically:NO];
    KVApertura *b = abrir(u, a, NULL);
    v = hay(b, nil);
    COMPROBAR(v.count == 1 && v[0].cambiado, "cambiado: se pregunta");
    [v[0] ajustar:b.doc.d];
    COMPROBAR(v[0].perdidos.count == 1 && [v[0].perdidos[0] isEqualToString:@"casilla"], "sin sitio: %s", [v[0].perdidos componentsJoinedByString:@","].UTF8String);
    o = [KVGuardado new];
    [o.formulario deLista:v[0].campos];
    [o.notas deLista:v[0].notas paginas:b.doc.paginas];
    COMPROBAR(guardar(o, b, a, NO).que == KVGuardadoBien && !o.hay, "se guarda");
    KVDoc *d = abrirDoc(u);
    c = [KVCampo leer:d.d pagina:0];
    COMPROBAR([campo(c, @"nombre").valor isEqualToString:@"Eva"] && [campo(c, @"a").valor isEqualToString:@"2"], "en su campo, y no en el que ahora tiene ese número: %s %s", campo(c, @"nombre").valor.UTF8String, campo(c, @"a").valor.UTF8String);
    COMPROBAR(de(d, 0, KV_NOTA_RESALTADO).count == 1 && [de(d, 0, KV_NOTA_RESALTADO)[0].texto isEqualToString:@"cambiada"], "la nota, cambiada y sin repetir");
    COMPROBAR(de(d, 1, KV_NOTA_TRAZO).count == 1 && de(d, 0, KV_NOTA_ICONO).count == 1, "lo nuevo");
    /* otra vez lo mismo: ya está todo */
    v = hay(b, nil);
    if (v.count) [v[0] ajustar:b.doc.d];
    COMPROBAR(v.count == 1 && !v[0].campos.count && !v[0].notas.count, "lo que ya está no se repite: %d", (int)v[0].notas.count);
    KVSesionEscribir(@"uno", nil);
    COMPROBAR(enSesiones() == 0, "borrada");

    /* cerrada justo después de guardar, antes de olvidar la sesión */
    for (int mas = 0; mas < 2; mas++) {
        [documento(1000) writeToURL:u atomically:NO];
        ap = abrir(u, a, NULL);
        g = conCambios(ap.doc);
        nombre = campo([KVCampo leer:ap.doc.d pagina:0], @"nombre");
        s = KVSesionDe(ap, g);
        KVSesionEscribir(@"dos", s);
        __block BOOL llamado = NO;
        g.antesDeColocar = ^(NSURL *n) {
            llamado = YES;
            KVSesionGuardando(@"dos", s, n);
        };
        NSDictionary *despues = nil;
        g.alGuardar = nil;
        if (mas) { /* con algo hecho mientras se guardaba */
            __block BOOL fin = NO;
            g.alGuardar = ^(KVGuardar q, kv_err e) { (void)e; fin = q == KVGuardadoBien; };
            [g guardar:ap almacen:a aunqueHayaCambiado:NO];
            [g.formulario escribir:@"Luz" en:nombre];
            [g.notas acabarDibujo];
            [g.notas trazar:0 color:KV_VIVOS[2] grosor:2 puntos:puntos(100)];
            despues = @{@"ruta": s[@"ruta"], @"nombre": s[@"nombre"], @"tamano": s[@"tamano"], @"ns": s[@"ns"], @"campos": [g.formulario aLista], @"notas": [g.notas aLista]};
            KVSesionEscribir(@"dos", despues);
            COMPROBAR(esperar(^BOOL { return fin; }), "guardado");
        } else {
            COMPROBAR(guardar(g, ap, a, NO).que == KVGuardadoBien, "guardado");
        }
        COMPROBAR(llamado && enSesiones() == 2, "queda la sesión y lo que se guardaba: %d", (int)enSesiones());
        b = abrir(u, a, NULL);
        v = hay(b, @"dos");
        if (!mas) {
            COMPROBAR(!v.count && enSesiones() == 0, "ya está dentro: ni se pregunta ni se repite");
            continue;
        }
        COMPROBAR(v.count == 1 && !v[0].cambiado && v[0].campos.count == 1 && v[0].notas.count == 1 && !v[0].perdidos.count, "solo lo de después: %d %d", (int)v[0].campos.count, (int)v[0].notas.count);
        o = [KVGuardado new];
        [o.formulario deLista:v[0].campos];
        [o.notas deLista:v[0].notas paginas:2];
        COMPROBAR(guardar(o, b, a, NO).que == KVGuardadoBien, "y se guarda");
        d = abrirDoc(u);
        COMPROBAR([campo([KVCampo leer:d.d pagina:0], @"nombre").valor isEqualToString:@"Luz"] && de(d, 0, KV_NOTA_TRAZO).count == 1 && de(d, 1, KV_NOTA_TRAZO).count == 1, "todo, una vez");
    }
    /* pasar de una a otra */
    KVSesionPasar(@"tres", s, @"dos");
    COMPROBAR(enSesiones() == 1 && KVSesionNombre(@"tres") && !KVSesionNombre(@"dos"), "pasada a otra: %d", (int)enSesiones());
    /* las de hace más de un mes, salvo las de ventanas que pueden volver */
    KVSesionEscribir(@"cuatro", s);
    KVSesionGuardando(@"cuatro", s, u);
    KVSesionEscribir(@"cinco", s);
    KVSesionEscribir(@"seis", s);
    COMPROBAR(enSesiones() == 5, "cinco: %d", (int)enSesiones());
    for (NSString *n in @[@"tres", @"cuatro", @"cuatro.guardando", @"cinco"])
        [[KVSesiones() URLByAppendingPathComponent:n] setResourceValue:[NSDate dateWithTimeIntervalSinceNow:-31 * 86400] forKey:NSURLContentModificationDateKey error:NULL];
    KVSesionesLimpiar([NSSet setWithObject:@"cuatro"]);
    COMPROBAR(enSesiones() == 3 && KVSesionNombre(@"cuatro") && KVSesionNombre(@"seis") && !KVSesionNombre(@"cinco"), "limpiar: %d", (int)enSesiones());
    [@"no es una lista" writeToURL:[KVSesiones() URLByAppendingPathComponent:@"siete"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    COMPROBAR(!KVSesionNombre(@"siete") && !KVSesionNombre(nil) && !KVSesionNombre(@"") && !hay(b, @"siete").firstObject.perdidos.count, "una estropeada no da nada");
}
/* Dos ventanas cerradas con cambios distintos en lo mismo: queda lo más nuevo y se dice lo otro. */
static void versiones(KVAlmacen *a) {
    NSURL *u = en(@"versiones.pdf");
    [documento(1000) writeToURL:u atomically:NO];
    KVApertura *ap = abrir(u, a, NULL);
    KVNota *n = [KVNota leer:ap.doc.d pagina:0][0];
    KVCampo *c = campo([KVCampo leer:ap.doc.d pagina:0], @"nombre");
    for (int caso = 0; caso < 3; caso++) { /* 1: la vieja la borra; 2: la nueva */
        for (int i = 0; i < 2; i++) {
            KVGuardado *g = [KVGuardado new];
            [g.formulario escribir:i ? @"Nueva" : @"Vieja" en:c];
            if (caso == i + 1) [g.notas borrar:[g.notas ficha:n]];
            else [g.notas cambiar:[g.notas ficha:n] color:n.color texto:i ? @"la nueva" : @"la vieja"];
            NSString *s = i ? @"a-nueva" : @"b-vieja";
            if (caso == 0) s = i ? @"b-nueva" : @"a-vieja";
            KVSesionEscribir(s, KVSesionDe(ap, g));
            enSesiones();
            if (!i) [[KVSesiones() URLByAppendingPathComponent:s] setResourceValue:[NSDate dateWithTimeIntervalSinceNow:-60] forKey:NSURLContentModificationDateKey error:NULL];
        }
        KVGuardado *o = [KVGuardado new];
        NSMutableArray<NSString *> *otros = [NSMutableArray new];
        NSArray<KVRecuperable *> *v = hay(ap, nil);
        for (KVRecuperable *r in v) {
            [otros addObjectsFromArray:[o.formulario deLista:r.campos]];
            [otros addObjectsFromArray:[o.notas deLista:r.notas paginas:2]];
            KVSesionEscribir(r.fichero, nil);
        }
        COMPROBAR(v.count == 2 && [[o.formulario valor:c] isEqualToString:@"Nueva"] && o.notas.fichas.count == 1, "queda lo más nuevo (%d)", caso);
        COMPROBAR([[o.notas ahora:n].texto ?: @"-" isEqualToString:caso == 2 ? @"-" : @"la nueva"], "también en la nota (%d)", caso);
        NSArray *dichos = caso == 1 ? @[@"nombre: Vieja"] : @[@"nombre: Vieja", @"la vieja"];
        COMPROBAR([otros isEqual:dichos], "y se dice lo demás (%d): %s", caso, [otros componentsJoinedByString:@" | "].UTF8String);
        COMPROBAR(enSesiones() == 0, "borradas");
    }
}
/* Cerrada justo tras colocar el fichero, y después otro lo cambia: lo que ya lleva dentro no se añade otra vez. */
static void yaPuesto(KVAlmacen *a) {
    const kv_cuad q = {{20.123f, 120.456f, 120.456f, 20.123f}, {180.333f, 180.333f, 200.777f, 200.777f}};
    NSData *cuadros = [NSData dataWithBytes:&q length:sizeof(q)];
    NSURL *u = en(@"puesto.pdf");
    [documento(1000) writeToURL:u atomically:NO];
    KVApertura *ap = abrir(u, a, NULL);
    KVGuardado *g = [KVGuardado new];
    for (kv_nota_clase k = KV_NOTA_RESALTADO; k <= KV_NOTA_TACHADO; k++) [g.notas anadir:[KVNota marca:k pagina:0 color:KV_VIVOS[1] cuadros:cuadros texto:nil]];
    for (NSString *s in @[@"tab\tulado", @"cr\r\nlf", @"sep\u2028linea", @"dos\nlineas", @"ñ é 😀"]) [g.notas anadir:[KVNota iconoEn:1 punto:en_punto(150.37f, 60.61f) ancho:300 alto:300 texto:s]];
    [g.notas trazar:1 color:KV_VIVOS[1] grosor:2 puntos:puntos(10.123f)];
    KVSesionEscribir(@"ya", KVSesionDe(ap, g));
    COMPROBAR(g.notas.fichas.count == 9 && guardar(g, ap, a, NO).que == KVGuardadoBien, "guardado");
    NSMutableData *mas = [[NSData dataWithContentsOfURL:u] mutableCopy];
    [mas appendBytes:"\n" length:1];
    [mas writeToURL:u atomically:NO];
    KVApertura *b = abrir(u, a, NULL);
    KVRecuperable *r = hay(b, nil).firstObject;
    COMPROBAR(r.cambiado && r.notas.count == 9, "se pregunta");
    [r ajustar:b.doc.d];
    COMPROBAR(!r.notas.count && !r.perdidos.count, "y no se repite nada: %d %d", (int)r.notas.count, (int)r.perdidos.count);
    KVSesionEscribir(@"ya", nil);
    /* lo que se deshizo mientras se guardaba sigue deshecho, aunque no quedara nada más */
    for (int mas1 = 0; mas1 < 2; mas1++) {
        [documento(1000) writeToURL:u atomically:NO];
        ap = abrir(u, a, NULL);
        g = [KVGuardado new];
        [g.notas trazar:1 color:KV_VIVOS[1] grosor:2 puntos:puntos(10)];
        NSDictionary *s = KVSesionDe(ap, g);
        g.antesDeColocar = ^(NSURL *x) { KVSesionGuardando(@"ya", s, x); };
        __block BOOL fin = NO;
        g.alGuardar = ^(KVGuardar x, kv_err e) { (void)e; fin = x == KVGuardadoBien; };
        [g guardar:ap almacen:a aunqueHayaCambiado:NO];
        [g.notas deshacer];
        if (mas1) [g.notas anadir:[KVNota iconoEn:0 punto:en_punto(50, 200) ancho:300 alto:300 texto:@"otra"]];
        KVSesionEscribir(@"ya", KVSesionDe(ap, g));
        COMPROBAR(esperar(^BOOL { return fin; }), "guardado");
        b = abrir(u, a, NULL);
        COMPROBAR(deTrazo(b.doc).count == 1, "el fichero lo lleva");
        r = hay(b, nil).firstObject;
        KVGuardado *o = [KVGuardado new];
        [o.notas deLista:r.notas paginas:2];
        COMPROBAR(r && !r.cambiado && guardar(o, b, a, NO).que == KVGuardadoBien, "se recupera");
        KVDoc *d = abrirDoc(u);
        COMPROBAR(!deTrazo(d).count && de(d, 0, KV_NOTA_ICONO).count == (NSUInteger)mas1, "deshecho: %d", (int)deTrazo(d).count);
        KVSesionEscribir(@"ya", nil);
    }
    COMPROBAR(enSesiones() == 0, "borrada");
}
/* Un sitio que tarda en contestar no hace esperar a los demás documentos. */
static IMP resolver;
static NSURL *resolverDespacio(id yo, SEL s, NSData *b, NSUInteger o, NSURL *r, BOOL *viejo, NSError **e) {
    NSURL *u = ((NSURL *(*)(id, SEL, NSData *, NSUInteger, NSURL *, BOOL *, NSError **))resolver)(yo, s, b, o, r, viejo, e);
    if ([u.path containsString:@"/despacio/"]) [NSThread sleepForTimeInterval:6];
    return u;
}
static void despacio(const char *yo, KVAlmacen *a) {
    NSFileManager *f = NSFileManager.defaultManager;
    NSURL *lejos = en(@"despacio/z.pdf"), *n = en(@"z-nuevo.pdf"), *diario = en(@"z-diario"), *u = en(@"cerca.pdf");
    NSURL *uno = en(@"despacio/f.pdf"), *dos = en(@"z/f.pdf");
    for (NSURL *x in @[lejos, dos]) [f createDirectoryAtURL:x.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:NULL];
    [documento(900000) writeToURL:lejos atomically:NO];
    [documento(1200000) writeToURL:n atomically:YES];
    NSData *d = documento(5000);
    [d writeToURL:uno atomically:NO];
    [d writeToURL:dos atomically:NO];
    [documento(1000) writeToURL:u atomically:NO];
    COMPROBAR(cortado(yo, n, lejos, diario, 300000) == 7, "cortado");
    KVApertura *p = abrir(uno, a, NULL), *q = abrir(dos, a, NULL), *r = abrir(u, a, NULL);
    [a apuntar:p.entrada];
    dispatch_sync(KVFicheros(), ^{});
    Method m = class_getClassMethod(NSURL.class, @selector(URLByResolvingBookmarkData:options:relativeToURL:bookmarkDataIsStale:error:));
    resolver = method_setImplementation(m, (IMP)resolverDespacio);
    NSDate *t = NSDate.date;
    [a apuntar:q.entrada]; /* recientes pregunta si es el mismo que el de allí */
    __block BOOL libre = NO;
    dispatch_async(KVFicheros(), ^{ libre = YES; });
    KVGuardado *g = conCambios(r.doc);
    NSDictionary *s = KVSesionDe(r, g);
    KVSesionEscribir(@"cerca", s);
    g.antesDeColocar = ^(NSURL *x) { KVSesionGuardando(@"cerca", s, x); };
    COMPROBAR(guardar(g, r, a, NO).que == KVGuardadoBien && !hay(abrir(u, a, NULL), @"cerca").count, "guardar y abrir otro");
    COMPROBAR(KVColocar(n, u, NULL, diario) == KVGuardadoBien && apuntados(diario) == 1, "sin ir a buscar lo que quedó a medias allí");
    double tarda = -t.timeIntervalSinceNow;
    COMPROBAR(!libre && tarda < 5, "sin esperarlo: %.1f s", tarda);
    dispatch_sync(KVFicheros(), ^{});
    method_setImplementation(m, resolver);
    COMPROBAR(-t.timeIntervalSinceNow > 5.5, "y de verdad tardaba");
}
static void firmas(NSURL *datos) {
    NSArray<KVFirma *> *(^de)(NSString *) = ^(NSString *n) {
        KVDoc *d = abrirDoc([datos URLByAppendingPathComponent:n]);
        return d ? [KVFirma leer:d.d] : nil;
    };
    NSString *(^dato)(KVFirma *, NSString *) = ^NSString *(KVFirma *f, NSString *k) {
        for (NSArray<NSString *> *x in f.datos) if ([x[0] isEqualToString:k]) return x[1];
        return nil;
    };
    KVFirma *f = de(@"rsa.pdf").firstObject;
    COMPROBAR(f.estado == KV_FIRMA_CUADRA && [f.titulo isEqualToString:@"f_firma_bien"] && [f.texto isEqualToString:@"f_firma_bien_texto"], "cuadra: %s", f.titulo.UTF8String);
    COMPROBAR(f.titular == KVDesconocida && dato(f, @"f_titular").length && [dato(f, @"f_autoridad") isEqualToString:@"f_desconocida"], "pero de una autoridad que el sistema no conoce: %d", (int)f.titular);
    for (NSString *n in @[@"mal_contenido.pdf", @"mal_firma.pdf", @"mal_impostor.pdf"]) {
        f = de(n).firstObject;
        COMPROBAR(f && f.estado != KV_FIRMA_CUADRA && f.titular == KVSinComprobar && !dato(f, @"f_titular"), "%s: ni cuadra ni se dice de quién parece", n.UTF8String);
    }
    f = de(@"ampliada.pdf").firstObject;
    COMPROBAR(f.estado == KV_FIRMA_CUADRA && [f.titulo isEqualToString:@"f_firma_antes"], "se añadió algo después: %s", f.titulo.UTF8String);
    f = de(@"sellada.pdf").firstObject;
    COMPROBAR((f.marcas & KV_FIRMA_SELLO_TIEMPO) && f.sello == KVDesconocida && [dato(f, @"f_autoridad") isEqualToString:@"f_desconocida"] && dato(f, @"f_autoridad_sello"), "un sello de cualquiera no acredita la fecha: %d", (int)f.sello);
    f = de(@"sello.pdf").lastObject; /* detrás de una firma, que ya no llega al final */
    COMPROBAR([f.titulo isEqualToString:@"f_sello_bien"] && !dato(f, @"f_titular") && dato(f, @"f_sellador"), "solo sello: %s", f.titulo.UTF8String);
    f = de(@"certifica.pdf").firstObject;
    COMPROBAR([f.clase isEqualToString:@"f_certificacion"] && [dato(f, @"f_permite") hasPrefix:@"f_permite_"], "certificación");
    COMPROBAR([dato(de(@"autofirmada.pdf").firstObject, @"f_certificado") isEqualToString:@"f_autofirmado"], "autofirmada");
    COMPROBAR(de(@"dos.pdf").count == 2, "dos firmas");
    COMPROBAR(de(@"vacia.pdf").firstObject.estado == KV_FIRMA_NO_CUADRA, "sin nada dentro no cuadra");
}

/* Dos ficheros que solo se parecen no son el mismo; uno que se ha movido, sí. */
static void parecidos(void) {
    NSFileManager *f = NSFileManager.defaultManager;
    KVAlmacen *a = [[KVAlmacen alloc] initEn:en(@"parecidos")];
    NSURL *u[3] = {en(@"uno/factura.pdf"), en(@"dos/factura.pdf"), en(@"tres/factura.pdf")};
    for (int i = 0; i < 3; i++) [f createDirectoryAtURL:u[i].URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:NULL];
    for (int i = 0; i < 2; i++) {
        [documento(5000) writeToURL:u[i] atomically:NO];
        KVApertura *p = [[KVApertura alloc] initCon:u[i]];
        COMPROBAR([p abrir:nil almacen:a] == KV_OK, "abre");
        if (i == 0) [p.entrada.marcas alternarDe:0 a:1];
        else COMPROBAR(!p.entrada.marcas.paginas.count, "sin los marcadores del otro");
        [a apuntar:p.entrada];
        dispatch_sync(KVFicheros(), ^{});
    }
    COMPROBAR(a.visibles.count == 2, "los dos en recientes: %d", (int)a.visibles.count);
    [f moveItemAtURL:u[0] toURL:u[2] error:NULL];
    KVApertura *p = [[KVApertura alloc] initCon:u[2]];
    COMPROBAR([p abrir:nil almacen:a] == KV_OK && [p.entrada.marcas hayDe:0 a:1], "el que se ha movido conserva los suyos");
    [a apuntar:p.entrada];
    dispatch_sync(KVFicheros(), ^{});
    COMPROBAR(a.visibles.count == 2, "y no sale dos veces: %d", (int)a.visibles.count);
}

/* ==================== Avisos de poca memoria ==================== */

/* El sistema los manda en cualquier momento: soltar lo guardado mientras se dibuja y se lee no puede cambiar un solo punto.
 * La página repite dos formularios translúcidos y un sombreado, que el motor guarda ya dibujados. */
static void pocaMemoria(void) {
    enum { LADO = 200, VUELTAS = 60 };
    static char forma[] = "<< /Type /XObject /Subtype /Form /BBox [0 0 60 60] /Group << /S /Transparency /I true >> /Resources << /ExtGState << /G << /ca 0.5 >> >> "
        "/Shading << /S << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 60 60] /Function << /FunctionType 2 /Domain [0 1] /C0 [1 0 0] /C1 [0 0 1] /N 1 >> >> >> >> /Length 47 >>\n"
        "stream\n/G gs /S sh 0 1 0 rg 10 10 40 40 re f 5 5 9 9 re f\nendstream";
    NSMutableString *q = [NSMutableString new];
    for (int i = 0; i < 24; i++) [q appendFormat:@"q %.1f 0 0 %.1f %d %d cm /X Do Q\n", 1 + i % 3 * 0.5, 1 + i % 2 * 0.5, i % 6 * 50, i / 6 * 70];
    NSString *pagina = [NSString stringWithFormat:@"<< /Length %lu >>\nstream\n%@endstream", (unsigned long)q.length, q];
    const char *o[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 300 300] /Resources << /XObject << /X 6 0 R >> >> >>",
        "<< /Type /Page /Parent 2 0 R /Contents 5 0 R >>", "<< /Type /Page /Parent 2 0 R /Contents 5 0 R /Rotate 90 >>", pagina.UTF8String, forma};
    trozo v[6];
    for (int i = 0; i < 6; i++) v[i] = (trozo){(const uint8_t *)o[i], strlen(o[i])};
    size_t n;
    uint8_t *b = pdf_trozos(v, 6, "/Root 1 0 R", &n);
    NSURL *u = en(@"memoria.pdf");
    [[NSData dataWithBytesNoCopy:b length:n] writeToURL:u atomically:NO];
    KVDoc *d = abrirDoc(u);
    if (!d) return;
    NSData *(^pintar)(int, int) = ^NSData *(int p, int hilos) {
        NSMutableData *x = [NSMutableData dataWithLength:LADO * LADO * 4];
        kv_pintar r = {.pagina = p, .ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = hilos};
        return kv_doc_pintar(d.d, &r, x.mutableBytes, LADO * 4) == 0 ? x : nil;
    };
    NSArray<NSData *> *bien = @[pintar(0, 1) ?: NSData.data, pintar(1, 1) ?: NSData.data];
    COMPROBAR(bien[0].length && ![bien[0] isEqual:bien[1]] && memcmp(bien[0].bytes, (const char *)bien[0].bytes + 4, LADO * 4), "se dibuja algo");
    __block _Atomic int malas = 0, quedan = 3;
    dispatch_group_t g = dispatch_group_create();
    dispatch_queue_t c = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    for (int h = 0; h < 2; h++) dispatch_group_async(g, c, ^{
        for (int i = 0; i < VUELTAS; i++) @autoreleasepool { if (![pintar((i + h) % 2, 1 + i % 2) isEqual:bien[(NSUInteger)((i + h) % 2)]]) malas++; }
        quedan--;
    });
    dispatch_group_async(g, c, ^{
        for (int i = 0; i < VUELTAS; i++) kv_texto_soltar(kv_doc_texto(d.d, i % 2));
        quedan--;
    });
    __block int avisos = 0;
    dispatch_group_async(g, c, ^{
        for (; atomic_load(&quedan) > 0; avisos++) {
            kv_doc_soltar_memoria(d.d);
            usleep(200);
        }
    });
    dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
    COMPROBAR(malas == 0 && avisos > 10, "%d dibujos distintos con %d avisos", malas, avisos);
}

/* ==================== Desplazamiento ==================== */

static double inercia(double v, double dt, double *segundos) { /* cuánto recorre, a ese ritmo de fotogramas */
    kvf_eje e = {0};
    double x = 0, t = 0;
    if (!kvf_soltar(&e, v, 20)) return 0;
    for (; e.fase == KVF_INERCIA && t < 60; t += dt) x += kvf_paso(&e, dt);
    *segundos = t;
    return x;
}
static void fisica(void) {
    const double L = 2000;
    double antes = 0;
    COMPROBAR(kvf_goma(0, L) == 0, "sin tirar, nada");
    for (double b = 1; b < 1e7; b *= 1.5) {
        double g = kvf_goma(b, L);
        COMPROBAR(g > antes && g < L && g < b, "la goma cede cada vez menos y nunca más que la ventana: %g -> %g", b, g);
        COMPROBAR(fabs(kvf_goma(-b, L) + g) < 1e-9 * L, "igual hacia los dos lados");
        antes = g;
    }
    kvf_eje e = {0};
    kvf_tomar(&e, L);
    double resto = kvf_arrastrar(&e, 100, L);
    COMPROBAR(resto == 100, "sin estirar, todo mueve el documento");
    kvf_sobra(&e, resto, L);
    COMPROBAR(e.tira > 0 && e.tira < 100, "al final se estira menos que el dedo: %g", e.tira);
    double a = kvf_arrastrar(&e, -130, L);
    COMPROBAR(fabs(a + 30) < 1e-6 && fabs(e.tira) < 1e-6, "al volver, primero se afloja y el resto mueve: %g, queda %g", a, e.tira);

    double t60, t120, t7, x60 = inercia(5000, 1 / 60.0, &t60), x120 = inercia(5000, 1 / 120.0, &t120), x7 = inercia(5000, 0.07, &t7), tn, xn = inercia(-5000, 1 / 120.0, &tn);
    COMPROBAR(fabs(x60 - x120) < 5 && fabs(x7 - x120) < 5, "la inercia no depende de los fotogramas por segundo: %g %g %g", x60, x120, x7);
    COMPROBAR(fabs(x120 + xn) < 1e-6, "igual hacia los dos lados");
    COMPROBAR(x120 > 5000 * 0.4995 * 0.95 && x120 < 5000 * 0.4995 * 1.02, "la de UIScrollView: %g", x120);
    COMPROBAR(t120 > 1 && t120 < 4, "y acaba: %g s", t120);
    e = (kvf_eje){0};
    COMPROBAR(!kvf_soltar(&e, 5, 20) && e.fase == KVF_QUIETO, "despacio se queda quieto");

    for (double v = -9000; v <= 9000; v += 3000) { /* choque con el borde a toda velocidad */
        if (v == 0) continue;
        e = (kvf_eje){0};
        kvf_soltar(&e, v, 20);
        kvf_paso(&e, 1 / 120.0);
        kvf_choque(&e);
        double peor = 0, t = 0;
        BOOL cruza = NO;
        for (; e.fase == KVF_MUELLE && t < 5; t += 1 / 120.0) {
            COMPROBAR(kvf_paso(&e, 1 / 120.0) == 0, "en el rebote el documento no se mueve");
            peor = MAX(peor, fabs(e.tira));
            cruza |= e.tira * v < -1e-6;
        }
        COMPROBAR(e.fase == KVF_QUIETO && e.tira == 0 && t < 1.5, "vuelve al borde: %g s", t);
        COMPROBAR(peor > 0 && peor < L / 2 && !cruza, "pasa algo y no oscila: %g", peor);
    }
    e = (kvf_eje){0};
    kvf_soltar(&e, 6000, 20);
    kvf_choque(&e);
    kvf_paso(&e, 0.05);
    double tira = e.tira;
    kvf_tomar(&e, L);
    COMPROBAR(e.fase == KVF_QUIETO && fabs(e.tira - tira) < 1e-6, "el dedo lo para donde está: %g %g", tira, e.tira);
    kvf_arrastrar(&e, 0, L);
    COMPROBAR(fabs(e.tira - tira) < 1e-6, "y no da un salto: %g %g", tira, e.tira);
    kvf_eje raros[] = {{0}, {0}};
    kvf_soltar(&raros[0], 1e9, 20);
    COMPROBAR(isfinite(kvf_paso(&raros[0], 1e6)) && raros[0].fase == KVF_QUIETO, "una pausa enorme no lo rompe");
    kvf_soltar(&raros[1], 3000, 20);
    COMPROBAR(kvf_paso(&raros[1], 0) == 0, "sin tiempo no se mueve");

    COMPROBAR(kvf_curva(0) == 0 && kvf_curva(1) == 1, "la animación empieza y acaba donde debe");
    for (double x = 0; x < 1; x += 0.05) COMPROBAR(kvf_curva(x + 0.05) > kvf_curva(x) && kvf_curva(x + 0.05) - kvf_curva(x) < 0.5, "sin saltos ni vueltas atrás");
    double f = kvf_foco(300, 500, 2);
    COMPROBAR(fabs(f + (300 - f) * 2 - 500) < 1e-9, "el punto acaba donde se pide: %g", f);
}

/* El fichero, con la «ñ» de su nombre en el disco en un carácter o en dos. Su URL la da así, y la que sale de un permiso, a veces
 * de la otra manera. */
static NSURL *conEne(NSString *dir, BOOL dos, NSData *d) {
    NSString *b = @"informe a\u00f1o.pdf";
    NSURL *c = en(dir);
    [NSFileManager.defaultManager createDirectoryAtURL:c withIntermediateDirectories:YES attributes:nil error:NULL];
    b = dos ? b.decomposedStringWithCanonicalMapping : b.precomposedStringWithCanonicalMapping;
    char ruta[PATH_MAX];
    snprintf(ruta, sizeof(ruta), "%s/%s", c.fileSystemRepresentation, b.UTF8String);
    int fd = open(ruta, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    COMPROBAR(fd >= 0 && write(fd, d.bytes, d.length) == (ssize_t)d.length, "crear %s", ruta);
    close(fd);
    return [NSFileManager.defaultManager contentsOfDirectoryAtURL:c includingPropertiesForKeys:nil options:0 error:NULL].firstObject;
}
static NSURL *porPermiso(NSURL *u) {
    return [NSURL URLByResolvingBookmarkData:[u bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:NULL] options:0 relativeToURL:nil bookmarkDataIsStale:NULL error:NULL];
}
static void acentos(const char *yo, KVAlmacen *a) {
    for (int dos = 0; dos < 2; dos++) {
        /* recientes: tras guardar, por el permiso */
        NSURL *u = conEne([NSString stringWithFormat:@"ene-r%d", dos], dos, documento(1000)), *w = porPermiso(u);
        KVApertura *ap = abrir(u, a, NULL);
        [ap.entrada.marcas alternarDe:1 a:2];
        [a apuntar:ap.entrada];
        dispatch_sync(KVFicheros(), ^{});
        NSUInteger habia = a.visibles.count;
        COMPROBAR(guardar(conCambios(ap.doc), ap, a, NO).que == KVGuardadoBien, "guardar con eñe");
        KVApertura *b = abrir(w, a, NULL);
        [a apuntar:b.entrada];
        dispatch_sync(KVFicheros(), ^{});
        COMPROBAR([b.entrada.marcas hayDe:1 a:2] && a.visibles.count == habia, "eñe %d: el mismo reciente, con sus marcadores: %d de %d", dos, (int)a.visibles.count, (int)habia);
        /* cambios sin guardar, y otro lo cambia */
        u = conEne([NSString stringWithFormat:@"ene-s%d", dos], dos, documento(1000));
        w = porPermiso(u);
        ap = abrir(u, a, NULL);
        KVSesionEscribir(@"ene", KVSesionDe(ap, conCambios(ap.doc)));
        int fd = open(u.fileSystemRepresentation, O_WRONLY | O_APPEND);
        COMPROBAR(write(fd, "\n", 1) == 1, "añadir");
        close(fd);
        COMPROBAR(hay(abrir(u, a, NULL), nil).count == 1 && hay(abrir(w, a, NULL), nil).count == 1, "eñe %d: se ofrecen los cambios se abra como se abra", dos);
        KVSesionEscribir(@"ene", nil);
        /* un guardado cortado y otro bueno por la otra URL */
        for (int i = 0; i < 2; i++) {
            u = conEne([NSString stringWithFormat:@"ene-c%d%d", dos, i], dos, documento(900000));
            NSURL *x = i ? u : porPermiso(u), *n = en(@"ene-nuevo.pdf"), *diario = en(@"ene-diario");
            [documento(1200000) writeToURL:n atomically:YES];
            COMPROBAR(cortado(yo, n, i ? porPermiso(u) : u, diario, 300000) == 7, "cortado");
            COMPROBAR(KVEscribirEncima(n, x, diario) == KVGuardadoBien && apuntados(diario) == 0, "eñe %d: el guardado bueno deja sin efecto el cortado", dos);
        }
    }
}
/* Quien tiene el fichero no contesta nunca. */
@interface Callado : NSObject <NSFilePresenter>
@property (nonatomic, copy) NSURL *presentedItemURL;
@property (nonatomic, strong) NSOperationQueue *presentedItemOperationQueue;
@end
@implementation Callado
- (void)relinquishPresentedItemToWriter:(void (^)(void (^)(void)))w { (void)w; }
@end
static void callado(KVAlmacen *a) {
    NSURL *u = en(@"callado.pdf");
    NSData *d = documento(1000);
    [d writeToURL:u atomically:NO];
    KVApertura *ap = abrir(u, a, NULL);
    KVGuardado *g = conCambios(ap.doc);
    Callado *q = [Callado new];
    q.presentedItemURL = u;
    q.presentedItemOperationQueue = [NSOperationQueue new];
    [NSFileCoordinator addFilePresenter:q];
    double espera = KVEsperaSitio;
    KVEsperaSitio = 0.5;
    vuelta r = guardar(g, ap, a, NO);
    KVEsperaSitio = espera;
    [NSFileCoordinator removeFilePresenter:q];
    COMPROBAR(r.que == KVGuardarSinSitio && !g.enMarcha && g.hay && [[NSData dataWithContentsOfURL:u] isEqual:d], "si no contesta se deja, sin tocar nada: %d", (int)r.que);
    COMPROBAR(guardar(g, ap, a, NO).que == KVGuardadoBien, "y cuando ya contesta, se guarda");
}

/* En un iPhone no están las fuentes de macOS en su sitio, pero el simulador ve las del Mac. Con esto el motor y el núcleo, que van dentro
 * de este programa, no las encuentran; CoreText, que está fuera, no se entera. */
static _Atomic bool sinFuentes;
static _Atomic int negadas;
int open(const char *ruta, int modo, ...) {
    static int (*suya)(const char *, int, ...);
    if (!suya) suya = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
    if (sinFuentes && strncmp(ruta, "/System/Library/Fonts/", 22) == 0) {
        negadas++;
        errno = ENOENT;
        return -1;
    }
    va_list v;
    va_start(v, modo);
    int permisos = modo & O_CREAT ? va_arg(v, int) : 0;
    va_end(v);
    return suya(ruta, modo, permisos);
}
/* Un PDF chino, japonés o coreano que no lleva su letra: en iOS el motor no conoce ninguna, y la da CoreText. Una línea por escritura
 * y estilo, y a la derecha una japonesa en vertical. */
static void asia(void) {
    static const struct { const char *cuales, *cmap, *orden, *texto; } L[] = {
        {"HeiseiKakuGo-W5", "UniJIS-UTF16-H", "Japan1", "65E5672C8A9E3042"}, {"HeiseiMin-W3,Bold", "UniJIS-UTF16-H", "Japan1", "65E5672C8A9E3042"},
        {"STSong-Light", "UniGB-UTF16-H", "GB1", "4E2D658795E88BED"}, {"STHeiti-Regular,Bold", "UniGB-UTF16-H", "GB1", "4E2D658795E88BED"},
        {"MSung-Light", "UniCNS-UTF16-H", "CNS1", "7E419AD49580865F"}, {"MHei-Medium,Bold", "UniCNS-UTF16-H", "CNS1", "7E419AD49580865F"},
        {"HYSMyeongJo-Medium", "UniKS-UTF16-H", "Korea1", "D55CAE00C5B4B9D0"}, {"HYGoThic-Medium,Bold", "UniKS-UTF16-H", "Korea1", "D55CAE00C5B4B9D0"},
        {"HeiseiKakuGo-W5", "UniJIS-UTF16-V", "Japan1", "65E5672C30FC3001"},
    };
    enum { N = 9, LADO = 400 };
    NSMutableArray<NSString *> *o = [@[@"<< /Type /Catalog /Pages 2 0 R >>", @"<< /Type /Pages /Kids [3 0 R] /Count 1 >>"] mutableCopy];
    NSMutableString *f = [NSMutableString new], *t = [NSMutableString new];
    for (int i = 0; i < N; i++) {
        int n = 5 + 2 * i;
        [f appendFormat:@"/F%d %d 0 R ", i, n];
        if (i < N - 1) [t appendFormat:@"BT /F%d 30 Tf 10 %d Td <%s> Tj ET\n", i, 360 - 40 * i, L[i].texto];
        else [t appendFormat:@"BT /F%d 30 Tf 300 380 Td <%s> Tj ET\n", i, L[i].texto];
    }
    [o addObject:[NSString stringWithFormat:@"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 400 400] /Contents 4 0 R /Resources << /Font << %@>> >> >>", f]];
    [o addObject:[NSString stringWithFormat:@"<< /Length %d >>\nstream\n%@\nendstream", (int)t.length, t]];
    for (int i = 0; i < N; i++) {
        [o addObject:[NSString stringWithFormat:@"<< /Type /Font /Subtype /Type0 /BaseFont /%s /Encoding /%s /DescendantFonts [%d 0 R] >>", L[i].cuales, L[i].cmap, 6 + 2 * i]];
        [o addObject:[NSString stringWithFormat:@"<< /Type /Font /Subtype /CIDFontType0 /BaseFont /%s /CIDSystemInfo << /Registry (Adobe) /Ordering (%s) /Supplement 2 >> /DW 1000 >>", L[i].cuales, L[i].orden]];
    }
    NSUInteger n = o.count;
    trozo v[4 + 2 * N];
    for (NSUInteger i = 0; i < n; i++) v[i] = (trozo){(const uint8_t *)o[i].UTF8String, strlen(o[i].UTF8String)};
    size_t largo;
    uint8_t *b = pdf_trozos(v, (int)n, "/Root 1 0 R", &largo);
    NSData *x = [NSData dataWithBytesNoCopy:b length:largo];
    sinFuentes = true;
    for (int con = 0; con < 2; con++) {
        if (con) KVLetrasDelSistema();
        NSURL *u = en(@"asia.pdf");
        [x writeToURL:u atomically:YES];
        KVDoc *d = abrirDoc(u);
        if (!d) return;
        NSMutableData *px = [NSMutableData dataWithLength:LADO * LADO * 4];
        kv_pintar r = {.ancho = LADO, .alto = LADO, .w = LADO, .h = LADO, .hilos = 2};
        COMPROBAR(kv_doc_pintar(d.d, &r, px.mutableBytes, LADO * 4) == 0, "pintar");
        const uint8_t *p = px.bytes;
        int tinta[N] = {0};
        for (int y = 0; y < LADO; y++) for (int k = 0; k < LADO; k++) if (p[4 * (y * LADO + k)] < 128) {
            if (k >= 260) tinta[N - 1]++;
            else if (y >= 10 && y < 10 + 40 * (N - 1)) tinta[(y - 10) / 40]++;
        }
        printf("asia, %s CoreText:", con ? "con" : "sin");
        for (int i = 0; i < N; i++) printf(" %d", tinta[i]);
        printf("; faltan %u\n", kv_doc_sin_letra(d.d));
        if (!con) {
            COMPROBAR(negadas && kv_doc_sin_letra(d.d) && !tinta[0] && !tinta[2] && !tinta[4] && !tinta[6], "sin las de macOS y sin CoreText no puede haberlas");
            continue;
        }
        COMPROBAR(kv_doc_sin_letra(d.d) == 0, "faltan letras: %u", kv_doc_sin_letra(d.d));
        for (int i = 0; i < N; i++) COMPROBAR(tinta[i] > 300 && tinta[i] < 3000, "%s %s: %d puntos", L[i].orden, L[i].cuales, tinta[i]);
        for (int i = 0; i < 4; i++) COMPROBAR(tinta[2 * i + 1] > tinta[2 * i], "%s, la negrita: %d y %d", L[2 * i].orden, tinta[2 * i], tinta[2 * i + 1]);
        NSString *a = NSProcessInfo.processInfo.environment[@"KV_ASIA"]; /* para verlo */
        if (a) {
            CGColorSpaceRef c = CGColorSpaceCreateDeviceRGB();
            CGContextRef g = CGBitmapContextCreate(px.mutableBytes, LADO, LADO, 8, LADO * 4, c, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
            CGImageRef m = CGBitmapContextCreateImage(g);
            CGImageDestinationRef w = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:a], CFSTR("public.png"), 1, NULL);
            CGImageDestinationAddImage(w, m, NULL);
            COMPROBAR(CGImageDestinationFinalize(w), "%s", a.UTF8String);
            CFRelease(w), CGImageRelease(m), CGContextRelease(g), CGColorSpaceRelease(c);
        }
    }
    sinFuentes = false;
}

int main(int c, char **v) {
    @autoreleasepool {
        if (c == 6 && strcmp(v[1], "corte") == 0) {
            int64_t tras = atoll(v[5]);
            KVAlEscribir = ^(int64_t n) { if (n > tras) _exit(7); };
            KVEscribirEncima([NSURL fileURLWithPath:@(v[2])], [NSURL fileURLWithPath:@(v[3])], [NSURL fileURLWithPath:@(v[4])]);
            return 1;
        }
        carpeta = [[NSURL fileURLWithPath:NSTemporaryDirectory()].URLByResolvingSymlinksInPath URLByAppendingPathComponent:[@"kv-logica-" stringByAppendingString:NSUUID.UUID.UUIDString]];
        [NSFileManager.defaultManager createDirectoryAtURL:carpeta withIntermediateDirectories:YES attributes:nil error:NULL];
        setenv("CFFIXED_USER_HOME", carpeta.fileSystemRepresentation, 1); /* ni sesiones ni diario en los de quien prueba */
        KVPrepararMotor(nil);
        KVAlmacen *a = [[KVAlmacen alloc] initEn:en(@"almacen")];
        NSURL *u = en(@"doc.pdf");
        [documento(1000) writeToURL:u atomically:YES];
        @autoreleasepool {
            KVDoc *d = abrirDoc(u);
            if (d) {
                formato();
                formulario(d);
                notas(d);
                textos(d);
                busqueda(d);
            }
        }
        fisica();
        recientes();
        guardarBien(a);
        copia(a);
        if (c > 1) cifrado(@(v[1]), a);
        if (c > 1) firmas([[NSURL fileURLWithPath:@(v[1])].URLByDeletingLastPathComponent URLByAppendingPathComponent:@"firmas"]);
        fallosAlGuardar(c > 2 ? [NSURL fileURLWithPath:@(v[2])] : nil, a);
        parecidos();
        pocaMemoria();
        sesiones(a);
        for (NSString *n in [NSFileManager.defaultManager contentsOfDirectoryAtPath:KVSesiones().path error:NULL]) [NSFileManager.defaultManager removeItemAtURL:[KVSesiones() URLByAppendingPathComponent:n] error:NULL];
        versiones(a);
        yaPuesto(a);
        despacio(v[0], a);
        despuesDelCorte(v[0]);
        diario(v[0]);
        cortes(v[0]);
        acentos(v[0], a);
        callado(a);
        asia();
        dispatch_barrier_sync(KVCierre(), ^{});
        [NSFileManager.defaultManager removeItemAtURL:carpeta error:NULL];
    }
    printf("logica: %d fallos\n", fallos);
    return fallos != 0;
}
