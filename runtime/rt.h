#pragma once
#include <stdint.h>
typedef struct { uint32_t orig, pad; uint64_t neu; } pe2_entry;
typedef struct {
    const char *name;
    uint32_t base, size, entry_rva, nexports;
    uint8_t *img;
} pe2_module;
/* fixed low layout (all below 4 GB; the host binary is linked at 0x60000000) */
#define PE2_THUNKS 0x2f000000u
#define PE2_TEB    0x2f100000u
#define PE2_STACK  0x30000000u
#define PE2_STACKSZ (8u << 20)
#define PE2_LOWHEAP 0x40000000u
#define PE2_LOWHEAPSZ (256u << 20)
void pe2_init(void);
int  pe2_load(pe2_module *m, const char *path, const pe2_entry *map, uint32_t nmap);
uint32_t pe2_export(pe2_module *m, const char *name);
uint64_t pe2_call(uint32_t orig_target, const uint32_t *args, uint32_t nargs);
