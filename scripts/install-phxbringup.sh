#!/bin/bash
# Install a rebuilt PhxBringup.kext into the EFI, or restore a backup.
#
#   sudo ./install-phxbringup.sh install <new.kext> <reference.kext>
#   sudo ./install-phxbringup.sh restore <backup.kext>
#
# PhxBringup is OpenCore-injected: a bad build can stop the machine booting. So `install`
# REFUSES unless the kext currently on the ESP is byte-identical to <reference.kext> --
# that is what proves the source tree we built from matches what is deployed.
#
# Recovery if a boot fails: OpenCore picker -> Reset NVRAM, or boot a backup EFI USB.
set -euo pipefail

BK=/Users/Shared/gpu/backup
[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }

MODE=${1:-}; SRC=${2:-}; REF=${3:-}
case "$MODE" in install|restore) ;; *) echo "usage: $0 install <new.kext> <reference.kext> | restore <backup.kext>" >&2; exit 1 ;; esac
[ -n "$SRC" ] && [ -d "$SRC" ] || { echo "not a kext bundle: $SRC" >&2; exit 1; }
if [ "$MODE" = install ]; then
  [ -n "$REF" ] && [ -d "$REF" ] || { echo "install needs a reference kext to verify against" >&2; exit 1; }
fi

# Find the ESP from the boot volume's APFS physical store: disk numbers change between boots.
BOOTWHOLE=$(diskutil info / | awk -F: '/Part of Whole/{gsub(/[ \t]/,"",$2);print $2}')
PHYS=$(diskutil info "$BOOTWHOLE" | awk -F: '/Physical Store/{gsub(/[ \t]/,"",$2);print $2}')
[ -n "$PHYS" ] || { echo "could not find the APFS physical store" >&2; exit 1; }
WHOLE=${PHYS%s*}
ESP=${WHOLE}s1
echo "boot $BOOTWHOLE -> physical $PHYS -> ESP $ESP"
diskutil mount "$ESP" >/dev/null 2>&1 || true
ESPDIR=$(diskutil info "$ESP" | awk -F: '/Mount Point/{sub(/^[ \t]+/,"",$2);print $2}')
[ -n "$ESPDIR" ] && [ -d "$ESPDIR/EFI/OC/Kexts" ] || { echo "ESP not mounted with an OC/Kexts dir: '$ESPDIR'" >&2; exit 1; }

DST="$ESPDIR/EFI/OC/Kexts/PhxBringup.kext"
[ -d "$DST" ] || { echo "no PhxBringup.kext on the ESP" >&2; exit 1; }
BIN=Contents/MacOS/PhxBringup

if [ "$MODE" = install ]; then
  HAVE=$(md5 -q "$DST/$BIN"); WANT=$(md5 -q "$REF/$BIN")
  if [ "$HAVE" != "$WANT" ]; then
    echo "REFUSING: the installed kext does not match the reference." >&2
    echo "  installed: $HAVE" >&2
    echo "  reference: $WANT" >&2
    echo "The source tree we built from is not what is deployed. Investigate before replacing." >&2
    exit 1
  fi
  echo "installed kext matches reference ($HAVE) - safe to replace"
fi

mkdir -p "$BK"
TS=$(date +%Y%m%d-%H%M%S)
ditto "$DST" "$BK/PhxBringup.$TS.kext"
[ -f "$BK/PhxBringup.$TS.kext/$BIN" ] || { echo "backup failed, aborting" >&2; exit 1; }
echo "backed up installed kext -> $BK/PhxBringup.$TS.kext"

rm -rf "$DST"
ditto "$SRC" "$DST"
[ "$(md5 -q "$DST/$BIN")" = "$(md5 -q "$SRC/$BIN")" ] || { echo "copy verification FAILED" >&2; exit 1; }
sync
echo "$MODE ok: PhxBringup.kext replaced and verified ($(stat -f%z "$DST/$BIN") bytes)"
echo "reboot to use it. Rollback: sudo $0 restore $BK/PhxBringup.$TS.kext"
echo "if it will not boot: OpenCore picker -> Reset NVRAM, or a backup EFI USB."
exit 0