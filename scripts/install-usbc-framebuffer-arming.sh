#!/bin/bash
# Supply NVRAM phxfb-usbc-test from OpenCore on every boot, so the AuBox Displays menu is
# available after a restart without a manual nvram write.
#
#   sudo ./install-usbc-framebuffer-arming.sh [config.plist]
#   sudo ./install-usbc-framebuffer-arming.sh --remove [config.plist]
#
# With no path it locates the ESP the same way enable-am5-pci-enumeration.sh does.
#
# WHY: PhxAMDFB::start publishes the second framebuffer (head 1, the ARZOPA over USB-C) only
# when NVRAM phxfb-usbc-test is set, and takeBootArming() removes the variable and commits
# NVRAM as it takes it -- one boot per arming. OpenCore's NVRAM/Add block for the Apple boot
# GUID (7C436110-AB2A-4BBB-A880-FE41995C9F82) is written before boot.efi runs, so the variable
# is there again on every boot and the menu comes back after a restart. The value is the same
# byte nvram writes for "=1"; the kext only tests whether the variable exists.
#
# The panic ladder is NOT weakened. Head 1 is created by head 0's start, which still requires
# phxfb-boot, and phxfb-boot is deliberately not in NVRAM/Add -- scripts/phxboot.sh arms it
# only after a good boot. A boot that panics after that point comes back on the firmware
# framebuffer with no head 1, exactly as before. One-boot escape without touching the EFI:
#   sudo nvram -d phxfb-boot   then restart.
#
# Only this one key is touched, and the edit is verified to change nothing else, so unrelated
# live EFI settings (boot-args, injected kexts, SMBIOS) survive. This is still boot-affecting:
# the previous config is backed up and rollback is printed.
set -euo pipefail

[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }

MODE=add
if [ "${1:-}" = --remove ]; then MODE=remove; shift; fi
[ $# -le 1 ] || { echo "usage: $0 [--remove] [config.plist]" >&2; exit 2; }

GUID=7C436110-AB2A-4BBB-A880-FE41995C9F82
KEY=phxfb-usbc-test
KEYPATH="NVRAM.Add.$GUID.$KEY"

CFG=${1:-}
if [ -z "$CFG" ]; then
  BOOTWHOLE=$(diskutil info / | awk -F: '/Part of Whole/{gsub(/[ \t]/,"",$2);print $2}')
  PHYS=$(diskutil info "$BOOTWHOLE" | awk -F: '/Physical Store/{gsub(/[ \t]/,"",$2);print $2}')
  [ -n "$PHYS" ] || { echo "could not find the APFS physical store" >&2; exit 1; }
  WHOLE=${PHYS%s*}
  diskutil mount "${WHOLE}s1" >/dev/null 2>&1 || true
  ESPDIR=$(diskutil info "${WHOLE}s1" | awk -F: '/Mount Point/{sub(/^[ \t]+/,"",$2);print $2}')
  [ -n "$ESPDIR" ] && [ -d "$ESPDIR/EFI/OC" ] || { echo "ESP not mounted with an EFI/OC dir: '$ESPDIR'" >&2; exit 1; }
  CFG="$ESPDIR/EFI/OC/config.plist"
fi
[ -f "$CFG" ] || { echo "no config at $CFG" >&2; exit 1; }
plutil -lint "$CFG" >/dev/null

# The Add block for the Apple boot GUID must already exist: this script adds one key to it,
# it does not build the surrounding structure.
plutil -extract "NVRAM.Add.$GUID" xml1 -o - "$CFG" >/dev/null 2>&1 ||
  { echo "no NVRAM/Add block for $GUID in $CFG - inspect by hand" >&2; exit 1; }

present=0
plutil -extract "$KEYPATH" raw -o - "$CFG" >/dev/null 2>&1 && present=1
if [ "$MODE" = add ] && [ "$present" = 1 ]; then
  echo "already supplied by OpenCore - nothing to do"
  exit 0
fi
if [ "$MODE" = remove ] && [ "$present" = 0 ]; then
  echo "not present in $CFG - nothing to do"
  exit 0
fi

BK="/Users/Shared/gpu/backup/config.$(date +%Y%m%d-%H%M%S).plist"
mkdir -p "$(dirname "$BK")"
cp -p "$CFG" "$BK"
echo "config: $CFG"
echo "backup: $BK"

# Stage beside the target so the replace is one atomic move on the same filesystem.
STAGE="$(dirname "$CFG")/.aubox-usbc-arming.plist"
trap 'rm -f "$STAGE"' EXIT
cp -p "$CFG" "$STAGE"
if [ "$MODE" = add ]; then
  plutil -insert "$KEYPATH" -data MQ== "$STAGE"
else
  plutil -remove "$KEYPATH" "$STAGE"
fi
plutil -lint "$STAGE" >/dev/null

# Nothing but this one key may differ. Compares the parsed plists, so a reformat that changed
# a value anywhere else is caught too.
python3 -I - "$CFG" "$STAGE" "$GUID" "$KEY" "$MODE" <<'PY'
import plistlib, sys
before_path, after_path, guid, key, mode = sys.argv[1:6]
load = lambda p: plistlib.loads(open(p, 'rb').read())
before, after = load(before_path), load(after_path)

def block(d):
    return d['NVRAM']['Add'][guid]

want = dict(block(before))
if mode == 'add':
    want[key] = b'1'
else:
    del want[key]
if block(after) != want:
    sys.exit("the NVRAM/Add block did not change as expected - refusing")
rest_b = {k: v for k, v in before['NVRAM']['Add'].items() if k != guid}
rest_a = {k: v for k, v in after['NVRAM']['Add'].items() if k != guid}
if rest_b != rest_a:
    sys.exit("another NVRAM/Add GUID changed - refusing")
if {k: v for k, v in before.items() if k != 'NVRAM'} != {k: v for k, v in after.items() if k != 'NVRAM'}:
    sys.exit("a section outside NVRAM changed - refusing")
nb = {k: v for k, v in before['NVRAM'].items() if k != 'Add'}
na = {k: v for k, v in after['NVRAM'].items() if k != 'Add'}
if nb != na:
    sys.exit("NVRAM settings outside Add changed - refusing")
print("verified: only NVRAM/Add/%s/%s changed" % (guid, key))
PY

mv -f "$STAGE" "$CFG"
trap - EXIT
plutil -lint "$CFG" >/dev/null
sync

echo
if [ "$MODE" = add ]; then
  echo "OpenCore now supplies $KEY on every boot. Restart with both monitors connected,"
  echo "then open AuBox Displays and pick 144 Hz. The ARZOPA stays dark until a mode is set."
  echo "Check it took effect after the restart:"
  echo "  ioreg -rc PhxAMDFB -d1 | grep PhxFBHead   # expect 0 and 1"
else
  echo "Removed $KEY from OpenCore. After the next restart the menu needs a manual"
  echo "  sudo nvram phxfb-usbc-test=1"
  echo "before each boot again."
fi
echo "Rollback: sudo cp \"$BK\" \"$CFG\""