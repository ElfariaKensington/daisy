/* A rewritten 32-bit VST 2 plug-in, driven from 64-bit code.

   The plug-in's own code (its VSTPluginMain, dispatcher and process functions) runs rewritten; this file is the host
   side of the boundary: the AEffect the plug-in returns is a 32-bit structure in low memory, every call into it
   passes 32-bit arguments, audio buffers are low-memory arrays of 32-bit pointers, and the plug-in's calls back to
   the host (audioMaster) arrive at a native function here.

   As a program (build_m32.py --plugin) it is the test host: it opens the plug-in, lists its parameters, runs a
   sine through processReplacing and reports what came out. M32_VST_FRAMES / M32_VST_PARAM=i:value adjust the run.

   Why not inside a 64-bit DAW directly: a 64-bit host process reserves its whole low 4 GB (__PAGEZERO), and the
   rewritten code needs its image, stack and heap there. Hosting therefore needs a helper process (this runtime) and
   a small 64-bit shim plug-in that forwards the host's calls to it; this file is the helper's half. */
#include "m32.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* AEffect, 32-bit layout */
enum { AE_MAGIC = 0, AE_DISPATCHER = 4, AE_PROCESS = 8, AE_SETPARAM = 12, AE_GETPARAM = 16, AE_NPROGRAMS = 20, AE_NPARAMS = 24,
       AE_NIN = 28, AE_NOUT = 32, AE_FLAGS = 36, AE_UNIQUEID = 72, AE_VERSION = 76, AE_PROCREPL = 80 };
enum { effOpen = 0, effClose = 1, effGetParamName = 8, effGetParamDisplay = 7, effGetParamLabel = 6, effSetSampleRate = 10,
       effSetBlockSize = 11, effMainsChanged = 12, effGetEffectName = 45, effGetVendorString = 47, effGetProductString = 48 };
enum { audioMasterAutomate = 0, audioMasterVersion = 1, audioMasterCurrentId = 2, audioMasterIdle = 3, audioMasterGetTime = 7,
       audioMasterGetSampleRate = 16, audioMasterGetBlockSize = 17, audioMasterGetVendorString = 32, audioMasterGetProductString = 33,
       audioMasterCanDo = 37 };

static uint32_t g_ae;
static float g_rate = 44100;
static uint32_t g_block = 512;

/* the plug-in's calls to its host: (AEffect *, opcode, index, value, ptr, float opt) -> intptr */
MAC(m32_audio_master) {
    switch ((int32_t)a[1]) {
    case audioMasterVersion: return 2400;
    case audioMasterGetSampleRate: return (uint32_t)g_rate;
    case audioMasterGetBlockSize: return g_block;
    case audioMasterGetVendorString: if (a[4]) strcpy(P(a[4]), "DAISY"); return 1;
    case audioMasterGetProductString: if (a[4]) strcpy(P(a[4]), "DAISY plug-in host"); return 1;
    case audioMasterCanDo: return 0;
    default: return 0;
    }
}
/* operator new / delete of the plug-in's C++ (libstdc++ of the time): low memory */
MAC(_Znwm) { return A32(lo_alloc(a[0] ? a[0] : 1, 1)); }
MAC(_Znam) { return A32(lo_alloc(a[0] ? a[0] : 1, 1)); }
MAC(_ZdlPv) { if (a[0]) lo_free(P(a[0])); return 0; }
MAC(_ZdaPv) { if (a[0]) lo_free(P(a[0])); return 0; }

static uint32_t f32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static uint32_t field(uint32_t off) { return *(uint32_t *)P(g_ae + off); }
static uint32_t dispatch(int32_t op, int32_t index, int32_t value, uint32_t ptr, float opt) {
    uint32_t args[6] = {g_ae, (uint32_t)op, (uint32_t)index, (uint32_t)value, ptr, f32(opt)};
    return (uint32_t)m32_call(field(AE_DISPATCHER), args, 6);
}
static float get_param(int i) { uint32_t args[2] = {g_ae, (uint32_t)i}; return (float)m32_call_fp(field(AE_GETPARAM), args, 2); }
static void set_param(int i, float v) { uint32_t args[3] = {g_ae, (uint32_t)i, f32(v)}; m32_call(field(AE_SETPARAM), args, 3); }

uint32_t m32_native_addr(const char *name);
uint32_t m32_export_addr(const char *name);

int m32_plugin_host(void) {
    uint32_t entry = m32_export_addr("_VSTPluginMain"); if (!entry) entry = m32_export_addr("_main_macho");
    if (!entry) { fprintf(stderr, "vst: the bundle has no VSTPluginMain\n"); return 1; }
    uint32_t master = m32_native_addr("_m32_audio_master");
    g_ae = (uint32_t)m32_call(entry, &master, 1);
    if (!g_ae || field(AE_MAGIC) != 0x56737450) { fprintf(stderr, "vst: VSTPluginMain returned %#x (no AEffect)\n", g_ae); return 1; }
    int np = (int)field(AE_NPARAMS), nin = (int)field(AE_NIN), nout = (int)field(AE_NOUT);
    printf("vst: AEffect at %#x, id %.4s, version %u, %d programs, %d parameters, %d in, %d out, flags %#x\n", g_ae,
           (char *)&(uint32_t){__builtin_bswap32(field(AE_UNIQUEID))}, field(AE_VERSION), (int)field(AE_NPROGRAMS), np, nin, nout, field(AE_FLAGS));
    char *buf = lo_alloc(256, 1);
    dispatch(effOpen, 0, 0, 0, 0);
    dispatch(effSetSampleRate, 0, 0, 0, g_rate);
    dispatch(effSetBlockSize, 0, (int32_t)g_block, 0, 0);
    dispatch(effGetEffectName, 0, 0, A32(buf), 0); printf("vst: name '%s'", buf); buf[0] = 0;
    dispatch(effGetVendorString, 0, 0, A32(buf), 0); printf(", vendor '%s'\n", buf);
    if (getenv("M32_VST_PARAM")) { int i; float v; if (sscanf(getenv("M32_VST_PARAM"), "%d:%f", &i, &v) == 2) set_param(i, v); }
    for (int i = 0; i < np && i < 32; i++) {
        char name[64] = "", disp[64] = "", label[64] = "";
        buf[0] = 0; dispatch(effGetParamName, i, 0, A32(buf), 0); snprintf(name, sizeof name, "%s", buf);
        buf[0] = 0; dispatch(effGetParamDisplay, i, 0, A32(buf), 0); snprintf(disp, sizeof disp, "%s", buf);
        buf[0] = 0; dispatch(effGetParamLabel, i, 0, A32(buf), 0); snprintf(label, sizeof label, "%s", buf);
        printf("vst:   param %d %-12s = %.3f (%s %s)\n", i, name, get_param(i), disp, label);
    }
    dispatch(effMainsChanged, 0, 1, 0, 0);
    /* a 440 Hz sine at half scale through processReplacing, in blocks */
    uint32_t frames = getenv("M32_VST_FRAMES") ? (uint32_t)atoi(getenv("M32_VST_FRAMES")) : 44100;
    int ch = nin > nout ? nin : nout; if (ch < 1) ch = 1; if (ch > 8) ch = 8;
    uint32_t *ins = lo_alloc(4 * ch, 1), *outs = lo_alloc(4 * ch, 1);
    for (int c = 0; c < ch; c++) { ins[c] = A32(lo_alloc(4 * g_block, 1)); outs[c] = A32(lo_alloc(4 * g_block, 1)); }
    uint32_t proc = field(AE_PROCREPL) ? field(AE_PROCREPL) : field(AE_PROCESS);
    double ein = 0, eout = 0, peak = 0, diff = 0; uint64_t n = 0;
    for (uint32_t t = 0; t < frames; t += g_block) {
        uint32_t len = frames - t < g_block ? frames - t : g_block;
        for (int c = 0; c < ch; c++) {
            float *x = P(ins[c]), *y = P(outs[c]);
            for (uint32_t i = 0; i < len; i++) { x[i] = 0.5f * sinf(2 * (float)M_PI * 440 * (t + i) / g_rate); y[i] = 0; }
        }
        uint32_t args[4] = {g_ae, A32(ins), A32(outs), len};
        m32_call(proc, args, 4);
        for (uint32_t i = 0; i < len; i++) {
            float x = ((float *)P(ins[0]))[i], y = ((float *)P(outs[0]))[i];
            ein += x * x; eout += y * y; diff += (y - x) * (y - x); if (fabsf(y) > peak) peak = fabsf(y); n++;
        }
    }
    printf("vst: %llu frames: input RMS %.4f, output RMS %.4f, output peak %.4f, RMS of (output - input) %.4f\n",
           (unsigned long long)n, sqrt(ein / n), sqrt(eout / n), peak, sqrt(diff / n));
    dispatch(effMainsChanged, 0, 0, 0, 0);
    dispatch(effClose, 0, 0, 0, 0);
    return 0;
}
