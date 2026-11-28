/* The link between a converted plug-in's 64-bit shim (loaded by the host) and its helper process (the rewritten
   32-bit plug-in, which needs the low 4 GB a 64-bit host reserves). Requests and replies are fixed-size messages
   on two pipes (the helper's descriptors 3 and 4); audio and large data (chunks, MIDI event lists) go through a
   shared memory block the shim creates and names in M32_SERVE. One request is in flight at a time. */
#pragma once
#include <stdint.h>

#define PIPC_MAXCH     8
#define PIPC_MAXFRAMES 8192
#define PIPC_CHUNK     (1u << 20)
#define PIPC_DATA      1024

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

typedef struct {
    float in[PIPC_MAXCH][PIPC_MAXFRAMES];
    float out[PIPC_MAXCH][PIPC_MAXFRAMES];
    uint8_t chunk[PIPC_CHUNK];
} pipc_shm;

/* VST 2 dispatcher opcodes whose pointer argument carries data (the rest pass none across) */
enum { PV_SETPROGNAME = 4, PV_GETPROGNAME = 5, PV_GETPARAMLABEL = 6, PV_GETPARAMDISPLAY = 7, PV_GETPARAMNAME = 8,
       PV_GETCHUNK = 23, PV_SETCHUNK = 24, PV_PROCESSEVENTS = 25, PV_GETPROGNAMEINDEXED = 29, PV_GETINPUTPROPS = 33,
       PV_GETOUTPUTPROPS = 34, PV_GETEFFECTNAME = 45, PV_GETVENDORSTRING = 47, PV_GETPRODUCTSTRING = 48, PV_CANDO = 51,
       PV_GETPARAMPROPS = 56 };
static inline int pipc_out_buffer(int op) {     /* the plug-in writes into a buffer the host gave (strings, small structs) */
    return op == PV_GETPROGNAME || op == PV_GETPARAMLABEL || op == PV_GETPARAMDISPLAY || op == PV_GETPARAMNAME || op == PV_GETPROGNAMEINDEXED
        || op == PV_GETINPUTPROPS || op == PV_GETOUTPUTPROPS || op == PV_GETEFFECTNAME || op == PV_GETVENDORSTRING || op == PV_GETPRODUCTSTRING
        || op == PV_GETPARAMPROPS;
}
static inline int pipc_in_string(int op) { return op == PV_SETPROGNAME || op == PV_CANDO; }
