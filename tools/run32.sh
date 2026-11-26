#!/bin/bash
# run32.sh <app path under pe2mac-run> <secs> [ENV=..]: run a 32-bit DAISY app in the GUI session on daisy-host, log in app.log next to it
a=$1; s=$2; shift 2; ssh daisy-host bash -s <<X
cd pe2mac-run; d=\$(dirname "$a"); b=\$(basename "$a" .app); rm -f "\$d/app.log"; e=(); for v in $*; do e+=(--env "\$v"); done
x=\$(ls "$a/Contents/MacOS" | head -1); open -n --stdout \$PWD/\$d/app.log --stderr \$PWD/\$d/app.log "\${e[@]}" "$a"
for i in \$(seq 1 $s); do sleep 1; pgrep -x "\$x" >/dev/null || break; done
echo "alive \$(pgrep -x "\$x" | wc -l | tr -d ' ') after \$i s"; pkill -x "\$x"; grep -avE '^nv|^NV' "\$d/app.log" | tail -\${T:-25}
X
