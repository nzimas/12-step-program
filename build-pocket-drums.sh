#!/usr/bin/env bash
# Link 12-Step Program against the built BR25 USB audio core.
set -euo pipefail

project=$(cd "$(dirname "$0")" && pwd)
# The SMC Pad platform, core and JieLi toolchain stay in the original checkout.
repo="${SMCPAD_REPO:-$HOME/code/smc-pad-pocket-feedback/open-smc-pad-pocket}"
if [ ! -d "$repo" ]; then echo "SMC Pad SDK not found at $repo (set SMCPAD_REPO)" >&2; exit 2; fi
toolchain=$(cd "$repo"/tools/jl-toolchain/jieli-linux-toolchains-* && pwd -P)
bluetooth="${SMCPAD_DRUM_BT:-0}"
output="$project/pocket-drums/build"
# Flavours: tank (the Strike engine and its spring tank, the default), zx
# (Zx.c, an AY-3-8912 and beeper engine) and sid (Sid.c, a MOS 6581/8580
# engine). Only one fits on the Pocket at a time.
engine="${POCKET_DRUM_ENGINE:-strike}"
zx=0
sid=0
image_name=12-step-program
case "$engine" in
    strike|tank) engine=strike; source_file=Strike.c; legacy=0 ;;
    zx) source_file=Zx.c; legacy=0; zx=1; output="$output/zx"; image_name=12-step-program-zx ;;
    sid) source_file=Sid.c; legacy=0; sid=1; output="$output/sid"; image_name=12-step-program-sid ;;
    crushed) source_file=Strike.c; legacy=0; output="$output/crushed" ;;
    fm) source_file=Drums.c; legacy=1; output="$output/legacy" ;;
    *) echo "Unknown drum engine: $engine" >&2; exit 2 ;;
esac
if [ "$bluetooth" = 1 ]; then output="$output/bluetooth"; fi
mkdir -p "$output"
# Every build gets the next build number of its flavour: tank's is kept in
# pocket-drums/build-number, ZX's in pocket-drums/build-number-zx, SID's in
# pocket-drums/build-number-sid. The firmware reports it on its console
# ("ver"), and the image is also kept as 12-step-program-build-N.bin,
# 12-step-program-zx-build-N.bin or 12-step-program-sid-build-N.bin.
build_file="$project/pocket-drums/build-number"
if [ "$zx" = 1 ]; then build_file="$build_file-zx"; fi
if [ "$sid" = 1 ]; then build_file="$build_file-sid"; fi
build_number=$(( $(cat "$build_file" 2>/dev/null || echo 0) + 1 ))
cd "$repo"
arduino/make_system.sh

docker run --rm -i --platform linux/amd64 \
    -e SMCPAD_DRUM_BT="$bluetooth" -e POCKET_BUILD="$build_number" \
    -e POCKET_DRUM_ENGINE="$engine" \
    -e POCKET_DRUM_SOURCE="$source_file" -e POCKET_DRUM_LEGACY="$legacy" -e POCKET_ZX="$zx" -e POCKET_SID="$sid" \
    -v "$repo:/source:ro" -v "$toolchain:/opt/jieli:ro" -v "$project/pocket-drums:/drums:ro" -v "$output:/output" jl-build bash -s <<'BUILD'
set -eu
cd /source
platform=arduino/smcpad
core="$platform/cores/smcpad"
sketch=/drums
tool=/opt/jieli/pi32v2/bin
sysroot=/opt/jieli/pi32v2
work=$(mktemp -d)
includes=(-I"$core" -I"$platform/variants/smcpad" -I"$platform/system/include" -I"$sketch")
for lib in "$platform"/libraries/*/src; do includes+=(-I"$lib"); done
flags=(-target pi32v2 -mcpu=r3 -integrated-as -Oz -fno-common -ffunction-sections -fdata-sections
       -mllvm -enable-ipra=false -isystem "$sysroot/include" -DARDUINO=10819
       -DARDUINO_SMCPAD -DARDUINO_ARCH_BR25 -DSMCPAD -DSMCPAD_DRUM_BT="$SMCPAD_DRUM_BT"
       -DPOCKET_DRUM_LEGACY="$POCKET_DRUM_LEGACY" -DPOCKET_ZX="$POCKET_ZX" -DPOCKET_SID="$POCKET_SID" "${includes[@]}")
cxx=(-std=gnu++14 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit)
for file in "$core"/*.cpp "$core/api"/*.cpp "$platform"/libraries/*/src/*.cpp; do
    "$tool/clang++" "${flags[@]}" "${cxx[@]}" -c "$file" -o "$work/$(basename "$file").o"
done
for file in "$core"/*.c; do
    "$tool/clang" "${flags[@]}" -std=gnu11 -c "$file" -o "$work/$(basename "$file").o"
done
drums_flags=()
if [ "$POCKET_DRUM_ENGINE" = crushed ]; then
    drums_flags=(-DPOCKET_SHORT_DELAYS=1 -DPOCKET_WAVEFOLD=3 -DPOCKET_DIGITAL_DRIVE=2 -DPOCKET_RECIPE_BANK=1)
fi
"$tool/clang++" "${flags[@]}" "${cxx[@]}" -x c++ -include Arduino.h \
    -DPOCKET_BUILD="$POCKET_BUILD" -c "$sketch/PocketDrums.ino" -o "$work/sketch.o"
"$tool/clang" "${flags[@]}" "${drums_flags[@]}" -O3 -Wno-unused-function -std=gnu11 -c "$sketch/$POCKET_DRUM_SOURCE" -o "$work/drums.o"
"$tool/ld" -o /output/pocket-drums.elf "$work"/*.o "$platform/system/smcpad_core.o" \
    --start-group "$platform/system/libsmcpad_native.a" "$sysroot/lib/r3/"{libc,libm,libcompiler-rt}.a \
    --end-group "-T$platform/system/sdk.ld" --gc-sections --sort-common --dont-complain-call-overflow
BUILD

"$repo/arduino/smcpad/tools/host/smcpad_pack" "$output/pocket-drums.elf" \
    "$output/pocket-drums.bin" --template "$repo/arduino/smcpad/system/app_template.bin"
# The application area starts at flash 0x9000; the flavours keep their data
# from 0x59000 up (pocket-drums/PocketDrums.ino, namespace store), which DFU
# leaves alone only while the image ends below it.
image_size=$(wc -c < "$output/pocket-drums.bin" | tr -d ' ')
if [ "$image_size" -gt $(( 0x59000 - 0x9000 )) ]; then
    echo "The image is $image_size bytes: it would reach the data areas at 0x59000" >&2
    exit 1
fi
echo "$build_number" > "$build_file"
cp "$output/pocket-drums.bin" "$output/$image_name-build-$build_number.bin"
echo "build $build_number"
shasum -a 256 "$output/pocket-drums.bin"
