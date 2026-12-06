#!/bin/bash
set -euo pipefail

src=$(cd "$(dirname "$0")" && pwd)
output=${1:?Usage: build.sh OUTPUT_DIRECTORY}
mkdir -p "$output"
output=$(cd "$output" && pwd)
if [[ -e "$output/PhoenixXHCIDiag.kext" ]]; then
    printf 'Bundle already exists in %s\n' "$output" >&2
    exit 1
fi
sdk=$(xcrun --show-sdk-path)
sdk_version=$(xcrun --show-sdk-version)
headers="$sdk/System/Library/Frameworks/Kernel.framework/Headers"
build=$(mktemp -d "$output/.phoenix-xhci-diag.XXXXXXXX")
trap 'rm -rf -- "$build"' EXIT
bundle="$build/PhoenixXHCIDiag.kext"
mkdir -p "$bundle/Contents/MacOS"

common=(-arch x86_64 -mmacosx-version-min=26.0 -mkernel -nostdlib -fno-builtin
        -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -isystem "$headers" -Os -Wall -Wextra -Werror
        -Wno-deprecated-declarations)
xcrun clang "${common[@]}" -c "$src/kmod_info.c" -o "$build/kmod_info.o"
xcrun clang++ "${common[@]}" -std=c++17 -fapple-kext -fno-rtti -fno-exceptions \
    -c "$src/PhoenixXHCIDiag.cpp" -o "$build/PhoenixXHCIDiag.o"
xcrun clang++ -arch x86_64 -mmacosx-version-min="$sdk_version" -nostdlib -Wl,-kext -Wl,-no_data_const \
    -L "$sdk/usr/lib" -lkmodc++ -lkmod "$build/kmod_info.o" "$build/PhoenixXHCIDiag.o" \
    -o "$bundle/Contents/MacOS/PhoenixXHCIDiag"

cp "$src/Info.plist" "$bundle/Contents/Info.plist"
plutil -lint "$bundle/Contents/Info.plist"
codesign -s - "$bundle"
codesign --verify --strict "$bundle"
mv "$bundle" "$output/"
printf '%s\n' "$output/PhoenixXHCIDiag.kext"
