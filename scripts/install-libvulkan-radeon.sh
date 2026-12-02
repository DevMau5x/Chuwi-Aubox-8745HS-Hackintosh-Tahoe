#!/bin/bash
# Install a rebuilt libvulkan_radeon.dylib (RADV) over the live one, or restore a backup.
#
#   sudo ./install-libvulkan-radeon.sh install <new.dylib>
#   sudo ./install-libvulkan-radeon.sh restore <backup.dylib>
#
# Unlike PhxBringup this is not boot-critical, but WindowServer links it: a bad build takes the
# compositor down until it is restored. So `install` verifies the incoming file before replacing
# anything -- right architecture, right install name, and a dependency list that is a superset of
# the current one -- and always leaves a timestamped backup.
#
# Takes effect for new processes at once; WindowServer needs a restart:
#   sudo launchctl kickstart -k system/com.apple.WindowServer
set -euo pipefail

BK=/Users/Shared/gpu/backup
DST=/Library/GPUBundles/nvmtl/libvulkan_radeon.dylib
ID=radv-5555494430853611a5f6358ba9589efbabdf75c1

[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }
MODE=${1:-}
case "$MODE" in install|restore) ;; *) echo "usage: $0 install <new.dylib> | restore <backup.dylib>" >&2; exit 1 ;; esac
SRC=${2:-}
[ -n "$SRC" ] && [ -f "$SRC" ] || { echo "no such file: ${SRC:-<missing>}" >&2; exit 1; }
[ -f "$DST" ] || { echo "no live dylib at $DST" >&2; exit 1; }

deps() { otool -L "$1" | tail -n +2 | awk '{print $1}' | sort -u; }

if [ "$MODE" = install ]; then
  file "$SRC" | grep -q 'x86_64' || { echo "REFUSING: $SRC is not x86_64" >&2; exit 1; }
  NEWNAME=$(otool -D "$SRC" | tail -1)
  WANTNAME=$(otool -D "$DST" | tail -1)
  [ "$NEWNAME" = "$WANTNAME" ] || { echo "REFUSING: install_name '$NEWNAME' != live '$WANTNAME'" >&2; exit 1; }
  MISSING=$(comm -23 <(deps "$DST") <(deps "$SRC"))
  if [ -n "$MISSING" ]; then
    echo "REFUSING: the new dylib dropped dependencies the live one has:" >&2
    echo "$MISSING" >&2; exit 1
  fi
  echo "checks ok: x86_64, install_name $NEWNAME, dependencies a superset of the live dylib"
fi

mkdir -p "$BK"
TS=$(date +%Y%m%d-%H%M%S)
cp -p "$DST" "$BK/libvulkan_radeon.$TS.dylib"
[ -s "$BK/libvulkan_radeon.$TS.dylib" ] || { echo "backup failed, aborting" >&2; exit 1; }
echo "backed up live dylib -> $BK/libvulkan_radeon.$TS.dylib"

install -m 755 -o root -g wheel "$SRC" "$DST"
codesign --force --sign - --identifier "$ID" "$DST" >/dev/null 2>&1 || true
codesign --verify --strict "$DST" 2>/dev/null && echo "codesign verified (adhoc, id $ID)" || echo "WARNING: codesign verify failed"
[ "$(md5 -q "$DST")" = "$(md5 -q "$SRC")" ] || echo "note: hash differs from source (expected -- codesign rewrote the signature)"
echo "$MODE ok. New processes use it now; WindowServer after:"
echo "  sudo launchctl kickstart -k system/com.apple.WindowServer"
echo "Rollback: sudo $0 restore $BK/libvulkan_radeon.$TS.dylib"