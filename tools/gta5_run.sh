#!/bin/bash
# gta5_run.sh: unattended first pass of GTA 5 through DAISY. Pulls only the program files (exe/dll) from the
# Steam depots on the PC, merges the depots into one folder, runs intake, then the 64-bit rewrite.
# Everything goes to one log; a final STATUS line says how it ended.
H=$HOME/Work/pe2mac; D=$HOME/Work/pe2mac-data/games/gta5; L=$D/run.log; mkdir -p "$D/x"
exec >>"$L" 2>&1; echo "=== start $(date)"
C='Library/Application Support/Steam/Steam.AppBundle/Steam/Contents/MacOS/steamapps/content/app_271590'
for dep in 271591 271592 271593 271594 271595 1899671; do
  rsync -a --include='*/' --include='*.exe' --include='*.dll' --include='*.EXE' --include='*.DLL' --exclude='*' \
    "daisy-host:$C/depot_$dep/" "$D/x/" || { echo "STATUS: copy of depot $dep failed"; exit 1; }
done
echo "--- program files"; find "$D/x" -type f | sed "s|$D/x/||" | sort
cd "$H" || exit 1
echo "--- intake"; .venv/bin/python -I tools/intake.py "$D/x" "$D/intake" | tail -3
EXE=$(cd "$D/x" && ls GTA5.exe 2>/dev/null || ls *.exe | head -1); echo "--- exe: $EXE"
echo "--- imports"; .venv/bin/python -I tools/pe_imports.py "$D/x/$EXE" 2>&1 | head -80
echo "--- rewrite"; .venv/bin/python -I tools/daisy64.py "$D/x" "$EXE" gta5 2>&1 | tail -60
rc=${PIPESTATUS[0]}; echo "STATUS: daisy64 rc $rc at $(date)"
