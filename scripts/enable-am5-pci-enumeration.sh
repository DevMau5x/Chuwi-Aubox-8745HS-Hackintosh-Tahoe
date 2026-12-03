#!/bin/bash
# Enable the CaseySJ "IOPCIIsHotplugPort | Fix PCI bus enumeration on AM5" kernel patch in an
# OpenCore config.plist.
#
#   sudo ./enable-am5-pci-enumeration.sh [config.plist]
#
# With no argument it locates the ESP the same way install-phxbringup.sh does.
#
# WHY: with this patch off, IOPCIFamily treats some AMD GPP ports as hotplug and does not scan behind
# them at boot. A card that trains its PCIe link slightly late is then never enumerated. On this board
# the Realtek RTL8852BE trains in time and appears, while an Intel AC 3168 in the SAME slot does not
# appear at all - even though that card works in another machine. The patch replaces a conditional
# branch (0x75 JNE) with an unconditional one (0x75 -> 0xEB JMP) so the port is always enumerated.
# Its companion "probeBusGated | Disable 10 bit tags" patches were already enabled here.
#
# This changes PCI enumeration for every device, so it is boot-affecting: the previous config is
# backed up, and rollback is printed. If the machine will not boot: OpenCore picker -> Reset NVRAM,
# or boot a backup EFI USB.
set -euo pipefail

[ "$(id -u)" = 0 ] || { echo "run with sudo" >&2; exit 1; }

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

BK="/Users/Shared/gpu/backup/config.$(date +%Y%m%d-%H%M%S).plist"
mkdir -p "$(dirname "$BK")"
cp "$CFG" "$BK"
echo "config: $CFG"
echo "backup: $BK"

python3 -I - "$CFG" <<'PY'
import plistlib, sys, re
path = sys.argv[1]
raw = open(path, 'r', encoding='utf-8').read()

d = plistlib.loads(raw.encode('utf-8'))
hits = [p for p in d['Kernel']['Patch'] if 'IOPCIIsHotplugPort' in p.get('Comment', '')]
if len(hits) != 1:
    sys.exit(f"expected exactly one IOPCIIsHotplugPort patch, found {len(hits)} - inspect by hand")
p = hits[0]
if p.get('Identifier') != 'com.apple.iokit.IOPCIFamily':
    sys.exit(f"unexpected Identifier {p.get('Identifier')!r} - refusing")
if p.get('Enabled'):
    print("already enabled - nothing to do")
    sys.exit(0)

# Text-level edit so the rest of the file keeps its formatting; anchored on the unique comment.
comment = p['Comment']
pat = re.compile(
    r'(<string>' + re.escape(comment) + r'</string>\s*'
    r'<key>Count</key>\s*<integer>\d+</integer>\s*'
    r'<key>Enabled</key>\s*)<false/>')
new, n = pat.subn(r'\1<true/>', raw)
if n != 1:
    sys.exit(f"anchor matched {n} times, expected 1 - refusing to guess")

# Validate before writing.
d2 = plistlib.loads(new.encode('utf-8'))
q = [x for x in d2['Kernel']['Patch'] if 'IOPCIIsHotplugPort' in x.get('Comment', '')][0]
assert q['Enabled'] is True, "patch not enabled after edit"
assert len(d2['Kernel']['Patch']) == len(d['Kernel']['Patch']), "patch count changed"
open(path, 'w', encoding='utf-8').write(new)
print(f"enabled: {comment}")
print(f"kernel range {q['MinKernel']} .. {q['MaxKernel']}, identifier {q['Identifier']}")
PY

sync
echo
echo "Reboot with the Intel card fitted, then check it enumerated:"
echo "  ioreg -r -c IOPCIDevice -l | grep -oE '\"IOName\" = \"pci8086,[0-9a-f]+\"'"
echo "Rollback: sudo cp \"$BK\" \"$CFG\""
echo "If it will not boot: OpenCore picker -> Reset NVRAM, or a backup EFI USB."
