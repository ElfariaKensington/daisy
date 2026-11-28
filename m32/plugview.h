/* A 32-bit Mac plug-in's editor, in the helper process (m32/vsthost.c, shim/plughost.h). Included at the end of
   carbon.m.

   The plug-in gets a composited Carbon window that is never put on the screen: its content is the bitmap of the
   window (carbon.m), which is copied into the shared picture the host's view shows. On it is the HIView layer the
   plug-in builds its editor from (user panes, embedding, frames, hit testing, coordinate conversion, drawing by
   kEventControlDraw with the CGContext HIToolbox would pass), which the 64-bit system no longer has.

   Input from the host's view becomes the events HIToolbox sent: the window's kEventMouseDown/Dragged/Up/Moved,
   then, when the window's handlers leave a click alone, kEventControlClick and kEventControlTrack to the view under
   the mouse; the wheel and keys go to the view under the mouse and the focused view. The mouse state a plug-in's
   own tracking loop reads (GetCurrentButtonState, GetMouse...) follows the host's view while the loop runs, and the
   host's requests are answered meanwhile. */

#include "shim/plugipc.h"
#include <math.h>
enum { errInvalidControl = -30584, errNoRootControl_ = -30590 };   /* Controls.h values the 64-bit SDK no longer declares */

/* ---------------------------------------------------------------- views */
static void edit_key(hview *v, EventRef raw); static void edit_draw(hview *v, CGContextRef g);
static hview *view_of(uint32_t h) { hview *v = P(h); return h && !(h & 3) && h < 0xc0000000u && v->magic == VIEW_MAGIC && v->self == h ? v : NULL; }
static hview *target_view(uint32_t t) { uint32_t *p = P(t); if (!t || (t & 3) || t >= 0xc0000000u) return NULL; return p[0] == (uint32_t)WIN_MAGIC + 2 ? view_of(p[1]) : NULL; }
static hview *view_new(float x, float y, float w, float h) {
    hview *v = lo_alloc(sizeof *v, 1);
    v->magic = VIEW_MAGIC; v->self = A32(v); v->target[0] = (uint32_t)WIN_MAGIC + 2; v->target[1] = A32(v);
    v->x = x; v->y = y; v->w = w; v->h = h; v->visible = 1; v->refs = 1;
    return v;
}
static cwin *view_window(hview *v) { while (v && v->parent) v = v->parent; return v ? v->win : NULL; }
static void view_unlink(hview *v) {
    if (!v->parent) return;
    hview **q = &v->parent->kid; while (*q && *q != v) q = &(*q)->next; if (*q) *q = v->next;
    v->parent = NULL; v->next = NULL;
}
static void view_add(hview *parent, hview *v) {
    view_unlink(v);
    hview **q = &parent->kid; while (*q) q = &(*q)->next; *q = v; v->parent = parent; v->next = NULL;
}
/* a view's top left in its window's content (window coordinates) */
static void view_origin(hview *v, float *ox, float *oy) {
    float x = 0, y = 0;
    for (hview *p = v; p && p->parent; p = p->parent) { x += p->x - p->parent->bx; y += p->y - p->parent->by; }
    *ox = x; *oy = y;
}
/* the root of a window and its content view (kHIViewWindowContentID, 'wind' 1) */
static hview *win_root(cwin *c);
static hview *content_of(cwin *c) { hview *r = win_root(c); return r ? r->kid : NULL; }

/* ---------------------------------------------------------------- the plug-in's window */
static pipc_shm *g_psh;                    /* the shared block: the picture goes there */
static void (*g_service)(int);             /* answers the host (plughost.h ph_service) */
static int g_in_event;                     /* inside an event the plug-in handles: input only updates the mouse state */
static float g_mx, g_my;                   /* the mouse, in the window */
static UInt32 g_btn, g_mods;               /* buttons down (bit 0 primary), Carbon modifiers */
static int g_dirty_draw; static float g_dr[4];   /* views to draw: the union of what was invalidated */
static hview *g_focus, *g_under;
static uint64_t g_last_present;
static hview *g_roots[64]; static int g_nroots;
static hview *win_root(cwin *c) {
    if (!c) return NULL;
    for (int i = 0; i < g_nroots; i++) if (g_roots[i]->win == c) return g_roots[i];
    if (g_nroots >= 64) return NULL;
    hview *r = view_new(0, 0, c->w, c->h); r->win = c; r->sig = 0; r->id = 0;
    hview *ct = view_new(0, 0, c->w, c->h); ct->sig = 'wind'; ct->id = 1; view_add(r, ct);
    g_roots[g_nroots++] = r; return r;
}
static void dirty_rect(cwin *c, float x, float y, float w, float h) {
    if (!c || c != g_pwin || w <= 0 || h <= 0) { if (c && c != g_pwin) c->view.needsDisplay = YES; return; }
    if (!g_dirty_draw) { g_dr[0] = x; g_dr[1] = y; g_dr[2] = x + w; g_dr[3] = y + h; }
    else { g_dr[0] = fminf(g_dr[0], x); g_dr[1] = fminf(g_dr[1], y); g_dr[2] = fmaxf(g_dr[2], x + w); g_dr[3] = fmaxf(g_dr[3], y + h); }
    g_dirty_draw = 1;
}
static void view_dirty(hview *v) { if (!v) return; float ox, oy; view_origin(v, &ox, &oy); dirty_rect(view_window(v), ox, oy, v->w, v->h); }

static OSStatus view_dispatch(hview *v, EventRef ev) {
    UInt32 cl = GetEventClass(ev), k = GetEventKind(ev);
    for (int i = 0; v && i < v->nh; i++) {
        whandler *h = &v->hs[i];
        if (!h->live || h->cls != cl || h->kind != k) continue;
        g_in_event++; OSStatus r = call_program_handler(h->upp, OUR_CALLREF, ev, h->user); g_in_event--;
        if (r != eventNotHandledErr) return r;
    }
    return eventNotHandledErr;
}
/* a window event for the plug-in's window: its handlers only (the native application target knows no such window) */
static OSStatus pwin_dispatch(cwin *c, EventRef ev) {
    UInt32 cl = GetEventClass(ev), k = GetEventKind(ev);
    for (int i = 0; c && i < c->nh; i++) {
        whandler *h = &c->hs[i];
        if (!h->live || h->cls != cl || h->kind != k) continue;
        g_in_event++; OSStatus r = call_program_handler(h->upp, OUR_CALLREF, ev, h->user); g_in_event--;
        if (r != eventNotHandledErr) return r;
    }
    return eventNotHandledErr;
}

/* ---- QuickDraw regions, as the plug-in sees them: a Handle to {rgnSize, rgnBBox}; only rectangles are kept ---- */
static uint32_t rgn_new(void) { uint32_t *h = lo_alloc(8, 1); int16_t *r = lo_alloc(16, 1); r[0] = 10; h[0] = A32(r); return A32(h); }
static int16_t *rgn_box(uint32_t h) { if (!h) return NULL; uint32_t d = *(uint32_t *)P(h); return d ? (int16_t *)P(d) + 1 : NULL; }

/* ---- drawing: the dirty views, as HIToolbox draws a composited window: each view, then its subviews ---- */
static void draw_view(hview *v, CGContextRef g, float ox, float oy, uint32_t rgn) {
    if (!v->visible) return;
    float ax = ox + v->x, ay = oy + v->y;
    if (v->parent) {                     /* the root draws nothing itself */
        float x0 = fmaxf(ax, g_dr[0]), y0 = fmaxf(ay, g_dr[1]), x1 = fminf(ax + v->w, g_dr[2]), y1 = fminf(ay + v->h, g_dr[3]);
        if (x1 <= x0 || y1 <= y0) return;
        CGContextSaveGState(g);
        CGContextTranslateCTM(g, ax, ay); CGContextClipToRect(g, CGRectMake(0, 0, v->w, v->h));
        CGContextTranslateCTM(g, -v->bx, -v->by);
        int16_t *b = rgn_box(rgn); b[0] = (int16_t)(y0 - ay + v->by); b[1] = (int16_t)(x0 - ax + v->bx); b[2] = (int16_t)(y1 - ay + v->by); b[3] = (int16_t)(x1 - ax + v->bx);
        EventRef ev = NULL; CreateEvent(NULL, kEventClassControl, kEventControlDraw, GetCurrentEventTime(), 0, &ev);
        void *vp = (void *)(uintptr_t)v->self; SetEventParameter(ev, kEventParamDirectObject, typeControlRef, sizeof vp, &vp);
        SetEventParameter(ev, kEventParamCGContextRef, typeCGContextRef, sizeof g, &g);
        uint64_t rh = rgn; SetEventParameter(ev, kEventParamRgnHandle, typeQDRgnHandle, sizeof rh, &rh);
        if (view_dispatch(v, ev) == eventNotHandledErr && v->edit) edit_draw(v, g);
        ReleaseEvent(ev);
        CGContextRestoreGState(g);
    }
    for (hview *k = v->kid; k; k = k->next) draw_view(k, g, ax - v->bx, ay - v->by, rgn);
}
static void plug_draw(void) {
    cwin *c = g_pwin; if (!c || !g_dirty_draw) return;
    g_dirty_draw = 0;
    static uint32_t rgn; if (!rgn) rgn = rgn_new();
    CGContextRef g = c->ctx;
    CGContextSaveGState(g);
    CGContextTranslateCTM(g, 0, c->bh); CGContextScaleCTM(g, 1, -1);      /* composited: top left origin, y down */
    CGContextClipToRect(g, CGRectMake(0, 0, c->w, c->h));
    hview *r = win_root(c);
    if (r) draw_view(r, g, 0, 0, rgn);
    CGContextRestoreGState(g);
    g_dirty_present = 1;
}
/* the window's bitmap (its port is the top left) into the shared picture */
static void plug_present(int force) {
    cwin *c = g_pwin; if (!c || !g_psh || (!g_dirty_present && !force)) return;
    g_dirty_present = 0; g_last_present = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    const uint8_t *px = CGBitmapContextGetData(c->ctx); size_t stride = CGBitmapContextGetBytesPerRow(c->ctx);
    int w = c->w < PIPC_FBW ? c->w : PIPC_FBW, h = c->h < PIPC_FBH ? c->h : PIPC_FBH;
    for (int y = 0; y < h; y++) memcpy(g_psh->fb + (size_t)y * PIPC_FBW, px + (size_t)y * stride, 4 * (size_t)w);
    __atomic_add_fetch(&g_psh->ed_seq, 1, __ATOMIC_RELEASE);
}
/* inside a plug-in's own loop (it polls the mouse, or runs the event loop itself): answer the host, follow the
   mouse, and show what it drew; draw only where the event loop would (draw = 1) */
static void plug_poll(int draw) {
    if (!g_pwin) return;
    if (g_service) g_service(0);
    if (draw) plug_draw();
    if (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - g_last_present > 15000000) { if (cwin_of_ctx(g_pwin->ctx) && !draw) g_dirty_present = 1; plug_present(0); }
}

/* the window the plug-in's editor opens in: w x h, hidden, composited */
uint32_t m32_plug_open(pipc_shm *sh, int w, int h) {
    app_ready();
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];   /* a helper: no Dock icon; its menus can still open */
    g_psh = sh;
    cwin *c = lo_alloc(sizeof *c, 1);
    c->magic = (uint32_t)WIN_MAGIC; c->self = A32(c); c->target[0] = (uint32_t)WIN_MAGIC + 1; c->target[1] = A32(c);
    c->wclass = kDocumentWindowClass; c->visible = 1;
    make_backing(c, w > 0 ? w : 1, h > 0 ? h : 1);
    if (g_nwins < 256) g_wins[g_nwins++] = c;
    g_pwin = c; win_root(c);
    g_btn = 0; g_mods = 0; g_focus = g_under = NULL;
    return c->self;
}
static void pwin_resize(int w, int h) {
    cwin *c = g_pwin; if (!c || w < 1 || h < 1) return;
    make_backing(c, w, h);
    hview *r = win_root(c); if (r) { r->w = w; r->h = h; if (r->kid) { r->kid->w = w; r->kid->h = h; } }
    dirty_rect(c, 0, 0, w, h);
}
void m32_plug_opened(int w, int h) { pwin_resize(w, h); plug_draw(); plug_present(1); }
void m32_plug_close(void) {
    cwin *c = g_pwin; g_pwin = NULL;
    for (int i = 0; i < g_nroots; i++) if (g_roots[i]->win == c) { g_roots[i] = g_roots[--g_nroots]; break; }
    for (int i = 0; i < g_nwins; i++) if (g_wins[i] == c) { g_wins[i] = g_wins[--g_nwins]; break; }
    if (c) { c->magic = 0; CGContextRelease(c->ctx); }
}
void m32_plug_place(int x, int y) { g_sx = x; g_sy = y; }
void m32_plug_service_hook(void (*f)(int)) { g_service = f; }
/* the editor's events and timers (the native run loop: Carbon timers the plug-in installed), then its picture */
void m32_plug_pump(void) {
    @autoreleasepool {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
        plug_draw(); plug_present(0);
    }
}

/* ---- input ---- */
static hview *view_at(hview *v, float x, float y) {     /* x, y in v's parent's content */
    if (!v->visible || (v->parent && (x < v->x || y < v->y || x >= v->x + v->w || y >= v->y + v->h))) return NULL;
    float lx = x - (v->parent ? v->x : 0) + v->bx, ly = y - (v->parent ? v->y : 0) + v->by;
    hview *hit = NULL;
    for (hview *k = v->kid; k; k = k->next) { hview *h = view_at(k, lx, ly); if (h) hit = h; }   /* the last added is on top */
    return hit ? hit : v;
}
static EventRef mouse_event(UInt32 kind, int button, int clicks) {
    EventRef ev = NULL; CreateEvent(NULL, kEventClassMouse, kind, GetCurrentEventTime(), 0, &ev);
    HIPoint wp = CGPointMake(g_mx, g_my), gp = CGPointMake(g_sx + g_mx, g_sy + g_my);
    SetEventParameter(ev, kEventParamMouseLocation, typeHIPoint, sizeof gp, &gp);
    SetEventParameter(ev, kEventParamWindowMouseLocation, typeHIPoint, sizeof wp, &wp);
    void *w = (void *)(uintptr_t)g_pwin->self; SetEventParameter(ev, kEventParamWindowRef, typeWindowRef, sizeof w, &w);
    SetEventParameter(ev, kEventParamKeyModifiers, typeUInt32, 4, &g_mods);
    EventMouseButton b = (EventMouseButton)(button + 1); SetEventParameter(ev, kEventParamMouseButton, typeMouseButton, sizeof b, &b);
    UInt32 cc = (UInt32)clicks; SetEventParameter(ev, kEventParamClickCount, typeUInt32, 4, &cc);
    UInt32 chord = g_btn; SetEventParameter(ev, kEventParamMouseChord, typeUInt32, 4, &chord);
    HIPoint d = CGPointZero; SetEventParameter(ev, kEventParamMouseDelta, typeHIPoint, sizeof d, &d);
    return ev;
}
static OSStatus control_event(hview *v, UInt32 kind, int button) {   /* kEventControlClick / Track / ContextualMenuClick, in v */
    float ox, oy; view_origin(v, &ox, &oy);
    EventRef ev = NULL; CreateEvent(NULL, kEventClassControl, kind, GetCurrentEventTime(), 0, &ev);
    void *vp = (void *)(uintptr_t)v->self; SetEventParameter(ev, kEventParamDirectObject, typeControlRef, sizeof vp, &vp);
    HIPoint lp = CGPointMake(g_mx - ox + v->bx, g_my - oy + v->by);
    SetEventParameter(ev, kEventParamMouseLocation, typeHIPoint, sizeof lp, &lp);
    SetEventParameter(ev, kEventParamWindowMouseLocation, typeHIPoint, sizeof lp, &lp);
    SetEventParameter(ev, kEventParamKeyModifiers, typeUInt32, 4, &g_mods);
    EventMouseButton b = (EventMouseButton)(button + 1); SetEventParameter(ev, kEventParamMouseButton, typeMouseButton, sizeof b, &b);
    UInt32 cc = 1; SetEventParameter(ev, kEventParamClickCount, typeUInt32, 4, &cc);
    OSStatus r = view_dispatch(v, ev); ReleaseEvent(ev); return r;
}
static UInt32 carbon_mods_of(int m) { return (m & PM_SHIFT ? shiftKey : 0) | (m & PM_CMD ? cmdKey : 0) | (m & PM_ALT ? optionKey : 0) | (m & PM_CTRL ? controlKey : 0); }
void m32_plug_input(const pipc_input *in) {
    cwin *c = g_pwin; if (!c) return;
    g_mods = carbon_mods_of(in->mods);
    if (in->type == PI_MOVE || in->type == PI_DOWN || in->type == PI_UP || in->type == PI_WHEEL) { g_mx = in->x; g_my = in->y; }
    int b = in->button >= 0 && in->button < 3 ? in->button : 0;
    if (in->type == PI_DOWN) g_btn |= 1u << b; else if (in->type == PI_UP) g_btn &= ~(1u << b);
    if (g_in_event) return;               /* the plug-in's own loop reads the state above */
    hview *r = win_root(c); if (!r) return;
    switch (in->type) {
    case PI_MOVE: case PI_LEAVE: {
        hview *u = in->type == PI_LEAVE ? NULL : view_at(r, g_mx, g_my);
        if (g_under && u != g_under && !g_btn) {          /* left a view: its tracking area's exit */
            EventRef ev = NULL; CreateEvent(NULL, kEventClassControl, kEventControlTrackingAreaExited, GetCurrentEventTime(), 0, &ev);
            float ox, oy; view_origin(g_under, &ox, &oy); HIPoint lp = CGPointMake(g_mx - ox, g_my - oy);
            SetEventParameter(ev, kEventParamMouseLocation, typeHIPoint, sizeof lp, &lp); SetEventParameter(ev, kEventParamKeyModifiers, typeUInt32, 4, &g_mods);
            view_dispatch(g_under, ev); ReleaseEvent(ev);
        }
        g_under = u;
        if (in->type == PI_LEAVE) break;
        EventRef ev = mouse_event(g_btn ? kEventMouseDragged : kEventMouseMoved, in->button >= 0 ? b : 0, 0);
        pwin_dispatch(c, ev); ReleaseEvent(ev); break; }
    case PI_DOWN: {
        EventRef ev = mouse_event(kEventMouseDown, b, in->clicks > 0 ? in->clicks : 1);
        OSStatus res = pwin_dispatch(c, ev); ReleaseEvent(ev);
        if (res != eventNotHandledErr) break;
        /* the window's handlers left it: the view under the mouse gets the click, then its own tracking */
        hview *v = view_at(r, g_mx, g_my); g_focus = v;
        for (; v && v->parent; v = v->parent) {
            OSStatus cr = control_event(v, b == 1 ? kEventControlContextualMenuClick : kEventControlClick, b);
            if (cr == eventNotHandledErr && b != 1) cr = control_event(v, kEventControlTrack, b);
            if (cr != eventNotHandledErr) break;
        }
        break; }
    case PI_UP: { EventRef ev = mouse_event(kEventMouseUp, b, in->clicks > 0 ? in->clicks : 1); pwin_dispatch(c, ev); ReleaseEvent(ev); break; }
    case PI_WHEEL: {
        EventRef ev = mouse_event(kEventMouseWheelMoved, 0, 0);
        EventMouseWheelAxis ax = kEventMouseWheelAxisY; SetEventParameter(ev, kEventParamMouseWheelAxis, typeMouseWheelAxis, sizeof ax, &ax);
        SInt32 d = in->wheel / 120 ? in->wheel / 120 : (in->wheel > 0 ? 1 : -1); SetEventParameter(ev, kEventParamMouseWheelDelta, typeSInt32, 4, &d);
        OSStatus res = eventNotHandledErr;
        for (hview *v = view_at(r, g_mx, g_my); v && v->parent && res == eventNotHandledErr; v = v->parent) res = view_dispatch(v, ev);
        if (res == eventNotHandledErr) pwin_dispatch(c, ev);
        ReleaseEvent(ev); break; }
    case PI_KEYDOWN: case PI_KEYUP: {
        UniChar u = (UniChar)in->chr; char mc = u < 128 ? (char)u : '?';
        UInt32 code = (UInt32)in->keycode;
        EventRef raw = NULL; CreateEvent(NULL, kEventClassKeyboard, in->type == PI_KEYDOWN ? kEventRawKeyDown : kEventRawKeyUp, GetCurrentEventTime(), 0, &raw);
        SetEventParameter(raw, kEventParamKeyMacCharCodes, typeChar, 1, &mc);
        SetEventParameter(raw, kEventParamKeyCode, typeUInt32, 4, &code);
        SetEventParameter(raw, kEventParamKeyModifiers, typeUInt32, 4, &g_mods);
        if (u) SetEventParameter(raw, kEventParamKeyUnicodes, typeUnicodeText, 2, &u);
        OSStatus res = eventNotHandledErr;
        if (in->type == PI_KEYDOWN && u) {    /* text input first (a plug-in's text field), with the raw key inside */
            EventRef ti = NULL; CreateEvent(NULL, kEventClassTextInput, kEventTextInputUnicodeForKeyEvent, GetCurrentEventTime(), 0, &ti);
            SetEventParameter(ti, kEventParamTextInputSendText, typeUnicodeText, 2, &u);
            SetEventParameter(ti, kEventParamTextInputSendKeyboardEvent, typeEventRef, sizeof raw, &raw);
            res = pwin_dispatch(c, ti); ReleaseEvent(ti);
        }
        for (hview *v = g_focus; v && v->parent && res == eventNotHandledErr; v = v->parent) res = view_dispatch(v, raw);
        if (res == eventNotHandledErr && g_focus && g_focus->edit && in->type == PI_KEYDOWN) { edit_key(g_focus, raw); res = noErr; }
        if (res == eventNotHandledErr) pwin_dispatch(c, raw);
        ReleaseEvent(raw); break; }
    }
    plug_draw(); plug_present(0);
}

/* ---------------------------------------------------------------- the HIView and Control Manager calls */
#define V(i) view_of(a[i])
static void put_hirect(uint32_t p, float x, float y, float w, float h) { if (p) { float *r = P(p); r[0] = x; r[1] = y; r[2] = w; r[3] = h; } }
MAC(CreateUserPaneControl) {   /* (window, const Rect *bounds, features, ControlRef *out) */
    const int16_t *r = P(a[1]); hview *v = view_new(r ? r[1] : 0, r ? r[0] : 0, r ? r[3] - r[1] : 0, r ? r[2] - r[0] : 0); v->features = a[2];
    cwin *c = win_of(a[0]); if (c) { hview *ct = content_of(c); if (ct) view_add(ct, v); }
    EventRef ev = NULL; CreateEvent(NULL, kEventClassControl, kEventControlInitialize, GetCurrentEventTime(), 0, &ev); view_dispatch(v, ev); ReleaseEvent(ev);
    if (a[3]) *(uint32_t *)P(a[3]) = v->self;
    return 0;
}
MAC(CreateRootControl)      { cwin *c = win_of(a[0]); hview *ct = content_of(c); if (a[1]) *(uint32_t *)P(a[1]) = ct ? ct->self : 0; return ct ? 0 : (uint32_t)errInvalidWindowRef; }
MAC(GetRootControl)         { cwin *c = win_of(a[0]); hview *ct = content_of(c); if (a[1]) *(uint32_t *)P(a[1]) = ct ? ct->self : 0; return ct ? 0 : (uint32_t)errNoRootControl; }
MAC(EmbedControl)           { hview *v = V(0), *p = V(1); if (!v || !p) return (uint32_t)errInvalidControl; view_add(p, v); view_dirty(v); return 0; }
MAC(HIViewAddSubview)       { hview *p = V(0), *v = V(1); if (!v || !p) return (uint32_t)errInvalidControl; view_add(p, v); view_dirty(v); return 0; }
MAC(HIViewRemoveFromSuperview) { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; view_dirty(v); view_unlink(v); if (g_focus == v) g_focus = NULL; if (g_under == v) g_under = NULL; return 0; }
MAC(DisposeControl)         { hview *v = V(0); if (v) { view_unlink(v); if (g_focus == v) g_focus = NULL; if (g_under == v) g_under = NULL; v->magic = 0; } return 0; }
MAC(HIViewGetRoot)          { cwin *c = win_of(a[0]); hview *r = win_root(c); return r ? r->self : 0; }
MAC(HIViewFindByID) {       /* (start, HIViewID {signature, id} by value, HIViewRef *out) */
    hview *s = V(0); uint32_t sig = a[1], id = a[2]; hview *found = NULL;
    hview *stack[256]; int n = 0; if (s) stack[n++] = s;
    while (n && !found) { hview *v = stack[--n]; if (v->sig == sig && v->id == id && sig) found = v; for (hview *k = v->kid; k && n < 256; k = k->next) stack[n++] = k; }
    if (a[3]) *(uint32_t *)P(a[3]) = found ? found->self : 0;
    return found ? 0 : (uint32_t)errUnknownControl;
}
MAC(HIViewGetSuperview)     { hview *v = V(0); return v && v->parent ? v->parent->self : 0; }
MAC(HIViewGetWindow)        { hview *v = V(0); cwin *c = view_window(v); return c ? c->self : 0; }
MAC(GetControlOwner)        { hview *v = V(0); cwin *c = view_window(v); return c ? c->self : 0; }
MAC(HIViewSetFrame) {       /* (view, const HIRect *) */
    hview *v = V(0); const float *r = P(a[1]); if (!v || !r) return (uint32_t)errInvalidControl;
    view_dirty(v); int sized = v->w != r[2] || v->h != r[3];
    v->x = r[0]; v->y = r[1]; v->w = r[2]; v->h = r[3]; view_dirty(v);
    if (sized) { EventRef ev = NULL; CreateEvent(NULL, kEventClassControl, kEventControlBoundsChanged, GetCurrentEventTime(), 0, &ev); void *vp = (void *)(uintptr_t)v->self; SetEventParameter(ev, kEventParamDirectObject, typeControlRef, sizeof vp, &vp); view_dispatch(v, ev); ReleaseEvent(ev); }
    return 0;
}
MAC(HIViewGetFrame)         { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; put_hirect(a[1], v->x, v->y, v->w, v->h); return 0; }
MAC(HIViewGetBounds)        { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; put_hirect(a[1], v->bx, v->by, v->w, v->h); return 0; }
MAC(HIViewSetBoundsOrigin)  { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; memcpy(&v->bx, &a[1], 4); memcpy(&v->by, &a[2], 4); view_dirty(v); return 0; }
MAC(HIViewMoveBy)           { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; float dx, dy; memcpy(&dx, &a[1], 4); memcpy(&dy, &a[2], 4); view_dirty(v); v->x += dx; v->y += dy; view_dirty(v); return 0; }
MAC(HIViewPlaceInSuperviewAt) { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; view_dirty(v); memcpy(&v->x, &a[1], 4); memcpy(&v->y, &a[2], 4); view_dirty(v); return 0; }
MAC(HIViewSetVisible)       { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; v->visible = a[1] & 0xff; view_dirty(v); return 0; }
MAC(HIViewIsVisible)        { hview *v = V(0); return v && v->visible; }
MAC(SetControlVisibility)   { hview *v = V(0); if (!v) return (uint32_t)errInvalidControl; v->visible = a[1] & 0xff; view_dirty(v); return 0; }
MAC(HIViewSetNeedsDisplay)  { if (a[1] & 0xff) view_dirty(V(0)); return 0; }
MAC(HIViewSetNeedsDisplayInRect) {   /* (view, const HIRect *, Boolean) */
    hview *v = V(0); const float *r = P(a[1]); if (!v || !(a[2] & 0xff)) return 0;
    if (!r) { view_dirty(v); return 0; }
    float ox, oy; view_origin(v, &ox, &oy); dirty_rect(view_window(v), ox + r[0] - v->bx, oy + r[1] - v->by, r[2], r[3]); return 0;
}
MAC(HIViewRender)           { plug_draw(); plug_present(1); return 0; }
MAC(Draw1Control)           { view_dirty(V(0)); plug_draw(); return 0; }
MAC(HIViewScrollRect)       { view_dirty(V(0)); return 0; }
MAC(HIViewConvertPoint) {   /* (HIPoint *, from view, to view): NULL is the window's root */
    float *p = P(a[0]); hview *f = V(1), *t = V(2); if (!p) return (uint32_t)paramErr;
    float fx = 0, fy = 0, tx = 0, ty = 0;
    if (f) { view_origin(f, &fx, &fy); fx -= f->bx; fy -= f->by; } if (t) { view_origin(t, &tx, &ty); tx -= t->bx; ty -= t->by; }
    p[0] += fx - tx; p[1] += fy - ty; return 0;
}
MAC(HIViewConvertRect) {    /* (HIRect *, from, to) */
    float *p = P(a[0]); hview *f = V(1), *t = V(2); if (!p) return (uint32_t)paramErr;
    float fx = 0, fy = 0, tx = 0, ty = 0;
    if (f) { view_origin(f, &fx, &fy); fx -= f->bx; fy -= f->by; } if (t) { view_origin(t, &tx, &ty); tx -= t->bx; ty -= t->by; }
    p[0] += fx - tx; p[1] += fy - ty; return 0;
}
/* coordinate spaces: 1 = screen (72 dpi), 3 = window, 4 = view, 2 = screen pixels */
static void to_window(uint32_t space, uint32_t obj, float *x, float *y) {
    if (space == 4) { hview *v = view_of(obj); if (v) { float ox, oy; view_origin(v, &ox, &oy); *x += ox - v->bx; *y += oy - v->by; } }
    else if (space == 1 || space == 2) { *x -= g_sx; *y -= g_sy; }
}
static void from_window(uint32_t space, uint32_t obj, float *x, float *y) {
    if (space == 4) { hview *v = view_of(obj); if (v) { float ox, oy; view_origin(v, &ox, &oy); *x -= ox - v->bx; *y -= oy - v->by; } }
    else if (space == 1 || space == 2) { *x += g_sx; *y += g_sy; }
}
MAC(HIPointConvert)         { float *p = P(a[0]); if (!p) return (uint32_t)paramErr; to_window(a[1], a[2], &p[0], &p[1]); from_window(a[3], a[4], &p[0], &p[1]); return 0; }
MAC(HIRectConvert)          { float *p = P(a[0]); if (!p) return (uint32_t)paramErr; to_window(a[1], a[2], &p[0], &p[1]); from_window(a[3], a[4], &p[0], &p[1]); return 0; }
MAC(HIViewGetViewForMouseEvent) {   /* (start, event, HIViewRef *out): the deepest view under the event's window point */
    hview *s = V(0); EventRef ev = HP(a[1]); HIPoint wp = CGPointMake(g_mx, g_my);
    if (ev) GetEventParameter(ev, kEventParamWindowMouseLocation, typeHIPoint, NULL, sizeof wp, NULL, &wp);
    hview *r = s; while (r && r->parent) r = r->parent;
    hview *hit = r ? view_at(r, (float)wp.x, (float)wp.y) : NULL;
    if (a[2]) *(uint32_t *)P(a[2]) = hit ? hit->self : (s ? s->self : 0);
    return hit || s ? 0 : (uint32_t)errInvalidControl;
}
MAC(HIViewGetSubviewHit)    { hview *v = V(0); const float *p = (const float *)&a[1]; hview *h = v ? view_at(v, p[0] + v->x, p[1] + v->y) : NULL; if (a[4]) *(uint32_t *)P(a[4]) = h && h != v ? h->self : 0; return 0; }
MAC(HIViewNewTrackingArea)  { if (a[3]) *(uint32_t *)P(a[3]) = 0x7c000000u | (a[0] & 0xffffff); return 0; }
MAC(HIViewDisposeTrackingArea) { return 0; }
MAC(HIViewAdvanceFocus)     { return 0; }
MAC(SetKeyboardFocus)       { hview *v = V(1); g_focus = v; return 0; }
MAC(GetKeyboardFocus)       { if (a[1]) *(uint32_t *)P(a[1]) = g_focus ? g_focus->self : 0; return 0; }
MAC(SetUserFocusWindow)     { return 0; }
MAC(SetControlDragTrackingEnabled) { return 0; }
MAC(SetAutomaticControlDragTrackingEnabledForWindow) { return 0; }
MAC(GetControlEventTarget)  { hview *v = V(0); return v ? A32(v->target) : 0; }
MAC(SetControlReference)    { hview *v = V(0); if (v) v->refcon = a[1]; return 0; }
MAC(GetControlReference)    { hview *v = V(0); return v ? v->refcon : 0; }
MAC(HIViewSetID)            { hview *v = V(0); if (v) { v->sig = a[1]; v->id = a[2]; } return 0; }
MAC(SetControlID)           { hview *v = V(0); const uint32_t *id = P(a[1]); if (v && id) { v->sig = id[0]; v->id = id[1]; } return 0; }
MAC(GetControlByID)         { cwin *c = win_of(a[0]); const uint32_t *id = P(a[1]); hview *r = win_root(c); uint32_t args[4] = {r ? r->self : 0, id ? id[0] : 0, id ? id[1] : 0, a[2]}; return n_mac_HIViewFindByID(args); }
MAC(GetWindowAttributes)    { if (a[1]) *(uint32_t *)P(a[1]) = kWindowCompositingAttribute | kWindowStandardHandlerAttribute | (win_of(a[0]) == g_pwin && g_pwin ? 0 : kWindowCloseBoxAttribute); return 0; }
MAC(IsWindowActive)         { return 1; }
MAC(IsWindowHilited)        { return 1; }
MAC(HIViewGetFirstSubview)  { hview *v = V(0); return v && v->kid ? v->kid->self : 0; }
MAC(HIViewGetNextView)      { hview *v = V(0); return v && v->next ? v->next->self : 0; }
MAC(HIObjectIsOfClass)      { return view_of(a[0]) ? 1 : 0; }
/* a view is released like a CF object (cf.m's CFRelease asks here first) */
int m32_view_release(uint32_t h) { hview *v = view_of(h); if (!v) return 0; if (--v->refs <= 0) { view_unlink(v); if (g_focus == v) g_focus = NULL; if (g_under == v) g_under = NULL; v->magic = 0; } return 1; }
int m32_view_retain(uint32_t h) { hview *v = view_of(h); if (!v) return 0; v->refs++; return 1; }

/* ---- the mouse and keyboard state a plug-in's own tracking loop reads ---- */
MAC(GetCurrentButtonState)      { plug_poll(0); return g_pwin ? g_btn : (uint32_t)GetCurrentButtonState(); }
MAC(GetCurrentEventButtonState) { plug_poll(0); return g_pwin ? g_btn : (uint32_t)GetCurrentEventButtonState(); }
MAC(GetCurrentKeyModifiers)     { plug_poll(0); return g_pwin ? g_mods : (uint32_t)GetCurrentKeyModifiers(); }
MAC(GetCurrentEventKeyModifiers) { plug_poll(0); return g_pwin ? g_mods : (uint32_t)GetCurrentEventKeyModifiers(); }
MAC(Button)                     { plug_poll(0); return g_pwin ? (g_btn & 1) != 0 : (GetCurrentButtonState() & 1) != 0; }
MAC(StillDown)                  { plug_poll(0); return g_pwin ? (g_btn & 1) != 0 : (GetCurrentButtonState() & 1) != 0; }
MAC(WaitMouseUp)                { plug_poll(0); return g_pwin ? (g_btn & 1) != 0 : (GetCurrentButtonState() & 1) != 0; }
MAC(GetMouse)                   { plug_poll(0); int16_t *p = P(a[0]); if (p) { if (g_pwin) { p[0] = (int16_t)g_my; p[1] = (int16_t)g_mx; } else { NSPoint m = [NSEvent mouseLocation]; p[0] = (int16_t)(screen_h() - m.y); p[1] = (int16_t)m.x; } } return 0; }
MAC(GetGlobalMouse)             { plug_poll(0); int16_t *p = P(a[0]); if (p) { if (g_pwin) { p[0] = (int16_t)(g_sy + g_my); p[1] = (int16_t)(g_sx + g_mx); } else { NSPoint m = [NSEvent mouseLocation]; p[0] = (int16_t)(screen_h() - m.y); p[1] = (int16_t)m.x; } } return 0; }
MAC(HIGetMousePosition)         { plug_poll(0); float *p = P(a[2]); if (p) { p[0] = g_mx; p[1] = g_my; from_window(a[0], a[1], &p[0], &p[1]); } return 0; }
MAC(GetDragMouse)               { return (uint32_t)paramErr; }
MAC(GetDragPasteboard)          { return (uint32_t)paramErr; }
MAC(GetDblTime)                 { return 30; }
MAC(GetCaretTime)               { return 30; }
MAC(Delay) {                    /* (ticks, UInt32 *final): the host is answered while it waits */
    uint64_t until = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + (uint64_t)a[0] * 1000000000ull / 60;
    do { plug_poll(1); usleep(2000); } while (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) < until);
    if (a[1]) *(uint32_t *)P(a[1]) = (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) * 60 / 1000000000ull); return 0;
}
MAC(RunCurrentEventLoop) {      /* (EventTimeout seconds, a double): the plug-in's own event loop */
    double t; memcpy(&t, a, 8);
    if (!g_pwin) { RunCurrentEventLoop(t); return 0; }
    uint64_t until = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + (uint64_t)(t > 0 ? t * 1e9 : 0);
    do { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true); plug_poll(1); if (t > 0) usleep(2000); } while (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) < until);
    return 0;
}
/* TrackMouseLocation(port, Point *out, MouseTrackingResult *): waits for the mouse to move or the button to go up */
MAC(TrackMouseLocation) {
    float x0 = g_mx, y0 = g_my; UInt32 b0 = g_btn;
    if (!g_pwin) return (uint32_t)paramErr;
    for (int i = 0; i < 6000; i++) { plug_poll(1); if (g_mx != x0 || g_my != y0 || g_btn != b0) break; usleep(5000); }
    int16_t *p = P(a[1]); if (p) { p[0] = (int16_t)g_my; p[1] = (int16_t)g_mx; }
    if (a[2]) *(uint16_t *)P(a[2]) = !(g_btn & 1) ? kMouseTrackingMouseReleased : (g_mx != x0 || g_my != y0) ? kMouseTrackingMouseDragged : kMouseTrackingTimedOut;
    return 0;
}
MAC(TrackMouseLocationWithOptions) { uint32_t b[3] = {a[0], a[3], a[5]}; if (a[4]) *(uint32_t *)P(a[4]) = 0; return n_mac_TrackMouseLocation(b); }

/* ---- the window calls that differ for the editor's window (no NSWindow) ---- */
static int pwin(uint32_t h) { return g_pwin && win_of(h) == g_pwin; }

/* ---- a text field: what a plug-in types a value into ---- */
static void edit_key(hview *v, EventRef raw) {
    UniChar u = 0; UInt32 code = 0; GetEventParameter(raw, kEventParamKeyUnicodes, typeUnicodeText, NULL, 2, NULL, &u); GetEventParameter(raw, kEventParamKeyCode, typeUInt32, NULL, 4, NULL, &code);
    if (!v->text) v->text = [[NSMutableString alloc] init];
    if (code == 51 || u == 8 || u == 127) { if (v->text.length) [v->text deleteCharactersInRange:NSMakeRange(v->text.length - 1, 1)]; }
    else if (u >= 32 && u < 0xf700) [v->text appendString:[NSString stringWithCharacters:&u length:1]];
    view_dirty(v);
}
static void edit_draw(hview *v, CGContextRef g) {
    CGContextSetRGBFillColor(g, 1, 1, 1, 1); CGContextFillRect(g, CGRectMake(0, 0, v->w, v->h));
    CGContextSetRGBStrokeColor(g, 0.3, 0.3, 0.3, 1); CGContextStrokeRect(g, CGRectMake(0.5, 0.5, v->w - 1, v->h - 1));
    NSString *t = v->text ?: @""; CTFontRef f = CTFontCreateWithName(CFSTR("Helvetica"), fminf(fmaxf(v->h - 6, 8), 13), NULL);
    NSDictionary *at = @{(id)kCTFontAttributeName: (id)f, (id)kCTForegroundColorFromContextAttributeName: @YES};
    CTLineRef l = CTLineCreateWithAttributedString((CFAttributedStringRef)[[[NSAttributedString alloc] initWithString:[t stringByAppendingString:@"|"] attributes:at] autorelease]);
    CGContextSetRGBFillColor(g, 0, 0, 0, 1);
    CGContextSaveGState(g); CGContextTranslateCTM(g, 3, v->h / 2 + (CTFontGetAscent(f) - CTFontGetDescent(f)) / 2); CGContextScaleCTM(g, 1, -1);
    CGContextSetTextPosition(g, 0, 0); CTLineDraw(l, g); CGContextRestoreGState(g);
    CFRelease(l); CFRelease(f);
}
MAC(CreateEditUnicodeTextControl) {   /* (window, const Rect *, CFStringRef text, Boolean password, style, ControlRef *out) */
    const int16_t *r = P(a[1]); hview *v = view_new(r ? r[1] : 0, r ? r[0] : 0, r ? r[3] - r[1] : 0, r ? r[2] - r[0] : 0);
    v->edit = 1; v->text = [[NSMutableString alloc] initWithString:(NSString *)O(a[2]) ?: @""];
    cwin *c = win_of(a[0]); if (c) { hview *ct = content_of(c); if (ct) view_add(ct, v); }
    if (a[5]) *(uint32_t *)P(a[5]) = v->self;
    return 0;
}
MAC(GetControlData) {   /* (control, part, tag, size, void *buffer, Size *actual) */
    hview *v = V(0); if (!v || !v->edit) return (uint32_t)errDataNotSupported;
    if (a[2] == 'cfst') { if (a[4]) *(uint32_t *)P(a[4]) = H(CFBridgingRetain([v->text copy])); if (a[5]) *(uint32_t *)P(a[5]) = 4; return 0; }
    if (a[2] == 'text') { const char *u = v->text.UTF8String; uint32_t n = (uint32_t)strlen(u); if (a[4]) memcpy(P(a[4]), u, n < a[3] ? n : a[3]); if (a[5]) *(uint32_t *)P(a[5]) = n; return 0; }
    if (a[2] == 'sele') { if (a[4]) { int16_t *s = P(a[4]); s[0] = s[1] = (int16_t)v->text.length; } return 0; }
    return (uint32_t)errDataNotSupported;
}
MAC(GetControlDataSize) { hview *v = V(0); if (!v || !v->edit) return (uint32_t)errDataNotSupported; if (a[3]) *(uint32_t *)P(a[3]) = a[2] == 'text' ? (uint32_t)strlen(v->text.UTF8String) : 4; return 0; }
MAC(SetControlData) {   /* (control, part, tag, size, const void *data) */
    hview *v = V(0); if (!v || !v->edit) return (uint32_t)errDataNotSupported;
    if (a[2] == 'cfst' && a[4]) { [v->text setString:(NSString *)O(*(uint32_t *)P(a[4])) ?: @""]; view_dirty(v); }
    else if (a[2] == 'text' && a[4]) { [v->text setString:[[[NSString alloc] initWithBytes:P(a[4]) length:a[3] encoding:NSUTF8StringEncoding] autorelease] ?: @""]; view_dirty(v); }
    return 0;
}
/* an event the plug-in sends to a view or to its window itself */
OSStatus m32_view_send(hview *v, EventRef ev) {
    OSStatus r = view_dispatch(v, ev);
    if (r == eventNotHandledErr && v->edit && GetEventClass(ev) == kEventClassKeyboard && GetEventKind(ev) != kEventRawKeyUp) { edit_key(v, ev); r = noErr; }
    return r;
}
OSStatus m32_pwin_send(cwin *c, EventRef ev) { return pwin_dispatch(c, ev); }

/* ---- menus: the native Menu Manager, popped up where the editor is on the screen ---- */
extern OSStatus x_CreateNewMenu(MenuID, MenuAttributes, MenuRef *) __asm("_CreateNewMenu");
extern void     x_InsertMenu(MenuRef, MenuID) __asm("_InsertMenu");
extern void     x_DeleteMenu(MenuID) __asm("_DeleteMenu");
extern OSStatus x_InsertMenuItemTextWithCFString(MenuRef, CFStringRef, MenuItemIndex, MenuItemAttributes, MenuCommand) __asm("_InsertMenuItemTextWithCFString");
extern long     x_PopUpMenuSelect(MenuRef, short, short, MenuItemIndex) __asm("_PopUpMenuSelect");
extern OSStatus x_SetMenuItemHierarchicalMenu(MenuRef, MenuItemIndex, MenuRef) __asm("_SetMenuItemHierarchicalMenu");
MAC(CreateNewMenu)          { MenuRef m = NULL; OSStatus r = x_CreateNewMenu((MenuID)a[0], a[1], &m); if (a[2]) *(uint32_t *)P(a[2]) = PH(m); return (uint32_t)r; }
MAC(InsertMenu)             { x_InsertMenu(HP(a[0]), (MenuID)a[1]); return 0; }
MAC(DeleteMenu)             { x_DeleteMenu((MenuID)a[0]); return 0; }
MAC(DisposeMenu)            { MenuRef m = HP(a[0]); if (m) CFRelease(m); return 0; }
MAC(ReleaseMenu)            { MenuRef m = HP(a[0]); if (m) CFRelease(m); return 0; }
MAC(InsertMenuItemTextWithCFString) { return (uint32_t)x_InsertMenuItemTextWithCFString(HP(a[0]), (CFStringRef)O(a[1]), (MenuItemIndex)a[2], a[3], a[4]); }
MAC(SetItemCmd)             { x_SetMenuItemCommandKey(HP(a[0]), (MenuItemIndex)a[1], false, (UInt16)(uint8_t)a[2]); return 0; }   /* 64-bit: SetMenuItemCommandKey */
MAC(SetMenuItemHierarchicalID) { return (uint32_t)x_SetMenuItemHierarchicalMenu(HP(a[0]), (MenuItemIndex)a[1], x_GetMenuHandle((MenuID)a[2])); }   /* 64-bit: by the menu itself */
MAC(SetMenuItemHierarchicalMenu) { return (uint32_t)x_SetMenuItemHierarchicalMenu(HP(a[0]), (MenuItemIndex)a[1], HP(a[2])); }
MAC(SetMenuItemIconHandle)  { return 0; }
MAC(PopUpMenuSelect) {      /* (menu, top, left, item): the menu opens over the editor, the helper comes forward for it */
    [NSApp activateIgnoringOtherApps:YES];
    long r = x_PopUpMenuSelect(HP(a[0]), (short)a[1], (short)a[2], (MenuItemIndex)a[3]);
    g_btn = 0;               /* the click that opened it ended inside the menu */
    return (uint32_t)r;
}
