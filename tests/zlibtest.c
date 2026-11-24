/* Ground truth: the game's zlib122.dll, rewritten, must produce the same crc32/adler32 as macOS's own libz
   (an independent build of the same algorithm) on every input, including the 5552-byte adler32 block edge. */
#include "../runtime/rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
extern pe2_entry zlib_entrymap[];
extern uint32_t zlib_entrycount;

int main(int argc, char **argv) {
    pe2_init();
    pe2_module z = {0};
    if (pe2_load(&z, argc > 1 ? argv[1] : "zlib122.dll", zlib_entrymap, zlib_entrycount)) return 1;
    uint32_t f_crc = pe2_export(&z, "crc32"), f_adl = pe2_export(&z, "adler32"), f_ver = pe2_export(&z, "zlibVersion");
    printf("zlib122.dll at %#x, %u entries; crc32=%#x adler32=%#x\n", z.base, zlib_entrycount, f_crc, f_adl);
    printf("arm  zlibVersion() from the rewritten DLL = \"%s\"\n", (char *)(uintptr_t)(uint32_t)pe2_call(f_ver, 0, 0));
    uint8_t *buf = (uint8_t *)(uintptr_t)PE2_LOWHEAP;
    srand(1234);
    for (int i = 0; i < (1 << 22); i++) buf[i] = rand();
    const uint32_t lens[] = {0, 1, 3, 15, 16, 255, 5551, 5552, 5553, 65536, 1000003, 1 << 22};
    int fail = 0, n = 0;
    for (unsigned i = 0; i < sizeof lens / sizeof *lens; i++)
        for (uint32_t off = 0; off < 4; off += 3) {
            uint32_t L = lens[i] - (lens[i] && off ? 1 : 0);
            uint32_t a1[3] = {0, PE2_LOWHEAP + off, L}, a2[3] = {1, PE2_LOWHEAP + off, L};
            uint32_t gc = (uint32_t)pe2_call(f_crc, a1, 3), ga = (uint32_t)pe2_call(f_adl, a2, 3);
            uint32_t rc = (uint32_t)crc32(0, buf + off, L), ra = (uint32_t)adler32(1, buf + off, L);
            n += 2;
            if (gc != rc || ga != ra) { fail++; printf("  DIFF len=%u off=%u crc %08x/%08x adler %08x/%08x\n", L, off, gc, rc, ga, ra); }
        }
    printf("arm  crc32+adler32, rewritten vs macOS libz: %d/%d match\n", n - 2 * fail, n);
    /* negative control: the comparison must be able to fail - one flipped byte changes the rewritten crc */
    uint32_t a[3] = {0, PE2_LOWHEAP, 65536};
    uint32_t before = (uint32_t)pe2_call(f_crc, a, 3);
    buf[100] ^= 1;
    uint32_t after = (uint32_t)pe2_call(f_crc, a, 3);
    printf("arm  control: flipped byte changes crc %08x -> %08x : %s\n", before, after, before != after ? "FIRES" : "BLIND");
    return fail || before == after;
}
