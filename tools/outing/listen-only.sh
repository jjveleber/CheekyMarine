#!/usr/bin/env bash
# Put the CAN interface into listen-only mode (the safe default).
# Env: IFACE (default can0). Needs sudo for `ip link set`.
set -euo pipefail

IFACE="${IFACE:-can0}"

details=$(ip -d link show "$IFACE")
case "$details" in
  *vcan*)
    echo "vcan: mode switch skipped"
    exit 0
    ;;
esac

sudo ip link set "$IFACE" down
sudo ip link set "$IFACE" type can bitrate 250000 listen-only on
sudo ip link set "$IFACE" up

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
