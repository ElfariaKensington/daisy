#!/bin/bash
# build_sc.sh <dxc source> <dxc build> <dxilconv source> <metal shader converter prefix> <out>
# The shader tools DAISY carries (kit/sc), for Intel Macs on macOS 13 and later (Apple chips run them through Rosetta):
# bin/dxc + lib/libdxcompiler.dylib (the DirectX shader compiler), bin/dxbc2dxil (Direct3D 11 bytecode to DXIL),
# bin/dxasm (DXIL text to a container), bin/conv12 (DXIL to Metal, with lib/libmetalirconverter.dylib).
set -e
D="$1"; B="$2"; H="$3"; M="$4"; O="$5"; T="-arch x86_64 -mmacosx-version-min=13.0 -ffile-prefix-map=$(cd "$D/.." && pwd)=. -ffile-prefix-map=$HOME=~"   # no build folder or home path inside the tools
mkdir -p "$O/bin" "$O/lib" "$H/o"
I="-I$H/shim -I$H/include -I$H/lib -I$H -I$D/include -I$B/include -I$D/external/DirectX-Headers/include -I$D/external/DirectX-Headers/include/wsl/stubs -I$D/external/DirectX-Headers/include/directx"
F="-std=c++17 -O2 -fno-rtti -fexceptions -fms-extensions -w -DNDEBUG -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS"
for f in main.cpp lib/ShaderBinary/ShaderBinary.cpp lib/DxbcConverter/DxbcConverter.cpp lib/DxbcConverter/DxbcUtil.cpp \
         lib/DxilConvPasses/ScopeNestedCFG.cpp lib/DxilConvPasses/ScopeNestInfo.cpp lib/DxilConvPasses/InitializePasses.cpp \
         lib/DxilConvPasses/NormalizeDxil.cpp lib/DxilConvPasses/DxilCleanup.cpp; do
    clang++ $T $F $I -c "$H/$f" -o "$H/o/$(basename "$f").o"
done
L="$B/lib"; libs=""
for l in DxilContainer DxilRootSignature DxilHash DXIL DxcBindingTable DxilCompression HLSL ipo Vectorize InstCombine ScalarOpts \
         TransformUtils ipa Analysis Target BitWriter BitReader AsmParser IRReader Linker DxilPIXPasses ProfileData Core DxcSupport \
         MSSupport Support DxilValidation; do libs="$libs $L/libLLVM$l.a"; done
clang++ $T -o "$O/bin/dxbc2dxil" "$H"/o/*.o $libs -lz -lcurses
clang++ $T -std=c++17 -O2 -fms-extensions -w -I$D/include -I$B/include -o "$O/bin/dxasm" "$(dirname "$0")/dxasm.cpp"
clang $T -O2 -w -I"$M/include" -o "$O/bin/conv12" "$(dirname "$0")/conv12.c" -L"$M/lib" -lmetalirconverter -Wl,-rpath,@executable_path/../lib
cp "$B/bin/dxc" "$O/bin/"; cp "$B/lib/libdxcompiler.dylib" "$M/lib/libmetalirconverter.dylib" "$O/lib/"
install_name_tool -add_rpath @executable_path/../lib "$O/bin/dxc" 2>/dev/null || true
for f in "$O"/bin/* "$O"/lib/*; do codesign -s - -f "$f" >/dev/null; done
echo "shader tools in $O:"; for f in "$O"/bin/* "$O"/lib/*; do printf '  %s %s\n' "$(basename "$f")" "$(lipo -archs "$f")"; done
