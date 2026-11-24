#!/bin/bash
# pure.sh <app or binary>...: proves a built program holds no shader converter, run-time compiler or foreign layer
bad=0
for a in "$@"; do b=$a; [ -d "$a" ] && b=$(ls "$a"/Contents/MacOS/* | head -1)
  [ -f "$b" ] || { echo "FAIL no such file: $b"; bad=1; continue; }
  for w in metal_stdlib 'kernel void' shader_to_msl newLibraryWithSource dxvk DXVK dxmt DXMT winemetal MoltenVK D3DMetal rosetta Rosetta libwine pthread_jit MAP_JIT; do
    n=$( (strings -a "$b"; nm -a "$b" 2>/dev/null) | grep -c -- "$w"); [ "$n" = 0 ] || { echo "FAIL $(basename $b): $w x$n"; bad=1; }; done
  otool -L "$b" | awk 'NR>1{print $1}' | grep -vE '^(/usr/lib/|/System/Library/Frameworks/)' && { echo "FAIL $(basename $b): links outside Apple's own libraries"; bad=1; }
done
[ $bad = 0 ] && echo "ok   pure: $*"; exit $bad
