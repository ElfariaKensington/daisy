/* The 64-bit VST 2 plug-in a host loads for a converted 32-bit plug-in. It has no audio code of its own: it starts
   the helper (the rewritten plug-in, plugclient.h) and passes every dispatcher call, parameter and block of audio
   across. The plug-in's own editor runs in the helper and is shown in the host's editor view (editview.m).
   Build: clang -bundle -arch x86_64 -arch arm64 vstshim.c editview.m -framework Cocoa -o <Name> */
#include "plugclient.h"
#include "editview.h"

typedef struct AEffect AEffect;
typedef intptr_t (*audioMasterCallback)(AEffect *, int32_t, int32_t, intptr_t, void *, float);
struct AEffect {                         /* VST 2 ABI, 64-bit layout (natural alignment) */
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
enum { effClose = 1, effEditGetRect = 13, effEditOpen = 14, effEditClose = 15, effEditIdle = 19, effFlagsHasEditor = 1, effFlagsCanReplacing = 1 << 4 };
enum { audioMasterAutomate = 0, audioMasterGetTime = 7, audioMasterSizeWindow = 15, audioMasterUpdateDisplay = 42, audioMasterBeginEdit = 43, audioMasterEndEdit = 44 };
typedef struct { int16_t top, left, bottom, right; } ERect;

typedef struct { AEffect e; pclient c; audioMasterCallback master; ERect rect; void *view; } shim;

/* what the plug-in told its host, passed on from the host's main thread (the editor view's timer) */
static void note(void *ctx, const pipc_note *n) {
    shim *s = ctx;
    switch (n->kind) {
    case PN_AUTOMATE: s->master(&s->e, audioMasterAutomate, n->index, 0, NULL, n->value); break;
    case PN_BEGIN: s->master(&s->e, audioMasterBeginEdit, n->index, 0, NULL, 0); break;
    case PN_END: s->master(&s->e, audioMasterEndEdit, n->index, 0, NULL, 0); break;
    case PN_SIZE: s->rect.bottom = (int16_t)n->h; s->rect.right = (int16_t)n->w; s->master(&s->e, audioMasterSizeWindow, n->w, n->h, NULL, 0); break;
    case PN_UPDATE: s->master(&s->e, audioMasterUpdateDisplay, 0, 0, NULL, 0); break;
    }
}
static intptr_t editor(shim *s, int32_t op, void *ptr) {
    pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_DISPATCH; m.opcode = op;
    if (op == effEditIdle) {                      /* the view drains the helper's notes; without one open, do it here */
        pipc_note n; while (!s->view && s->c.sh && PIPC_POP(s->c.sh, nt_w, nt_r, note, n)) note(s, &n);
        return 0;
    }
    if (op == effEditGetRect) {
        if (!ptr) return 0;
        if (!s->view) { if (pc_call(&s->c, &m) || !m.ret) return 0; memcpy(&s->rect, m.data, sizeof s->rect); }
        *(ERect **)ptr = &s->rect; return 1;
    }
    if (op == effEditOpen) {
        if (s->view) { dv_destroy(s->view); s->view = NULL; m.opcode = effEditClose; pc_call(&s->c, &m); m.opcode = effEditOpen; }
        if (!ptr || pc_call(&s->c, &m) || !m.ret) return 0;
        memcpy(&s->rect, m.data, sizeof s->rect);
        s->view = dv_create(&s->c, s->rect.right - s->rect.left, s->rect.bottom - s->rect.top, note, s);
        dv_attach(s->view, ptr);
        return 1;
    }
    /* effEditClose */
    if (s->view) { dv_destroy(s->view); s->view = NULL; }
    pc_call(&s->c, &m);
    return 0;
}
#define SH(e) ((shim *)(e))

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t index, intptr_t value, void *ptr, float opt) {
    shim *s = SH(e);
    if (op == effEditGetRect || op == effEditOpen || op == effEditClose || op == effEditIdle) return editor(s, op, ptr);
    pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA);
    m.op = PIPC_DISPATCH; m.opcode = op; m.index = index; m.value = value; m.opt = opt;
    if (pipc_in_string(op) && ptr) { strncpy((char *)m.data, ptr, PIPC_DATA - 1); m.data[PIPC_DATA - 1] = 0; }
    if (op == PV_SETCHUNK && ptr && s->c.sh) { size_t n = (size_t)value > PIPC_CHUNK ? PIPC_CHUNK : (size_t)value; memcpy(s->c.sh->chunk, ptr, n); m.len = (int32_t)n; }
    if (op == PV_PROCESSEVENTS && ptr && s->c.sh) {     /* VstEvents {numEvents, reserved, events[]}: 32-byte events, copied */
        int32_t n = *(int32_t *)ptr; void **ev = (void **)((char *)ptr + 16);
        if (n > (int32_t)(PIPC_CHUNK / 32)) n = PIPC_CHUNK / 32;
        if (n > (int32_t)(PIPC_EVENTS / 32)) n = PIPC_EVENTS / 32;
        for (int i = 0; i < n; i++) memcpy(s->c.sh->events + 32 * i, ev[i], 32);
        m.len = n * 32;
    }
    if (pc_call(&s->c, &m)) return 0;
    if (pipc_out_buffer(op) && ptr) {
        if (op == PV_GETINPUTPROPS || op == PV_GETOUTPUTPROPS) memcpy(ptr, m.data, 128);
        else if (op == PV_GETPARAMPROPS) memcpy(ptr, m.data, 152);
        else { m.data[PIPC_DATA - 1] = 0; strcpy(ptr, (char *)m.data); }
    }
    if (op == PV_GETCHUNK && ptr) {                     /* the chunk stays valid until the next request, as the API expects */
        static __thread uint8_t *keep; free(keep); keep = malloc(m.len ? m.len : 1); memcpy(keep, s->c.sh->chunk, m.len); *(void **)ptr = keep;
    }
    if (op == effClose) { if (s->view) { dv_destroy(s->view); s->view = NULL; } pc_stop(&s->c); free(s); }
    return (intptr_t)m.ret;
}
static void set_parameter(AEffect *e, int32_t i, float v) { pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_SETPARAM; m.index = i; m.fval = v; pc_call(&SH(e)->c, &m); }
static float get_parameter(AEffect *e, int32_t i) { pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_GETPARAM; m.index = i; return pc_call(&SH(e)->c, &m) ? 0 : m.fval; }
/* the host's transport for this block, for plug-ins that follow tempo (VstTimeInfo: eight doubles, then
   timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags) */
static void transport(shim *s) {
    pipc_shm *sh = s->c.sh; if (!sh) return;
    const double *d = (const double *)s->master(&s->e, audioMasterGetTime, 0, 0x2f00 /* ppq, tempo, bars, cycle, signature */, NULL, 0);
    pipc_time t; memset(&t, 0, sizeof t);
    if (d) {
        const int32_t *k = (const int32_t *)(d + 8);
        t.samplePos = d[0]; t.sampleRate = d[1]; t.ppqPos = d[3]; t.tempo = d[4]; t.barStartPos = d[5]; t.cycleStart = d[6]; t.cycleEnd = d[7];
        t.num = k[0]; t.den = k[1]; t.flags = k[5]; t.valid = 1;
    }
    sh->time = t;
}
static void run(AEffect *e, float **in, float **out, int32_t frames, int add) {
    shim *s = SH(e); pipc_shm *sh = s->c.sh;
    transport(s);
    for (int32_t done = 0; done < frames;) {
        int32_t n = frames - done > PIPC_MAXFRAMES ? PIPC_MAXFRAMES : frames - done;
        if (sh) for (int c = 0; c < e->numInputs && c < PIPC_MAXCH; c++) memcpy(sh->in[c], in[c] + done, 4 * (size_t)n);
        pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_PROCESS; m.value = n;
        int ok = sh && !pc_call(&s->c, &m);
        for (int c = 0; c < e->numOutputs && c < PIPC_MAXCH; c++)
            for (int32_t i = 0; i < n; i++) { float v = ok ? sh->out[c][i] : 0; out[c][done + i] = add ? out[c][done + i] + v : v; }
        done += n;
    }
}
static void process_replacing(AEffect *e, float **in, float **out, int32_t n) { run(e, in, out, n, 0); }
static void process_adding(AEffect *e, float **in, float **out, int32_t n) { run(e, in, out, n, 1); }

__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master) {
    shim *s = calloc(1, sizeof *s); if (!s) return NULL;
    s->master = master;
    if (pc_start(&s->c, (const void *)VSTPluginMain)) { pc_stop(&s->c); free(s); return NULL; }
    pipc_msg m; memset(&m, 0, sizeof m); m.op = PIPC_INFO;
    if (pc_call(&s->c, &m) || m.op != PIPC_INFO) { pc_stop(&s->c); free(s); return NULL; }   /* the helper found no plug-in */
    pipc_info in; memcpy(&in, m.data, sizeof in);
    AEffect *e = &s->e;
    e->magic = in.magic; e->numPrograms = in.numPrograms; e->numParams = in.numParams;
    e->numInputs = in.numInputs > PIPC_MAXCH ? PIPC_MAXCH : in.numInputs; e->numOutputs = in.numOutputs > PIPC_MAXCH ? PIPC_MAXCH : in.numOutputs;
    e->flags = in.flags | effFlagsCanReplacing;   /* the plug-in's own editor is offered when it has one */
    e->initialDelay = in.initialDelay; e->uniqueID = in.uniqueID; e->version = in.version; e->ioRatio = 1;
    e->dispatcher = dispatcher; e->process = process_adding; e->processReplacing = process_replacing;
    e->setParameter = set_parameter; e->getParameter = get_parameter; e->object = s;
    return e;
}
__attribute__((visibility("default"))) AEffect *main_macho(audioMasterCallback master) { return VSTPluginMain(master); }
