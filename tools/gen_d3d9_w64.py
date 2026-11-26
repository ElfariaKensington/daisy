import sys; sys.dont_write_bytecode = True
# gen_d3d9_w64.py <mingw include dir> > w64/d9thunks.m
# The typed 64-bit entry points for the Direct3D 9 / DirectSound code in runtime/. Each method of each interface,
# with the exact parameter types of the public Windows headers: pointers arrive as 64 bits, 32-bit values are
# zero-extended, floats come from their own registers. The entry point packs them into a[] and calls the body the
# shared source defines (COM(iface, method, n)); a method with no body fails loudly the first time it is called.
import re, os
I = sys.argv[1]; KINDS = '--kinds' in sys.argv
KIND_OUT = {}
# the interface names the shared code registers under -> the public interface whose method list they implement
MAP = {'IDirect3D9': 'IDirect3D9', 'IDirect3DDevice9': 'IDirect3DDevice9', 'D3DSurface': 'IDirect3DSurface9',
       'D3DTexture': 'IDirect3DTexture9', 'D3DCube': 'IDirect3DCubeTexture9', 'D3DVolTex': 'IDirect3DVolumeTexture9',
       'D3DVolume': 'IDirect3DVolume9', 'D3DVB': 'IDirect3DVertexBuffer9', 'D3DIB': 'IDirect3DIndexBuffer9',
       'D3DDecl': 'IDirect3DVertexDeclaration9', 'D3DShader': 'IDirect3DVertexShader9', 'D3DQuery': 'IDirect3DQuery9',
       'D3DStateBlock': 'IDirect3DStateBlock9', 'D3DSwap': 'IDirect3DSwapChain9'}
HEADERS = ['d3d9.h']
EXPORTS = [('d3d9', 'Direct3DCreate9', 'ptr', ['u'])]
if '--dsound' in sys.argv:
    MAP = {'IDirectSound8': 'IDirectSound8', 'IDirectSoundBuffer8': 'IDirectSoundBuffer8', 'IDirectSoundNotify': 'IDirectSoundNotify',
           'IDirectSound3DBuffer': 'IDirectSound3DBuffer', 'IDirectSound3DListener': 'IDirectSound3DListener'}
    HEADERS = ['dsound.h']
    EXPORTS = [('dsound', 'DirectSoundCreate', 'u', ['p', 'p', 'p']), ('dsound', 'DirectSoundCreate8', 'u', ['p', 'p', 'p']),
               ('dsound', 'DirectSoundEnumerateA', 'u', ['p', 'p']), ('dsound', 'DirectSoundEnumerateW', 'u', ['p', 'p']),
               ('dsound', 'DirectSoundCaptureCreate', 'u', ['p', 'p', 'p']), ('dsound', 'DirectSoundCaptureEnumerateA', 'u', ['p', 'p']), ('dsound', 'GetDeviceID', 'u', ['p', 'p'])]
src = re.sub(r'/\*.*?\*/|//[^\n]*', '', ''.join(open(os.path.join(I, h), errors='replace').read() for h in HEADERS), flags=re.S)
types = re.sub(r'/\*.*?\*/', '', ''.join(open(os.path.join(I, h), errors='replace').read() for h in ('d3d9types.h', 'd3d9caps.h', 'dsound.h') if os.path.exists(os.path.join(I, h))), flags=re.S)
structs = set(re.findall(r'\}\s*(\w+)\s*(?:,[^;]*)?;', types))
structs -= set(re.findall(r'typedef enum\s*\w*\s*\{[^}]*\}\s*(\w+)', types))
PTR = {'HWND', 'HMONITOR', 'HDC', 'HANDLE', 'REFIID', 'REFGUID', 'LPVOID', 'PVOID', 'LPCSTR', 'LPSTR', 'LPCWSTR', 'LPGUID', 'LPCGUID', 'LPUNKNOWN', 'LPDWORD', 'LPLONG',
       'LPDIRECTSOUNDBUFFER', 'LPCDSBUFFERDESC', 'LPDSBCAPS', 'LPDSCAPS', 'LPWAVEFORMATEX', 'LPCWAVEFORMATEX', 'LPDIRECTSOUND', 'LPD3DVECTOR', 'LPDS3DBUFFER', 'LPCDS3DBUFFER',
       'LPDS3DLISTENER', 'LPCDS3DLISTENER', 'LPCDSBPOSITIONNOTIFY', 'LPDSENUMCALLBACKA', 'LPDSENUMCALLBACKW', 'LPDIRECTSOUNDBUFFER8', 'LPDSEFFECTDESC'}
U32 = {'DWORD', 'UINT', 'INT', 'int', 'BOOL', 'ULONG', 'LONG', 'D3DCOLOR', 'WINBOOL', 'unsigned int'}
F32 = {'float', 'FLOAT', 'D3DVALUE'}
ifs = {}
for m in re.finditer(r'DECLARE_INTERFACE_(?:IID_)?\((\w+),\s*(\w+)[^)]*\)\s*\{(.*?)\};', src, re.S):
    meth = []
    for mm in re.finditer(r'STDMETHOD(?:_\(([^,]+),\s*(\w+)\)|\((\w+)\))\s*\((.*?)\)\s*PURE;', m.group(3), re.S):
        ret = (mm.group(1) or 'HRESULT').strip(); name = mm.group(2) or mm.group(3)
        ps = [p.strip() for p in re.sub(r'\s+', ' ', mm.group(4)).split(',')]
        assert ps[0] in ('THIS', 'THIS_') or ps[0].startswith('THIS_'), (name, ps)
        ps[0] = ps[0][5:].strip() if ps[0].startswith('THIS_') else ''
        meth.append((name, ret, [p for p in ps if p and p != 'void']))
    ifs[m.group(1)] = (m.group(2), meth)
def methods(n):
    if n == 'IUnknown': return [('QueryInterface', 'HRESULT', ['REFIID riid', 'void **o']), ('AddRef', 'ULONG', []), ('Release', 'ULONG', [])]
    base, own = ifs[n]
    return methods(base) + own
def kind(p, where):
    t = re.sub(r'\b(const|CONST|struct)\b', '', p).strip()
    if KINDS and re.match(r'IDirect\w+\s*\*\s*\w+$', t): return 'o'
    if '*' in t or '[' in t: return 'p'
    t = t.rsplit(' ', 1)[0].strip() if ' ' in t else t
    if t in PTR or t.startswith('LP') or t.startswith('IDirect') and '*' in p: return 'p'
    if t in F32: return 'f'
    if t in U32 or (re.match(r'D3D[A-Z0-9_]+$', t) and t not in structs) or t in ('DSCAPS',) and False: return 'u'
    sys.exit(f'gen_d3d9_w64: {where}: no rule for parameter type "{p}"')
def rkind(r, where):
    r = r.strip()
    if r in ('HRESULT', 'ULONG', 'UINT', 'DWORD', 'BOOL', 'WINBOOL', 'INT', 'LONG') or re.match(r'D3D[A-Z0-9_]+$', r) and r not in structs: return 'u'
    if r in F32: return 'f'
    if r == 'void': return 'v'
    if r in PTR: return 'ptr'
    sys.exit(f'gen_d3d9_w64: {where}: no rule for return type "{r}"')
CT = {'o': 'uint64_t', 'p': 'uint64_t', 'u': 'uint32_t', 'f': 'float'}
RT = {'u': 'uint32_t', 'f': 'float', 'v': 'void', 'ptr': 'uint64_t'}
out = ['/* generated by tools/gen_d3d9_w64.py from the public Windows headers; do not edit */', '#include "w64.h"', '#include <stdint.h>', '#include <string.h>',
       'typedef uint64_t (*d9_fn)(const uint64_t *a);', 'd9_fn d9_find(const char *dll, const char *name);',
       'static inline uint64_t d9_u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }', 'static inline float d9_f(uint64_t v) { uint32_t u = (uint32_t)v; float f; memcpy(&f, &u, 4); return f; }']
def emit(dll, name, rk, ks):
    KIND_OUT[f'{dll}.{name}'] = ''.join(ks)
    params = ', '.join(f'{CT[k]} p{i}' for i, k in enumerate(ks)) or 'void'
    pack = ', '.join(f'd9_u(p{i})' if k == 'f' else f'(uint64_t)p{i}' for i, k in enumerate(ks)) or '0'
    call = f'static d9_fn f; if (!f) f = d9_find("{dll}.dll", "{name}"); uint64_t a[] = {{{pack}}}; '
    body = {'u': 'return (uint32_t)f(a);', 'ptr': 'return f(a);', 'v': 'f(a);', 'f': 'return d9_f(f(a));'}[rk]
    out.append(f'W64({dll}, {name}, {RT[rk]}, {params}) {{ {call}{body} }}')
n = 0
for dll, name, rk, ks in EXPORTS: emit(dll, name, rk, ks); n += 1
for mine, pub in MAP.items():
    seen = set()
    for name, ret, ps in methods(pub):
        if name in seen: continue
        seen.add(name)
        emit(mine, name, rkind(ret, f'{pub}::{name}'), ['o'] + [kind(p, f'{pub}::{name}') for p in ps]); n += 1
if KINDS: import json; print(json.dumps(KIND_OUT)); sys.exit(0)
print('\n'.join(out)); print(f'/* {n} entry points */')
