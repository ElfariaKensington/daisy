/* autest <type> <subtype> <manufacturer> [param=value...]: open an Audio Unit effect the way a host does, feed it
   1 s of a 440 Hz sine through its render callback and report input and output levels (a check that a converted
   unit really processes, which auval does not measure). An instrument ('aumu') is played a middle C for half a
   second by MIDI instead. Build: clang tools/autest.c -framework AudioToolbox -o autest */
#include <AudioToolbox/AudioToolbox.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static long g_t;
static OSStatus feed(void *ref, AudioUnitRenderActionFlags *f, const AudioTimeStamp *ts, UInt32 bus, UInt32 n, AudioBufferList *io) {
    for (UInt32 b = 0; b < io->mNumberBuffers; b++) { float *x = io->mBuffers[b].mData; for (UInt32 i = 0; i < n; i++) x[i] = 0.5f * sinf(2 * (float)M_PI * 440 * (g_t + i) / 44100); }
    return noErr;
}
static OSType fourcc(const char *s) { return (OSType)s[0] << 24 | (OSType)s[1] << 16 | (OSType)s[2] << 8 | (OSType)s[3]; }

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: autest type subtype manufacturer [param=value...]\n"); return 2; }
    AudioComponentDescription d = {fourcc(argv[1]), fourcc(argv[2]), fourcc(argv[3]), 0, 0};
    AudioComponent c = AudioComponentFindNext(NULL, &d);
    if (!c) { printf("not found\n"); return 1; }
    AudioUnit u; OSStatus r = AudioComponentInstanceNew(c, &u); if (r) { printf("open: %d\n", (int)r); return 1; }
    int synth = d.componentType == 'aumu';
    AURenderCallbackStruct cb = {feed, NULL};
    if (!synth) AudioUnitSetProperty(u, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
    if ((r = AudioUnitInitialize(u))) { printf("initialize: %d\n", (int)r); return 1; }
    for (int k = 4; k < argc; k++) { int i; float v; if (sscanf(argv[k], "%d=%f", &i, &v) == 2) AudioUnitSetParameter(u, i, kAudioUnitScope_Global, 0, v, 0); }
    float l[512], rr[512]; struct { UInt32 n; AudioBuffer b[2]; } io = {2, {{1, sizeof l, l}, {1, sizeof rr, rr}}};
    double ein = 0, eout = 0, diff = 0; long n = 0;
    AudioTimeStamp ts = {0}; ts.mFlags = kAudioTimeStampSampleTimeValid;
    for (g_t = 0; g_t < 44100; g_t += 512) {
        AudioUnitRenderActionFlags f = 0; ts.mSampleTime = g_t;
        if (synth && g_t == 0) MusicDeviceMIDIEvent(u, 0x90, 60, 100, 0);
        if (synth && g_t == 22016) MusicDeviceMIDIEvent(u, 0x80, 60, 0, 0);
        if ((r = AudioUnitRender(u, &f, &ts, 0, 512, (AudioBufferList *)&io))) { printf("render: %d\n", (int)r); return 1; }
        for (int i = 0; i < 512; i++) { float x = 0.5f * sinf(2 * (float)M_PI * 440 * (g_t + i) / 44100) * !synth, y = ((float *)io.b[0].mData)[i]; ein += x * x; eout += y * y; diff += (y - x) * (y - x); n++; }
    }
    if (synth) printf("note on 0-0.5 s: ");
    printf("%ld frames: input RMS %.4f, output RMS %.4f, RMS of (output - input) %.4f\n", n, sqrt(ein / n), sqrt(eout / n), sqrt(diff / n));
    AudioUnitUninitialize(u); AudioComponentInstanceDispose(u);
    return 0;
}
