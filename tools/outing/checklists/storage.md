# Storage session checklist

Follows the spec "First outing: live NMEA 2000 data gathering on the
boat", section "Storage session" (and "Transmit test"). Boat in
storage, engine off. Run commands in `~/outing`.

Before you start: Dell and phone charged, multimeter, adapter and
drop. Photo of the Garmin device list is for the transmit test.

- [ ] 1. Meter the boat battery. Low? Note it (skews P2).
      `python3 outing.py mark "battery meter"`
- [ ] 2. Electronics breaker OFF. n2kd and plotter running. Connect
      the drop to the chosen tee.
      `python3 outing.py mark "drop connected"`
- [ ] 3. Breaker ON (the power cycle).
      `python3 outing.py mark "breaker on"`
      Wait about 30 s. Meter NET-S to NET-C at the drop end (about 12 V
      = bus powered). Then:
      `python3 outing.py census --since-mark "breaker on"`
- [ ] 4. Chartplotter power button. Wait for boot.
      `python3 outing.py mark "plotter on"`
- [ ] 5. `python3 outing.py status`, then
      `python3 outing.py census --since-mark "breaker on"`
      Check A1, A2, A3. Who claimed which address before and after the
      plotter came on? A2 fails: plotter off, breaker off, unplug.
- [ ] 6. Run 15 minutes at rest.
      `python3 outing.py mark "rest start"`
      then `python3 outing.py census --since-mark "rest start"` and
      `python3 outing.py values --since-mark "rest start"`
      Check A4, A6, A8, A11, A12. (Depth on a trailer reads nothing.)
- [ ] 7. Meter the helm socket, read the Garmin voltage (P2, engine
      off). `python3 outing.py mark "socket meter"`
- [ ] 8. Transmit test, only if 2 to 5 went cleanly (below).
- [ ] 9. Plotter off, breaker off, unplug the drop.
      `python3 outing.py mark "plotter off"`
      `python3 outing.py status`
      `python3 outing.py keep`
      Leave the drop routed if it can stay.

## Transmit test

Preconditions, all of them: engine off; A1 and A2 held; the census
found a free address; no alarms on the Garmin; Jeremy says go.

- [ ] Photo of the Garmin device list (before).
- [ ] Free address: `python3 outing.py census --since-mark "breaker on"`
      shows "suggested free address". Window must cover the power cycle.
- [ ] Jeremy at the boat, watching the Garmin, hand near the
      adapter's USB cable.
- [ ] Passwordless sudo is still ON on CapnButts (owner decision,
      2026-12-05: auto mode depends on it; a narrow sudoers rule
      comes later).
- [ ] Jeremy says go. FirstMate (the Claude session) runs, in the
      background: `sudo -n ./tx-test.sh --auto 240` (use the
      suggested address instead of 240, range 128 to 251). Owner
      decision, 2026-12-05. Exactly that line: no environment
      variables (no `TX_*`, no `VAR=value`). If `sudo -n` refuses,
      nothing was sent: FirstMate stops and tells Jeremy.
- [ ] It listens 30 s for a baseline (refuses if the bus is silent
      or our address is heard),
      switches to normal mode, then before each of the four sends
      (claim, request product info, request configuration info,
      request address claims) counts down `sending in 5 s` to
      `sending in 1 s`. FirstMate relays each step.
- [ ] At the end it restores listen-only, prints a census of the
      test, then `tx-test done`. Then `python3 outing.py status` must
      say LISTEN-ONLY.
- [ ] Photo of the Garmin device list (after). A new or lingering entry
      for our device is OK: document it only.

Manual mode instead (Jeremy at the Dell keyboard):
`sudo ./tx-test.sh 240`, five prompts, each needs its own Enter:
mode switch, then the four sends. Ctrl-C at a prompt aborts.
FirstMate never runs manual mode and never answers its prompts.

Abort at any step: any Garmin alarm, any device dropping off the
Garmin list, any error counter rising, bus-off, anything you do not
like. Auto mode: Jeremy says stop, FirstMate runs
`touch ~/outing/tx-stop` (stops within about a second, in a
countdown or a wait), or Jeremy pulls the
adapter USB cable (instant). Manual mode: Ctrl-C. The script restores
listen-only itself and marks `tx-test abort`. Closed terminal, a
failed check or a baseline source going silent does the same.

If it prints "PULL THE ADAPTER USB CABLE NOW", or restore is slow:
pull the adapter's USB cable. To restore by hand: `sudo ./listen-only.sh`.

Logs: `tx-test-<epoch>.log`, a baseline file and (auto) a sources
file next to the scripts, owned by Jeremy (the script gives them back
after sudo).

## Photos

- [ ] Backbone (free port or tee) for the connection plan.
- [ ] Garmin device list, before and after the transmit test.
