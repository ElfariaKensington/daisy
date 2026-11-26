#!/bin/bash
cd "$(dirname "$0")/../.."; B=build/tess; rm -rf $B; mkdir -p $B; PY=".venv/bin/python -I"; W=/opt/homebrew/opt/llvm/bin; D=~/Work/pe2mac-data
for d in "d3d11:D3D11CreateDevice" "msvcrt:printf sprintf fopen fread fseek ftell fclose malloc memcpy memset memcmp exit fflush __iob_func __acrt_iob_func fabs fabsf pow floorf powf sinf cosf sqrtf abs exp2f log2f"; do n=${d%%:*}; { echo "LIBRARY $n.dll"; echo EXPORTS; for f in ${d#*:}; do echo $f; done; } > $B/$n.def; $W/llvm-lib /machine:x64 /def:$B/$n.def /out:$B/$n.lib >/dev/null; done
$W/clang -target x86_64-w64-mingw32 -O1 -ffreestanding -fno-stack-protector -fno-builtin -mno-stack-arg-probe -D_UCRT_NO=1 -D__USE_MINGW_ANSI_STDIO=0 -D__MSVCRT__ -D_CRTIMP= -isystem $D/z64/mingw64/include -w -c tests/d3d11/tess.c -o $B/tess.obj || exit 1
printf '.globl __main\n__main: ret\n' > $B/m.s; $W/clang -target x86_64-w64-mingw32 -c $B/m.s -o $B/m.obj
lld-link /subsystem:console /nodefaultlib /entry:main /out:$B/tess.exe $B/tess.obj $B/m.obj $B/d3d11.lib $B/msvcrt.lib 2>&1 | head -20; [ -f $B/tess.exe ] || exit 1
$PY pe2mac/pe64.py build $B/tess.exe tst $B/tst || exit 1; sed -i '' "s|$B/||" $B/tst.s; $PY tools/build_dx11lib.py $D/dxbc-tess $B/lib
R=pe2mac-run/tess; ssh daisy-host "rm -rf $R; mkdir -p $R/w64"; rsync -a $B/tst.s $B/*.bin $B/tst.flags $B/lib $D/dxbc-tess/*.dxbc daisy-host:$R/; rsync -aL w64/ daisy-host:$R/w64/; rsync -a tests/w64/exe_main.c daisy-host:$R/
ssh daisy-host bash -s <<'X'
mkdir -p ~/pe2mac-run/tess-sc ~/pe2mac-run/tess-learn; cd pe2mac-run/tess; sed -i '' 's|../../w64/w64.h|w64/w64.h|' exe_main.c; printf '#include "w64/w64.h"\nextern const w64_mod tst_mod;\nconst w64_mod *const app_mods[] = {&tst_mod, 0};\n' > m.c
clang -O1 -g -Wno-everything -Wl,-no_pie -Wl,-w -Wl,-no_compact_unwind -framework Cocoa -framework Metal -framework QuartzCore -framework AudioToolbox -framework GameController -o tess exe_main.c m.c w64/*.c w64/*.s w64/*.m tst.s $(cat tst.flags) 2>&1 | head; W64_SHADERS=$PWD/lib DYLD_INSERT_LIBRARIES=$HOME/nvmtl-tests/g3-20260918/cand_shim.dylib NVMTL_PLUGIN=$HOME/pe2mac-run/cand/NVMTLDriver.bundle/Contents/MacOS/NVMTLDriver W64_SC=$HOME/pe2mac-run/tess-sc W64_LEARN_DIR=$HOME/pe2mac-run/tess-learn ./tess 2>&1 | grep -v "MISSING SHADER" | tail -25; echo "rc $?"
X
