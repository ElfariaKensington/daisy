/* pe2mac runtime: maps a 32-bit PE at its own base, fills the translation table from the rewriter's entry map,
   points unresolved imports at reporting stubs, and calls into rewritten code on a low 32-bit stack. */
#include "rt.h"
#include <mach/mach.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

uint64_t pe2_call_game(uint64_t, const uint32_t *, uint32_t, uint64_t, uint64_t, uint64_t);
extern char pe2_missing[];
static uint32_t *g_table;            /* new_address = g_table[original_address] (16 GB of lazily-zero pages) */
static char g_missing_names[4096][96];
static uint32_t g_nmissing;

static void *low_alloc(uint32_t at, uint32_t size) {
    vm_address_t a = at;
    kern_return_t kr = vm_allocate(mach_task_self(), &a, size, VM_FLAGS_FIXED);
    if (kr != KERN_SUCCESS) { fprintf(stderr, "pe2: vm_allocate %#x+%#x failed (%d)\n", at, size, kr); exit(70); }
    return (void *)a;
}

void pe2_missing_c(uint32_t idx) {
    fprintf(stderr, "pe2: called unimplemented import #%u %s\n", idx, idx < g_nmissing ? g_missing_names[idx] : "?");
    exit(71);
}

static void crash(int sig, siginfo_t *si, void *uc_) {
    ucontext_t *uc = uc_;
    _STRUCT_X86_THREAD_STATE64 *s = &uc->uc_mcontext->__ss;
    fprintf(stderr, "pe2: signal %d at rip=%#llx addr=%p r10(orig target)=%#llx esp=%#llx eax=%#llx ecx=%#llx\n",
            sig, s->__rip, si->si_addr, s->__r10, s->__rsp, s->__rax, s->__rcx);
    _exit(72);
}

void pe2_init(void) {
    g_table = mmap(NULL, 1ull << 34, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (g_table == MAP_FAILED) { perror("pe2: table"); exit(70); }
    low_alloc(PE2_THUNKS, 1 << 20);
    uint32_t *teb = low_alloc(PE2_TEB, 0x1000);
    low_alloc(PE2_STACK, PE2_STACKSZ);
    low_alloc(PE2_LOWHEAP, PE2_LOWHEAPSZ);
    teb[0] = 0xffffffffu;                      /* SEH chain end */
    teb[1] = PE2_STACK + PE2_STACKSZ;          /* stack top */
    teb[2] = PE2_STACK;                        /* stack limit */
    teb[0x18 / 4] = PE2_TEB;                   /* self */
    if ((uint64_t)(uintptr_t)pe2_call_game >= 0x100000000ull) { fprintf(stderr, "pe2: host code above 4 GB\n"); exit(70); }
    struct sigaction sa = {0};
    sa.sa_sigaction = crash; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); sigaction(SIGILL, &sa, 0); sigaction(SIGFPE, &sa, 0);
}

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

int pe2_load(pe2_module *m, const char *path, const pe2_entry *map, uint32_t nmap) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return -1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(n);
    if (fread(b, 1, n, f) != (size_t)n) { fclose(f); return -1; }
    fclose(f);
    uint32_t pe = rd32(b + 0x3c), opt = pe + 24;
    uint16_t nsec = rd16(b + pe + 6), optsz = rd16(b + pe + 20);
    m->base = rd32(b + opt + 28); m->size = rd32(b + opt + 56); m->entry_rva = rd32(b + opt + 16);
    uint8_t *img = low_alloc(m->base, (m->size + 0xfff) & ~0xfffu);
    memcpy(img, b, rd32(b + opt + 60));                                   /* headers */
    for (int i = 0; i < nsec; i++) {
        const uint8_t *s = b + opt + optsz + 40 * i;
        uint32_t va = rd32(s + 12), rs = rd32(s + 16), rp = rd32(s + 20);
        if (rs) memcpy(img + va, b + rp, rs);
    }
    m->img = img;
    /* imports: every IAT slot -> a reporting stub until a native implementation is registered */
    uint32_t imp = rd32(b + opt + 104);
    for (uint32_t d = imp; d && rd32(img + d + 12); d += 20) {
        const char *dll = (const char *)img + rd32(img + d + 12);
        uint32_t oft = rd32(img + d), ft = rd32(img + d + 16);
        for (uint32_t k = 0;; k++) {
            uint32_t e = rd32(img + (oft ? oft : ft) + 4 * k);
            if (!e) break;
            uint32_t idx = g_nmissing++;
            if (idx >= 4096) { fprintf(stderr, "pe2: too many imports\n"); exit(70); }
            if (e & 0x80000000u) snprintf(g_missing_names[idx], 96, "%s!#%u", dll, e & 0xffff);
            else snprintf(g_missing_names[idx], 96, "%s!%s", dll, (const char *)img + e + 2);
            uint8_t *stub = (uint8_t *)(uintptr_t)(PE2_THUNKS + 32 * idx);
            stub[0] = 0x41; stub[1] = 0xba; memcpy(stub + 2, &idx, 4);           /* mov r10d, idx */
            stub[6] = 0x49; stub[7] = 0xbb; uint64_t t = (uint64_t)(uintptr_t)pe2_missing; memcpy(stub + 8, &t, 8);
            stub[16] = 0x41; stub[17] = 0xff; stub[18] = 0xe3;                   /* jmp r11 */
            uint32_t sa = PE2_THUNKS + 32 * idx;
            memcpy(img + ft + 4 * k, &sa, 4);
            g_table[sa] = sa;
        }
    }
    mprotect((void *)(uintptr_t)PE2_THUNKS, 1 << 20, PROT_READ | PROT_EXEC);
    for (uint32_t i = 0; i < nmap; i++) {
        if (map[i].neu >= 0x100000000ull) { fprintf(stderr, "pe2: rewritten code above 4 GB\n"); exit(70); }
        g_table[map[i].orig] = (uint32_t)map[i].neu;
    }
    free(b);
    return 0;
}

uint32_t pe2_export(pe2_module *m, const char *name) {
    uint8_t *img = m->img;
    uint32_t pe = rd32(img + 0x3c), ed = rd32(img + pe + 24 + 96);
    uint32_t nn = rd32(img + ed + 24), af = rd32(img + ed + 28), an = rd32(img + ed + 32), ao = rd32(img + ed + 36);
    for (uint32_t i = 0; i < nn; i++)
        if (!strcmp((const char *)img + rd32(img + an + 4 * i), name))
            return m->base + rd32(img + af + 4 * rd16(img + ao + 2 * i));
    return 0;
}

uint64_t pe2_call(uint32_t orig, const uint32_t *args, uint32_t nargs) {
    uint32_t neu = g_table[orig];
    if (!neu) { fprintf(stderr, "pe2: no rewritten code for %#x\n", orig); exit(73); }
    return pe2_call_game(neu, args, nargs, PE2_STACK + PE2_STACKSZ - 64, (uint64_t)(uintptr_t)g_table, PE2_TEB);
}
