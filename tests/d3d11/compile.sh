#!/bin/bash
cd "$(dirname "$0")/../.."; B=build/dx; mkdir -p $B; PY=".venv/bin/python -I"; D=~/Work/pe2mac-data/z64
$PY pe2mac/pe64.py build $D/py/vcruntime140.dll vcrt $B/vcrt --base 0x200000000 && $PY pe2mac/pe64.py build $D/dxc/d3dcompiler_47.dll dxc $B/dxc --base 0x240000000 --tables-ok || exit 1
sed -i '' "s|$B/||" $B/*.s; R=pe2mac-run/dx; ssh daisy-host "mkdir -p $R/w64 $R/tests/d3d11 $R/out"; rsync -a $B/*.s $B/*.bin $B/*.flags daisy-host:$R/; rsync -aL w64/ daisy-host:$R/w64/; rsync -a tests/d3d11/ daisy-host:$R/tests/d3d11/
ssh daisy-host bash -s <<'X'
cd pe2mac-run/dx; clang -O1 -g -Wno-everything -Wl,-no_pie -Wl,-w -Wl,-no_compact_unwind -o compile tests/d3d11/compile.c w64/*.c w64/*.s vcrt.s dxc.s $(cat vcrt.flags dxc.flags) || exit 1
H=tests/d3d11/hlsl; ./compile $H/basic.hlsl out vs_main:vs_5_0 vs_full:vs_5_0 ps_main:ps_5_0 ps_color:ps_5_0 ps_math:ps_5_0 ps_int:ps_5_0 ps_flow:ps_5_0 ps_idx:ps_5_0 ps_tex:ps_5_0 ps_buf:ps_5_0 ps_mrt:ps_5_0 ps_clip:ps_5_0 2>&1 | tail -20; ./compile $H/cs.hlsl out cs_sum:cs_5_0 cs_img:cs_5_0 2>&1 | grep -v control | tail -4
X
mkdir -p ~/Work/pe2mac-data/dxbc; rsync -a daisy-host:pe2mac-run/dx/out/ ~/Work/pe2mac-data/dxbc/; ls ~/Work/pe2mac-data/dxbc | wc -l
