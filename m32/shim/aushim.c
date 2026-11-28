/* The 64-bit Audio Unit (v2, effect) a host loads for a converted 32-bit VST 2 plug-in. Like the VST shim it has no
   audio code: the helper process runs the rewritten plug-in (plugclient.h). This file is a plain-C Audio Unit: the
   factory named in Info.plist's AudioComponents entry returns the plug-in interface, and the selectors a host and
   auval use are answered here (formats, parameters from the plug-in's own names, connections and render callbacks,
   state save and restore through ClassInfo). A plug-in with an editor offers it as the unit's Cocoa view
   (kAudioUnitProperty_CocoaUI): the view factory class is in editview.m and its view shows the helper's picture.
   Build: clang -bundle -arch x86_64 -arch arm64 -DDV_AU aushim.c editview.m -framework AudioToolbox -framework Cocoa
   -framework CoreFoundation -o <Name> */
#include "plugclient.h"
#include "editview.h"
#include <AudioToolbox/AudioToolbox.h>
#include <AudioUnit/AUCocoaUIView.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#ifndef DV_FACTORY
#define DV_FACTORY DaisyViewFactory
#endif
#define DV_STR2(x) #x
#define DV_STR(x) DV_STR2(x)
enum { kDaisyInstanceProperty = 0x44415953 };     /* private: the factory's way from an AudioUnit to its instance */

enum { effSetSampleRate = 10, effSetBlockSize = 11, effMainsChanged = 12 };
#define MAXLIST 32

typedef struct { AudioUnitPropertyID id; AudioUnitPropertyListenerProc proc; void *user; } listener;
typedef struct {
    AudioComponentPlugInInterface itf;      /* must be first: the host calls through it */
    AudioComponentInstance inst; AudioComponentDescription desc;
    pclient c; pipc_info info; int ok;
    Float64 rate; UInt32 maxframes, initialized, bypass;
    AURenderCallbackStruct input_cb; AudioUnitConnection conn; int has_cb, has_conn;
    listener ls[MAXLIST]; int nls;
    AURenderCallbackStruct notify[8]; int nnotify;
    float *inbuf[PIPC_MAXCH];
    float *defaults; char (*names)[64];
    AUPreset preset;                        /* the present preset: a number and a name the host gives or reads back */
    int synth;                              /* an instrument: no audio input, MIDI in (type 'aumu') */
    uint8_t midi[256][32]; int nmidi; pthread_mutex_t mlock;   /* VstMidiEvents waiting for the next render */
    int started;                            /* the helper runs (it starts when audio or live values are first needed) */
    HostCallbackInfo host; int has_host;    /* the host's transport, for plug-ins that follow tempo */
    void *view;                             /* the editor view the host was given, while it lives */
    int hin, hout;                          /* the channels the host uses (mono or stereo of a wider plug-in) */
} au;
static int start_helper(au *a);
void *M32AUFactory(const AudioComponentDescription *desc);
void au_view_gone(void *ctx);
static void au_transport(au *a);

/* ---- the helper ---- */
static void dispatch(au *a, int32_t op, int32_t index, int64_t value, float opt, char *out) {
    if (start_helper(a)) return;
    pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA);
    m.op = PIPC_DISPATCH; m.opcode = op; m.index = index; m.value = value; m.opt = opt;
    if (pc_call(&a->c, &m)) return;
    if (out) { m.data[63] = 0; strcpy(out, (char *)m.data); }
}
static float get_param(au *a, int i) { if (start_helper(a)) return a->defaults[i]; pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_GETPARAM; m.index = i; return pc_call(&a->c, &m) ? 0 : m.fval; }
static void set_param(au *a, int i, float v) { if (start_helper(a)) return; pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_SETPARAM; m.index = i; m.fval = v; pc_call(&a->c, &m); }

static void notify(au *a, AudioUnitPropertyID id, AudioUnitScope sc, AudioUnitElement el) {
    for (int i = 0; i < a->nls; i++) if (a->ls[i].id == id) a->ls[i].proc(a->ls[i].user, a->inst, id, sc, el);
}
/* The host may use fewer channels than the plug-in has (a stereo track on an 8-channel analyser): its inputs are
   spread over the plug-in's (a mono input feeds every one) and its outputs are the plug-in's first ones. Stereo
   is offered by default; Logic lists an effect only for the channel layouts it says it can take. */
static UInt32 channels(au *a, AudioUnitScope sc) { return (UInt32)(sc == kAudioUnitScope_Input ? a->hin : a->hout); }
static int max_channels(au *a, AudioUnitScope sc) { return sc == kAudioUnitScope_Input ? a->info.numInputs : a->info.numOutputs; }
static int channel_layouts(au *a, AUChannelInfo *o) {
    int n = 0, ni = a->info.numInputs, no = a->info.numOutputs;
    #define LAYOUT(i, x) do { int dup_ = 0; for (int k_ = 0; k_ < n; k_++) dup_ |= o[k_].inChannels == (i) && o[k_].outChannels == (x); if (!dup_) { o[n].inChannels = (SInt16)(i); o[n].outChannels = (SInt16)(x); n++; } } while (0)
    if (a->synth) { if (no >= 2) LAYOUT(0, 2); LAYOUT(0, 1); LAYOUT(0, no); }
    else { if (ni >= 1 && no >= 2) { LAYOUT(2, 2); LAYOUT(1, 2); } LAYOUT(1, 1); LAYOUT(ni, no); }
    #undef LAYOUT
    return n;
}
static void format(au *a, AudioUnitScope sc, AudioStreamBasicDescription *f) {
    memset(f, 0, sizeof *f);
    f->mSampleRate = a->rate; f->mFormatID = kAudioFormatLinearPCM;
    f->mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved | kAudioFormatFlagsNativeEndian;
    f->mBytesPerPacket = 4; f->mFramesPerPacket = 1; f->mBytesPerFrame = 4; f->mChannelsPerFrame = channels(a, sc); f->mBitsPerChannel = 32;
}

/* ---- interface ---- */
/* The plug-in's description, written at conversion (Resources/daisy-plugin.info): channels, delay and parameters.
   Open reads only this, so a host or the system's sandboxed component scanner can open and query the unit without
   the helper process (measured: the scanner opens each unit, and inside it the helper cannot run); the helper
   starts on Initialize or on the first live parameter value. */
static int read_info(au *a) {
    Dl_info di; if (!dladdr((const void *)read_info, &di) || !di.dli_fname) return -1;
    char p[2048]; const char *sl = strrchr(di.dli_fname, '/'); if (!sl) return -1;
    snprintf(p, sizeof p, "%.*s/../Resources/daisy-plugin.info", (int)(sl - di.dli_fname), di.dli_fname);
    FILE *f = fopen(p, "r"); if (!f) return -1;
    char line[256]; int n = 0;
    a->info.magic = 0x56737450;
    while (fgets(line, sizeof line, f)) {
        int i; float v; char name[128] = "";
        if (sscanf(line, "flags %d", &a->info.flags) == 1) continue;
        if (sscanf(line, "inputs %d", &a->info.numInputs) == 1 || sscanf(line, "outputs %d", &a->info.numOutputs) == 1 || sscanf(line, "delay %d", &a->info.initialDelay) == 1) continue;
        if (sscanf(line, "params %d", &n) == 1 && n >= 0 && n < 4096) { a->info.numParams = n; a->defaults = calloc(n + 1, sizeof(float)); a->names = calloc(n + 1, 64); continue; }
        if (a->defaults && sscanf(line, "param %d %f %127[^\n]", &i, &v, name) >= 2 && i >= 0 && i < n) { a->defaults[i] = v; strlcpy(a->names[i], name, 64); }
    }
    fclose(f);
    return a->defaults ? 0 : -1;
}
static int start_helper(au *a) {
    if (a->started) return a->started < 0;
    a->started = -1;
    if (pc_start(&a->c, (const void *)read_info)) return 1;
    pipc_msg m; memset(&m, 0, sizeof m); m.op = PIPC_INFO;
    if (pc_call(&a->c, &m) || m.op != PIPC_INFO) return 1;
    a->started = 1;
    dispatch(a, 0, 0, 0, 0, NULL);            /* effOpen */
    return 0;
}
static OSStatus Open(void *self, AudioComponentInstance ci) {
    au *a = self; a->inst = ci; a->rate = 44100; a->maxframes = 4096;
    if (read_info(a)) return kAudioUnitErr_FailedInitialization;
    if (a->info.numInputs > PIPC_MAXCH) a->info.numInputs = PIPC_MAXCH; if (a->info.numOutputs > PIPC_MAXCH) a->info.numOutputs = PIPC_MAXCH;
    a->synth = (a->info.flags & 0x100) != 0;                   /* effFlagsIsSynth */
    if (a->synth) a->info.numInputs = 0;
    a->hin = a->info.numInputs < 2 ? a->info.numInputs : 2; a->hout = a->info.numOutputs < 2 ? a->info.numOutputs : 2;
    if ((!a->synth && a->info.numInputs < 1) || a->info.numOutputs < 1) return kAudioUnitErr_FailedInitialization;   /* an effect has both */
    pthread_mutex_init(&a->mlock, NULL);
    for (int c = 0; c < PIPC_MAXCH; c++) a->inbuf[c] = calloc(PIPC_MAXFRAMES, sizeof(float));
    a->ok = 1;
    return noErr;
}
static OSStatus Close(void *self) {
    au *a = self;
    if (a->view) { dv_set_gone(a->view, NULL, NULL); dv_detach_client(a->view); a->view = NULL; }   /* the host may keep the view a moment longer */
    if (a->started > 0) { dispatch(a, 1, 0, 0, 0, NULL); pc_stop(&a->c); }   /* effClose */
    for (int c = 0; c < PIPC_MAXCH; c++) free(a->inbuf[c]);
    if (a->preset.presetName) CFRelease(a->preset.presetName);
    free(a->defaults); free(a->names); free(a);
    return noErr;
}
static OSStatus Initialize(void *self) {
    au *a = self;
    if (start_helper(a)) return kAudioUnitErr_FailedInitialization;
    dispatch(a, effSetSampleRate, 0, 0, (float)a->rate, NULL);
    dispatch(a, effSetBlockSize, 0, a->maxframes, 0, NULL);
    dispatch(a, effMainsChanged, 0, 1, 0, NULL);
    a->initialized = 1; return noErr;
}
static OSStatus Uninitialize(void *self) { au *a = self; if (a->initialized) dispatch(a, effMainsChanged, 0, 0, 0, NULL); a->initialized = 0; return noErr; }
static OSStatus Reset(void *self, AudioUnitScope sc, AudioUnitElement el) {
    au *a = self;                             /* a plug-in clears its delay lines and filters when it is switched off and on */
    if (a->initialized) { dispatch(a, effMainsChanged, 0, 0, 0, NULL); dispatch(a, effMainsChanged, 0, 1, 0, NULL); }
    return noErr;
}

static CFDictionaryRef class_info(au *a) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    SInt32 v[4] = {0, (SInt32)a->desc.componentType, (SInt32)a->desc.componentSubType, (SInt32)a->desc.componentManufacturer};
    const char *k[4] = {kAUPresetVersionKey, kAUPresetTypeKey, kAUPresetSubtypeKey, kAUPresetManufacturerKey};
    for (int i = 0; i < 4; i++) {
        CFStringRef key = CFStringCreateWithCString(NULL, k[i], kCFStringEncodingASCII); CFNumberRef n = CFNumberCreate(NULL, kCFNumberSInt32Type, &v[i]);
        CFDictionarySetValue(d, key, n); CFRelease(key); CFRelease(n);
    }
    CFStringRef nk = CFStringCreateWithCString(NULL, kAUPresetNameKey, kCFStringEncodingASCII);
    CFDictionarySetValue(d, nk, a->preset.presetName ? a->preset.presetName : CFSTR("Untitled")); CFRelease(nk);
    int n = a->info.numParams; float *p = calloc(n + 1, sizeof(float));
    for (int i = 0; i < n; i++) p[i] = get_param(a, i);           /* the state: every parameter's value */
    CFDataRef data = CFDataCreate(NULL, (const UInt8 *)p, n * sizeof(float)); free(p);
    CFStringRef dk = CFStringCreateWithCString(NULL, kAUPresetDataKey, kCFStringEncodingASCII);
    CFDictionarySetValue(d, dk, data); CFRelease(dk); CFRelease(data);
    return d;
}
static OSStatus set_class_info(au *a, CFPropertyListRef pl) {
    if (!pl || CFGetTypeID(pl) != CFDictionaryGetTypeID()) return kAudioUnitErr_InvalidPropertyValue;
    CFStringRef dk = CFStringCreateWithCString(NULL, kAUPresetDataKey, kCFStringEncodingASCII);
    CFDataRef data = CFDictionaryGetValue(pl, dk); CFRelease(dk);
    CFStringRef nk = CFStringCreateWithCString(NULL, kAUPresetNameKey, kCFStringEncodingASCII);
    CFStringRef name = CFDictionaryGetValue(pl, nk); CFRelease(nk);
    if (name && CFGetTypeID(name) == CFStringGetTypeID()) { if (a->preset.presetName) CFRelease(a->preset.presetName); a->preset.presetName = CFRetain(name); a->preset.presetNumber = -1; }
    if (data && CFGetTypeID(data) == CFDataGetTypeID()) {
        const float *p = (const float *)CFDataGetBytePtr(data); CFIndex n = CFDataGetLength(data) / sizeof(float);
        for (CFIndex i = 0; i < n && i < a->info.numParams; i++) set_param(a, (int)i, p[i]);
    }
    notify(a, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0);
    return noErr;
}

static OSStatus GetPropertyInfo(void *self, AudioUnitPropertyID id, AudioUnitScope sc, AudioUnitElement el, UInt32 *size, Boolean *wr) {
    au *a = self; UInt32 s = 0; Boolean w = false;
    switch (id) {
    case kAudioUnitProperty_ClassInfo: s = sizeof(CFPropertyListRef); w = true; break;
    case kAudioUnitProperty_MakeConnection: if (a->synth) return kAudioUnitErr_InvalidProperty; if (sc != kAudioUnitScope_Input) return kAudioUnitErr_InvalidScope; s = sizeof(AudioUnitConnection); w = true; break;
    case kAudioUnitProperty_SetRenderCallback: if (a->synth) return kAudioUnitErr_InvalidProperty; if (sc != kAudioUnitScope_Input) return kAudioUnitErr_InvalidScope; s = sizeof(AURenderCallbackStruct); w = true; break;
    case kAudioUnitProperty_SampleRate: s = sizeof(Float64); w = true; break;
    case kAudioUnitProperty_StreamFormat:
        if (sc != kAudioUnitScope_Input && sc != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
        if (el || (a->synth && sc == kAudioUnitScope_Input)) return kAudioUnitErr_InvalidElement;     /* an instrument has no input bus */ s = sizeof(AudioStreamBasicDescription); w = true; break;
    case kAudioUnitProperty_ElementCount: s = sizeof(UInt32); break;
    case kAudioUnitProperty_ParameterList: s = sc == kAudioUnitScope_Global ? sizeof(AudioUnitParameterID) * a->info.numParams : 0; break;
    case kAudioUnitProperty_ParameterInfo: if (sc != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope; s = sizeof(AudioUnitParameterInfo); break;
    case kAudioUnitProperty_Latency: case kAudioUnitProperty_TailTime: if (sc != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope; s = sizeof(Float64); break;
    case kAudioUnitProperty_PresentPreset: case kAudioUnitProperty_CurrentPreset: if (sc != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope; s = sizeof(AUPreset); w = true; break;
    case kAudioUnitProperty_SupportedNumChannels: { AUChannelInfo l[8]; s = (UInt32)(sizeof(AUChannelInfo) * channel_layouts(a, l)); break; }
    case kAudioUnitProperty_MaximumFramesPerSlice: s = sizeof(UInt32); w = true; break;
    case kAudioUnitProperty_BypassEffect: case kAudioUnitProperty_InPlaceProcessing:
        if (sc != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope; s = sizeof(UInt32); w = true; break;
    case kAudioUnitProperty_ShouldAllocateBuffer: s = sizeof(UInt32); w = true; break;
    case kAudioUnitProperty_LastRenderError: s = sizeof(OSStatus); break;
    case kAudioUnitProperty_FactoryPresets: s = sizeof(CFArrayRef); break;
    case kAudioUnitProperty_HostCallbacks: s = sizeof(HostCallbackInfo); w = true; break;
    case kAudioUnitProperty_CocoaUI: if (!(a->info.flags & 1)) return kAudioUnitErr_InvalidProperty; s = sizeof(AudioUnitCocoaViewInfo); break;
    case kDaisyInstanceProperty: s = sizeof(void *); break;
    default: return kAudioUnitErr_InvalidProperty;
    }
    if (size) *size = s; if (wr) *wr = w; return noErr;
}
static OSStatus GetProperty(void *self, AudioUnitPropertyID id, AudioUnitScope sc, AudioUnitElement el, void *out, UInt32 *size) {
    au *a = self; UInt32 need; Boolean w;
    OSStatus r = GetPropertyInfo(self, id, sc, el, &need, &w); if (r) return r;
    if (!out) { if (size) *size = need; return noErr; }
    if (!size || *size < need) return kAudioUnitErr_InvalidPropertyValue;
    switch (id) {
    case kAudioUnitProperty_ClassInfo: *(CFPropertyListRef *)out = class_info(a); break;
    case kAudioUnitProperty_CocoaUI: {          /* this bundle (.../X.component/Contents/MacOS/X) and the factory class in it */
        Dl_info di; if (!dladdr((const void *)M32AUFactory, &di) || !di.dli_fname) return kAudioUnitErr_InvalidProperty;
        char path[2048]; snprintf(path, sizeof path, "%s", di.dli_fname);
        for (int i = 0; i < 3; i++) { char *sl = strrchr(path, '/'); if (sl) *sl = 0; }
        AudioUnitCocoaViewInfo vi;
        vi.mCocoaAUViewBundleLocation = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), true);
        vi.mCocoaAUViewClass[0] = CFStringCreateWithCString(NULL, DV_STR(DV_FACTORY), kCFStringEncodingUTF8);
        *(AudioUnitCocoaViewInfo *)out = vi; break; }
    case kDaisyInstanceProperty: *(void **)out = a; break;
    case kAudioUnitProperty_SampleRate: *(Float64 *)out = a->rate; break;
    case kAudioUnitProperty_StreamFormat: format(a, sc, out); break;
    case kAudioUnitProperty_ElementCount: *(UInt32 *)out = sc == kAudioUnitScope_Global || sc == kAudioUnitScope_Output || (sc == kAudioUnitScope_Input && !a->synth) ? 1 : 0; break;
    case kAudioUnitProperty_ParameterList: for (int i = 0; i < a->info.numParams && sc == kAudioUnitScope_Global; i++) ((AudioUnitParameterID *)out)[i] = i; break;
    case kAudioUnitProperty_ParameterInfo: {
        if ((int)el >= a->info.numParams) return kAudioUnitErr_InvalidParameter;
        AudioUnitParameterInfo *pi = out; memset(pi, 0, sizeof *pi);
        char n[256] = ""; strlcpy(n, a->names[el], sizeof n);
        if (!n[0]) snprintf(n, sizeof n, "Parameter %u", (unsigned)el);
        strlcpy(pi->name, n, sizeof pi->name);
        pi->cfNameString = CFStringCreateWithCString(NULL, n, kCFStringEncodingMacRoman);
        pi->unit = kAudioUnitParameterUnit_Generic; pi->minValue = 0; pi->maxValue = 1; pi->defaultValue = a->defaults[el];
        /* meta: a VST plug-in may change its other parameters when one is set (a mode switch, a linked control) and
           has no way to say which; hosts then read the others again (auval fails a unit that changes them unannounced) */
        pi->flags = kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable | kAudioUnitParameterFlag_HasCFNameString | kAudioUnitParameterFlag_CFNameRelease
                  | kAudioUnitParameterFlag_IsGlobalMeta;
        break; }
    case kAudioUnitProperty_Latency: *(Float64 *)out = a->info.initialDelay / a->rate; break;
    case kAudioUnitProperty_TailTime: *(Float64 *)out = 0; break;
    case kAudioUnitProperty_SupportedNumChannels: { AUChannelInfo l[8]; int n = channel_layouts(a, l); memcpy(out, l, sizeof(AUChannelInfo) * n); break; }
    case kAudioUnitProperty_MaximumFramesPerSlice: *(UInt32 *)out = a->maxframes; break;
    case kAudioUnitProperty_BypassEffect: *(UInt32 *)out = a->bypass; break;
    case kAudioUnitProperty_InPlaceProcessing: *(UInt32 *)out = 0; break;
    case kAudioUnitProperty_ShouldAllocateBuffer: *(UInt32 *)out = 1; break;
    case kAudioUnitProperty_LastRenderError: *(OSStatus *)out = noErr; break;
    case kAudioUnitProperty_FactoryPresets: *(CFArrayRef *)out = CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks); break;
    case kAudioUnitProperty_PresentPreset: case kAudioUnitProperty_CurrentPreset: {
        AUPreset p = a->preset; if (!p.presetName) { p.presetName = CFSTR("Untitled"); p.presetNumber = -1; }
        if (id == kAudioUnitProperty_PresentPreset) CFRetain(p.presetName);       /* the caller releases the present preset's name */
        *(AUPreset *)out = p; break; }
    default: return kAudioUnitErr_InvalidProperty;
    }
    *size = need; return noErr;
}
static OSStatus SetProperty(void *self, AudioUnitPropertyID id, AudioUnitScope sc, AudioUnitElement el, const void *in, UInt32 size) {
    au *a = self; UInt32 need; Boolean w;
    OSStatus r = GetPropertyInfo(self, id, sc, el, &need, &w); if (r) return r;
    if (!w) return kAudioUnitErr_PropertyNotWritable;
    if (!in) {                                  /* clearing a connection or callback */
        if (id == kAudioUnitProperty_SetRenderCallback) a->has_cb = 0; else if (id == kAudioUnitProperty_MakeConnection) a->has_conn = 0;
        return noErr;
    }
    if (size < need) return kAudioUnitErr_InvalidPropertyValue;
    switch (id) {
    case kAudioUnitProperty_ClassInfo: return set_class_info(a, *(CFPropertyListRef *)in);
    case kAudioUnitProperty_HostCallbacks: memcpy(&a->host, in, size < sizeof a->host ? size : sizeof a->host); a->has_host = 1; break;
    case kAudioUnitProperty_MakeConnection: a->conn = *(const AudioUnitConnection *)in; a->has_conn = a->conn.sourceAudioUnit != NULL; break;
    case kAudioUnitProperty_SetRenderCallback: a->input_cb = *(const AURenderCallbackStruct *)in; a->has_cb = a->input_cb.inputProc != NULL; break;
    case kAudioUnitProperty_SampleRate: case kAudioUnitProperty_StreamFormat: {
        Float64 sr; UInt32 ch = channels(a, sc);
        if (id == kAudioUnitProperty_StreamFormat) {
            const AudioStreamBasicDescription *f = in;
            if (f->mFormatID != kAudioFormatLinearPCM || f->mBitsPerChannel != 32 || !(f->mFormatFlags & kAudioFormatFlagIsFloat)
                || !(f->mFormatFlags & kAudioFormatFlagIsNonInterleaved) || f->mChannelsPerFrame < 1 || (int)f->mChannelsPerFrame > max_channels(a, sc)) return kAudioUnitErr_FormatNotSupported;
            if (f->mChannelsPerFrame != ch && a->initialized) return kAudioUnitErr_Initialized;
            if (sc == kAudioUnitScope_Input) a->hin = (int)f->mChannelsPerFrame; else a->hout = (int)f->mChannelsPerFrame;
            sr = f->mSampleRate;
        } else sr = *(const Float64 *)in;
        if (sr <= 0) return kAudioUnitErr_InvalidPropertyValue;
        if (a->initialized && sr != a->rate) return kAudioUnitErr_Initialized;
        a->rate = sr;
        notify(a, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0); notify(a, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0);
        notify(a, kAudioUnitProperty_SampleRate, sc, el);
        break; }
    case kAudioUnitProperty_MaximumFramesPerSlice: {
        UInt32 f = *(const UInt32 *)in; if (!f || f > PIPC_MAXFRAMES) return kAudioUnitErr_InvalidPropertyValue;
        if (a->initialized && f != a->maxframes) return kAudioUnitErr_Initialized;
        a->maxframes = f; notify(a, id, sc, el); break; }
    case kAudioUnitProperty_BypassEffect: a->bypass = *(const UInt32 *)in != 0; notify(a, id, sc, el); break;
    case kAudioUnitProperty_PresentPreset: case kAudioUnitProperty_CurrentPreset: {
        const AUPreset *p = in; if (p->presetNumber >= 0) return kAudioUnitErr_InvalidPropertyValue;   /* no factory presets */
        if (a->preset.presetName) CFRelease(a->preset.presetName);
        a->preset.presetNumber = p->presetNumber; a->preset.presetName = p->presetName ? CFRetain(p->presetName) : NULL;
        notify(a, id, sc, el); break; }
    default: break;                              /* in-place, allocation and host callbacks: accepted, not needed */
    }
    return noErr;
}
static OSStatus AddPropertyListener(void *self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void *user) {
    au *a = self; if (a->nls >= MAXLIST) return kAudioUnitErr_InvalidPropertyValue;
    a->ls[a->nls++] = (listener){id, proc, user}; return noErr;
}
static OSStatus RemovePropertyListener(void *self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc) {
    au *a = self; for (int i = 0; i < a->nls; i++) if (a->ls[i].id == id && a->ls[i].proc == proc) { a->ls[i--] = a->ls[--a->nls]; }
    return noErr;
}
static OSStatus RemovePropertyListenerWithUserData(void *self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void *user) {
    au *a = self; for (int i = 0; i < a->nls; i++) if (a->ls[i].id == id && a->ls[i].proc == proc && a->ls[i].user == user) { a->ls[i--] = a->ls[--a->nls]; }
    return noErr;
}
static OSStatus AddRenderNotify(void *self, AURenderCallback proc, void *user) { au *a = self; if (a->nnotify >= 8) return kAudioUnitErr_InvalidPropertyValue; a->notify[a->nnotify++] = (AURenderCallbackStruct){proc, user}; return noErr; }
static OSStatus RemoveRenderNotify(void *self, AURenderCallback proc, void *user) {
    au *a = self; for (int i = 0; i < a->nnotify; i++) if (a->notify[i].inputProc == proc && a->notify[i].inputProcRefCon == user) { a->notify[i--] = a->notify[--a->nnotify]; }
    return noErr;
}
static OSStatus GetParameter(void *self, AudioUnitParameterID id, AudioUnitScope sc, AudioUnitElement el, AudioUnitParameterValue *v) {
    au *a = self; if (sc != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope; if ((int)id >= a->info.numParams) return kAudioUnitErr_InvalidParameter;
    *v = get_param(a, (int)id); return noErr;
}
static OSStatus SetParameter(void *self, AudioUnitParameterID id, AudioUnitScope sc, AudioUnitElement el, AudioUnitParameterValue v, UInt32 off) {
    au *a = self; if (sc != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope; if ((int)id >= a->info.numParams) return kAudioUnitErr_InvalidParameter;
    set_param(a, (int)id, v < 0 ? 0 : v > 1 ? 1 : v); return noErr;
}
static OSStatus ScheduleParameters(void *self, const AudioUnitParameterEvent *ev, UInt32 n) {
    for (UInt32 i = 0; i < n; i++)
        if (ev[i].eventType == kParameterEvent_Immediate) SetParameter(self, ev[i].parameter, ev[i].scope, ev[i].element, ev[i].eventValues.immediate.value, 0);
        else SetParameter(self, ev[i].parameter, ev[i].scope, ev[i].element, ev[i].eventValues.ramp.endValue, 0);
    return noErr;
}
static OSStatus Render(void *self, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, UInt32 bus, UInt32 frames, AudioBufferList *io) {
    au *a = self;
    if (!a->initialized) return kAudioUnitErr_Uninitialized;
    if (bus) return kAudioUnitErr_InvalidElement;
    if (frames > a->maxframes) return kAudioUnitErr_TooManyFramesToProcess;
    if (!io || io->mNumberBuffers < (UInt32)a->hout) return kAudio_ParamError;
    AudioUnitRenderActionFlags f0 = flags ? *flags : 0;
    for (int i = 0; i < a->nnotify; i++) { AudioUnitRenderActionFlags f = f0 | kAudioUnitRenderAction_PreRender; a->notify[i].inputProc(a->notify[i].inputProcRefCon, &f, ts, bus, frames, io); }
    /* the input: pulled from the connected unit or the render callback, into buffers of our own; an instrument's
       input is the MIDI that arrived since the last render, handed to the plug-in first */
    int nin = a->hin, hout = a->hout;
    if (a->synth) {
        pthread_mutex_lock(&a->mlock); int n = a->nmidi; if (n && a->c.sh) memcpy(a->c.sh->events, a->midi, 32 * (size_t)n); a->nmidi = 0; pthread_mutex_unlock(&a->mlock);
        if (n) { pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_DISPATCH; m.opcode = PV_PROCESSEVENTS; m.len = n * 32; pc_call(&a->c, &m); }
    }
    struct { UInt32 n; AudioBuffer b[PIPC_MAXCH]; } in; in.n = nin;
    for (int c = 0; c < nin; c++) { in.b[c].mNumberChannels = 1; in.b[c].mDataByteSize = frames * 4; in.b[c].mData = a->inbuf[c]; memset(a->inbuf[c], 0, frames * 4); }
    OSStatus r = noErr; AudioUnitRenderActionFlags pf = 0;
    if (a->has_conn) r = AudioUnitRender(a->conn.sourceAudioUnit, &pf, ts, a->conn.sourceOutputNumber, frames, (AudioBufferList *)&in);
    else if (a->has_cb) r = a->input_cb.inputProc(a->input_cb.inputProcRefCon, &pf, ts, 0, frames, (AudioBufferList *)&in);
    else if (!a->synth) return kAudioUnitErr_NoConnection;
    if (r) return r;
    for (int c = 0; c < hout; c++) if (!io->mBuffers[c].mData) io->mBuffers[c].mData = nin ? in.b[c < nin ? c : 0].mData : a->inbuf[c];   /* host asked us to provide */
    if (a->bypass && nin) {
        for (int c = 0; c < hout; c++) if (io->mBuffers[c].mData != in.b[c < nin ? c : 0].mData) memcpy(io->mBuffers[c].mData, in.b[c < nin ? c : 0].mData, frames * 4);
    } else {
        pipc_shm *sh = a->c.sh;
        for (int c = 0; c < a->info.numInputs && nin; c++) memcpy(sh->in[c], in.b[c % nin].mData, frames * 4);
        au_transport(a);
        pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_PROCESS; m.value = frames;
        int ok = !pc_call(&a->c, &m);
        for (int c = 0; c < hout; c++) { if (ok) memcpy(io->mBuffers[c].mData, sh->out[c], frames * 4); else memset(io->mBuffers[c].mData, 0, frames * 4); io->mBuffers[c].mDataByteSize = frames * 4; }
        if (!ok) r = kAudioUnitErr_FailedInitialization;      /* the helper is gone */
    }
    for (int i = 0; i < a->nnotify; i++) { AudioUnitRenderActionFlags f = f0 | kAudioUnitRenderAction_PostRender; a->notify[i].inputProc(a->notify[i].inputProcRefCon, &f, ts, bus, frames, io); }
    return r;
}

/* MIDI for an instrument: kept as 32-byte VstMidiEvents (type 1, size 32, delta frames, ..., 4 MIDI bytes) */
static OSStatus queue_midi(au *a, UInt32 st, UInt32 d1, UInt32 d2, UInt32 offset) {
    if (!a->synth) return kAudioUnitErr_InvalidProperty;
    pthread_mutex_lock(&a->mlock);
    if (a->nmidi < 256) {
        uint8_t *e = a->midi[a->nmidi++]; memset(e, 0, 32);
        int32_t h[3] = {1, 32, (int32_t)offset}; memcpy(e, h, 12);
        e[24] = (uint8_t)st; e[25] = (uint8_t)d1; e[26] = (uint8_t)d2;
    }
    pthread_mutex_unlock(&a->mlock);
    return noErr;
}
static OSStatus MIDIEvent(void *self, UInt32 st, UInt32 d1, UInt32 d2, UInt32 offset) { return queue_midi(self, st, d1, d2, offset); }
static OSStatus SysEx(void *self, const UInt8 *data, UInt32 len) { return noErr; }       /* system exclusive is not passed on */
static OSStatus StartNote(void *self, MusicDeviceInstrumentID inst, MusicDeviceGroupID group, NoteInstanceID *id, UInt32 offset, const MusicDeviceNoteParams *p) {
    UInt32 note = p ? (UInt32)p->mPitch : 60, vel = p ? (UInt32)p->mVelocity : 100;
    if (id) *id = note;
    return queue_midi(self, 0x90 | (group & 15), note & 127, vel & 127, offset);
}
static OSStatus StopNote(void *self, MusicDeviceGroupID group, NoteInstanceID id, UInt32 offset) { return queue_midi(self, 0x80 | (group & 15), id & 127, 0, offset); }

static AudioComponentMethod Lookup(SInt16 sel) {
    switch (sel) {
    case kAudioUnitInitializeSelect: return (AudioComponentMethod)Initialize;
    case kAudioUnitUninitializeSelect: return (AudioComponentMethod)Uninitialize;
    case kAudioUnitGetPropertyInfoSelect: return (AudioComponentMethod)GetPropertyInfo;
    case kAudioUnitGetPropertySelect: return (AudioComponentMethod)GetProperty;
    case kAudioUnitSetPropertySelect: return (AudioComponentMethod)SetProperty;
    case kAudioUnitAddPropertyListenerSelect: return (AudioComponentMethod)AddPropertyListener;
    case kAudioUnitRemovePropertyListenerSelect: return (AudioComponentMethod)RemovePropertyListener;
    case kAudioUnitRemovePropertyListenerWithUserDataSelect: return (AudioComponentMethod)RemovePropertyListenerWithUserData;
    case kAudioUnitAddRenderNotifySelect: return (AudioComponentMethod)AddRenderNotify;
    case kAudioUnitRemoveRenderNotifySelect: return (AudioComponentMethod)RemoveRenderNotify;
    case kAudioUnitGetParameterSelect: return (AudioComponentMethod)GetParameter;
    case kAudioUnitSetParameterSelect: return (AudioComponentMethod)SetParameter;
    case kAudioUnitScheduleParametersSelect: return (AudioComponentMethod)ScheduleParameters;
    case kAudioUnitRenderSelect: return (AudioComponentMethod)Render;
    case kAudioUnitResetSelect: return (AudioComponentMethod)Reset;
    case kMusicDeviceMIDIEventSelect: return (AudioComponentMethod)MIDIEvent;
    case kMusicDeviceSysExSelect: return (AudioComponentMethod)SysEx;
    case kMusicDeviceStartNoteSelect: return (AudioComponentMethod)StartNote;
    case kMusicDeviceStopNoteSelect: return (AudioComponentMethod)StopNote;
    default: return NULL;
    }
}

/* ---- the editor ---- */
/* what the plug-in told its host: a value it changed and its edit gestures go to the host's parameter listeners */
static void au_note(void *ctx, const pipc_note *n) {
    au *a = ctx;
    if (n->kind != PN_AUTOMATE && n->kind != PN_BEGIN && n->kind != PN_END) return;
    if (n->index < 0 || n->index >= a->info.numParams) return;
    AudioUnitEvent ev; memset(&ev, 0, sizeof ev);
    ev.mArgument.mParameter.mAudioUnit = a->inst; ev.mArgument.mParameter.mParameterID = (AudioUnitParameterID)n->index;
    ev.mArgument.mParameter.mScope = kAudioUnitScope_Global; ev.mArgument.mParameter.mElement = 0;
    ev.mEventType = n->kind == PN_BEGIN ? kAudioUnitEvent_BeginParameterChangeGesture : n->kind == PN_END ? kAudioUnitEvent_EndParameterChangeGesture : kAudioUnitEvent_ParameterValueChange;
    AUEventListenerNotify(NULL, NULL, &ev);
}
/* the factory asks for a view: the helper opens the editor, the view shows it; the editor closes when the host lets
   the view go */
void *au_editor_view(void *inst) {
    au *a = inst; if (!a || start_helper(a)) return NULL;
    if (a->view) { dv_set_gone(a->view, NULL, NULL); a->view = NULL; pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_DISPATCH; m.opcode = PV_EDITCLOSE; pc_call(&a->c, &m); }
    pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_DISPATCH; m.opcode = PV_EDITOPEN;
    if (pc_call(&a->c, &m) || !m.ret) return NULL;
    int16_t r[4]; memcpy(r, m.data, sizeof r);
    a->view = dv_create(&a->c, r[3] - r[1], r[2] - r[0], au_note, a);
    dv_set_gone(a->view, au_view_gone, a);
    return a->view;
}
void au_view_gone(void *ctx) {
    au *a = ctx; a->view = NULL;
    pipc_msg m; memset(&m, 0, sizeof m - PIPC_DATA); m.op = PIPC_DISPATCH; m.opcode = PV_EDITCLOSE; pc_call(&a->c, &m);
}
/* the host's transport at the start of a render, for plug-ins that follow tempo */
static void au_transport(au *a) {
    pipc_shm *sh = a->c.sh; if (!sh) return;
    pipc_time t; memset(&t, 0, sizeof t); t.sampleRate = a->rate;
    if (a->has_host && a->host.beatAndTempoProc) {
        Float64 beat = 0, tempo = 0;
        if (!a->host.beatAndTempoProc(a->host.hostUserData, &beat, &tempo)) { t.ppqPos = beat; t.tempo = tempo; t.valid = 1; }
        UInt32 dsn = 0; Float32 num = 0; UInt32 den = 0; Float64 bar = 0;
        if (a->host.musicalTimeLocationProc && !a->host.musicalTimeLocationProc(a->host.hostUserData, &dsn, &num, &den, &bar)) { t.num = (int32_t)num; t.den = (int32_t)den; t.barStartPos = bar; }
        Boolean playing = 0, changed = 0, cycling = 0; Float64 pos = 0, c0 = 0, c1 = 0;
        if (a->host.transportStateProc && !a->host.transportStateProc(a->host.hostUserData, &playing, &changed, &pos, &cycling, &c0, &c1)) {
            t.samplePos = pos; t.cycleStart = c0; t.cycleEnd = c1; t.flags = (playing ? 2 : 0) | (changed ? 1 : 0) | (cycling ? 4 | 1 << 12 : 0);
        }
    }
    sh->time = t;
}

/* the factory named in Info.plist (AudioComponents -> factoryFunction) */
__attribute__((visibility("default"))) void *M32AUFactory(const AudioComponentDescription *desc) {
    au *a = calloc(1, sizeof *a); if (!a) return NULL;
    a->itf.Open = Open; a->itf.Close = Close; a->itf.Lookup = Lookup; a->itf.reserved = NULL;
    if (desc) a->desc = *desc;
    return a;
}
