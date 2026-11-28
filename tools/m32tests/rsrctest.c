/* A 32-bit test program for the m32 runtime: read resources through the Resource Manager.
   The old i386 toolchain still links on an Intel Mac with the current command line tools:
     clang -arch i386 -mmacosx-version-min=10.6 -c rsrctest.c && ld -arch i386 -macos_version_min 10.6 -e _main -undefined dynamic_lookup -o rsrctest.i386 rsrctest.o
     python3 mkrsrc.py <file>   (gives <file> a resource fork with TEXT 128 and TEXT "hello")
     tools/build_m32.py rsrctest.i386 out && out/program <file> */
typedef struct { unsigned char hidden[80]; } FSRef;
typedef char **Handle;
extern int FSPathMakeRef(const char *, FSRef *, unsigned char *);
extern short FSOpenResFile(const FSRef *, signed char);
extern short ResError(void);
extern Handle Get1Resource(unsigned int, short);
extern Handle Get1NamedResource(unsigned int, const unsigned char *);
extern int GetHandleSize(Handle);
extern short Count1Types(void);
extern void CloseResFile(short);
extern int printf(const char *, ...);
int main(int argc, char **argv) {
    FSRef r; if (FSPathMakeRef(argv[1], &r, 0)) { printf("no file\n"); return 1; }
    short ref = FSOpenResFile(&r, 1); printf("open: ref %d err %d types %d\n", ref, ResError(), Count1Types());
    Handle h = Get1Resource('TEXT', 128); printf("TEXT 128: %s size %d: %.*s\n", h ? "found" : "missing", h ? GetHandleSize(h) : 0, h ? GetHandleSize(h) : 0, h ? *h : "");
    Handle n = Get1NamedResource('TEXT', (const unsigned char *)"\005hello"); printf("TEXT \"hello\": %s %.*s\n", n ? "found" : "missing", n ? GetHandleSize(n) : 0, n ? *n : "");
    Handle x = Get1Resource('TEXT', 999); printf("TEXT 999: %s err %d\n", x ? "found" : "missing", ResError());
    CloseResFile(ref);
    return 0;
}
