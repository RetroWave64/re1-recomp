#!/bin/sh
# Build the native libraries for the APK (arm64-v8a) into build/jniLibs:
#   libSDL2.so  SDL2 from source (CMake + Ninja from the Android SDK)
#   libre1.so   ResidentEvil.exe lifted (gen/re1/c, from tools/lift.py) + pcrecomp's win32hle + runtime/host
# Then package with Gradle in android/. Game-derived output: never commit or share it.
#
# pcrecomp: this project's own patched copy (build/pcrecomp, made by tools/pcrecomp.sh from the
# checkout in dev-tools/pcrecomp, which is left unchanged).
#
# Env: DEV_TOOLS (default: dev-tools in your home folder), and to override single tools
# ANDROID_HOME, NDK, SDL2_SRC, PCRECOMP, STB; also JOBS, OPT
# RECOMP_TRACE=1: the game built with pcrecomp's entry hook and recomp_trace.c, for RE1_TRACEARGS
# in re1.env (e.g. --poison ADDR); its objects are kept apart from the normal build's
set -eu
HERE=$(cd "$(dirname "$0")/.." && (pwd -W 2>/dev/null || pwd))
DEV_TOOLS=${DEV_TOOLS:-$(cd ~ && (pwd -W 2>/dev/null || pwd))/dev-tools}
export DEV_TOOLS
ANDROID_HOME=${ANDROID_HOME:-$DEV_TOOLS/android-sdk}
NDK=${NDK:-$(ls -d "$ANDROID_HOME"/ndk/* | tail -1)}
SDL2_SRC=${SDL2_SRC:-$DEV_TOOLS/SDL2/SDL2-2.32.10}
CMAKE_BIN=$(ls -d "$ANDROID_HOME"/cmake/*/bin | tail -1)
JOBS=${JOBS:-$(nproc)}
OPT=${OPT:--O2}
API=30
TC="$NDK/toolchains/llvm/prebuilt/windows-x86_64"
CC="$TC/bin/clang.exe --target=aarch64-linux-android$API"
B="$HERE/build/android"
OUT="$HERE/build/jniLibs/arm64-v8a"
mkdir -p "$B/obj" "$OUT"

PCRECOMP=$(sh "$HERE/tools/pcrecomp.sh")

# --- SDL2 ---
if [ ! -f "$B/sdl2/libSDL2.so" ]; then
  "$CMAKE_BIN/cmake.exe" -S "$SDL2_SRC" -B "$B/sdl2" -G Ninja \
    -DCMAKE_MAKE_PROGRAM="$CMAKE_BIN/ninja.exe" \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$API -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF
  "$CMAKE_BIN/cmake.exe" --build "$B/sdl2" -j "$JOBS"
fi
cp "$B/sdl2/libSDL2.so" "$OUT/"

# --- the runtime: win32hle + runtime/host ---
HLE="$PCRECOMP/runtime/win32hle"
R32="$PCRECOMP/runtime/recomp32"
COMMON="-fPIC -fno-strict-aliasing -fwrapv -w -I$B/sdl2/include -I$B/sdl2/include-config-release/SDL2 -I$B/sdl2/include/SDL2 -I$HERE/runtime/compat -I$R32 -I$HLE -DHLE_NO_METAL"
NEWEST_H=$(ls -t "$HLE"/*.h "$R32"/*.h "$HERE"/runtime/host/*.h "$HERE"/runtime/compat/*.h "$HERE"/runtime/compat/SDL2/*.h 2>/dev/null | head -1)
compile() {  # src obj extra-flags [rt: also rebuilt after a runtime header changed]
  [ "$2" -nt "$1" ] && { [ "${4:-}" != rt ] || [ -z "$NEWEST_H" ] || [ "$2" -nt "$NEWEST_H" ]; } && return 0
  $CC $COMMON $3 -c "$1" -o "$2" || { echo "FAILED $1" >&2; return 1; }
}
RT_OBJS=""
pids=""
for f in $(ls "$HLE"/*.c | grep -v _selftest.c) "$HERE"/runtime/host/*.c; do
  o="$B/obj/rt_$(basename "$f" .c).o"; RT_OBJS="$RT_OBJS $o"
  compile "$f" "$o" "-O2 -D_GNU_SOURCE" rt &
  pids="$pids $!"
done
# Fonts for the game's GDI text: runtime/compat/ttf_stb.c answers SDL_ttf's calls on
# stb_truetype (STB, default dev-tools/stb, not in this repository).
STB=${STB:-$DEV_TOOLS/stb}
if [ -f "$STB/stb_truetype.h" ]; then TTF_FLAGS="-DHAVE_STB_TRUETYPE -I$STB"
else echo "no stb_truetype.h in $STB: the game's GDI text is not drawn" >&2; TTF_FLAGS=""; fi
if [ "${RECOMP_TRACE:-0}" = 1 ]; then
  o="$B/obj/rt_recomp_trace.o"; RT_OBJS="$RT_OBJS $o"
  compile "$HERE/runtime/compat/re1_trace.c" "$o" "-O2 -DRECOMP_TRACE" rt &
  pids="$pids $!"
fi
o="$B/obj/rt_ttf_stb.o"; RT_OBJS="$RT_OBJS $o"
compile "$HERE/runtime/compat/ttf_stb.c" "$o" "-O2 $TTF_FLAGS" &
pids="$pids $!"
fail=0
for p in $pids; do wait "$p" || fail=1; done
[ $fail = 0 ] || { echo "compile failed" >&2; exit 1; }

# --- the lifted exe ---
G="$HERE/gen/re1/c"
[ -f "$G/recomp_funcs.h" ] || { echo "nothing lifted: run tools/lift.py first" >&2; exit 1; }
GOBJS=""
pids=""
GO="$B/obj"; GFLAGS=""
[ "${RECOMP_TRACE:-0}" = 1 ] && { GO="$B/obj-trace"; GFLAGS="-DRECOMP_TRACE"; mkdir -p "$GO"; }
for f in "$G"/*.c; do
  o="$GO/re1_$(basename "$f" .c).o"; GOBJS="$GOBJS $o"
  if [ ! "$o" -nt "$f" ]; then
    ( $CC $COMMON -I"$G" $OPT $GFLAGS -include recomp_funcs.h -c "$f" -o "$o" || { echo "FAILED $f" >&2; exit 1; } ) &
    pids="$pids $!"
  fi
done
fail=0
for p in $pids; do wait "$p" || fail=1; done
[ $fail = 0 ] || { echo "compile failed" >&2; exit 1; }
$CC -shared -o "$OUT/libre1.so" $GOBJS $RT_OBJS -L"$OUT" -lSDL2 -lGLESv3 -lEGL -llog -landroid -lm -Wl,--no-undefined
ls -la "$OUT"
