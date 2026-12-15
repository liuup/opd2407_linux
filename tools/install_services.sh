#!/bin/bash
# Install / reload the Mac-side services for the OPD2407 tablet as user launchd agents:
#   com.opd2407.nbd    tools/nbd_server.py rootfs/debian.img   (port 10809, keeps the Mac awake while attached)
#   com.opd2407.proxy  tools/http_proxy.py                     (port 3128)
# usage: tools/install_services.sh [install|uninstall|status]
set -e
P="$(cd "$(dirname "$0")/.." && pwd)"; LA="$HOME/Library/LaunchAgents"; D="gui/$(id -u)"
case "${1:-install}" in
  install)
    mkdir -p "$LA" "$P/logs"
    for s in nbd proxy; do
      launchctl bootout "$D/com.opd2407.$s" 2>/dev/null || true
      cp "$P/tools/launchd/com.opd2407.$s.plist" "$LA/"
      launchctl bootstrap "$D" "$LA/com.opd2407.$s.plist"
    done
    sleep 2; "$0" status ;;
  uninstall)
    for s in nbd proxy; do launchctl bootout "$D/com.opd2407.$s" 2>/dev/null || true; rm -f "$LA/com.opd2407.$s.plist"; done
    echo removed ;;
  status)
    for s in nbd proxy; do
      st=$(launchctl print "$D/com.opd2407.$s" 2>/dev/null | awk '/^\tstate =/{print $3} /^\tpid =/{print "pid", $3}' | tr '\n' ' ')
      echo "com.opd2407.$s: ${st:-not loaded}"
    done
    lsof -nP -iTCP:10809 -iTCP:3128 -sTCP:LISTEN 2>/dev/null | awk 'NR>1{print "  listening:", $1, $9}' ;;
esac
