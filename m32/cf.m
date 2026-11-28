/* CoreFoundation, the Memory Manager, file references and AppKit C functions for rewritten 32-bit Mac programs.
   CF objects are Objective-C objects in a 64-bit process, so a CFTypeRef the program holds is a handle like any id
   (objc.m). Sizes that changed between the two views (CFIndex, long, CGFloat, ByteCount) are converted here. */
#import <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>
#include "m32.h"

#define O(h) ((id)m32_o(h))
#define H(o) m32_h((void *)(o))
#define CF(h) ((CFTypeRef)m32_o(h))
void *m32_callbacks(uint32_t a);
static uint64_t ret_bool(Boolean b) { return b ? 1 : 0; }
static int32_t i32(uint32_t v) { return (int32_t)v; }

/* ---- Memory Manager: a Handle is a low-memory master pointer {data, size} so the program can dereference it ---- */
typedef struct { uint32_t data, size; } mhandle;
static uint32_t g_memerr;
static uint32_t new_handle(uint32_t size, const void *src) {
    mhandle *h = lo_alloc(sizeof *h, 1); h->size = size; h->data = A32(lo_alloc(size ? size : 4, 1));
    if (src) memcpy(P(h->data), src, size);
    return A32(h);
}
MAC(NewHandle)       { g_memerr = 0; return new_handle(a[0], NULL); }
MAC(NewHandleClear)  { g_memerr = 0; return new_handle(a[0], NULL); }
MAC(DisposeHandle)   { mhandle *h = P(a[0]); if (h) { lo_free(P(h->data)); lo_free(h); } return 0; }
MAC(GetHandleSize)   { mhandle *h = P(a[0]); return h ? h->size : 0; }
MAC(SetHandleSize)   { mhandle *h = P(a[0]); if (!h) return 0; void *n = lo_alloc(a[1] ? a[1] : 4, 1); memcpy(n, P(h->data), h->size < a[1] ? h->size : a[1]); lo_free(P(h->data)); h->data = A32(n); h->size = a[1]; return 0; }
MAC(HLock)           { return 0; }
MAC(HLockHi)         { return 0; }
MAC(HUnlock)         { return 0; }
MAC(MoveHHi)         { return 0; }
MAC(PtrToHand)       { if (a[1]) *(uint32_t *)P(a[1]) = new_handle(a[2], P(a[0])); return 0; }
MAC(NewPtr)          { return A32(lo_alloc(a[0] ? a[0] : 4, 0)); }
MAC(NewPtrClear)     { return A32(lo_alloc(a[0] ? a[0] : 4, 1)); }
MAC(DisposePtr)      { lo_free(P(a[0])); return 0; }
MAC(MemError)        { return g_memerr; }
MAC(BlockMoveData)   { memmove(P(a[1]), P(a[0]), a[2]); return 0; }
MAC(BlockMove)       { memmove(P(a[1]), P(a[0]), a[2]); return 0; }

/* ---- Resource Manager: resource forks are not read; every file behaves as having none (the program's own error
   path), which is what a file copied from a modern volume usually is ---- */
static uint32_t g_reserr;
MAC(FSOpenResFile)   { g_reserr = (uint32_t)resFNotFound; return 0xffff; }
MAC(FSCreateResFile) { g_reserr = (uint32_t)resFNotFound; return 0xffff; }
MAC(CloseResFile)    { return 0; }
MAC(CurResFile)      { return 0xffff; }
MAC(UseResFile)      { return 0; }
MAC(ResError)        { return g_reserr; }
MAC(Get1Resource)    { g_reserr = (uint32_t)resNotFound; return 0; }
MAC(Get1NamedResource) { g_reserr = (uint32_t)resNotFound; return 0; }
MAC(GetResource)     { g_reserr = (uint32_t)resNotFound; return 0; }
MAC(Get1IndType)     { if (a[0]) *(uint32_t *)P(a[0]) = 0; return 0; }
MAC(Count1Types)     { return 0; }
MAC(Unique1ID)       { return 128; }
MAC(AddResource)     { g_reserr = (uint32_t)resFNotFound; return 0; }
MAC(ChangedResource) { return 0; }
MAC(RemoveResource)  { return 0; }
MAC(ReleaseResource) { return 0; }
MAC(GetResAttrs)     { return 0; }
MAC(SetResAttrs)     { return 0; }
MAC(GetResInfo)      { return 0; }

/* ---- file references (FSRef is 80 opaque bytes in both views; FSCatalogInfo is packed the same way) ---- */
MAC(FSPathMakeRef)   { Boolean d = 0; OSStatus r = FSPathMakeRef((const UInt8 *)S(0), P(a[1]), a[2] ? &d : NULL); if (a[2]) *(uint8_t *)P(a[2]) = d; return (uint32_t)r; }
MAC(FSRefMakePath)   { return (uint32_t)FSRefMakePath(P(a[0]), P(a[1]), a[2]); }
MAC(FSGetCatalogInfo) {
    /* FSGetCatalogInfo(ref, whichInfo, catalogInfo, outName, fsSpec, parentRef): no FSSpec in 64-bit */
    return (uint32_t)FSGetCatalogInfo(P(a[0]), a[1], P(a[2]), P(a[3]), NULL, P(a[5]));
}
MAC(FSResolveAliasFile) {
    Boolean f = 0, al = 0; OSErr r = FSResolveAliasFile(P(a[0]), a[1] & 0xff, &f, &al);
    if (a[2]) *(uint8_t *)P(a[2]) = f; if (a[3]) *(uint8_t *)P(a[3]) = al; return (uint32_t)(int32_t)r;
}
MAC(FSGetForkSize)   { SInt64 s = 0; OSErr r = FSGetForkSize((FSIORefNum)a[0], &s); if (a[1]) memcpy(P(a[1]), &s, 8); return (uint32_t)(int32_t)r; }
MAC(FSReadFork) {    /* (refnum, posMode, SInt64 offset, ByteCount count, buffer, ByteCount *actual) */
    ByteCount got = 0; SInt64 off; memcpy(&off, a + 2, 8);
    OSErr r = FSReadFork((FSIORefNum)a[0], (UInt16)a[1], off, a[4], P(a[5]), &got); if (a[6]) *(uint32_t *)P(a[6]) = (uint32_t)got; return (uint32_t)(int32_t)r;
}
MAC(FSWriteFork) {
    ByteCount put = 0; SInt64 off; memcpy(&off, a + 2, 8);
    OSErr r = FSWriteFork((FSIORefNum)a[0], (UInt16)a[1], off, a[4], P(a[5]), &put); if (a[6]) *(uint32_t *)P(a[6]) = (uint32_t)put; return (uint32_t)(int32_t)r;
}
MAC(FSFindFolder)    { return (uint32_t)FSFindFolder((FSVolumeRefNum)a[0], a[1], a[2] & 0xff, P(a[3])); }
MAC(Gestalt)         { SInt32 v = 0; OSErr r = Gestalt(a[0], &v); if (a[1]) *(int32_t *)P(a[1]) = v; return (uint32_t)(int32_t)r; }
MAC(GetCurrentProcess) { ProcessSerialNumber p = {0, kCurrentProcess}; if (a[0]) memcpy(P(a[0]), &p, 8); return 0; }
MAC(TickCount)       { return (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 16666667ull); }
MAC(SysBeep)         { NSBeep(); return 0; }

/* ---- CoreFoundation ---- */
MAC(CFRelease)       { if (a[0]) CFRelease(CF(a[0])); return 0; }
MAC(CFRetain)        { if (a[0]) CFRetain(CF(a[0])); return a[0]; }
MAC(CFGetTypeID)     { return (uint32_t)CFGetTypeID(CF(a[0])); }
MAC(CFStringGetTypeID) { return (uint32_t)CFStringGetTypeID(); }
MAC(CFDataGetTypeID) { return (uint32_t)CFDataGetTypeID(); }
MAC(CFEqual)         { return ret_bool(CFEqual(CF(a[0]), CF(a[1]))); }
MAC(CFShow)          { CFShow(CF(a[0])); return 0; }
MAC(CFBundleGetMainBundle) { return H(CFBundleGetMainBundle()); }
MAC(CFBundleCopyBundleURL) { return H(CFBundleCopyBundleURL((CFBundleRef)CF(a[0]))); }
MAC(CFBundleCopyResourcesDirectoryURL) { return H(CFBundleCopyResourcesDirectoryURL((CFBundleRef)CF(a[0]))); }
MAC(CFBundleGetInfoDictionary) { return H(CFBundleGetInfoDictionary((CFBundleRef)CF(a[0]))); }
MAC(CFBundleGetValueForInfoDictionaryKey) { return H(CFBundleGetValueForInfoDictionaryKey((CFBundleRef)CF(a[0]), CF(a[1]))); }
MAC(CFBundleGetIdentifier) { return H(CFBundleGetIdentifier((CFBundleRef)CF(a[0]))); }
MAC(CFURLGetFileSystemRepresentation) { return ret_bool(CFURLGetFileSystemRepresentation(CF(a[0]), a[1] & 0xff, P(a[2]), i32(a[3]))); }
MAC(CFURLGetFSRef)   { return ret_bool(CFURLGetFSRef(CF(a[0]), P(a[1]))); }
MAC(CFURLCreateCopyDeletingLastPathComponent) { return H(CFURLCreateCopyDeletingLastPathComponent(NULL, CF(a[1]))); }
MAC(CFURLCreateFromFSRef) { return H(CFURLCreateFromFSRef(NULL, P(a[1]))); }
MAC(CFStringCreateWithCString) { return H(CFStringCreateWithCString(NULL, S(1), a[2])); }
MAC(CFStringCreateWithBytes) { return H(CFStringCreateWithBytes(NULL, P(a[1]), i32(a[2]), a[3], a[4] & 0xff)); }
MAC(CFStringCreateWithCharacters) { return H(CFStringCreateWithCharacters(NULL, P(a[1]), i32(a[2]))); }
MAC(CFStringCreateWithPascalString) { return H(CFStringCreateWithPascalString(NULL, P(a[1]), a[2])); }
MAC(CFStringCreateMutableCopy) { return H(CFStringCreateMutableCopy(NULL, i32(a[1]), CF(a[2]))); }
MAC(CFStringCreateCopy) { return H(CFStringCreateCopy(NULL, CF(a[1]))); }
MAC(CFStringGetPascalString) { return ret_bool(CFStringGetPascalString(CF(a[0]), P(a[1]), i32(a[2]), a[3])); }
MAC(CFStringGetCString) { return ret_bool(CFStringGetCString(CF(a[0]), P(a[1]), i32(a[2]), a[3])); }
/* A range past the end of the string was cut short by the CoreFoundation of the time; today's raises an exception
   that would end the program, so the range is cut here (measured: Angband 3.0.9b asks for 200 of 6 characters). */
static CFRange clamp(CFStringRef s, int32_t loc, int32_t len) {
    CFIndex n = s ? CFStringGetLength(s) : 0; if (loc < 0) loc = 0; if (loc > n) loc = (int32_t)n; if (len < 0 || loc + len > n) len = (int32_t)(n - loc);
    return CFRangeMake(loc, len);
}
MAC(CFStringGetLength) { return (uint32_t)CFStringGetLength(CF(a[0])); }
MAC(CFStringGetCharacters) { CFStringGetCharacters(CF(a[0]), clamp(CF(a[0]), i32(a[1]), i32(a[2])), P(a[3])); return 0; }
MAC(CFStringGetMaximumSizeForEncoding) { return (uint32_t)CFStringGetMaximumSizeForEncoding(i32(a[0]), a[1]); }
MAC(CFStringGetBytes) {   /* (str, CFRange{loc,len}, enc, lossByte, isExternal, buffer, maxBufLen, CFIndex *usedBufLen) */
    CFIndex used = 0, n = CFStringGetBytes(CF(a[0]), clamp(CF(a[0]), i32(a[1]), i32(a[2])), a[3], a[4] & 0xff, a[5] & 0xff, P(a[6]), i32(a[7]), &used);
    if (a[8]) *(int32_t *)P(a[8]) = (int32_t)used; return (uint32_t)n;
}
MAC(CFStringTrimWhitespace) { CFStringTrimWhitespace((CFMutableStringRef)CF(a[0])); return 0; }
MAC(CFStringCompare) { return (uint32_t)CFStringCompare(CF(a[0]), CF(a[1]), a[2]); }
static int num_type32(uint32_t t) { return t == kCFNumberLongType || t == kCFNumberCFIndexType || t == kCFNumberNSIntegerType ? kCFNumberSInt32Type : t == kCFNumberCGFloatType ? kCFNumberFloat32Type : (int)t; }
MAC(CFNumberCreate)  { return H(CFNumberCreate(NULL, num_type32(a[1]), P(a[2]))); }
MAC(CFNumberGetValue) { return ret_bool(CFNumberGetValue(CF(a[0]), num_type32(a[1]), P(a[2]))); }
MAC(CFDataCreate)    { return H(CFDataCreate(NULL, P(a[1]), i32(a[2]))); }
MAC(CFDataGetLength) { return (uint32_t)CFDataGetLength(CF(a[0])); }
MAC(CFDataGetBytes)  { CFDataGetBytes(CF(a[0]), CFRangeMake(i32(a[1]), i32(a[2])), P(a[3])); return 0; }
MAC(CFDataGetBytePtr) {   /* the bytes of a native object are above 4 GB: the program reads a low copy */
    CFDataRef d = CF(a[0]); if (!d) return 0; CFIndex n = CFDataGetLength(d);
    void *c = lo_alloc(n ? (uint32_t)n : 4, 0); memcpy(c, CFDataGetBytePtr(d), n); return A32(c);
}
static const CFArrayCallBacks *arr_cb(uint32_t a) { return a ? (m32_callbacks(a) ?: &kCFTypeArrayCallBacks) : NULL; }
MAC(CFArrayCreateMutable) { return H(CFArrayCreateMutable(NULL, i32(a[1]), arr_cb(a[2]))); }
MAC(CFArrayCreateMutableCopy) { return H(CFArrayCreateMutableCopy(NULL, i32(a[1]), CF(a[2]))); }
MAC(CFArrayGetCount) { return (uint32_t)CFArrayGetCount(CF(a[0])); }
MAC(CFArrayGetValueAtIndex) { return H(CFArrayGetValueAtIndex(CF(a[0]), i32(a[1]))); }
MAC(CFArrayAppendValue) { CFArrayAppendValue((CFMutableArrayRef)CF(a[0]), CF(a[1])); return 0; }
MAC(CFArrayInsertValueAtIndex) { CFArrayInsertValueAtIndex((CFMutableArrayRef)CF(a[0]), i32(a[1]), CF(a[2])); return 0; }
MAC(CFArraySetValueAtIndex) { CFArraySetValueAtIndex((CFMutableArrayRef)CF(a[0]), i32(a[1]), CF(a[2])); return 0; }
MAC(CFArrayRemoveValueAtIndex) { CFArrayRemoveValueAtIndex((CFMutableArrayRef)CF(a[0]), i32(a[1])); return 0; }
MAC(CFArrayRemoveAllValues) { CFArrayRemoveAllValues((CFMutableArrayRef)CF(a[0])); return 0; }
MAC(CFDictionaryCreate) {  /* (alloc, keys[], values[], count, keyCallBacks, valueCallBacks): arrays of handles */
    int32_t n = i32(a[3]); if (n < 0 || n > 65536) return 0;
    const void **k = calloc(n + 1, sizeof *k), **v = calloc(n + 1, sizeof *v);
    for (int i = 0; i < n; i++) { k[i] = CF(((uint32_t *)P(a[1]))[i]); v[i] = CF(((uint32_t *)P(a[2]))[i]); }
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, n, a[4] ? &kCFTypeDictionaryKeyCallBacks : NULL, a[5] ? &kCFTypeDictionaryValueCallBacks : NULL);
    free(k); free(v); return H(d);
}
MAC(CFDictionaryGetValue) { return H(CFDictionaryGetValue(CF(a[0]), CF(a[1]))); }
MAC(CFPropertyListCreateXMLData) { return H(CFPropertyListCreateData(NULL, CF(a[1]), kCFPropertyListXMLFormat_v1_0, 0, NULL)); }
MAC(CFPreferencesCopyAppValue) { return H(CFPreferencesCopyAppValue(CF(a[0]), CF(a[1]))); }
MAC(CFPreferencesSetAppValue) { CFPreferencesSetAppValue(CF(a[0]), CF(a[1]), CF(a[2])); return 0; }
MAC(CFPreferencesAppSynchronize) { return ret_bool(CFPreferencesAppSynchronize(CF(a[0]))); }
MAC(CSCopyUserName)  { return H(CSCopyUserName(a[0] & 0xff)); }

/* ---- AppKit C functions ---- */
MAC(NSApplicationMain) {
    int argc = (int)a[0]; const char **argv = calloc(argc + 1, sizeof *argv);
    for (int i = 0; i < argc; i++) argv[i] = (const char *)P(((uint32_t *)P(a[1]))[i]);
    return (uint32_t)NSApplicationMain(argc, argv);
}
MAC(NSApplicationLoad) { return ret_bool(NSApplicationLoad()); }
MAC(NSBeep)          { NSBeep(); return 0; }
MAC(NSRunAlertPanel) {   /* (title, msgFormat, default, alternate, other, ...) */
    NSAlert *al = [NSAlert new]; al.messageText = O(a[0]) ?: @"";
    if (a[1]) al.informativeText = O(m32_fmt_string(a[1], a + 5));
    if (a[2]) [al addButtonWithTitle:O(a[2])]; if (a[3]) [al addButtonWithTitle:O(a[3])]; if (a[4]) [al addButtonWithTitle:O(a[4])];
    NSModalResponse r = [al runModal]; [al release];
    return r == NSAlertFirstButtonReturn ? 1 : r == NSAlertSecondButtonReturn ? 0 : (uint32_t)-1;
}
MAC(AHRegisterHelpBook) { return 0; }      /* Help Viewer books are not registered: the program's help menu opens nothing */
MAC(SetSystemUIMode) { return (uint32_t)SetSystemUIMode(a[0], a[1]); }
MAC(GetSystemUIMode) { SystemUIMode m; SystemUIOptions o; GetSystemUIMode(&m, &o); if (a[0]) *(uint32_t *)P(a[0]) = m; if (a[1]) *(uint32_t *)P(a[1]) = o; return 0; }

/* ---- Apple events and speech recognition: not available to the program (it is told so and carries on) ---- */
MAC(NewAEEventHandlerUPP) { return a[0]; }
MAC(AEInstallEventHandler) { if (getenv("M32_TRACE")) fprintf(stderr, "m32: Apple event handler not installed\n"); return 0; }
MAC(AEGetParamPtr)   { return (uint32_t)errAEDescNotFound; }
#define SR_NONE(n) MAC(n) { return (uint32_t)-5100; }    /* kSRNotAvailable */
SR_NONE(SROpenRecognitionSystem) SR_NONE(SRNewRecognizer) SR_NONE(SRNewLanguageModel) SR_NONE(SRAddText) SR_NONE(SREmptyLanguageObject)
SR_NONE(SRGetIndexedItem) SR_NONE(SRGetProperty) SR_NONE(SRSetProperty) SR_NONE(SRSetLanguageModel) SR_NONE(SRStartListening)
SR_NONE(SRStopListening) SR_NONE(SRReleaseObject)
