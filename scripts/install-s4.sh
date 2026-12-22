#!/bin/bash
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
cd "$(dirname "$0")/.."
display='/Library/Application Support/AuBox Displays/usb-c-primary.sh'
wifi=/usr/local/libexec/aubox-wifi
job=/Library/LaunchDaemons/local.aubox.wifi.plist
[[ -f "$display" && -x /usr/local/libexec/phxwaked ]] || { echo "Install the AuBox display and GPU wake runtime first."; exit 1; }
bash -n tools/aubox-displays/usb-c-primary.sh
bash -n scripts/aubox-wifi.sh
plutil -lint LaunchDaemons/local.aubox.wifi.plist
[[ ${1:-} != --check ]] || exit 0
[[ $EUID == 0 ]] || exit 1
backup=$(mktemp -d /var/root/aubox-s4.XXXXXX)
echo "Previous files saved in $backup"
for f in "$display" "$wifi" "$job"; do
    if [[ -f $f ]]; then cp -p "$f" "$backup/"; fi
done
# Preserve the tested local variant with its optional transport command.
if ! grep -q 'Verified incoming rate' "$display" || ! grep -q -- '--wake-hbr' "$display"; then
    install -o root -g wheel -m 755 tools/aubox-displays/usb-c-primary.sh "$display"
fi
install -o root -g wheel -m 755 scripts/aubox-wifi.sh "$wifi"
install -o root -g wheel -m 644 LaunchDaemons/local.aubox.wifi.plist "$job"
echo "Restart normally to load the updated services."
