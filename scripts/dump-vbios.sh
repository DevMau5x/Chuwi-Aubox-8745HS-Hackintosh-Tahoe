#!/bin/bash
# dump-vbios.sh — run on an Ubuntu LIVE USB (Try Ubuntu), as root, on the Chuwi 8745HS.
# Dumps the AMD GPU VBIOS + monitor EDID + GPU info and copies them onto the EFI partition
# (FAT32, readable from macOS) so they're available back in macOS at /Volumes/EFI/hackintosh-dump/.
#   sudo bash dump-vbios.sh
set -u
OUT=/tmp/hackintosh-dump
mkdir -p "$OUT"
echo "== GPU VBIOS / EDID dump =="

if [ "$(id -u)" != 0 ]; then echo "Run with sudo: sudo bash $0"; exit 1; fi

# make sure amdgpu is loaded and debugfs mounted
modprobe amdgpu 2>/dev/null
mount -t debugfs none /sys/kernel/debug 2>/dev/null

# 1) VBIOS from amdgpu debugfs (try every card)
VB=""
for f in /sys/kernel/debug/dri/*/amdgpu_vbios; do
  [ -f "$f" ] || continue
  cp "$f" "$OUT/vbios.bin" 2>/dev/null
  sz=$(stat -c%s "$OUT/vbios.bin" 2>/dev/null || echo 0)
  sig=$(xxd -p -l2 "$OUT/vbios.bin" 2>/dev/null)
  if [ "$sz" -gt 1024 ] && [ "$sig" = "55aa" ]; then VB="$f"; echo "VBIOS OK: $f ($sz bytes, sig 55aa)"; break; fi
done
if [ -z "$VB" ]; then
  echo "!! amdgpu_vbios not found/valid. Trying PCI ROM..."
  for d in /sys/bus/pci/devices/*; do
    v=$(cat "$d/vendor" 2>/dev/null); c=$(cat "$d/device" 2>/dev/null)
    if [ "$v" = "0x1002" ]; then
      echo 1 > "$d/rom" 2>/dev/null
      if [ -f "$d/rom" ]; then cat "$d/rom" > "$OUT/vbios.bin" 2>/dev/null; echo 0 > "$d/rom" 2>/dev/null; fi
      sz=$(stat -c%s "$OUT/vbios.bin" 2>/dev/null || echo 0)
      sig=$(xxd -p -l2 "$OUT/vbios.bin" 2>/dev/null)
      [ "$sz" -gt 1024 ] && [ "$sig" = "55aa" ] && { VB="$d/rom"; echo "VBIOS OK from PCI ROM ($sz bytes)"; break; }
    fi
  done
fi
[ -z "$VB" ] && echo "!! WARNING: no valid VBIOS dumped. Send the log below anyway."

# 2) monitor EDID (every connected connector)
for e in /sys/class/drm/card*-*/edid; do
  [ -f "$e" ] || continue
  conn=$(basename "$(dirname "$e")")
  sz=$(stat -c%s "$e" 2>/dev/null || echo 0)
  [ "$sz" -gt 0 ] && cp "$e" "$OUT/edid-$conn.bin" && echo "EDID: $conn ($sz bytes)"
done

# 3) GPU / driver info useful for the modeset work
lspci -nn | grep -iE "VGA|Display|3D" > "$OUT/gpu-lspci.txt" 2>/dev/null
dmesg | grep -iE "amdgpu|dcn|dmub|vbios|phy|link" | tail -200 > "$OUT/amdgpu-dmesg.txt" 2>/dev/null
for d in /sys/bus/pci/devices/*; do
  [ "$(cat "$d/vendor" 2>/dev/null)" = "0x1002" ] && { lspci -vvv -s "$(basename "$d")" > "$OUT/gpu-pci-detail.txt" 2>/dev/null; break; }
done
cat /sys/kernel/debug/dri/*/name 2>/dev/null > "$OUT/dri-name.txt"
ls -la /sys/class/drm/ > "$OUT/drm-connectors.txt" 2>/dev/null

echo "== contents =="; ls -la "$OUT"

# 4) copy onto the EFI partition (FAT32 with an EFI/ folder) so macOS can read it
DEST=""
# already-mounted ESP?
for m in $(lsblk -rno MOUNTPOINT,FSTYPE 2>/dev/null | awk '$2=="vfat"{print $1}'); do
  [ -d "$m/EFI" ] && { DEST="$m"; break; }
done
# otherwise find and mount the ESP
if [ -z "$DEST" ]; then
  for p in $(lsblk -rno PATH,FSTYPE,PARTTYPE 2>/dev/null | awk '$2=="vfat"{print $1}'); do
    T=$(mktemp -d); mount "$p" "$T" 2>/dev/null || { rmdir "$T"; continue; }
    if [ -d "$T/EFI" ]; then DEST="$T"; echo "Mounted ESP $p at $T"; break; fi
    umount "$T" 2>/dev/null; rmdir "$T"
  done
fi
if [ -n "$DEST" ]; then
  mkdir -p "$DEST/hackintosh-dump"
  cp "$OUT"/* "$DEST/hackintosh-dump/" 2>/dev/null
  sync
  echo "== COPIED to EFI partition: $DEST/hackintosh-dump/ =="
  echo "   In macOS this will be /Volumes/EFI/hackintosh-dump/"
  ls -la "$DEST/hackintosh-dump/"
else
  echo "!! Could not find the EFI partition. Copy $OUT to your USB manually:"
  echo "   e.g. cp -r $OUT /media/ubuntu/<your-usb>/"
fi
echo "== DONE. Reboot into macOS; the files are in /Volumes/EFI/hackintosh-dump/ =="