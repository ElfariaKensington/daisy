/* The converted plug-in's editor inside the host: a view that shows the picture the helper draws (plugipc.h) and
   sends the mouse, wheel and keys it receives back to it. The VST 2 shim puts it in the view the host gives to
   effEditOpen; the Audio Unit shim hands it out as its Cocoa view.

   Each converted plug-in carries its own copy of this class, so its name is made unique per plug-in at build time
   (-DDV_CLASS=...): two classes of one name in one host would share one implementation. */
#import <Cocoa/Cocoa.h>
#include "plugclient.h"
#include "editview.h"

#ifndef DV_CLASS
#define DV_CLASS DaisyEditView
#endif

@interface DV_CLASS : NSView {
@public
    pclient *client; dv_note_fn note; void *ctx;
    uint32_t seen; int w, h; NSTimer *timer; NSTrackingArea *track; int32_t sx, sy;
    void (*gone)(void *); void *gone_ctx;
}
@end

@implementation DV_CLASS
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (void)tick:(NSTimer *)t {
    (void)t;
    pipc_shm *sh = client ? client->sh : NULL;
    if (!sh) return;
    pipc_note n;
    while (PIPC_POP(sh, nt_w, nt_r, note, n)) {
        if (n.kind == PN_SIZE && n.w > 0 && n.h > 0 && (n.w != w || n.h != h)) { w = n.w; h = n.h; [self setFrameSize:NSMakeSize(w, h)]; }
        if (note) note(ctx, &n);
    }
    if (sh->ed_seq != seen) { seen = sh->ed_seq; [self setNeedsDisplay:YES]; }
    /* where the view is on the screen, so the plug-in's menus and pop-ups open over it */
    if (self.window) {
        NSRect r = [self convertRect:self.bounds toView:nil]; r = [self.window convertRectToScreen:r];
        CGFloat top = NSScreen.screens.count ? NSMaxY(NSScreen.screens[0].frame) : 0;
        int32_t x = (int32_t)r.origin.x, y = (int32_t)(top - NSMaxY(r));
        if (x != sx || y != sy) { sx = x; sy = y; sh->ed_sx = x; sh->ed_sy = y; }
    }
}
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    if (self.window && !timer) {
        timer = [NSTimer timerWithTimeInterval:1.0 / 60 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
        [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
    } else if (!self.window && timer) { [timer invalidate]; timer = nil; }
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (track) { [self removeTrackingArea:track]; [track release]; }
    track = [[NSTrackingArea alloc] initWithRect:self.bounds options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:track];
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    pipc_shm *sh = client ? client->sh : NULL;
    CGContextRef g = NSGraphicsContext.currentContext.CGContext;
    if (!sh || !sh->ed_open) { CGContextSetRGBFillColor(g, 0.15, 0.15, 0.15, 1); CGContextFillRect(g, NSRectToCGRect(self.bounds)); return; }
    int iw = w < PIPC_FBW ? w : PIPC_FBW, ih = h < PIPC_FBH ? h : PIPC_FBH;
    CGDataProviderRef dp = CGDataProviderCreateWithData(NULL, sh->fb, (size_t)PIPC_FBW * 4 * ih, NULL);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGImageRef im = CGImageCreate(iw, ih, 8, 32, PIPC_FBW * 4, cs, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, dp, NULL, false, kCGRenderingIntentDefault);
    CGContextSaveGState(g);
    CGContextTranslateCTM(g, 0, ih); CGContextScaleCTM(g, 1, -1);      /* the view is flipped; the picture's first row is its top */
    CGContextSetInterpolationQuality(g, kCGInterpolationNone);
    if (im) CGContextDrawImage(g, CGRectMake(0, 0, iw, ih), im);
    CGContextRestoreGState(g);
    CGImageRelease(im); CGColorSpaceRelease(cs); CGDataProviderRelease(dp);
}
static int32_t dv_mods(NSEventModifierFlags f) {
    return (f & NSEventModifierFlagShift ? PM_SHIFT : 0) | (f & NSEventModifierFlagControl ? PM_CTRL : 0)
         | (f & NSEventModifierFlagOption ? PM_ALT : 0) | (f & NSEventModifierFlagCommand ? PM_CMD : 0);
}
- (void)send:(int)type event:(NSEvent *)e button:(int)b {
    pipc_shm *sh = client ? client->sh : NULL;
    if (!sh || !sh->ed_open) return;
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    pipc_input in = {type, (int32_t)floor(p.x), (int32_t)floor(p.y), b, dv_mods(e.modifierFlags), 0, 0, 0, 0};
    if (type == PI_DOWN || type == PI_UP) in.clicks = (int32_t)e.clickCount;
    if (type == PI_WHEEL) in.wheel = (int32_t)(e.hasPreciseScrollingDeltas ? e.scrollingDeltaY * 4 : e.scrollingDeltaY * 40);
    if (type == PI_KEYDOWN || type == PI_KEYUP) { in.keycode = e.keyCode; NSString *c = e.characters; in.chr = c.length ? [c characterAtIndex:0] : 0; }
    PIPC_PUSH(sh, in_w, in_r, input, in);
}
- (void)mouseDown:(NSEvent *)e { [self.window makeFirstResponder:self]; [self send:PI_DOWN event:e button:0]; }
- (void)mouseUp:(NSEvent *)e { [self send:PI_UP event:e button:0]; }
- (void)rightMouseDown:(NSEvent *)e { [self send:PI_DOWN event:e button:1]; }
- (void)rightMouseUp:(NSEvent *)e { [self send:PI_UP event:e button:1]; }
- (void)otherMouseDown:(NSEvent *)e { [self send:PI_DOWN event:e button:2]; }
- (void)otherMouseUp:(NSEvent *)e { [self send:PI_UP event:e button:2]; }
- (void)mouseMoved:(NSEvent *)e { [self send:PI_MOVE event:e button:-1]; }
- (void)mouseDragged:(NSEvent *)e { [self send:PI_MOVE event:e button:0]; }
- (void)rightMouseDragged:(NSEvent *)e { [self send:PI_MOVE event:e button:1]; }
- (void)otherMouseDragged:(NSEvent *)e { [self send:PI_MOVE event:e button:2]; }
- (void)mouseExited:(NSEvent *)e { [self send:PI_LEAVE event:e button:-1]; }
- (void)scrollWheel:(NSEvent *)e { [self send:PI_WHEEL event:e button:-1]; }
- (void)keyDown:(NSEvent *)e { [self send:PI_KEYDOWN event:e button:-1]; }
- (void)keyUp:(NSEvent *)e { [self send:PI_KEYUP event:e button:-1]; }
- (void)dealloc { [timer invalidate]; [track release]; if (gone) gone(gone_ctx); [super dealloc]; }
@end

/* the editor is already open in the helper (PV_EDITOPEN answered with its size) */
void *dv_create(pclient *c, int w, int h, dv_note_fn note, void *ctx) {
    DV_CLASS *v = [[DV_CLASS alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
    v->client = c; v->note = note; v->ctx = ctx; v->w = w; v->h = h; v->seen = ~0u; v->sx = v->sy = INT32_MIN;
    return v;
}
void dv_attach(void *view, void *parent) { if (view && parent) [(NSView *)parent addSubview:(NSView *)view]; }
void dv_destroy(void *view) {
    DV_CLASS *v = view; if (!v) return;
    [v->timer invalidate]; v->timer = nil; v->client = NULL;
    [v removeFromSuperview]; [v release];
}
void dv_set_gone(void *view, void (*g)(void *), void *ctx) { DV_CLASS *v = view; if (v) { v->gone = g; v->gone_ctx = ctx; } }
void dv_detach_client(void *view) { DV_CLASS *v = view; if (v) { [v->timer invalidate]; v->timer = nil; v->client = NULL; } }

#ifdef DV_AU
/* the Audio Unit's Cocoa view factory (kAudioUnitProperty_CocoaUI names this class) */
#import <AudioUnit/AudioUnit.h>
#import <AudioUnit/AUCocoaUIView.h>
#ifndef DV_FACTORY
#define DV_FACTORY DaisyViewFactory
#endif
void *au_editor_view(void *inst);
@interface DV_FACTORY : NSObject <AUCocoaUIBase> @end
@implementation DV_FACTORY
- (unsigned)interfaceVersion { return 0; }
- (NSString *)description { return @"Editor"; }
- (NSView *)uiViewForAudioUnit:(AudioUnit)unit withSize:(NSSize)size {
    (void)size; void *inst = NULL; UInt32 n = sizeof inst;
    if (AudioUnitGetProperty(unit, 0x44415953, kAudioUnitScope_Global, 0, &inst, &n) || !inst) return nil;
    NSView *v = au_editor_view(inst);
    return [v autorelease];     /* the host owns the view now; when it lets it go the editor closes */
}
@end
#endif
