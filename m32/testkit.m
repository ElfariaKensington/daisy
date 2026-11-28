/* Test switch for rewritten 32-bit Mac apps: M32_SCRIPT drives the app the way a person would, through AppKit's own
   paths (menu items are performed on the real menu bar, keys are posted as key events to the key window).
   M32_SCRIPT="4:menu Game/New;8:keys yes\r;12:keys \e"   (seconds after launch : action)
   Nothing happens unless the variable is set. */
#import <Cocoa/Cocoa.h>

static NSMenuItem *find_item(NSMenu *m, NSArray<NSString *> *path, NSUInteger k) {
    for (NSMenuItem *it in m.itemArray) {
        if ([it.title caseInsensitiveCompare:path[k]] != NSOrderedSame) continue;
        if (k + 1 == path.count) return it;
        if (it.submenu) { [it.submenu.delegate menuNeedsUpdate:it.submenu]; return find_item(it.submenu, path, k + 1); }
    }
    return nil;
}
static void post_key(unichar c) {
    NSWindow *w = NSApp.keyWindow ?: NSApp.mainWindow ?: NSApp.windows.firstObject;
    NSString *s = [NSString stringWithCharacters:&c length:1];
    unsigned short code = c == '\r' ? 36 : c == 27 ? 53 : 0;
    for (int up = 0; up < 2; up++) {
        NSEvent *e = [NSEvent keyEventWithType:up ? NSEventTypeKeyUp : NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:w.windowNumber context:nil characters:s charactersIgnoringModifiers:s isARepeat:NO keyCode:code];
        [NSApp postEvent:e atStart:NO];
    }
}
static void run_step(NSString *act) {
    if ([act hasPrefix:@"menu "]) {
        NSArray *path = [[act substringFromIndex:5] componentsSeparatedByString:@"/"];
        NSMenuItem *it = find_item(NSApp.mainMenu, path, 0);
        fprintf(stderr, "m32 script: menu %s: %s\n", [act substringFromIndex:5].UTF8String, it ? "chosen" : "not found");
        if (it) [it.menu performActionForItemAtIndex:[it.menu indexOfItem:it]];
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
