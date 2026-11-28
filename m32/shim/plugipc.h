/* The link between a converted plug-in's 64-bit shim (loaded by the host) and its helper process (the rewritten
   plug-in, which needs the low 4 GB a 64-bit host reserves). Requests and replies are fixed-size messages on two
   channels, each a pair of pipes, one request in flight on each:
   - control (the helper's descriptors 3 and 4): the dispatcher, the editor. The helper answers it on the thread its
     editor lives on, as a host calls a plug-in from its main thread.
   - audio (descriptors 5 and 6): processing, parameters and MIDI, answered on a thread of their own, so an editor
     that is drawing or inside a mouse drag never holds up the sound.
   Audio and large data go through a shared memory block the shim creates and names in M32_SERVE. The editor's
   picture, the input the host's view received and what the plug-in tells its host (automation, edit gestures, a
   new editor size) are there too, in rings that need no request. */
#pragma once
#include <stdint.h>

#define PIPC_MAXCH     8
#define PIPC_MAXFRAMES 8192
#define PIPC_CHUNK     (1u << 20)
#define PIPC_DATA      1024

#define PIPC_EVENTS   (64u << 10)
#define PIPC_FBW      2048           /* the largest editor (pixels); its picture is BGRA rows of PIPC_FBW */
#define PIPC_FBH      1536
#define PIPC_RING     256

enum { PIPC_INFO = 1, PIPC_DISPATCH, PIPC_SETPARAM, PIPC_GETPARAM, PIPC_PROCESS, PIPC_QUIT };

typedef struct {
    int32_t op, opcode, index, len;     /* len: bytes used in data (or, for chunks and events, in the shared chunk area) */
    int64_t value, ret;
    float opt, fval;
    uint8_t data[PIPC_DATA];
} pipc_msg;

typedef struct {                        /* the AEffect fields the shim copies (PIPC_INFO reply, in data) */
    int32_t magic, numPrograms, numParams, numInputs, numOutputs, flags, initialDelay, uniqueID, version;
} pipc_info;

/* input the host's editor view received, for the helper (shim writes, helper reads). Points are in the editor's
   own pixels from its top left. */
enum { PI_MOVE = 1, PI_DOWN, PI_UP, PI_WHEEL, PI_KEYDOWN, PI_KEYUP, PI_LEAVE };
typedef struct { int32_t type, x, y, button, mods, clicks, wheel, keycode; uint32_t chr; } pipc_input;
enum { PM_SHIFT = 1, PM_CTRL = 2, PM_ALT = 4, PM_CMD = 8 };
/* what the plug-in tells its host (helper writes, shim reads on its main thread) */
enum { PN_AUTOMATE = 1, PN_BEGIN, PN_END, PN_SIZE, PN_UPDATE };
typedef struct { int32_t kind, index, w, h; float value; } pipc_note;

typedef struct {                        /* the host's transport at the start of the block being processed */
    double sampleRate, samplePos, ppqPos, tempo, barStartPos, cycleStart, cycleEnd;
    int32_t num, den, flags, valid;     /* flags: VST 2 kVstTransport* bits; valid: the host gave this block's */
} pipc_time;

typedef struct {
    float in[PIPC_MAXCH][PIPC_MAXFRAMES];
    float out[PIPC_MAXCH][PIPC_MAXFRAMES];
    uint8_t chunk[PIPC_CHUNK];          /* control channel: program chunks */
    uint8_t events[PIPC_EVENTS];        /* audio channel: the MIDI events of the next block */
    pipc_time time;
    /* the editor: its size and the picture the helper drew (seq changes after each new picture) */
    volatile uint32_t ed_open, ed_w, ed_h, ed_seq;
    volatile int32_t ed_sx, ed_sy;      /* the host's view: its top left on the screen (top left origin) */
    volatile uint32_t in_w, in_r; pipc_input input[PIPC_RING];
    volatile uint32_t nt_w, nt_r; pipc_note note[PIPC_RING];
    uint32_t fb[PIPC_FBW * PIPC_FBH];
} pipc_shm;
/* the channel a request goes on */
static inline int pipc_audio(const pipc_msg *m) {
    return m->op == PIPC_PROCESS || m->op == PIPC_SETPARAM || m->op == PIPC_GETPARAM || (m->op == PIPC_DISPATCH && m->opcode == 25 /* effProcessEvents */);
}
/* a ring write: one writer, one reader, a full ring drops the newest entry */
#define PIPC_PUSH(sh, w, r, arr, v) do { uint32_t w_ = (sh)->w; if (w_ - (sh)->r < PIPC_RING) { (sh)->arr[w_ % PIPC_RING] = (v); __atomic_store_n(&(sh)->w, w_ + 1, __ATOMIC_RELEASE); } } while (0)
#define PIPC_POP(sh, w, r, arr, out) ((sh)->r != __atomic_load_n(&(sh)->w, __ATOMIC_ACQUIRE) ? ((out) = (sh)->arr[(sh)->r % PIPC_RING], __atomic_store_n(&(sh)->r, (sh)->r + 1, __ATOMIC_RELEASE), 1) : 0)

/* VST 2 dispatcher opcodes whose pointer argument carries data (the rest pass none across) */
enum { PV_SETPROGNAME = 4, PV_GETPROGNAME = 5, PV_GETPARAMLABEL = 6, PV_GETPARAMDISPLAY = 7, PV_GETPARAMNAME = 8,
       PV_GETCHUNK = 23, PV_SETCHUNK = 24, PV_PROCESSEVENTS = 25, PV_GETPROGNAMEINDEXED = 29, PV_GETINPUTPROPS = 33,
       PV_GETOUTPUTPROPS = 34, PV_GETEFFECTNAME = 45, PV_GETVENDORSTRING = 47, PV_GETPRODUCTSTRING = 48, PV_CANDO = 51,
       PV_GETPARAMPROPS = 56, PV_EDITGETRECT = 13, PV_EDITOPEN = 14, PV_EDITCLOSE = 15 };
static inline int pipc_out_buffer(int op) {     /* the plug-in writes into a buffer the host gave (strings, small structs) */
    return op == PV_GETPROGNAME || op == PV_GETPARAMLABEL || op == PV_GETPARAMDISPLAY || op == PV_GETPARAMNAME || op == PV_GETPROGNAMEINDEXED
        || op == PV_GETINPUTPROPS || op == PV_GETOUTPUTPROPS || op == PV_GETEFFECTNAME || op == PV_GETVENDORSTRING || op == PV_GETPRODUCTSTRING
        || op == PV_GETPARAMPROPS;
}
static inline int pipc_in_string(int op) { return op == PV_SETPROGNAME || op == PV_CANDO; }
