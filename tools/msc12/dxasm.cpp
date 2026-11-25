// dxasm <in.ll> <out.dxc>: DXIL text to a container, with the shader compiler's own assembler (run once, at build)
#include "dxc/Support/WinIncludes.h"
#include "dxc/dxcapi.h"
#include <dlfcn.h>
#include <stdio.h>
int main(int c, char **v) {
  void *h = dlopen(v[3], RTLD_NOW); if (!h) { puts(dlerror()); return 1; }
  auto mk = (DxcCreateInstanceProc)dlsym(h, "DxcCreateInstance"); IDxcLibrary *lib = 0; IDxcAssembler *as = 0;
  if (mk(CLSID_DxcLibrary, IID_PPV_ARGS(&lib)) || mk(CLSID_DxcAssembler, IID_PPV_ARGS(&as))) return 2;
  FILE *f = fopen(v[1], "rb"); if (!f) return 3; fseek(f, 0, 2); long n = ftell(f); rewind(f); char *b = new char[n]; fread(b, 1, n, f); fclose(f);
  IDxcBlobEncoding *in = 0; lib->CreateBlobWithEncodingFromPinned(b, n, CP_UTF8, &in); IDxcOperationResult *r = 0; HRESULT s = as->AssembleToContainer(in, &r); if (s || !r) { printf("assemble %x\n", s); return 4; }
  r->GetStatus(&s); if (s) { IDxcBlobEncoding *e = 0; r->GetErrorBuffer(&e); printf("%.*s\n", e ? (int)e->GetBufferSize() : 0, e ? (char *)e->GetBufferPointer() : ""); return 5; }
  IDxcBlob *o = 0; r->GetResult(&o); f = fopen(v[2], "wb"); fwrite(o->GetBufferPointer(), 1, o->GetBufferSize(), f); fclose(f); return 0; }
