#!/bin/sh
# Copy the game files into the app's folder on the device without a setup screen: from a GOG
# folder already pushed to the device (default /sdcard/Download/RE1), copied as the app
# (run-as, which the debug build allows), so the game can write its saves and settings.
#   tools/push_game.sh [device folder]
# The app must be installed and started once (so its folder exists).
set -eu
export MSYS_NO_PATHCONV=1
DEV_TOOLS=${DEV_TOOLS:-$(cd ~ && (pwd -W 2>/dev/null || pwd))/dev-tools}
ANDROID_HOME=${ANDROID_HOME:-$DEV_TOOLS/android-sdk}
ADB=${ADB:-$ANDROID_HOME/platform-tools/adb.exe}
PKG=com.re1thor.game
SRC=${1:-/sdcard/Download/RE1}
D=/sdcard/Android/data/$PKG/files
$ADB shell "run-as $PKG sh -c 'mkdir -p $D && cd $SRC && cp -r ResidentEvil.exe USA $D/ && mkdir -p $D/SAVE && ls $D && du -sh $D'"
