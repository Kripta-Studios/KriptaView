/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVBienvenida.h"

/* Botón de una fila de «Recientes». */
@interface KVReciente : NSButton { @public NSURL *url; } @end
@implementation KVReciente
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *t in self.trackingAreas) [self removeTrackingArea:t];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:self.bounds options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp owner:self userInfo:nil]];
}
- (void)mouseEntered:(NSEvent *)e { self.layer.backgroundColor = [NSColor.labelColor colorWithAlphaComponent:.07].CGColor; }
- (void)mouseExited:(NSEvent *)e { self.layer.backgroundColor = NULL; }
@end

@interface KVBienvenida : NSView @end

@implementation KVBienvenida {
    BOOL _encima;
}

- (instancetype)initWithFrame:(NSRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    NSImageView *ico = [NSImageView imageViewWithImage:[NSImage imageNamed:NSImageNameApplicationIcon]];
    ico.imageScaling = NSImageScaleProportionallyUpOrDown;
    [ico.widthAnchor constraintEqualToConstant:104].active = [ico.heightAnchor constraintEqualToConstant:104].active = YES;
    NSTextField *t = [NSTextField labelWithString:@"KriptaView"], *s = [NSTextField labelWithString:L(@"Arrastra un PDF aquí o elige uno")];
    t.font = [NSFont systemFontOfSize:24 weight:NSFontWeightSemibold];
    s.textColor = NSColor.secondaryLabelColor;
    NSButton *b = [NSButton buttonWithTitle:L(@"Abrir…") target:nil action:@selector(openDocument:)];
    b.controlSize = NSControlSizeLarge;
    b.keyEquivalent = @"\r";
    NSStackView *p = [NSStackView stackViewWithViews:@[ico, t, s, b]];
    p.orientation = NSUserInterfaceLayoutOrientationVertical;
    p.spacing = 6;
    [p setCustomSpacing:16 afterView:s];
    NSArray *rec = NSDocumentController.sharedDocumentController.recentDocumentURLs;
    if (rec.count) {
        NSTextField *c = [NSTextField labelWithString:L(@"Recientes")];
        c.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
        c.textColor = NSColor.tertiaryLabelColor;
        [p setCustomSpacing:24 afterView:b];
        [p addArrangedSubview:c];
        for (NSURL *u in [rec subarrayWithRange:NSMakeRange(0, MIN(rec.count, 6u))]) {
            KVReciente *f = [KVReciente buttonWithTitle:[u.lastPathComponent stringByDeletingPathExtension] target:self action:@selector(abrir:)];
            f->url = u;
            f.bordered = NO;
            f.wantsLayer = YES;
            f.layer.cornerRadius = 7;
            f.image = [NSImage imageWithSystemSymbolName:@"doc.text" accessibilityDescription:nil];
            f.imagePosition = NSImageLeading;
            f.imageHugsTitle = YES;
            f.lineBreakMode = NSLineBreakByTruncatingMiddle;
            f.toolTip = u.path.stringByAbbreviatingWithTildeInPath;
            [p addArrangedSubview:f];
            [f.widthAnchor constraintLessThanOrEqualToConstant:320].active = YES;
            [f.heightAnchor constraintEqualToConstant:26].active = YES;
        }
    }
    p.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:p];
    [NSLayoutConstraint activateConstraints:@[
        [p.centerXAnchor constraintEqualToAnchor:self.centerXAnchor], [p.topAnchor constraintEqualToAnchor:self.topAnchor constant:40],
        [p.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-36], [self.widthAnchor constraintEqualToConstant:420]]];
    return self;
}

- (void)abrir:(KVReciente *)b { [self abrirURL:b->url]; }
- (void)abrirURL:(NSURL *)u {
    [NSDocumentController.sharedDocumentController openDocumentWithContentsOfURL:u display:YES completionHandler:^(NSDocument *d, BOOL ya, NSError *e) {
        if (e) [NSApp presentError:e];
    }];
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)d { _encima = YES; self.needsDisplay = YES; return NSDragOperationCopy; }
- (void)draggingExited:(id<NSDraggingInfo>)d { _encima = NO; self.needsDisplay = YES; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)d {
    [self draggingExited:nil];
    NSArray *v = [d.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    for (NSURL *u in v) [self abrirURL:u];
    return v.count > 0;
}
- (void)drawRect:(NSRect)r {
    if (!_encima) return;
    NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 10, 10) xRadius:16 yRadius:16];
    p.lineWidth = 3;
    [[NSColor.controlAccentColor colorWithAlphaComponent:.12] setFill];
    [NSColor.controlAccentColor setStroke];
    [p fill];
    [p stroke];
}

@end

static NSWindow *ventana;

void KVEnsenarBienvenida(void) {
    ventana = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 420, 320)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:YES];
    ventana.releasedWhenClosed = NO;
    ventana.titlebarAppearsTransparent = YES;
    ventana.titleVisibility = NSWindowTitleHidden;
    ventana.title = @"KriptaView";
    ventana.movableByWindowBackground = YES;
    ventana.restorable = NO;
    ventana.tabbingMode = NSWindowTabbingModeDisallowed;
    KVBienvenida *v = [[KVBienvenida alloc] initWithFrame:NSMakeRect(0, 0, 420, 320)];
    ventana.contentView = v;
    [ventana setContentSize:v.fittingSize];
    [ventana center];
    if (KVEnPrueba()) [ventana orderBack:nil];
    else [ventana makeKeyAndOrderFront:nil];
}

void KVQuitarBienvenida(void) {
    [ventana close];
    ventana = nil;
}
