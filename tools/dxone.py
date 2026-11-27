"""dxone.py <shader.dxbc> <out base> [<geometry shader.dxbc>]: rewrite one Direct3D 11 shader to Metal.
Writes <out base>.metal (the Metal source, when the shader has code of its own) and <out base>.json (how its
resources are bound). With a geometry shader given, the vertex shader is rewritten in the form that shader needs.
Run by a converted app's shader helper the first time the program creates a shader."""
import sys; sys.dont_write_bytecode = True
import os, json
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pe2mac'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dxbc

def put(path, text):   # whole file or nothing: the app may be reading the folder
    with open(path + '.tmp', 'w') as f: f.write(text)
    os.replace(path + '.tmp', path)

src, base = sys.argv[1], sys.argv[2]; name = os.path.basename(base); b = open(src, 'rb').read()
try:
    if len(sys.argv) > 3:
        r = dxbc.slice_gs(dxbc.Shader(open(sys.argv[3], 'rb').read()))
        if not r: sys.exit('geometry shader form not handled')
        text, bind = dxbc.rewrite(b, name, layer=(r[1], r[2]))
    else:
        text, bind = dxbc.rewrite(b, name)
    put(base + '.metal', text); put(base + '.json', json.dumps(bind))
except dxbc.Bad as e:
    if str(e) == 'geometry shader' and len(sys.argv) == 3 and dxbc.slice_gs(dxbc.Shader(b)):
        put(base + '.json', json.dumps({'pass': 1}))
    else:
        sys.exit(f'{name}: {e}')
