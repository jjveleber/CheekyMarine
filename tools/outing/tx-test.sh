#!/usr/bin/env bash
# Controlled first transmit onto the boat bus.
# Manual: by hand, from a terminal: sudo ./tx-test.sh 240
#   Every send waits for Enter.
# Auto: sudo -n ./tx-test.sh --auto 240 (no terminal, no prompts)
#   Listens for a baseline first, counts down before each send, stops
#   when a baseline source goes silent or the file tx-stop appears.
# Any abort puts the interface back to listen-only. Env: IFACE
# (default can0). Needs root; the outing.py steps run as the user who
# ran sudo, so their files stay theirs.
# Test hooks: TX_DIR (log and stop file dir), TX_WAIT_*, TX_BASELINE_S,
# TX_PRESEND_S (seconds), OUTING_RAWLOG, OUTING_MARKS.
set -euo pipefail
# A dead output pipe must fail the write (and so stop the script
# through the restore), not kill bash before or during the restore.
trap '' PIPE

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IFACE="${IFACE:-can0}"
export IFACE
DIR="${TX_DIR:-$HERE}"
WAIT_NORMAL="${TX_WAIT_NORMAL:-10}"
WAIT_CLAIM="${TX_WAIT_CLAIM:-1}"
WAIT_REQUEST="${TX_WAIT_REQUEST:-3}"
BASELINE_S="${TX_BASELINE_S:-30}"
PRESEND="${TX_PRESEND_S:-5}"
STOP="$DIR/tx-stop"

AS_USER=()
if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then
  AS_USER=(sudo -u "$SUDO_USER" --)
  OWNER="$SUDO_USER:$(id -gn "$SUDO_USER")"
fi
OUT=("${AS_USER[@]}" python3 "$HERE/outing.py" --iface "$IFACE")
[ -z "${OUTING_RAWLOG:-}" ] || OUT+=(--rawlog "$OUTING_RAWLOG")
[ -z "${OUTING_MARKS:-}" ] || OUT+=(--marks "$OUTING_MARKS")

die() { echo "$*" >&2; exit 1; }

AUTO=0
if [ "${1:-}" = --auto ]; then AUTO=1; shift; fi
[ "$AUTO" = 1 ] || [ -t 0 ] || die "refused: run this from a terminal"
[ $# -eq 1 ] || die "usage: tx-test.sh [--auto] SA   (SA 128 to 251)"
SA="$1"
case "$SA" in
  ''|*[!0-9]*) die "refused: SA must be a number from 128 to 251" ;;
esac
{ [ "$SA" -ge 128 ] && [ "$SA" -le 251 ]; } \
  || die "refused: SA must be from 128 to 251"
case "$PRESEND" in
  ''|*[!0-9]*) die "refused: TX_PRESEND_S must be whole seconds" ;;
esac
if [ "$AUTO" = 1 ]; then
  [ "$(id -u)" = 0 ] \
    || die "refused: run as root: sudo -n ./tx-test.sh --auto $SA"
else
  [ "$(id -u)" = 0 ] || die "refused: run as root: sudo ./tx-test.sh $SA"
fi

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
SOURCES="$DIR/tx-test-$EPOCH-sources.json"
CANDUMP_PID=""
RESTORED=0
STARTED=0  # the tx-test start mark is written
DONE=0     # all four frames sent and checked

restore() {
  # Ignore signals before the guard: a second signal must not find
  # RESTORED=1 and exit before listen-only is back.
  trap '' INT TERM HUP PIPE
  [ "$RESTORED" = 0 ] || return 0
  RESTORED=1
  # Never let a dead terminal (echo fails) or a signal stop the restore.
  set +e
  echo
  echo "Restoring listen-only on $IFACE"
  "$HERE/listen-only.sh" || RESTORE_FAILED=1
  if [ -n "$CANDUMP_PID" ]; then
    kill "$CANDUMP_PID" 2>/dev/null || true
    wait "$CANDUMP_PID" 2>/dev/null || true
  fi
  if [ "$STARTED" = 1 ] && { [ "$DONE" = 0 ] || [ "$RESTORE_FAILED" = 1 ]; }
  then
    "${OUT[@]}" mark "tx-test abort"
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

stop_check() {  # auto: the file tx-stop next to the scripts stops it
  [ "$AUTO" = 0 ] || [ ! -e "$STOP" ] \
    || die "stop file found: stopping, restoring listen-only"
}

countdown() {  # auto: one line a second, stop file checked each tick
  local i
  stop_check
  for ((i = PRESEND; i > 0; i--)); do
    echo "sending in $i s"
    sleep 1 & wait $!
    stop_check
  done
}

pause() {  # pause SECONDS; auto: 1 s steps, stop file checked each
  if [ "$AUTO" = 0 ]; then
    sleep "$1"
    return
  fi
  local left="$1" step
  local bad="pause failed: stopping, restoring listen-only"
  # `sleep & wait` lets a trap run at once, not after the sleep.
  # Fail closed: an awk failure must never skip the wait.
  while :; do
    step=$(awk -v l="$left" \
      'BEGIN { print (l <= 0) ? "done" : (l > 1) ? 1 : l }') \
      || die "$bad"
    [ "$step" != done ] || break
    [ -n "$step" ] || die "$bad"
    sleep "$step" & wait $!
    left=$(awk -v l="$left" -v s="$step" 'BEGIN { print l - s }') \
      || die "$bad"
    stop_check
  done
  stop_check
}

next_step() {  # next_step DESCRIPTION [CANSEND LINE]
  if [ "$AUTO" = 0 ]; then
    confirm "$@"
    return
  fi
  echo
  echo "Next: $1"
  if [ -n "${2:-}" ]; then
    echo "  cansend $IFACE $2"
    countdown
    check  # liveness and claims again, right before the send
    stop_check  # a stop during that check: still no send
  else
    stop_check
  fi
}

check() {  # always from the start of normal mode: no blind gaps
  local live=()
  [ "$AUTO" = 0 ] || live=(--live "$SOURCES")
  "${OUT[@]}" txcheck --log "$LOG" --sa "$SA" --since "$SINCE" \
    --baseline "$BASELINE" "${live[@]}" \
    || die "txcheck found problems: stopping, restoring listen-only"
}

if [ "$AUTO" = 1 ]; then
  echo "stop file: $STOP"
  if [ -e "$STOP" ]; then
    rm -f "$STOP"
    echo "removed stale stop file tx-stop"
  fi
  [ "$PRESEND" -ge 3 ] \
    || echo "warning: countdown $PRESEND s (test setting), under 3 s"
fi

STARTED=1  # before the mark: an abort mark without a start is harmless
"${OUT[@]}" mark "tx-test start"
T0=$(date +%s.%N)
candump -L "$IFACE" > "$LOG" &
CANDUMP_PID=$!
sleep 0.5
kill -0 "$CANDUMP_PID" 2>/dev/null || die "candump did not start"
ip -j -d -s link show "$IFACE" > "$BASELINE"
[ ${#AS_USER[@]} = 0 ] || chown "$OWNER" "$LOG" "$BASELINE"

if [ "$AUTO" = 1 ]; then
  echo "Listening $BASELINE_S s for the baseline, nothing sent"
  pause "$BASELINE_S"
  "${OUT[@]}" txbaseline --log "$LOG" --since "$T0" \
    --until "$(date +%s.%N)" --out "$SOURCES" --sa "$SA" \
    || die "refused: no baseline, nothing sent (see above)"
fi

next_step "switch $IFACE to normal mode (can transmit and ack)"
if [ "$VCAN" = 0 ]; then
  # Taking the interface down ends candump (read: Network is down), so
  # stop it first and start a new one on the same log after the up.
  kill "$CANDUMP_PID" 2>/dev/null || true
  wait "$CANDUMP_PID" 2>/dev/null || true
  ip link set "$IFACE" down
  ip link set "$IFACE" type can bitrate 250000 listen-only off
  ip link set "$IFACE" up
  candump -L "$IFACE" >> "$LOG" &
  CANDUMP_PID=$!
  sleep 0.5
  kill -0 "$CANDUMP_PID" 2>/dev/null || die "candump did not restart"
fi
SINCE=$(date +%s.%N)
echo "Waiting $WAIT_NORMAL s, nothing sent"
pause "$WAIT_NORMAL"
stop_check
check

mapfile -t FRAMES < <("${OUT[@]}" frames --sa "$SA")
[ "${#FRAMES[@]}" = 4 ] || die "expected 4 frames, got ${#FRAMES[@]}"
n=0
for row in "${FRAMES[@]}"; do
  n=$((n + 1))
  label="${row%%$'\t'*}"
  frame="${row#*$'\t'}"
  next_step "$label" "$frame"
  cansend "$IFACE" "$frame"
  if [ "$n" = 1 ]; then wait_s="$WAIT_CLAIM"; else wait_s="$WAIT_REQUEST"; fi
  [ "$AUTO" = 0 ] || echo "sent; waiting $wait_s s"
  pause "$wait_s"
  stop_check
  check
done

DONE=1
restore
[ "$RESTORE_FAILED" = 0 ] || exit 1
# Still ignoring signals (restore): the end mark is always written.
"${OUT[@]}" mark "tx-test end"
trap - INT TERM HUP  # back in listen-only: Ctrl-C may stop the census
echo
"${OUT[@]}" census --since-mark "tx-test start" \
  || echo "census failed (see above); the test itself is done"
echo "tx-test done"
