#!/bin/bash
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
[[ $EUID -eq 0 && $# -eq 2 ]] || { echo "Usage: sudo $0 VALIDATED_RUNTIME TIMING_PLAN_DIRECTORY" >&2; exit 2; }
source_dir=$(cd "$(dirname "$0")" && pwd -P)
runtime=$(cd "$1" && pwd -P)
plans=$(cd "$2" && pwd -P)
target='/Library/Application Support/AuBox Displays'
label=local.aubox.usbc-video
plist="/Library/LaunchDaemons/$label.plist"
[[ ! -e $target && ! -e $plist ]] || { echo "Automatic activation is already installed."; exit 1; }
stage=$(mktemp -d '/Library/Application Support/.aubox-runtime.XXXXXX')
job=$(mktemp '/Library/LaunchDaemons/.aubox-job.XXXXXX')
trap 'rm -rf "$stage"; rm -f "$job"' EXIT
install -d -m 755 "$stage/plans"
for file in auto-activate.sh desktop-usbc.sh menu-switch.sh usb-c-primary.sh; do
    /usr/bin/install -o root -g wheel -m 755 "$source_dir/$file" "$stage/$file"
done
/usr/bin/install -o root -g wheel -m 644 "$source_dir/display-topology.py" "$stage/display-topology.py"
for file in aux-probe dmubboot fb1cfg; do
    /usr/bin/install -o root -g wheel -m 755 "$runtime/$file" "$stage/$file"
done
for file in arzopa-edid.log make-pattern-plans.py; do
    /usr/bin/install -o root -g wheel -m 644 "$runtime/$file" "$stage/$file"
done
/usr/bin/install -o root -g wheel -m 600 /Users/Shared/gpu/vbios.bin "$stage/vbios.bin"
/usr/bin/install -o root -g wheel -m 644 "$plans/hdmimode.py" "$plans"/plan_*.txt "$stage/plans/"
chmod 755 "$stage"
cat > "$job" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>local.aubox.usbc-video</string>
<key>ProgramArguments</key><array><string>/Library/Application Support/AuBox Displays/auto-activate.sh</string></array>
<key>RunAtLoad</key><true/>
<key>KeepAlive</key><true/>
<key>StandardOutPath</key><string>/var/log/aubox-usbc-video.log</string>
<key>StandardErrorPath</key><string>/var/log/aubox-usbc-video.log</string>
</dict></plist>
PLIST
plutil -lint "$job"
chown root:wheel "$job" "$stage" "$stage/plans"
chmod 644 "$job"
mv "$stage" "$target"
mv "$job" "$plist"
if ! launchctl bootstrap system "$plist"; then
    rm -f "$plist"
    rm -rf "$target"
    exit 1
fi
echo "Installed $label"
