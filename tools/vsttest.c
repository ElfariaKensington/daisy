/* vsttest <plug-in.vst> [param=value...]: load a VST 2 plug-in the way a 64-bit host does (dlopen the bundle's
   executable, VSTPluginMain, effOpen, sample rate and block size, resume) and run 1 s of a 440 Hz sine through
   processReplacing. Prints the plug-in's name, parameters, and input/output levels. A check tool for converted
   plug-ins; build: clang tools/vsttest.c -o vsttest */
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct AEffect AEffect;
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
static intptr_t master(AEffect *e, int32_t op, int32_t i, intptr_t v, void *p, float o) { return op == 1 ? 2400 : 0; }

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: vsttest <plug-in.vst> [index=value...]\n"); return 2; }
    const char *b = argv[1], *name = strrchr(b, '/'); name = name ? name + 1 : b;
    char exe[2048]; snprintf(exe, sizeof exe, "%s/Contents/MacOS/%.*s", b, (int)(strlen(name) - 4), name);
    void *h = dlopen(exe, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
    AEffect *(*entry)(void *) = (AEffect *(*)(void *))dlsym(h, "VSTPluginMain");
    if (!entry) { fprintf(stderr, "no VSTPluginMain\n"); return 1; }
    AEffect *e = entry((void *)master);
    if (!e || e->magic != 0x56737450) { fprintf(stderr, "no AEffect (%p)\n", (void *)e); return 1; }
    char s[512] = "";
    e->dispatcher(e, 0, 0, 0, NULL, 0);                    /* effOpen */
    e->dispatcher(e, 10, 0, 0, NULL, 44100);               /* effSetSampleRate */
    e->dispatcher(e, 11, 0, 512, NULL, 0);                 /* effSetBlockSize */
    e->dispatcher(e, 45, 0, 0, s, 0); printf("name '%s'", s); s[0] = 0;
    e->dispatcher(e, 47, 0, 0, s, 0); printf(", vendor '%s', %d params, %d in, %d out, flags %#x\n", s, e->numParams, e->numInputs, e->numOutputs, e->flags);
    for (int k = 2; k < argc; k++) { int i; float v; if (sscanf(argv[k], "%d=%f", &i, &v) == 2) e->setParameter(e, i, v); }
    for (int i = 0; i < e->numParams; i++) {
        char n[512] = "", d[512] = "", l[512] = "";
        e->dispatcher(e, 8, i, 0, n, 0); e->dispatcher(e, 7, i, 0, d, 0); e->dispatcher(e, 6, i, 0, l, 0);
        printf("  param %d %-12s = %.3f (%s %s)\n", i, n, e->getParameter(e, i), d, l);
    }
    e->dispatcher(e, 12, 0, 1, NULL, 0);                   /* effMainsChanged: on */
    int ch = e->numInputs > e->numOutputs ? e->numInputs : e->numOutputs; if (ch < 1) ch = 1;
    float *in[8], *out[8]; for (int c = 0; c < ch && c < 8; c++) { in[c] = calloc(512, 4); out[c] = calloc(512, 4); }
    double ein = 0, eout = 0, diff = 0, peak = 0; long n = 0;
    for (int t = 0; t < 44100; t += 512) {
        for (int c = 0; c < ch; c++) for (int i = 0; i < 512; i++) in[c][i] = 0.5f * sinf(2 * (float)M_PI * 440 * (t + i) / 44100);
        e->processReplacing(e, in, out, 512);
        for (int i = 0; i < 512; i++) { float x = in[0][i], y = out[0][i]; ein += x * x; eout += y * y; diff += (y - x) * (y - x); if (fabsf(y) > peak) peak = fabsf(y); n++; }
    }
    printf("%ld frames: input RMS %.4f, output RMS %.4f, output peak %.4f, RMS of (output - input) %.4f\n", n, sqrt(ein / n), sqrt(eout / n), peak, sqrt(diff / n));
    e->dispatcher(e, 12, 0, 0, NULL, 0);
    e->dispatcher(e, 1, 0, 0, NULL, 0);                    /* effClose */
    return 0;
}
