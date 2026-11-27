#!/bin/bash
# app/build_app.sh [out dir]: build DAISY.app, the converter, with the conversion tools inside it
set -e; H="$(cd "$(dirname "$0")/.." && pwd)"; O="${1:-$H/build}/DAISY.app"; rm -rf "$O"
C="$O/Contents"; mkdir -p "$C/MacOS" "$C/Resources/kit/tests/d3d11"
clang -arch x86_64 -arch arm64 -O2 -fobjc-arc -mmacosx-version-min=12.0 -ffile-prefix-map="$H"=. -framework Cocoa -framework WebKit "$H/app/main.m" -o "$C/MacOS/DAISY"
cp "$H/app/convert.sh" "$H/app/ui.html" "$H/assets/daisy.icns" "$C/Resources/"
rsync -aL --exclude __pycache__ --exclude '*.pyc' --exclude '.DS_Store' "$H/tools" "$H/pe2mac" "$H/runtime" "$H/w64" "$C/Resources/kit/"
mkdir -p "$C/Resources/kit/tests/w64"; cp "$H/tests/d3d11/post.m" "$C/Resources/kit/tests/d3d11/"; cp "$H/tests/w64/exe_main.c" "$C/Resources/kit/tests/w64/"
rsync -a "${DAISY_SYS:-$HOME/Work/pe2mac-data/z64/sys}/" "$C/Resources/kit/sys/"
cat > "$C/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>DAISY</string><key>CFBundleIdentifier</key><string>systems.nullmoth.daisy</string>
<key>CFBundleName</key><string>DAISY</string><key>CFBundleDisplayName</key><string>DAISY</string><key>CFBundleIconFile</key><string>daisy</string>
<key>CFBundlePackageType</key><string>APPL</string><key>CFBundleShortVersionString</key><string>1.0</string><key>CFBundleVersion</key><string>1</string>
<key>LSMinimumSystemVersion</key><string>12.0</string><key>NSHighResolutionCapable</key><true/>
<key>NSHumanReadableCopyright</key><string>NullMoth</string>
</dict></plist>
P
codesign -s - -f --deep "$O" 2>/dev/null
echo "built $O"
