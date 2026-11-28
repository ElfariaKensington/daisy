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
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "shim/plugipc.h"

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

static int serve(const char *shm_name);
int m32_plugin_host(void) {
    if (getenv("M32_SERVE")) return serve(getenv("M32_SERVE"));      /* started by the plug-in's shim inside a host */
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
    /* M32_VST_INFO=<file>: what a shim needs to describe the plug-in without starting it (an Audio Unit is opened and
       queried by the system's sandboxed component scanner, where the helper cannot run) */
    FILE *inf = getenv("M32_VST_INFO") ? fopen(getenv("M32_VST_INFO"), "w") : NULL;
    if (inf) {
        fprintf(inf, "inputs %d\noutputs %d\nparams %d\ndelay %d\nflags %u\n", nin, nout, np, (int)field(48), field(AE_FLAGS));
        for (int i = 0; i < np; i++) { buf[0] = 0; dispatch(effGetParamName, i, 0, A32(buf), 0); buf[63] = 0; fprintf(inf, "param %d %f %s\n", i, get_param(i), buf); }
        fclose(inf);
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

/* ---- helper mode: the shim inside the host sends requests on descriptor 3, replies go out on 4 ---- */
static int full_read(int fd, void *b, size_t n) { for (size_t d = 0; d < n;) { ssize_t r = read(fd, (char *)b + d, n - d); if (r <= 0) return -1; d += r; } return 0; }
static int full_write(int fd, const void *b, size_t n) { for (size_t d = 0; d < n;) { ssize_t r = write(fd, (const char *)b + d, n - d); if (r <= 0) return -1; d += r; } return 0; }
static int serve(const char *shm_name) {
    int fd = shm_open(shm_name, O_RDWR, 0);
    pipc_shm *sh = fd < 0 ? MAP_FAILED : mmap(NULL, sizeof(pipc_shm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (sh == MAP_FAILED) { fprintf(stderr, "vst helper: shared memory %s: %s\n", shm_name, strerror(errno)); return 1; }
    close(fd);
    uint32_t entry = m32_export_addr("_VSTPluginMain"); if (!entry) entry = m32_export_addr("_main_macho");
    uint32_t master = m32_native_addr("_m32_audio_master");
    g_ae = entry ? (uint32_t)m32_call(entry, &master, 1) : 0;
    if (g_ae && field(AE_MAGIC) != 0x56737450) g_ae = 0;
    if (getenv("M32_TRACE")) fprintf(stderr, "vst helper: plug-in %s, AEffect %#x\n", entry ? "found" : "missing", g_ae);
    uint32_t *ins = lo_alloc(4 * PIPC_MAXCH, 1), *outs = lo_alloc(4 * PIPC_MAXCH, 1);
    for (int c = 0; c < PIPC_MAXCH; c++) { ins[c] = A32(lo_alloc(4 * PIPC_MAXFRAMES, 1)); outs[c] = A32(lo_alloc(4 * PIPC_MAXFRAMES, 1)); }
    uint8_t *buf = lo_alloc(PIPC_DATA + 16, 1);
    pipc_msg m;
    while (!full_read(3, &m, sizeof m)) {
        if (getenv("M32_TRACE")) fprintf(stderr, "vst helper: request %d (opcode %d)\n", m.op, m.opcode);
        m.ret = 0;
        if (!g_ae && m.op != PIPC_QUIT) { m.ret = 0; m.op = -1; full_write(4, &m, sizeof m); continue; }
        switch (m.op) {
        case PIPC_INFO: {
            pipc_info in = {(int32_t)field(AE_MAGIC), (int32_t)field(AE_NPROGRAMS), (int32_t)field(AE_NPARAMS), (int32_t)field(AE_NIN), (int32_t)field(AE_NOUT),
                            (int32_t)field(AE_FLAGS), (int32_t)field(48) /* initialDelay */, (int32_t)field(AE_UNIQUEID), (int32_t)field(AE_VERSION)};
            memcpy(m.data, &in, sizeof in); m.len = sizeof in; break; }
        case PIPC_DISPATCH: {
            uint32_t ptr = 0;
            if (pipc_out_buffer(m.opcode)) { memset(buf, 0, PIPC_DATA); ptr = A32(buf); }
            else if (pipc_in_string(m.opcode)) { memcpy(buf, m.data, PIPC_DATA); buf[PIPC_DATA - 1] = 0; ptr = A32(buf); }
            else if (m.opcode == PV_SETCHUNK) { uint8_t *c = lo_alloc(m.len ? m.len : 1, 0); memcpy(c, sh->chunk, m.len); ptr = A32(c); }
            else if (m.opcode == PV_GETCHUNK) { ptr = A32(buf); *(uint32_t *)buf = 0; }
            else if (m.opcode == PV_PROCESSEVENTS) {       /* a list of 32-byte MIDI events: a 32-bit VstEvents */
                int n = m.len / 32; uint32_t *ev = lo_alloc(8 + 4 * n + 32 * n, 1);
                ev[0] = n; uint8_t *body = (uint8_t *)(ev + 2 + n); memcpy(body, sh->chunk, 32 * n);
                for (int i = 0; i < n; i++) ev[2 + i] = A32(body + 32 * i);
                ptr = A32(ev);
            }
            uint32_t args[6] = {g_ae, (uint32_t)m.opcode, (uint32_t)m.index, (uint32_t)m.value, ptr, f32(m.opt)};
            m.ret = (int32_t)m32_call(field(AE_DISPATCHER), args, 6);
            if (pipc_out_buffer(m.opcode)) { memcpy(m.data, buf, PIPC_DATA); m.len = PIPC_DATA; }
            else if (m.opcode == PV_GETCHUNK) {             /* the plug-in hands back a pointer to its chunk and its size */
                uint32_t cp = *(uint32_t *)buf; uint32_t n = m.ret > 0 && (uint32_t)m.ret <= PIPC_CHUNK ? (uint32_t)m.ret : 0;
                if (cp && n) memcpy(sh->chunk, P(cp), n); else n = 0;
                m.len = (int32_t)n; m.ret = n;
            } else if (m.opcode == PV_SETCHUNK) lo_free(P(ptr));
            else if (m.opcode == PV_PROCESSEVENTS) lo_free(P(ptr));
            break; }
        case PIPC_SETPARAM: set_param(m.index, m.fval); break;
        case PIPC_GETPARAM: m.fval = get_param(m.index); break;
        case PIPC_PROCESS: {
            uint32_t n = (uint32_t)m.value > PIPC_MAXFRAMES ? PIPC_MAXFRAMES : (uint32_t)m.value;
            int nin = (int)field(AE_NIN), nout = (int)field(AE_NOUT);
            for (int c = 0; c < nin && c < PIPC_MAXCH; c++) memcpy(P(ins[c]), sh->in[c], 4 * n);
            for (int c = 0; c < nout && c < PIPC_MAXCH; c++) memset(P(outs[c]), 0, 4 * n);
            uint32_t proc = field(AE_PROCREPL) ? field(AE_PROCREPL) : field(AE_PROCESS);
            uint32_t args[4] = {g_ae, A32(ins), A32(outs), n};
            m32_call(proc, args, 4);
            for (int c = 0; c < nout && c < PIPC_MAXCH; c++) memcpy(sh->out[c], P(outs[c]), 4 * n);
            break; }
        case PIPC_QUIT: m.ret = 0; full_write(4, &m, sizeof m); return 0;
        }
        if (full_write(4, &m, sizeof m)) break;
    }
    if (getenv("M32_TRACE")) fprintf(stderr, "vst helper: link closed (%s)\n", strerror(errno));
    return 0;
}
