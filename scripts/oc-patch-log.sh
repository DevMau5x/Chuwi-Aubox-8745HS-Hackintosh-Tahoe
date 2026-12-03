#!/bin/bash
# Read-only: report whether OpenCore actually APPLIED each kernel patch on the last boot.
#
#   sudo ./oc-patch-log.sh
#
# A patch can be Enabled=true in config.plist and still do nothing if its Find bytes are not present
# in the running kernel/extension. That matters here: config.plist carries two `probeBusGated`
# variants (12.0-15.x and 26.0+) because the bytes changed in Tahoe, but only ONE
# `IOPCIIsHotplugPort` variant covering 22.0.0-25.99.99 - so on Tahoe it may silently fail to match.
#
# Requires Misc/Debug/Target to include file logging (0x40); this config uses 67, which does.
set -euo pipefail

[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }

BOOTWHOLE=$(diskutil info / | awk -F: '/Part of Whole/{gsub(/[ \t]/,"",$2);print $2}')
PHYS=$(diskutil info "$BOOTWHOLE" | awk -F: '/Physical Store/{gsub(/[ \t]/,"",$2);print $2}')
[ -n "$PHYS" ] || { echo "could not find the APFS physical store" >&2; exit 1; }
WHOLE=${PHYS%s*}
diskutil mount "${WHOLE}s1" >/dev/null 2>&1 || true
ESPDIR=$(diskutil info "${WHOLE}s1" | awk -F: '/Mount Point/{sub(/^[ \t]+/,"",$2);print $2}')
[ -n "$ESPDIR" ] && [ -d "$ESPDIR/EFI" ] || { echo "ESP not mounted: '$ESPDIR'" >&2; exit 1; }

LOG=$(ls -t "$ESPDIR"/opencore-*.txt 2>/dev/null | head -1 || true)
if [ -z "$LOG" ]; then
  echo "no opencore-*.txt on the ESP at $ESPDIR" >&2
  echo "Is Misc/Debug/Target set for file logging (needs 0x40)?" >&2
  exit 2
fi
echo "newest OpenCore log: $LOG"
echo "mtime: $(stat -f%Sm "$LOG")"
echo
echo "=== kernel patch results (OCAK) ==="
grep -aiE "OCAK|IOPCIIsHotplugPort|probeBusGated" "$LOG" | tail -40 || echo "(no OCAK lines - patch logging may be off)"
echo
echo "=== any patch failures ==="
grep -aiE "failed|not found|no match|unable" "$LOG" | grep -aiE "patch|OCAK|find" | tail -20 || echo "(none)"
