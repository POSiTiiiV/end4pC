#!/bin/sh
# sudo sh installer/gamepad/install.sh [--undo] : the gamepad service (docs/gamepad.md), from the built shell in build/. Again after an update.
set -e
[ "$(id -u)" = 0 ] || { echo "run it with sudo"; exit 1; }
here="$(cd "$(dirname "$0")" && pwd)"
bin="$here/../../build/end4pC-padd"
rules=/etc/udev/rules.d/72-end4pC-pad.rules unit=/etc/systemd/system/end4pC-padd.service
if [ "${1:-}" = --undo ]; then
  systemctl disable --now end4pC-padd.service 2>/dev/null || true
  rm -f "$rules" "$unit" /usr/local/bin/end4pC-padd
  rm -rf /var/lib/end4pC-pad
  systemctl daemon-reload
  udevadm control --reload-rules
  udevadm trigger --action=add --subsystem-match=input --subsystem-match=hidraw
  echo "removed. The USB settings are the kernel's own again after a reboot."
  exit 0
fi
[ -d /run/systemd/system ] || { echo "this needs systemd"; exit 1; }
[ -x "$bin" ] || { echo "not built: $bin (meson compile -C build)"; exit 1; }
install -Dm755 "$bin" /usr/local/bin/end4pC-padd
install -Dm644 "$here/72-end4pC-pad.rules" "$rules"
install -Dm644 "$here/end4pC-padd.service" "$unit"
rm -f /etc/udev/rules.d/90-cosmic-byte-xbox.rules  # (an earlier form of the first rule)
udevadm control --reload-rules
systemctl daemon-reload
systemctl enable end4pC-padd.service
systemctl restart end4pC-padd.service
sleep 1
systemctl is-active --quiet end4pC-padd.service && echo "ok: the gamepad service runs" || { journalctl -u end4pC-padd -n 15 --no-pager; exit 1; }
