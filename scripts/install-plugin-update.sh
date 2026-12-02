#!/bin/bash
# Install a rebuilt NVMTLDriver into PhxGPU, or restore a backup.
#
#   sudo ./install-plugin-update.sh install <path-to-NVMTLDriver.new>
#   sudo ./install-plugin-update.sh restore <path-to-backup>
#
# Backups go to /Users/Shared/gpu/backup. nvrm610.conf is never touched.
# Already-running processes (including WindowServer) keep the plugin they loaded;
# new processes pick up the replacement immediately, WindowServer after a reboot.
set -euo pipefail

H=/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/PhxGPU/NVMTLDriver.bundle
B=$H/Contents/MacOS
BK=/Users/Shared/gpu/backup

[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
[ -d "$B" ] || { echo "no plugin bundle at $B" >&2; exit 1; }

MODE=${1:-}
SRC=${2:-}
[ -n "$MODE" ] && [ -n "$SRC" ] || { echo "usage: $0 install|restore <file>" >&2; exit 1; }
[ -f "$SRC" ] || { echo "not a file: $SRC" >&2; exit 1; }

case "$MODE" in
  install|restore) ;;
  *) echo "unknown mode: $MODE (install|restore)" >&2; exit 1 ;;
esac

file "$SRC" | grep -q 'Mach-O 64-bit bundle x86_64' || {
  echo "not an x86_64 Mach-O bundle: $SRC" >&2; file "$SRC" >&2; exit 1; }

mkdir -p "$BK"
TS=$(date +%Y%m%d-%H%M%S)
if [ "$MODE" = install ]; then
  cp "$B/NVMTLDriver" "$BK/NVMTLDriver.$TS"
  echo "backed up current plugin -> $BK/NVMTLDriver.$TS"
fi

cp "$SRC" "$B/.n"
chown root:wheel "$B/.n"
chmod 755 "$B/.n"
mv "$B/.n" "$B/NVMTLDriver"
codesign --force --sign - "$H" >/dev/null 2>&1
codesign --verify --strict "$H"

echo "$MODE ok: $(ls -l "$B/NVMTLDriver" | awk '{print $5" bytes"}'), signature verified"
echo "new processes load it now; WindowServer after a reboot."
[ "$MODE" = install ] && echo "rollback: sudo $0 restore $BK/NVMTLDriver.$TS"
exit 0