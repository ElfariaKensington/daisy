#!/bin/bash
cd "$(dirname "$0")/../.."; B=build/dx11; rm -rf $B; mkdir -p $B; PY=".venv/bin/python -I"; W=/opt/homebrew/opt/llvm/bin; D=~/Work/pe2mac-data
for d in "d3d11:D3D11CreateDevice" "msvcrt:printf sprintf fopen fread fseek ftell fclose malloc memcpy memset memcmp exit fflush __iob_func __acrt_iob_func fabs fabsf pow floorf powf sinf cosf sqrtf abs exp2f log2f"; do n=${d%%:*}; { echo "LIBRARY $n.dll"; echo EXPORTS; for f in ${d#*:}; do echo $f; done; } > $B/$n.def; $W/llvm-lib /machine:x64 /def:$B/$n.def /out:$B/$n.lib >/dev/null; done
$W/clang -target x86_64-w64-mingw32 -O1 -ffreestanding -fno-stack-protector -fno-builtin -mno-stack-arg-probe -D_UCRT_NO=1 -D__USE_MINGW_ANSI_STDIO=0 -D__MSVCRT__ -D_CRTIMP= -isystem $D/z64/mingw64/include -w -c tests/d3d11/dx11.c -o $B/dx11.obj || exit 1
printf '.globl __main\n__main: ret\n' > $B/m.s; $W/clang -target x86_64-w64-mingw32 -c $B/m.s -o $B/m.obj
lld-link /subsystem:console /nodefaultlib /entry:main /out:$B/dx11.exe $B/dx11.obj $B/m.obj $B/d3d11.lib $B/msvcrt.lib 2>&1 | head -20; [ -f $B/dx11.exe ] || exit 1
$PY pe2mac/pe64.py build $B/dx11.exe dxt $B/dxt || exit 1; sed -i '' "s|$B/||" $B/dxt.s; $PY tools/build_dx11lib.py $D/dxbc $B/lib
R=pe2mac-run/dx11; ssh daisy-host "rm -rf $R; mkdir -p $R/w64"; rsync -a $B/dxt.s $B/*.bin $B/dxt.flags $B/lib $D/dxbc/*.dxbc daisy-host:$R/; rsync -aL w64/ daisy-host:$R/w64/; rsync -a tests/w64/exe_main.c daisy-host:$R/
ssh daisy-host bash -s <<'X'
cd pe2mac-run/dx11; sed -i '' 's|../../w64/w64.h|w64/w64.h|' exe_main.c; printf '#include "w64/w64.h"\nextern const w64_mod dxt_mod;\nconst w64_mod *const app_mods[] = {&dxt_mod, 0};\n' > m.c
clang -O1 -g -Wno-everything -Wl,-no_pie -Wl,-w -Wl,-no_compact_unwind -framework Cocoa -framework Metal -framework QuartzCore -framework AudioToolbox -framework GameController -o dx11 exe_main.c m.c w64/*.c w64/*.s w64/*.m dxt.s $(cat dxt.flags) 2>&1 | head; W64_SHADERS=$PWD/lib ./dx11 2>&1; echo "rc $?"
X
