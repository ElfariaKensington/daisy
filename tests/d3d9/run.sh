#!/bin/bash
# 64-bit Direct3D 9 test: build the Windows program here, run it through DAISY on the test Mac, print its checks.
cd "$(dirname "$0")/../.."; B=build/d9; rm -rf $B; mkdir -p $B; PY=".venv/bin/python -I"; W=/opt/homebrew/opt/llvm/bin; D=~/Work/pe2mac-data
for d in "d3d9:Direct3DCreate9" "msvcrt:printf memcpy memset" "kernel32:GetModuleHandleA" "user32:RegisterClassA CreateWindowExA DefWindowProcA"; do n=${d%%:*}; { echo "LIBRARY $n.dll"; echo EXPORTS; for f in ${d#*:}; do echo $f; done; } > $B/$n.def; $W/llvm-lib /machine:x64 /def:$B/$n.def /out:$B/$n.lib >/dev/null; done
$W/clang -target x86_64-w64-mingw32 -O1 -ffreestanding -fno-stack-protector -fno-builtin -mno-stack-arg-probe -D_UCRT_NO=1 -D__USE_MINGW_ANSI_STDIO=0 -D__MSVCRT__ -D_CRTIMP= -isystem $D/z64/mingw64/include -w -c tests/d3d9/d9.c -o $B/d9.obj || exit 1
printf '.globl __main\n__main: ret\n' > $B/m.s; $W/clang -target x86_64-w64-mingw32 -c $B/m.s -o $B/m.obj
lld-link /subsystem:console /nodefaultlib /entry:main /out:$B/d9.exe $B/d9.obj $B/m.obj $B/d3d9.lib $B/msvcrt.lib $B/kernel32.lib $B/user32.lib 2>&1 | head -20; [ -f $B/d9.exe ] || exit 1
$PY pe2mac/pe64.py build $B/d9.exe dn $B/dn || exit 1; sed -i '' "s|$B/||" $B/dn.s
R=pe2mac-run/d9; ssh daisy-host "rm -rf $R; mkdir -p $R/w64"; rsync -a $B/dn.s $B/*.bin $B/dn.flags daisy-host:$R/; rsync -aL w64/ daisy-host:$R/w64/; rsync -a tests/w64/exe_main.c daisy-host:$R/
ssh daisy-host bash -s <<'X'
cd pe2mac-run/d9; sed -i '' 's|../../w64/w64.h|w64/w64.h|' exe_main.c; printf '#include "w64/w64.h"\nextern const w64_mod dn_mod;\nconst w64_mod *const app_mods[] = {&dn_mod, 0};\n' > m.c
clang -O1 -g -Wno-everything -Wl,-no_pie -Wl,-no_fixup_chains -Wl,-w -Wl,-no_compact_unwind -Wl,-pagezero_size,0x1000 -Wl,-image_base,0x100000000 -framework Cocoa -framework Metal -framework QuartzCore -framework AudioToolbox -framework GameController -o d9 exe_main.c m.c w64/*.c w64/*.s w64/*.m dn.s $(cat dn.flags) 2>&1 | head
rm -rf learn; mkdir learn; PE2_LEARN_DIR=$PWD/learn ./d9 > first.txt 2>&1; echo "first run: $(tail -1 first.txt), $(ls learn | wc -l | tr -d ' ') shaders to build"
X
# shaders are made here, at build time, from what the program asked for (the program never compiles one)
rm -rf $B/learn; rsync -a daisy-host:$R/learn $B/ && [ -n "$(ls $B/learn)" ] && { $PY tools/build_shaderlib.py $B/learn $B/shaders9.metallib | tail -2; rsync -a $B/shaders9.metallib daisy-host:$R/; }
ssh daisy-host "cd $R && ./d9 2>&1 | grep -v '^w64: .* at 0x' | tail -14"
