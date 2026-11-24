#!/bin/bash
# run64.sh <name> <secs> [ENV=..]: run a built app in the GUI session on daisy-host, print its log
n=$1; s=$2; shift 2; ssh daisy-host bash -s <<X
cd pe2mac-run/app_$n; rm -f o.txt shot.raw; mkdir -p learn; e=(); for v in $*; do e+=(--env "\$v"); done
open -n --stdout \$PWD/o.txt --stderr \$PWD/o.txt --env W64_ROOT=\$PWD/data --env W64_LEARN_DIR=\$PWD/learn --env W64_SHOT=\$PWD/shot.raw "\${e[@]}" $n.app; for i in \$(seq 1 $s); do sleep 1; pgrep -x $n >/dev/null || break; done
echo "alive \$(pgrep -x $n | wc -l | tr -d ' ') after \$i s"; pkill -x $n; grep -avE '^nv|^NV' o.txt | tail -\${T:-25}; ls learn | wc -l; ls -la shot.raw 2>/dev/null | awk '{print \$5}'
X
