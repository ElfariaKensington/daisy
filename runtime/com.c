/* Minimal COM plumbing for native interfaces handed to game code. */
#include "pe2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t com_vtable(const char *iface, const char *const *methods, uint32_t n) {
    char dll[96]; snprintf(dll, sizeof dll, "%s.dll", iface);
    uint32_t *vt = lo_alloc(4 * n, 1);
    for (uint32_t i = 0; i < n; i++) vt[i] = pe2_native_addr(dll, methods[i]);
    return A32(vt);
}
void *com_new(uint32_t vtbl, uint32_t size) {
    uint32_t *o = lo_alloc(size < 8 ? 8 : size, 1);
    o[0] = vtbl; o[1] = 1;
    return o;
}
