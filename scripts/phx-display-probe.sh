#!/bin/bash
# Read the active mode and, on request, sample the DCN 3.1.4 display registers.
set -euo pipefail

if [[ $# -gt 1 || ( $# -eq 1 && $1 != --hardware ) ]]; then
    echo "Usage: $0 [--hardware]" >&2
    exit 2
fi

echo "macOS display modes"
/usr/sbin/system_profiler SPDisplaysDataType
echo "PhxAMDFB timing and published modes"
/usr/sbin/ioreg -rc PhxAMDFB -d1 -w0 |
    /usr/bin/awk '
        /class PhxAMDFB|PhxFB(Width|Height|RefreshMilliHz|HTotal|VTotal)/ {print}
        /"IOFBModes"/ {
            modes = $0
            while (match(modes, /"ID"=[0-9]+/)) {
                print "      Hardware mode ID " substr(modes, RSTART + 5, RLENGTH - 5)
                modes = substr(modes, RSTART + RLENGTH)
            }
        }'

[[ ${1:-} == --hardware ]] || exit 0

# ReadRegs is root-only. Use the existing root-owned installation.
phxctl=/Users/Shared/gpu/phxctl/phxctl
if [[ ! -x "$phxctl" ]]; then
    echo "Missing installed PhxBringup diagnostic at $phxctl" >&2
    exit 1
fi
echo "GPU hot-plug sense (1 = asserted)"
status=$(/usr/bin/sudo "$phxctl" regs 0x53d4 0x53dc 0x53e4 0x53ec 0x53f4)
printf '%s\n' "$status" |
    while read -r address value; do
        printf 'HPD%d (%s) raw=%d stable=%d\n' "$(( (${address%:} - 0x53d4) / 8 ))" \
            "${address%:}" "$(( (value >> 1) & 1 ))" "$(( (value >> 4) & 1 ))"
    done

echo "OTG0 hardware frame counter (three-second sample)"
read_frame() {
    local sample
    sample=$(/usr/bin/sudo -n "$phxctl" regs 0x500c) || return
    printf '%d\n' "$(( ${sample##* } & 0xffffff ))"
}
first=$(read_frame)
/bin/sleep 3
second=$(read_frame)
delta=$(( (second - first) & 0xffffff ))
printf '%d frames in roughly three seconds (about %d Hz)\n' "$delta" "$(( (delta + 1) / 3 ))"
