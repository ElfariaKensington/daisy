/* Test switch for rewritten 32-bit Mac apps: M32_SCRIPT drives the app the way a person would, through AppKit's own
   paths (menu items are performed on the real menu bar, keys are posted as key events to the key window).
   M32_SCRIPT="4:menu Game/New;8:keys yes\r;12:keys \e"   (seconds after launch : action)
   Nothing happens unless the variable is set. */
#import <Cocoa/Cocoa.h>
#include <objc/runtime.h>

static NSMenuItem *find_item(NSMenu *m, NSArray<NSString *> *path, NSUInteger k) {
    for (NSMenuItem *it in m.itemArray) {
        if ([it.title caseInsensitiveCompare:path[k]] != NSOrderedSame) continue;
        if (k + 1 == path.count) return it;
        if (it.submenu) { [it.submenu.delegate menuNeedsUpdate:it.submenu]; return find_item(it.submenu, path, k + 1); }
    }
    return nil;
}
static void post_key_mods(unichar c, unsigned short code, NSEventModifierFlags mods);
static void post_key(unichar c) { post_key_mods(c, c == '\r' ? 36 : c == 27 ? 53 : 0, 0); }
static void post_key_mods(unichar c, unsigned short code, NSEventModifierFlags mods) {
    NSWindow *w = NSApp.keyWindow ?: NSApp.mainWindow;
    if (!w) for (NSWindow *x in NSApp.orderedWindows) if (x.visible && x.canBecomeKeyWindow) { w = x; break; }   /* the frontmost of the app's own */
    NSString *s = [NSString stringWithCharacters:&c length:1];
    for (int up = 0; up < 2; up++) {
        NSEvent *e = [NSEvent keyEventWithType:up ? NSEventTypeKeyUp : NSEventTypeKeyDown location:NSZeroPoint modifierFlags:mods timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:w.windowNumber context:nil characters:s charactersIgnoringModifiers:s isARepeat:NO keyCode:code];
        [NSApp postEvent:e atStart:NO];    /* queued, so a program waiting for its next event receives it */
    }
}
static void run_step(NSString *act) {
    if ([act hasPrefix:@"menu "]) {
        NSArray *path = [[act substringFromIndex:5] componentsSeparatedByString:@"/"];
        NSMenuItem *it = find_item(NSApp.mainMenu, path, 0);
        fprintf(stderr, "m32 script: menu %s: %s\n", [act substringFromIndex:5].UTF8String, !it ? "not found" : it.enabled ? "chosen" : "disabled");
        if (!it) for (NSMenuItem *t in NSApp.mainMenu.itemArray) {
            fprintf(stderr, "m32 script:   [%s]", t.title.UTF8String);
            for (NSMenuItem *x in t.submenu.itemArray) fprintf(stderr, " '%s'", x.title.UTF8String);
            fprintf(stderr, "\n");
        }
        if (it) fprintf(stderr, "m32 script:   target %s action %s\n", object_getClassName(it.target), sel_getName(it.action));
        if (it) [it.menu performActionForItemAtIndex:[it.menu indexOfItem:it]];
    } else if ([act hasPrefix:@"shot "]) {       /* a Carbon window's bitmap (carbon.m) */
        extern int m32_carbon_shot(const char *);
        fprintf(stderr, "m32 script: shot %s: %s\n", [act substringFromIndex:5].UTF8String, m32_carbon_shot([act substringFromIndex:5].UTF8String) ? "written" : "no window");
    } else if ([act hasPrefix:@"chord "]) {    /* "chord cmd-shift-g": one key with modifiers (letters only) */
        NSArray *parts = [[act substringFromIndex:6] componentsSeparatedByString:@"-"]; NSEventModifierFlags m = 0;
        for (NSString *x in parts) { if ([x isEqual:@"cmd"]) m |= NSEventModifierFlagCommand; else if ([x isEqual:@"shift"]) m |= NSEventModifierFlagShift; else if ([x isEqual:@"opt"]) m |= NSEventModifierFlagOption; else if ([x isEqual:@"ctrl"]) m |= NSEventModifierFlagControl; }
        static const unsigned short codes[26] = {0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6};
        unichar c = [parts.lastObject characterAtIndex:0];
        fprintf(stderr, "m32 script: chord %s\n", [act substringFromIndex:6].UTF8String);
        post_key_mods(c, c >= 'a' && c <= 'z' ? codes[c - 'a'] : 0, m);
    } else if ([act hasPrefix:@"keys "]) {
        NSString *k = [act substringFromIndex:5];
        k = [[k stringByReplacingOccurrencesOfString:@"\\r" withString:@"\r"] stringByReplacingOccurrencesOfString:@"\\e" withString:@"\x1b"];
        fprintf(stderr, "m32 script: keys (%lu)\n", (unsigned long)k.length);
        for (NSUInteger i = 0; i < k.length; i++) post_key([k characterAtIndex:i]);
    }
}
__attribute__((constructor)) static void m32_script(void) {
    const char *sc = getenv("M32_SCRIPT"); if (!sc || !*sc) return;
    for (NSString *step in [@(sc) componentsSeparatedByString:@";"]) {
        NSRange c = [step rangeOfString:@":"]; if (c.location == NSNotFound) continue;
        double t = [step substringToIndex:c.location].doubleValue; NSString *act = [[step substringFromIndex:c.location + 1] copy];
        /* a run loop timer, not a main-queue block: an action may start a loop that never returns (a game started
           from a menu), and the steps after it must still fire inside that loop */
        CFRunLoopTimerRef tm = CFRunLoopTimerCreateWithHandler(NULL, CFAbsoluteTimeGetCurrent() + t, 0, 0, 0, ^(CFRunLoopTimerRef x) { run_step(act); });
        CFRunLoopAddTimer(CFRunLoopGetMain(), tm, kCFRunLoopCommonModes);
    }
}
