#!/bin/bash
# Read-only: report which PhxBringup build is on the ESP, and whether any local backup or build
# directory is byte-identical to it. install-phxbringup.sh refuses to replace the ESP kext unless
# it is given a <reference.kext> whose binary matches exactly, so run this first to find that
# reference instead of guessing.
#
#   sudo ./esp-kext-md5.sh
#
# Mounts the ESP (already done on every boot by OpenCore) and changes nothing.
set -euo pipefail

BIN=Contents/MacOS/PhxBringup
[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }

BOOTWHOLE=$(diskutil info / | awk -F: '/Part of Whole/{gsub(/[ \t]/,"",$2);print $2}')
PHYS=$(diskutil info "$BOOTWHOLE" | awk -F: '/Physical Store/{gsub(/[ \t]/,"",$2);print $2}')
[ -n "$PHYS" ] || { echo "could not find the APFS physical store" >&2; exit 1; }
WHOLE=${PHYS%s*}
ESP=${WHOLE}s1
diskutil mount "$ESP" >/dev/null 2>&1 || true
ESPDIR=$(diskutil info "$ESP" | awk -F: '/Mount Point/{sub(/^[ \t]+/,"",$2);print $2}')
[ -n "$ESPDIR" ] && [ -d "$ESPDIR/EFI/OC/Kexts" ] || { echo "ESP not mounted with an OC/Kexts dir: '$ESPDIR'" >&2; exit 1; }

DST="$ESPDIR/EFI/OC/Kexts/PhxBringup.kext/$BIN"
[ -f "$DST" ] || { echo "no PhxBringup binary on the ESP at $DST" >&2; exit 1; }
HAVE=$(md5 -q "$DST")
echo "ESP $ESP -> $ESPDIR"
echo "installed PhxBringup: $HAVE  ($(stat -f%z "$DST") bytes, modified $(stat -f%Sm "$DST"))"
echo
echo "candidates that match it (any of these is a valid <reference.kext>):"
found=0
for c in /Users/Shared/gpu/backup/PhxBringup.*.kext \
         /Users/k/hackintosh-work/radv-work/kext-staged/PhxBringup.*.kext \
         /Users/k/hackintosh-work/radv-work/phxbringup-diag/build/PhxBringup.kext \
         /Users/k/hackintosh-work/radv-work/phxbringup-ref/build/PhxBringup.kext; do
  [ -f "$c/$BIN" ] || continue
  m=$(md5 -q "$c/$BIN")
  if [ "$m" = "$HAVE" ]; then echo "  MATCH  $c"; found=1; else echo "  differ $m  $c"; fi
done
echo
if [ "$found" = 1 ]; then
  echo "Pass a MATCH path as the third argument to install-phxbringup.sh."
else
  echo "NOTHING MATCHES. The deployed kext was built from a source state that no longer exists on"
  echo "disk (build.sh does rm -rf build). Do NOT force the install: rebuild the reference by"
  echo "reverting the source to the deployed configuration, or restore a known backup first."
  exit 2
fi
