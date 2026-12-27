/* SPDX-License-Identifier: AGPL-3.0-only */
/* Cerrar una ventana con las miniaturas a la vista, recién llegada a otra página, y abrir otra: AppKit puede colocar una vez más la
 * cerrada, y su lista no debe pedir nada del documento, que ya no está. No pasa todas las veces: se repite. */
#import "KVDocumento.h"
#import "KVLateral.h"
#import "KVVentana.h"
#import <objc/runtime.h>

/* lo que pone main.m */
void KVTrasPrimerFotograma(void (^hacer)(void)) { (void)hacer; }
void KVPrimerFotogramaListo(void) {}
BOOL KVSaliendo(void) { return NO; }

enum { PAGINAS = 100, VUELTAS = 6 };

/* La última página es de otra forma. */
static void pdf(NSURL *u) {
    NSMutableString *s = [NSMutableString stringWithString:@"%PDF-1.4\n"];
    NSMutableArray<NSString *> *objetos = [NSMutableArray new];
    NSMutableString *hijas = [NSMutableString new];
    for (int i = 0; i < PAGINAS; i++) [hijas appendString:i < PAGINAS - 1 ? @"3 0 R " : @"4 0 R"];
    [objetos addObject:@"<< /Type /Catalog /Pages 2 0 R >>"];
    [objetos addObject:[NSString stringWithFormat:@"<< /Type /Pages /Count %d /Kids [%@] >>", PAGINAS, hijas]];
    [objetos addObject:@"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] >>"];
    [objetos addObject:@"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 800 400] >>"];
    NSMutableString *tabla = [NSMutableString stringWithString:@"xref\n0 5\n0000000000 65535 f \n"];
    for (NSUInteger i = 0; i < objetos.count; i++) {
        [tabla appendFormat:@"%010lu 00000 n \n", (unsigned long)s.length];
        [s appendFormat:@"%lu 0 obj\n%@\nendobj\n", (unsigned long)i + 1, objetos[i]];
    }
    NSUInteger x = s.length;
    [s appendFormat:@"%@trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n%lu\n%%%%EOF\n", tabla, (unsigned long)x];
    if (![s writeToURL:u atomically:YES encoding:NSASCIIStringEncoding error:NULL]) abort();
}

static void girar(double s) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:s]]; }

static KVDocumento *abrir(NSURL *u) {
    KVDocumento *d = [[KVDocumento alloc] initWithContentsOfURL:u ofType:@"com.adobe.pdf" error:NULL];
    if (!d) abort();
    for (float w = 0; w != 800; girar(0.001)) kv_doc_tam(d.fichero.doc, PAGINAS - 1, &w, NULL); /* ya medida */
    [d makeWindowControllers];
    [d.ventana.window setContentSize:NSMakeSize(1100, 900)];
    [d.ventana performSelector:@selector(verMiniaturas:) withObject:nil];
    [d.ventana.window.contentView layoutSubtreeIfNeeded];
    return d;
}

static int antes, tras; /* las celdas que pide la lista de la ventana, abierta y ya cerrada */
static const void *cerrada;
static NSView *(*pedir)(id, SEL, NSTableView *, NSTableColumn *, NSInteger);
static NSView *contar(id yo, SEL s, NSTableView *t, NSTableColumn *c, NSInteger i) {
    if ((__bridge const void *)yo == cerrada) {
        tras++;
        return nil;
    }
    antes++;
    return pedir(yo, s, t, c, i);
}

int main(void) {
    @autoreleasepool {
        setenv("KV_GUION", "cerrar", 1);
        NSApplication.sharedApplication.activationPolicy = NSApplicationActivationPolicyProhibited;
        (void)[KVControlador new];
        pedir = (void *)method_setImplementation(class_getInstanceMethod(KVLateral.class, @selector(tableView:viewForTableColumn:row:)), (IMP)contar);
        NSURL *u = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[NSString stringWithFormat:@"cerrar-%d.pdf", getpid()]];
        pdf(u);
        for (int i = 0; i < VUELTAS; i++) {
            KVDocumento *d = abrir(u);
            kv_vista_ir_pagina(d.ventana.visor.vista, PAGINAS - 1);
            [d.ventana.lateral paginaCambiada];
            girar(0.02);
            cerrada = (__bridge const void *)d.ventana.lateral;
            [d close];
            KVDocumento *e = abrir(u);
            girar(0.3);
            cerrada = NULL;
            [e close];
        }
        [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
        printf("%d vueltas: %d celdas con la ventana abierta, y %d ya cerrada\n", VUELTAS, antes, tras);
    }
    return antes == 0 || tras != 0;
}
