#!/bin/sh
# Read the running RE1's guest memory on the Thor (a debug build, so run-as can read it).
#   tools/peek_thor.sh VA COUNT [od-type]     e.g. tools/peek_thor.sh 0xBE62E4 32 x1
#   tools/peek_thor.sh --dump VA COUNT FILE    raw bytes to FILE
# The game image is the rw anonymous mapping of 0x49C0000 bytes (SizeOfImage page-rounded).
export MSYS_NO_PATHCONV=1
ADB=${ADB:-$HOME/dev-tools/android-sdk/platform-tools/adb.exe}
DUMP=
[ "$1" = --dump ] && { DUMP=$4; shift; }
P=$($ADB shell pidof com.re1thor.game) || { echo "game not running" >&2; exit 1; }
BASE=$($ADB shell "run-as com.re1thor.game cat /proc/$P/maps" | awk '$2=="rw-p" && $6=="" {split($1,a,"-"); if (strtonum("0x" a[2])-strtonum("0x" a[1])==0x49C0000) {print a[1]; exit}}')
[ -n "$BASE" ] || { echo "image not found" >&2; exit 1; }
OFF=$(( 0x$BASE - 0x400000 + $1 ))
if [ -n "$DUMP" ]; then
  $ADB exec-out "run-as com.re1thor.game dd if=/proc/$P/mem bs=4096 iflag=skip_bytes,count_bytes skip=$OFF count=$(($2)) 2>/dev/null" > "$DUMP"
else
  $ADB exec-out "run-as com.re1thor.game dd if=/proc/$P/mem bs=1 skip=$OFF count=$(($2)) 2>/dev/null" | od -An -t${3:-x1}
fi
