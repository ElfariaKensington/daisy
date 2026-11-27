// DAISY.app: drop a Windows game (folder, installer or archive) on the window; convert.sh does the work.
#import <Cocoa/Cocoa.h>

@interface Drop : NSView @property (copy) void (^got)(NSURL *); @end
@implementation Drop
- (instancetype)initWithFrame:(NSRect)r { if ((self = [super initWithFrame:r])) [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]]; return self; }
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)s { return NSDragOperationCopy; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)s {
    NSURL *u = [NSURL URLFromPasteboard:s.draggingPasteboard]; if (u && self.got) self.got(u); return u != nil; }
- (void)drawRect:(NSRect)r {
    [[NSColor tertiaryLabelColor] setStroke]; NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 6, 6) xRadius:12 yRadius:12];
    CGFloat d[] = {6, 4}; [p setLineDash:d count:2 phase:0]; p.lineWidth = 2; [p stroke]; }
@end

@interface App : NSObject <NSApplicationDelegate>
@property NSWindow *win; @property NSTextField *pick, *status; @property NSTextView *log;
@property NSButton *convert, *choose; @property NSURL *src; @property NSTask *task; @property NSString *done;
@end
@implementation App
- (NSTextField *)label:(NSString *)s frame:(NSRect)r size:(CGFloat)z {
    NSTextField *t = [NSTextField labelWithString:s]; t.frame = r; t.font = [NSFont systemFontOfSize:z]; t.alignment = NSTextAlignmentCenter;
    t.lineBreakMode = NSLineBreakByTruncatingMiddle; return t; }
- (NSString *)script { return [[NSBundle mainBundle] pathForResource:@"convert" ofType:@"sh"]; }
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    self.win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 640, 480) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                             backing:NSBackingStoreBuffered defer:NO];
    self.win.title = @"DAISY"; [self.win center]; NSView *v = self.win.contentView;
    Drop *d = [[Drop alloc] initWithFrame:NSMakeRect(20, 300, 600, 160)]; __weak App *w = self; d.got = ^(NSURL *u) { [w chosen:u]; }; [v addSubview:d];
    NSImageView *icon = [NSImageView imageViewWithImage:[NSApp applicationIconImage]]; icon.frame = NSMakeRect(288, 390, 64, 64); [v addSubview:icon];
    self.pick = [self label:@"Drop a Windows game here: its folder, installer or archive" frame:NSMakeRect(40, 352, 560, 22) size:14]; [v addSubview:self.pick];
    self.choose = [NSButton buttonWithTitle:@"Choose…" target:self action:@selector(choosePressed)]; self.choose.frame = NSMakeRect(220, 312, 96, 32); [v addSubview:self.choose];
    self.convert = [NSButton buttonWithTitle:@"Convert" target:self action:@selector(convertPressed)]; self.convert.frame = NSMakeRect(324, 312, 96, 32);
    self.convert.keyEquivalent = @"\r"; self.convert.enabled = NO; [v addSubview:self.convert];
    self.status = [self label:@"Checking this Mac's tools…" frame:NSMakeRect(20, 270, 600, 20) size:12]; [v addSubview:self.status];
    NSScrollView *sv = [[NSScrollView alloc] initWithFrame:NSMakeRect(20, 20, 600, 240)]; sv.hasVerticalScroller = YES; sv.borderType = NSBezelBorder;
    self.log = [[NSTextView alloc] initWithFrame:sv.bounds]; self.log.editable = NO; self.log.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    self.log.autoresizingMask = NSViewWidthSizable; sv.documentView = self.log; [v addSubview:sv];
    [self.win makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
    [self run:@[@"--check"] then:^(int rc) { w.status.stringValue = rc ? @"Some tools are missing: see below" : @"Ready"; }];
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
- (void)applicationWillTerminate:(NSNotification *)n { if (self.task.running) [self.task terminate]; }
- (void)chosen:(NSURL *)u { if (self.task.running) return; self.src = u; self.pick.stringValue = u.path; self.convert.enabled = YES; }
- (void)choosePressed {
    NSOpenPanel *p = [NSOpenPanel openPanel]; p.canChooseDirectories = YES; p.canChooseFiles = YES; p.message = @"Choose a Windows game folder, installer or archive";
    if ([p runModal] == NSModalResponseOK) [self chosen:p.URL]; }
- (void)convertPressed {
    if (!self.src || self.task.running) return; self.log.string = @""; self.done = nil;
    self.convert.enabled = self.choose.enabled = NO; self.status.stringValue = @"Converting… this can take several minutes";
    __weak App *w = self;
    [self run:@[self.src.path] then:^(int rc) {
        w.convert.enabled = w.choose.enabled = YES;
        if (w.done) { w.status.stringValue = [@"Done: " stringByAppendingString:w.done]; [[NSWorkspace sharedWorkspace] selectFile:nil inFileViewerRootedAtPath:w.done]; }
        else w.status.stringValue = @"Conversion failed: see the log"; }];
}
- (void)append:(NSString *)s {
    for (NSString *l in [s componentsSeparatedByString:@"\n"]) if ([l hasPrefix:@"DONE "]) self.done = [l substringFromIndex:5];
    [self.log.textStorage appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:@{NSFontAttributeName: self.log.font, NSForegroundColorAttributeName: NSColor.textColor}]];
    [self.log scrollToEndOfDocument:nil]; }
- (void)run:(NSArray *)args then:(void (^)(int))fin {
    NSTask *t = [NSTask new]; t.executableURL = [NSURL fileURLWithPath:@"/bin/bash"]; t.arguments = [@[self.script] arrayByAddingObjectsFromArray:args];
    NSMutableDictionary *env = [NSProcessInfo.processInfo.environment mutableCopy]; env[@"PATH"] = @"/usr/bin:/bin:/usr/sbin:/sbin:/opt/homebrew/bin:/usr/local/bin"; t.environment = env;
    NSPipe *p = [NSPipe pipe]; t.standardOutput = p; t.standardError = p; __weak App *w = self;
    p.fileHandleForReading.readabilityHandler = ^(NSFileHandle *h) { NSData *d = h.availableData; if (!d.length) { h.readabilityHandler = nil; return; }
        NSString *s = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] ?: @""; dispatch_async(dispatch_get_main_queue(), ^{ [w append:s]; }); };
    t.terminationHandler = ^(NSTask *tt) { int rc = tt.terminationStatus; dispatch_async(dispatch_get_main_queue(), ^{ fin(rc); }); };
    NSError *e; self.task = t; if (![t launchAndReturnError:&e]) { [self append:e.localizedDescription]; fin(1); }
}
@end

int main(void) { @autoreleasepool { NSApplication *a = [NSApplication sharedApplication]; App *d = [App new]; a.delegate = d; a.activationPolicy = NSApplicationActivationPolicyRegular; [a run]; } return 0; }
