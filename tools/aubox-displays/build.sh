#!/bin/bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "Usage: $0 /path/to/validated/aubox-runtime" >&2
    exit 2
fi
runtime=$(cd "$1" && pwd -P)
for tool in fb1cfg dmubboot menu-switch.sh desktop-usbc.sh; do
    [[ -x "$runtime/$tool" ]] || { echo "Missing executable: $runtime/$tool" >&2; exit 1; }
done
here=$(cd "$(dirname "$0")" && pwd -P)
app="${AUBOX_APP_OUTPUT:-$HOME/Applications/AuBox Displays.app}"
mkdir -p "$app/Contents/MacOS"
cp "$here/Info.plist" "$app/Contents/Info.plist"
/usr/bin/plutil -insert AuBoxRuntimePath -string "$runtime" "$app/Contents/Info.plist"
swiftc "$here/AuBoxDisplays.swift" -framework AppKit -o "$app/Contents/MacOS/AuBoxDisplays"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
printf '%s\n' "$app"
