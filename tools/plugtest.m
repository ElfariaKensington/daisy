/* plugtest: a small 64-bit VST 2 host for checking a converted plug-in the way a host uses it, without a DAW.
   It loads the plug-in, runs audio on a thread of its own (as hosts do), opens the editor in a window, then plays a
   script of real mouse events into that window and reports what the plug-in did.

     plugtest <X.vst> [action]...
       wait:<seconds>             let the editor run
       drag:<x1>,<y1>,<x2>,<y2>   press, move and release in the editor (its own pixels, top left origin)
       click:<x>,<y>              press and release
       wheel:<x>,<y>,<lines>      scroll
       shot:<file.png>            the editor window's picture
       params                     every parameter's value and display text
   Output: "plugtest: ..." lines; "automate <index> <value>" for each value the plug-in reports to its host.
   Build: clang -fobjc-arc -arch x86_64 -arch arm64 plugtest.m -framework Cocoa -o plugtest */
#import <Cocoa/Cocoa.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>

typedef struct AEffect AEffect;
typedef intptr_t (*audioMasterCallback)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
struct AEffect {
    int32_t magic;
    intptr_t (*dispatcher)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
    void (*process)(AEffect *, float **, float **, int32_t);
    void (*setParameter)(AEffect *, int32_t, float);
    float (*getParameter)(AEffect *, int32_t);
    int32_t numPrograms, numParams, numInputs, numOutputs, flags;
    intptr_t resvd1, resvd2;
    int32_t initialDelay, realQualities, offQualities;
    float ioRatio;
    void *object, *user;
    int32_t uniqueID, version;
    void (*processReplacing)(AEffect *, float **, float **, int32_t);
    void (*processDoubleReplacing)(AEffect *, double **, double **, int32_t);
    char future[56];
};
typedef struct { int16_t top, left, bottom, right; } ERect;

static AEffect *g_e; static atomic_int g_run = 1; static NSWindow *g_win; static NSView *g_view;
static double g_time[8 + 4];   /* VstTimeInfo: 8 doubles, then 6 int32 (in the last two doubles' space and beyond) */
static intptr_t master(AEffect *e, int32_t op, int32_t index, intptr_t value, void *ptr, float opt) {
    (void)e;
    switch (op) {
    case 0: printf("automate %d %.4f\n", index, opt); fflush(stdout); return 0;
    case 1: return 2400;
    case 7: { g_time[1] = 44100; g_time[4] = 120; int32_t *k = (int32_t *)(g_time + 8); k[0] = 4; k[1] = 4; k[5] = 2 | 1 << 9 | 1 << 10 | 1 << 13; return (intptr_t)g_time; }
    case 15: printf("plugtest: the plug-in asks for an editor of %d x %d\n", index, (int)value); if (g_win) [g_win setContentSize:NSMakeSize(index, value)]; return 1;
    case 16: return 44100;
    case 17: return 512;
    case 37: return ptr && (!strcmp(ptr, "sizeWindow") || !strcmp(ptr, "sendVstTimeInfo")) ? 1 : 0;
    case 43: printf("begin edit %d\n", index); return 1;
    case 44: printf("end edit %d\n", index); return 1;
    default: return 0;
    }
}
static void *audio(void *x) {
    (void)x;
    float *in[8], *out[8];
    for (int c = 0; c < 8; c++) { in[c] = calloc(512, 4); out[c] = calloc(512, 4); }
    uint64_t n = 0, t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    while (atomic_load(&g_run)) {
        for (int c = 0; c < 8; c++) for (int i = 0; i < 512; i++) in[c][i] = 0.5f * sinf(2 * (float)M_PI * 440 * (n * 512 + i) / 44100);
        g_e->processReplacing(g_e, in, out, 512); n++;
        uint64_t due = t0 + n * 512 * 1000000000ull / 44100, now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        if (due > now) usleep((useconds_t)((due - now) / 1000));
    }
    printf("plugtest: %llu audio blocks processed\n", (unsigned long long)n);
    return NULL;
}
static void pump(double secs) {
    NSDate *until = [NSDate dateWithTimeIntervalSinceNow:secs];
    while ([until timeIntervalSinceNow] > 0) {
        NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (e) [NSApp sendEvent:e];
        g_e->dispatcher(g_e, 19, 0, 0, NULL, 0);   /* effEditIdle, as hosts send it */
    }
}
static void post(NSEventType t, double x, double y, int clicks) {
    NSPoint p = [g_view convertPoint:NSMakePoint(x, g_view.isFlipped ? y : g_view.bounds.size.height - y) toView:nil];
    NSView *ed = g_view.subviews.firstObject;
    if (ed) p = [ed convertPoint:NSMakePoint(x, ed.isFlipped ? y : ed.bounds.size.height - y) toView:nil];
    NSEvent *e = [NSEvent mouseEventWithType:t location:p modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:g_win.windowNumber context:nil eventNumber:0 clickCount:clicks pressure:t == NSEventTypeLeftMouseUp ? 0 : 1];
    [NSApp sendEvent:e];
}
static void params(void) {
    char d[256], l[256], nm[256];
    for (int i = 0; i < g_e->numParams; i++) {
        d[0] = l[0] = nm[0] = 0;
        g_e->dispatcher(g_e, 8, i, 0, nm, 0); g_e->dispatcher(g_e, 7, i, 0, d, 0); g_e->dispatcher(g_e, 6, i, 0, l, 0);
        printf("param %d %s = %.4f (%s %s)\n", i, nm, g_e->getParameter(g_e, i), d, l);
    }
}
int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: plugtest <X.vst> [action]...\n"); return 2; }
        NSString *b = [NSString stringWithUTF8String:argv[1]];
        NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[b stringByAppendingPathComponent:@"Contents/Info.plist"]];
        NSString *exe = [b stringByAppendingPathComponent:[@"Contents/MacOS" stringByAppendingPathComponent:info[@"CFBundleExecutable"] ?: b.lastPathComponent.stringByDeletingPathExtension]];
        void *h = dlopen(exe.fileSystemRepresentation, RTLD_NOW | RTLD_LOCAL);
        if (!h) { printf("plugtest: cannot load %s: %s\n", exe.UTF8String, dlerror()); return 1; }
        AEffect *(*entry)(audioMasterCallback) = dlsym(h, "VSTPluginMain");
        if (!entry || !(g_e = entry(master))) { printf("plugtest: no plug-in\n"); return 1; }
        printf("plugtest: %d parameters, %d in, %d out, flags %#x\n", g_e->numParams, g_e->numInputs, g_e->numOutputs, g_e->flags);
        g_e->dispatcher(g_e, 0, 0, 0, NULL, 0);
        g_e->dispatcher(g_e, 10, 0, 0, NULL, 44100);
        g_e->dispatcher(g_e, 11, 0, 512, NULL, 0);
        g_e->dispatcher(g_e, 12, 0, 1, NULL, 0);
        pthread_t at; pthread_create(&at, NULL, audio, NULL);
        [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular]; [NSApp finishLaunching];
        if (getenv("PLUGTEST_NOEDIT")) { printf("plugtest: editor not opened\n"); g_e->flags &= ~1; pump(1.5); }
        else if (!(g_e->flags & 1)) { printf("plugtest: the plug-in offers no editor\n"); }
        else {
            ERect *r = NULL; g_e->dispatcher(g_e, 13, 0, 0, &r, 0);
            int w = r ? r->right - r->left : 400, hh = r ? r->bottom - r->top : 300;
            printf("plugtest: editor %d x %d\n", w, hh);
            g_win = [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, w, hh) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
            g_view = g_win.contentView; [g_win makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
            intptr_t ok = g_e->dispatcher(g_e, 14, 0, 0, (__bridge void *)g_view, 0);
            printf("plugtest: effEditOpen -> %ld\n", (long)ok);
            pump(1.5);
        }
        for (int i = 2; i < argc; i++) {
            double a, b2, c, d; char f[1024];
            if (sscanf(argv[i], "wait:%lf", &a) == 1) pump(a);
            else if (sscanf(argv[i], "drag:%lf,%lf,%lf,%lf", &a, &b2, &c, &d) == 4) {
                post(NSEventTypeLeftMouseDown, a, b2, 1); pump(0.1);
                for (int k = 1; k <= 20; k++) { post(NSEventTypeLeftMouseDragged, a + (c - a) * k / 20, b2 + (d - b2) * k / 20, 1); pump(0.03); }
                post(NSEventTypeLeftMouseUp, c, d, 1); pump(0.5);
                printf("plugtest: dragged %.0f,%.0f -> %.0f,%.0f\n", a, b2, c, d);
            } else if (sscanf(argv[i], "click:%lf,%lf", &a, &b2) == 2) { post(NSEventTypeLeftMouseDown, a, b2, 1); pump(0.08); post(NSEventTypeLeftMouseUp, a, b2, 1); pump(0.5); printf("plugtest: clicked %.0f,%.0f\n", a, b2); }
            else if (sscanf(argv[i], "wheel:%lf,%lf,%lf", &a, &b2, &c) == 3) {
                NSView *ed = g_view.subviews.firstObject ?: g_view; NSPoint p = [ed convertPoint:NSMakePoint(a, ed.isFlipped ? b2 : ed.bounds.size.height - b2) toView:nil];
                CGEventRef ce = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitLine, 1, (int32_t)c);
                NSEvent *e = [NSEvent eventWithCGEvent:ce]; CFRelease(ce);
                (void)p; [ed scrollWheel:e]; pump(0.5); printf("plugtest: wheel %.0f lines\n", c);
            } else if (sscanf(argv[i], "shot:%1023s", f) == 1) {
                NSView *v = g_view; NSBitmapImageRep *rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
                [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
                [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithUTF8String:f] atomically:YES];
                printf("plugtest: picture in %s\n", f);
            } else if (!strcmp(argv[i], "params")) params();
            fflush(stdout);
        }
        if (g_e->flags & 1) g_e->dispatcher(g_e, 15, 0, 0, NULL, 0);
        atomic_store(&g_run, 0); pthread_join(at, NULL);
        g_e->dispatcher(g_e, 12, 0, 0, NULL, 0);
        g_e->dispatcher(g_e, 1, 0, 0, NULL, 0);
        printf("plugtest: closed\n");
    }
    return 0;
}
