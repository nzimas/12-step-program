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
engine="${POCKET_DRUM_ENGINE:-strike}"
case "$engine" in
    strike) source_file=Strike.c; legacy=0 ;;
    crushed) source_file=Strike.c; legacy=0; output="$output/crushed" ;;
    fm) source_file=Drums.c; legacy=1; output="$output/legacy" ;;
    *) echo "Unknown drum engine: $engine" >&2; exit 2 ;;
esac
if [ "$bluetooth" = 1 ]; then output="$output/bluetooth"; fi
mkdir -p "$output"
cd "$repo"
arduino/make_system.sh

docker run --rm -i --platform linux/amd64 \
    -e SMCPAD_DRUM_BT="$bluetooth" \
    -e POCKET_DRUM_ENGINE="$engine" \
    -e POCKET_DRUM_SOURCE="$source_file" -e POCKET_DRUM_LEGACY="$legacy" \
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
       -DPOCKET_DRUM_LEGACY="$POCKET_DRUM_LEGACY" "${includes[@]}")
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
    -c "$sketch/PocketDrums.ino" -o "$work/sketch.o"
"$tool/clang" "${flags[@]}" "${drums_flags[@]}" -O3 -Wno-unused-function -std=gnu11 -c "$sketch/$POCKET_DRUM_SOURCE" -o "$work/drums.o"
"$tool/ld" -o /output/pocket-drums.elf "$work"/*.o "$platform/system/smcpad_core.o" \
    --start-group "$platform/system/libsmcpad_native.a" "$sysroot/lib/r3/"{libc,libm,libcompiler-rt}.a \
    --end-group "-T$platform/system/sdk.ld" --gc-sections --sort-common --dont-complain-call-overflow
BUILD

"$repo/arduino/smcpad/tools/host/smcpad_pack" "$output/pocket-drums.elf" \
    "$output/pocket-drums.bin" --template "$repo/arduino/smcpad/system/app_template.bin"
shasum -a 256 "$output/pocket-drums.bin"
