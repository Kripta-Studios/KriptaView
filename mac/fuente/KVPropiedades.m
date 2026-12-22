/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVPropiedades.h"

static NSString *fecha(NSString *s) { /* D:AAAAMMDDhhmmss+hh'mm' */
    if (!s) return nil;
    NSString *d = [s hasPrefix:@"D:"] ? [s substringFromIndex:2] : s;
    d = [[d stringByReplacingOccurrencesOfString:@"'" withString:@""] stringByReplacingOccurrencesOfString:@"Z0000" withString:@"Z"];
    NSDateFormatter *f = [NSDateFormatter new];
    f.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    for (NSString *p in @[@"yyyyMMddHHmmssX", @"yyyyMMddHHmmss", @"yyyyMMddHHmm", @"yyyyMMdd", @"yyyy-MM-dd'T'HH:mm:ssX", @"yyyy-MM-dd'T'HH:mm:ss", @"yyyy-MM-dd HH:mm:ss"]) {
        f.dateFormat = p;
        NSDate *x = [f dateFromString:d];
        if (x) return [NSDateFormatter localizedStringFromDate:x dateStyle:NSDateFormatterLongStyle timeStyle:NSDateFormatterShortStyle];
    }
    return s;
}

static NSString *tamano(float w, float h) {
    static const struct { const char *n; double w, h; } t[] = {
        {"A3", 297, 420}, {"A4", 210, 297}, {"A5", 148, 210}, {"B5", 176, 250}, {"Letter", 215.9, 279.4}, {"Legal", 215.9, 355.6}, {"Tabloid", 279.4, 431.8}};
    double a = w * 25.4 / 72, b = h * 25.4 / 72;
    NSString *s = [NSString localizedStringWithFormat:@"%.0f × %.0f mm", a, b];
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (fabs(fmin(a, b) - t[i].w) < 1.5 && fabs(fmax(a, b) - t[i].h) < 1.5)
            return [NSString stringWithFormat:@"%s, %@ (%@)", t[i].n, a > b ? L(@"apaisado") : L(@"vertical"), s];
    return s;
}

void KVEnsenarPropiedades(KVFichero *f, NSURL *url, NSWindow *junto) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableArray<NSArray *> *v = [NSMutableArray new];
        void (^mas)(NSString *, NSString *) = ^(NSString *k, NSString *x) {
            x = [x stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (x.length) [v addObject:@[k, x]];
        };
        NSString *(^meta)(const char *) = ^(const char *k) { return KVTexto(kv_doc_meta(f.doc, k)); };
        float w, h;
        kv_doc_tam(f.doc, 0, &w, &h);
        NSNumber *n = [NSFileManager.defaultManager attributesOfItemAtPath:url.path error:NULL][NSFileSize];
        mas(L(@"Fichero"), url.lastPathComponent);
        mas(L(@"Título"), meta("Title"));
        mas(L(@"Autor"), meta("Author"));
        mas(L(@"Asunto"), meta("Subject"));
        mas(L(@"Palabras clave"), meta("Keywords"));
        mas(L(@"Páginas"), [NSString localizedStringWithFormat:@"%d", f.paginas]);
        mas(L(@"Tamaño de página"), tamano(w, h));
        mas(L(@"Tamaño del fichero"), n ? [NSByteCountFormatter stringFromByteCount:n.longLongValue countStyle:NSByteCountFormatterCountStyleFile] : nil);
        mas(L(@"Creado"), fecha(meta("CreationDate")));
        mas(L(@"Modificado"), fecha(meta("ModDate")));
        mas(L(@"Programa"), meta("Creator"));
        mas(L(@"Generado con"), meta("Producer"));
        mas(L(@"Versión de PDF"), meta("Version"));
        mas(L(@"Carpeta"), url.path.stringByDeletingLastPathComponent.stringByAbbreviatingWithTildeInPath);
        dispatch_async(dispatch_get_main_queue(), ^{
            static NSPanel *panel; /* uno para todos: se rellena con el documento que lo pide */
            if (!panel) {
                panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 400, 300)
                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskUtilityWindow backing:NSBackingStoreBuffered defer:YES];
                panel.releasedWhenClosed = NO;
                panel.hidesOnDeactivate = !KVEnPrueba();
                panel.title = L(@"Propiedades");
                panel.identifier = @"propiedades";
            }
            NSMutableArray *filas = [NSMutableArray new];
            for (NSArray *p in v) {
                NSTextField *a = [NSTextField labelWithString:p[0]], *b = [NSTextField wrappingLabelWithString:p[1]];
                a.textColor = NSColor.secondaryLabelColor;
                a.font = b.font = [NSFont systemFontOfSize:12];
                b.selectable = YES;
                b.maximumNumberOfLines = 4;
                b.preferredMaxLayoutWidth = 270;
                b.accessibilityLabel = p[0];
                [filas addObject:@[a, b]];
            }
            NSGridView *g = [NSGridView gridViewWithViews:filas];
            g.rowSpacing = 7;
            g.columnSpacing = 12;
            g.rowAlignment = NSGridRowAlignmentFirstBaseline;
            [g columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
            g.translatesAutoresizingMaskIntoConstraints = NO;
            NSView *c = [NSView new];
            [c addSubview:g];
            [NSLayoutConstraint activateConstraints:@[
                [g.leadingAnchor constraintEqualToAnchor:c.leadingAnchor constant:20], [g.trailingAnchor constraintEqualToAnchor:c.trailingAnchor constant:-20],
                [g.topAnchor constraintEqualToAnchor:c.topAnchor constant:18], [g.bottomAnchor constraintEqualToAnchor:c.bottomAnchor constant:-20]]];
            BOOL nuevo = !panel.visible;
            panel.contentView = c;
            [panel setContentSize:c.fittingSize];
            if (nuevo) {
                NSRect r = junto.frame, q = panel.frame;
                [panel setFrameOrigin:NSMakePoint(NSMidX(r) - q.size.width / 2, NSMidY(r) - q.size.height / 2)];
            }
            if (KVEnPrueba()) [panel orderBack:nil];
            else [panel makeKeyAndOrderFront:nil];
        });
    });
}
