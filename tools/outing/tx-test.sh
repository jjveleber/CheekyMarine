#!/usr/bin/env bash
# Controlled first transmit onto the boat bus. Run by hand, from a
# terminal, with sudo: sudo ./tx-test.sh 240
# Every send waits for Enter. Any abort puts the interface back to
# listen-only. Env: IFACE (default can0). Needs root; the outing.py
# steps run as the user who ran sudo, so their files stay theirs.
# Test hooks: TX_DIR (log dir), TX_WAIT_* (seconds), OUTING_RAWLOG,
# OUTING_MARKS.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IFACE="${IFACE:-can0}"
export IFACE
DIR="${TX_DIR:-$HERE}"
WAIT_NORMAL="${TX_WAIT_NORMAL:-10}"
WAIT_CLAIM="${TX_WAIT_CLAIM:-1}"
WAIT_REQUEST="${TX_WAIT_REQUEST:-3}"

AS_USER=()
if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then
  AS_USER=(sudo -u "$SUDO_USER" --)
fi
OUT=("${AS_USER[@]}" python3 "$HERE/outing.py" --iface "$IFACE")
[ -z "${OUTING_RAWLOG:-}" ] || OUT+=(--rawlog "$OUTING_RAWLOG")
[ -z "${OUTING_MARKS:-}" ] || OUT+=(--marks "$OUTING_MARKS")

die() { echo "$*" >&2; exit 1; }

[ -t 0 ] || die "refused: run this from a terminal"
[ $# -eq 1 ] || die "usage: tx-test.sh SA   (SA 128 to 251)"
SA="$1"
case "$SA" in
  ''|*[!0-9]*) die "refused: SA must be a number from 128 to 251" ;;
esac
{ [ "$SA" -ge 128 ] && [ "$SA" -le 251 ]; } \
  || die "refused: SA must be from 128 to 251"
[ "$(id -u)" = 0 ] || die "refused: run as root: sudo ./tx-test.sh $SA"

details=$(ip -d link show "$IFACE") || die "refused: no interface $IFACE"
case "$details" in *vcan*) VCAN=1 ;; *) VCAN=0 ;; esac
status_out=$("${OUT[@]}" status) \
  || die "refused: status failed: $status_out"
case "$status_out" in
  *"LISTEN-ONLY"*|*"vcan:"*) ;;
  *) die "refused: $IFACE is not listen-only" ;;
esac

EPOCH=$(date +%s)
LOG="$DIR/tx-test-$EPOCH.log"
BASELINE="$DIR/tx-test-$EPOCH-baseline.json"
CANDUMP_PID=""
RESTORED=0

restore() {
  [ "$RESTORED" = 0 ] || return 0
  RESTORED=1
  # Never let a dead terminal (echo fails) or a signal stop the restore.
  set +e
  trap '' INT TERM HUP
  echo
  echo "Restoring listen-only on $IFACE"
  "$HERE/listen-only.sh" || RESTORE_FAILED=1
  if [ -n "$CANDUMP_PID" ]; then
    kill "$CANDUMP_PID" 2>/dev/null || true
    wait "$CANDUMP_PID" 2>/dev/null || true
  fi
  echo "Test log: $LOG"
  # Last on screen: nothing may print after this.
  if [ "$RESTORE_FAILED" = 1 ]; then
    echo "!!! LISTEN-ONLY RESTORE FAILED. PULL THE ADAPTER USB CABLE NOW."
  fi
}
RESTORE_FAILED=0

on_exit() {
  local rc=$?
  restore
  if [ "$RESTORE_FAILED" = 1 ] && [ "$rc" = 0 ]; then rc=1; fi
  exit "$rc"
}
trap on_exit EXIT
trap 'echo; echo "Aborted."; restore; exit 130' INT
trap 'echo; echo "Terminated."; restore; exit 143' TERM
trap 'restore; exit 129' HUP

confirm() {  # confirm DESCRIPTION [CANSEND LINE]
  # Drop typeahead (double Enter, Enter during a wait): each send needs
  # its own keypress at this prompt.
  while read -r -t 0; do read -r -t 0.1 -n 1024 _ || break; done
  echo
  echo "Next: $1"
  [ -z "${2:-}" ] || echo "  cansend $IFACE $2"
  read -r -p "Enter to send, Ctrl-C to abort "
}

check() {  # always from the start of normal mode: no blind gaps
  "${OUT[@]}" txcheck --log "$LOG" --sa "$SA" --since "$SINCE" \
    --baseline "$BASELINE" \
    || die "txcheck found problems: stopping, restoring listen-only"
}

"${OUT[@]}" mark "tx-test start"
candump -L "$IFACE" > "$LOG" &
CANDUMP_PID=$!
sleep 0.5
kill -0 "$CANDUMP_PID" 2>/dev/null || die "candump did not start"
ip -j -d -s link show "$IFACE" > "$BASELINE"
[ ${#AS_USER[@]} = 0 ] || chown "$SUDO_USER": "$LOG" "$BASELINE"

confirm "switch $IFACE to normal mode (can transmit and ack)"
SINCE=$(date +%s.%N)
if [ "$VCAN" = 0 ]; then
  ip link set "$IFACE" down
  ip link set "$IFACE" type can bitrate 250000 listen-only off
  ip link set "$IFACE" up
fi
echo "Waiting $WAIT_NORMAL s, nothing sent"
sleep "$WAIT_NORMAL"
check

mapfile -t FRAMES < <("${OUT[@]}" frames --sa "$SA")
[ "${#FRAMES[@]}" = 4 ] || die "expected 4 frames, got ${#FRAMES[@]}"
n=0
for row in "${FRAMES[@]}"; do
  n=$((n + 1))
  label="${row%%$'\t'*}"
  frame="${row#*$'\t'}"
  confirm "$label" "$frame"
  cansend "$IFACE" "$frame"
  if [ "$n" = 1 ]; then wait_s="$WAIT_CLAIM"; else wait_s="$WAIT_REQUEST"; fi
  sleep "$wait_s"
  check
done

restore
[ "$RESTORE_FAILED" = 0 ] || exit 1
trap - INT TERM HUP  # back in listen-only: Ctrl-C may stop the census
echo
"${OUT[@]}" census --since-mark "tx-test start" \
  || echo "census failed (see above); the test itself is done"
"${OUT[@]}" mark "tx-test end"
echo "tx-test done"
