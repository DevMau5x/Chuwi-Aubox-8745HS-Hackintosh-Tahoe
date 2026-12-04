#!/bin/bash
# Start AuBox Displays at login, so the USB-C refresh menu is there after a restart.
#
#   ./install-login-item.sh [path/to/AuBox Displays.app]
#   ./install-login-item.sh --remove
#
# Run as yourself, NOT with sudo: this is a per-user GUI LaunchAgent, and under sudo it would
# install into root's home and load into the wrong session.
#
# WHY: the app is LSUIElement (menu bar only, no Dock icon) and macOS does not relaunch it at
# login on its own. Without this, a restart leaves the framebuffer armed but no menu to drive
# it -- the flag in OpenCore's NVRAM/Add publishes head 1, and nothing else starts the app.
#
# KeepAlive is false so "Quit AuBox Displays" stays quit; RunAtLoad starts exactly one at login.
set -euo pipefail

[ "$(id -u)" != 0 ] || { echo "run as yourself, not with sudo" >&2; exit 1; }

MODE=add
if [ "${1:-}" = --remove ]; then MODE=remove; shift; fi
[ $# -le 1 ] || { echo "usage: $0 [--remove] [AuBox Displays.app]" >&2; exit 2; }

LABEL=local.aubox.displays
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
DOMAIN="gui/$(id -u)"
HERE=$(cd "$(dirname "$0")" && pwd -P)

if [ "$MODE" = remove ]; then
  launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true
  rm -f "$PLIST"
  echo "removed the login item; AuBox Displays will not start at login"
  exit 0
fi

APP=${1:-"$HOME/Applications/AuBox Displays.app"}
BIN="$APP/Contents/MacOS/AuBoxDisplays"
[ -x "$BIN" ] || { echo "no executable at $BIN - build it with build.sh first" >&2; exit 1; }
TEMPLATE="$HERE/../../LaunchAgents/$LABEL.plist"
[ -f "$TEMPLATE" ] || { echo "missing plist template: $TEMPLATE" >&2; exit 1; }
LOG="$HOME/Library/Logs/AuBoxDisplays.log"

mkdir -p "$(dirname "$PLIST")" "$(dirname "$LOG")"
STAGE=$(mktemp "${TMPDIR:-/tmp}/aubox-agent.XXXXXX")
trap 'rm -f "$STAGE"' EXIT
cp "$TEMPLATE" "$STAGE"
# plistlib, not plutil: plutil -replace on an array index inserts instead of replacing, which
# left the template placeholder in ProgramArguments alongside the real path.
python3 -I - "$TEMPLATE" "$STAGE" "$BIN" "$LOG" <<'PY'
import plistlib, sys
template, out, binary, log = sys.argv[1:5]
d = plistlib.loads(open(template, 'rb').read())
d['ProgramArguments'] = [binary]
d['StandardOutPath'] = log
d['StandardErrorPath'] = log
def placeholder(v):
    if isinstance(v, str): return 'AUBOX-' in v
    if isinstance(v, dict): return any(placeholder(x) for x in v.values())
    if isinstance(v, list): return any(placeholder(x) for x in v)
    return False
if placeholder(d):
    sys.exit("template placeholders left in the plist")
if d['Label'] != 'local.aubox.displays':
    sys.exit("unexpected Label in the template")
open(out, 'wb').write(plistlib.dumps(d))
PY
plutil -lint "$STAGE" >/dev/null

# One instance only: a manually started copy would sit beside the one launchd starts.
if pgrep -qx AuBoxDisplays; then
  echo "stopping the running copy so launchd owns the single instance"
  pkill -TERM -x AuBoxDisplays || true
  for _ in $(seq 1 30); do pgrep -qx AuBoxDisplays || break; sleep 0.2; done
fi

mv -f "$STAGE" "$PLIST"
trap - EXIT
launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true
launchctl bootstrap "$DOMAIN" "$PLIST"
launchctl print "$DOMAIN/$LABEL" >/dev/null

echo "installed: $PLIST"
echo "app:       $BIN"
echo "log:       $LOG"
for _ in $(seq 1 30); do pgrep -qx AuBoxDisplays && break; sleep 0.2; done
if pgrep -qx AuBoxDisplays; then
  echo "running now as pid $(pgrep -x AuBoxDisplays); it will start at every login"
else
  echo "installed, but the app did not come up - check $LOG" >&2
  exit 1
fi
echo "Undo: $0 --remove"