#!/bin/bash
# convert.sh <game folder, installer or archive>   |   convert.sh --check
# What DAISY.app runs: unpack the game (intake.py), rewrite and build it for the Mac (daisy64.py, on this Mac),
# and leave "<title>/<title>.app" plus its data folder in ~/Applications/DAISY Games.
# The last line is "DONE <folder>" or "FAILED: <reason>"; the app reads it.
R="$(cd "$(dirname "$0")" && pwd)"; K="$HOME/Library/Application Support/DAISY"; OUT="${DAISY_GAMES:-$HOME/Applications/DAISY Games}"
PY="${DAISY_PY:-}"; [ -z "$PY" ] && [ -x "$K/venv/bin/python3" ] && PY="$K/venv/bin/python3"; [ -z "$PY" ] && PY=/usr/bin/python3

check() {
    local rc=0
    if xcode-select -p >/dev/null 2>&1 && xcrun -f clang >/dev/null 2>&1; then echo "ok clang"
    else echo "missing Command Line Tools: run  xcode-select --install"; rc=1; fi
    if "$PY" -c 1 >/dev/null 2>&1; then echo "ok python3"; else echo "missing python3: comes with the Command Line Tools"; rc=1; fi
    if "$PY" -c 'import capstone' >/dev/null 2>&1; then echo "ok capstone"
    else echo "missing capstone: run  /usr/bin/python3 -m venv \"$K/venv\" && \"$K/venv/bin/pip\" install capstone"; rc=1; fi
    if xcrun -f metal >/dev/null 2>&1; then echo "ok metal"; else echo "note: no Metal compiler (Xcode); Direct3D 9 games need it for their shader library"; fi
    command -v 7zz >/dev/null 2>&1 && echo "ok 7zz" || echo "note: no 7zz; some installers need it"
    return $rc
}
[ "$1" = --check ] && { check; exit $?; }
[ -e "$1" ] || { echo "FAILED: nothing at $1"; exit 1; }
if ! out=$(check); then echo "$out"; echo "FAILED: tools missing (see above)"; exit 1; fi

# the tools build inside their own folder, so they run from a writable copy
mkdir -p "$K"; rsync -a --delete "$R/kit/" "$K/kit/" || { echo "FAILED: could not copy the tools"; exit 1; }
W="$K/work"; rm -rf "$W"; mkdir -p "$W"
echo "Unpacking $(basename "$1")..."
j=$("$PY" -I "$K/kit/tools/intake.py" "$1" "$W/game"); rc=$?; j=$(printf '%s\n' "$j" | tail -1)
[ $rc = 0 ] && [ -n "$j" ] || { echo "FAILED: could not unpack or find the game's program"; exit 1; }
echo "$j"
get() { "$PY" -I -c 'import json,sys; v=json.loads(sys.argv[1]).get(sys.argv[2]); print("" if v is None else v)' "$j" "$1"; }
f=$(get folder); exe=$(get exe); bits=$(get bits); top=$(get top); [ -n "$top" ] || top="$f"
[ -n "$exe" ] || { echo "FAILED: no Windows program found"; exit 1; }
[ "$bits" = 64 ] || { echo "FAILED: $exe is a $bits-bit program; this version converts 64-bit programs"; exit 1; }

t="${DAISY_TITLE:-$(basename "${top%/}")}"; t=$(printf '%s' "$t" | tr -d '/:'); n=$(printf '%s' "$t" | tr -cd 'A-Za-z0-9' | cut -c1-24); [ -n "$n" ] || n=game
case "$t" in ''|.|..|-*|*/*) t="$n";; esac   # the folder below is replaced: it must be a plain child of OUT
D="$OUT/$t"; B=$(mktemp -d /tmp/daisy.XXXXXX) || exit 1   # the compile step needs a path with no spaces in it
echo "Building $t ($exe)..."
MACOSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET:-13.0} DAISY_HOST=local DAISY_OUT="$B" DAISY_SYS="$K/kit/sys" "$PY" -I "$K/kit/tools/daisy64.py" "$f" "$exe" "$n" --top "$top" > "$B/build.log" 2>&1
grep -E "error|verdict|blocker|MISSING" "$B/build.log" | head -20
[ -x "$B/$n.app/Contents/MacOS/$n" ] || { tail -30 "$B/build.log"; echo "FAILED: the build did not make an app (log above)"; exit 1; }
rm -rf "$B"/{src,bin,bin.dSYM,learn,Resources,build.log} "$K/kit/build" "$W"; rm -rf "$D"; mkdir -p "$OUT"; mv "$B" "$D"; chmod 755 "$D"
cd "$D" || exit 1
[ "$n" = "$t" ] || mv "$n.app" "$t.app"
/usr/libexec/PlistBuddy -c "Set :CFBundleName $t" "$t.app/Contents/Info.plist" >/dev/null 2>&1
[ -f "$R/daisy.icns" ] && cp "$R/daisy.icns" "$t.app/Contents/Resources/" && /usr/libexec/PlistBuddy -c 'Add :CFBundleIconFile string daisy' "$t.app/Contents/Info.plist" >/dev/null 2>&1
strip -S "$t.app/Contents/MacOS/"* 2>/dev/null; codesign -s - -f "$t.app" >/dev/null 2>&1
echo "DONE $D"
