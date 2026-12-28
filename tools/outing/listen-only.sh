#!/usr/bin/env bash
# Put the CAN interface into listen-only mode (the safe default).
# Env: IFACE (default can0). Run by hand it uses sudo for `ip link
# set`; run as root (the tx-test.sh restore) it calls ip directly, so a
# restore never waits on a sudo password.
set -euo pipefail

IFACE="${IFACE:-can0}"
SUDO=""
[ "$(id -u)" = 0 ] || SUDO=sudo

details=$(ip -d link show "$IFACE")
case "$details" in
  *vcan*)
    echo "vcan: mode switch skipped"
    exit 0
    ;;
esac

$SUDO ip link set "$IFACE" down
$SUDO ip link set "$IFACE" type can bitrate 250000 listen-only on
$SUDO ip link set "$IFACE" up

details=$(ip -d link show "$IFACE")
case "$details" in
  *LISTEN-ONLY*)
    echo "$IFACE: LISTEN-ONLY"
    ;;
  *)
    echo "$IFACE: NOT listen-only. Pull the adapter USB cable."
    exit 1
    ;;
esac
