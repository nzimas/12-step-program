#!/usr/bin/env bash
# Flash 12-Step Program over USB through the open bootloader (DFU). No Pico needed.
#
#   ./flash-pocket-drums.sh            # Bluetooth + USB audio + MIDI image (default)
#   ./flash-pocket-drums.sh usb        # USB-only image
#   ./flash-pocket-drums.sh path/to.bin
#
# Uses the SDK's host/dfu_flash.sh, taught to find the running app by its
# "12-Step Program" USB name. Needs dfu-util (brew install dfu-util).
set -euo pipefail

project=$(cd "$(dirname "$0")" && pwd)
repo="${SMCPAD_REPO:-$HOME/code/smc-pad-pocket-feedback/open-smc-pad-pocket}"
case "${1:-bluetooth}" in
    bluetooth) image="$project/pocket-drums/build/bluetooth/pocket-drums.bin" ;;
    usb) image="$project/pocket-drums/build/pocket-drums.bin" ;;
    *) image="$1" ;;
esac
[ -f "$image" ] || { echo "No image at $image" >&2; exit 2; }
[ -f "$repo/host/dfu_flash.sh" ] || { echo "SMC Pad SDK not found at $repo (set SMCPAD_REPO)" >&2; exit 2; }

script=$(mktemp "${TMPDIR:-/tmp}/dfu_flash.XXXXXX")
trap 'rm -f "$script"' EXIT
# builds from before the rename called themselves Pocket Drums on USB
sed -e 's/^APP_NAME="[^"]*"/APP_NAME="12-Step Program"/' \
    -e 's/^APP_NAME_LEGACY="[^"]*"/APP_NAME_LEGACY="Pocket Drums"/' "$repo/host/dfu_flash.sh" > "$script"
grep -q '^APP_NAME="12-Step Program"' "$script" || { echo "Could not adapt dfu_flash.sh" >&2; exit 2; }
shasum -a 256 "$image"
bash "$script" "$image"
