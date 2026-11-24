#!/bin/bash
# lastcrash.sh <process>: newest crash on daisy-host, short
ssh daisy-host "sleep 2; f=\$(ls -t ~/Library/Logs/DiagnosticReports/$1-*.ips 2>/dev/null | head -1); tail -n +2 \"\$f\" | python3 -c '
import json,sys
d=json.load(sys.stdin);t=d[\"threads\"][d[\"faultingThread\"]];print(d[\"exception\"].get(\"subtype\",d[\"exception\"]),d.get(\"asi\",\"\"))
im=d[\"usedImages\"]
for f in t[\"frames\"][:14]: print(hex(f[\"imageOffset\"]+(im[f[\"imageIndex\"]].get(\"base\") or 0)),f.get(\"symbol\"),f.get(\"symbolLocation\"))
s=t[\"threadState\"];print({k:hex(s[k][\"value\"]) for k in (\"rip\",\"rsp\",\"rax\",\"rcx\",\"rdx\",\"rdi\",\"r8\")})'" | cut -c1-200
