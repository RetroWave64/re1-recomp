#!/bin/sh
# Write bytes into the running RE1's guest memory on the Thor (debug build: run-as).
#   tools/poke_thor.sh VA HEXBYTES        e.g. tools/poke_thor.sh 0xBE9948 020f
# For tests only; write while no status screen or item box is open (they write their copy back).
export MSYS_NO_PATHCONV=1
ADB=${ADB:-$HOME/dev-tools/android-sdk/platform-tools/adb.exe}
P=$($ADB shell pidof com.re1thor.game) || { echo "game not running" >&2; exit 1; }
BASE=$($ADB shell "run-as com.re1thor.game cat /proc/$P/maps" | awk '$2=="rw-p" && $6=="" {split($1,a,"-"); if (strtonum("0x" a[2])-strtonum("0x" a[1])==0x49C0000) {print a[1]; exit}}')
[ -n "$BASE" ] || { echo "image not found" >&2; exit 1; }
OFF=$(( 0x$BASE - 0x400000 + $1 ))
OCT=$(echo "$2" | sed 's/\(..\)/\1 /g' | awk '{for(i=1;i<=NF;i++) printf "\\\\%03o", strtonum("0x" $i)}')
N=$(( ${#2} / 2 ))
$ADB shell "run-as com.re1thor.game sh -c \"printf '$OCT' | dd of=/proc/$P/mem bs=1 seek=$OFF count=$N conv=notrunc 2>/dev/null\""
