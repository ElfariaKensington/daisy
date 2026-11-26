#!/bin/bash
# learn12.sh <name> <secs> [ENV=..]: run a D3D12 app already built, fetch what it asked for, convert it, put it in the app; prints the log
n=$1; s=$2; shift 2; L=~/Work/pe2mac-data/farm/_learn/$n; mkdir -p $L; H=$(cd "$(dirname "$0")/.."; pwd)
RH=${DAISY_RHOME:-$(ssh daisy-host 'echo $HOME')}   # the test machine's home: the account differs from one SSD to another
T=${T:-40} "$H/tools/run64.sh" $n $s W64_SC="$RH/pe2mac-run/app_$n/sc" "$@" | cut -c1-${C:-200}
rsync -a daisy-host:pe2mac-run/app_$n/learn/ $L/ && python3 -I "$H/tools/gsmerge.py" $L && ~/Work/pe2mac-data/dxilconv/conv12 $L $L/out | tail -${V:-12} && rsync -a $L/out/ daisy-host:pe2mac-run/app_$n/sc/ \
  && ssh daisy-host "cd pe2mac-run/app_$n && mkdir -p $n.app/Contents/Resources && rsync -a --delete sc/ $n.app/Contents/Resources/sc/ && codesign -s - -f $n.app 2>/dev/null"   # the app finds its shaders itself, no W64_SC
