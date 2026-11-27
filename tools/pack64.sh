#!/bin/bash
# pack64.sh <name> <title> [args,comma,separated]: a double-click app in "Desktop/DAISY Games" on daisy-host, its files inside a folder of its own
ssh daisy-host bash -s <<X
D="\$HOME/Desktop/DAISY Games/$2"; mkdir -p "\$D"; A="\$D/$2.app"; rm -rf "\$A"; cp -R pe2mac-run/app_$1/$1.app "\$A"; rsync -a --exclude AppData pe2mac-run/app_$1/data/ "\$D/data/"
P="\$A/Contents/Info.plist"; /usr/libexec/PlistBuddy -c 'Set :CFBundleName "$2"' "\$P" >/dev/null; [ -n "$3" ] && /usr/libexec/PlistBuddy -c 'Add :LSEnvironment dict' -c 'Add :LSEnvironment:W64_ARGS string "$3"' "\$P" >/dev/null   # an empty W64_ARGS stops FFXIV at start; strip -S "\$A/Contents/MacOS/"* 2>/dev/null
U=\$(id -un); G=\$(id -F 2>/dev/null); N=\$(scutil --get ComputerName 2>/dev/null); L=\$(scutil --get LocalHostName 2>/dev/null); S=\$(hostname -s)
if grep -r -a -l -i -F -e "\$HOME" -e "/Users/\$U" -e "\$U" \${G:+-e "\$G"} \${N:+-e "\$N"} \${L:+-e "\$L"} -e "\$S" "\$A" | head -3 | grep .; then echo "REFUSED: the app names this Mac or its account"; rm -rf "\$A"; exit 1; fi
codesign -s - -f "\$A" 2>/dev/null; /System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "\$A"
open -n "\$A"; sleep 9; echo "$2: alive \$(pgrep -x $1 | wc -l | tr -d ' ')"; pkill -x $1
rm -rf pe2mac-run/app_$1/{src,bin.dSYM,bin,data,learn,Resources}
X
