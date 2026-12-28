# Outing toolkit

Follows the spec "First outing: live NMEA 2000 data gathering on the
boat" (docs/superpowers/specs/2026-12-03-first-outing-n2k-design.md),
section "The toolkit".

Scripts that read what the boat's NMEA 2000 bus carries while n2kd
records it. Python 3 standard library only. Nothing is installed.
Listen-only is the normal state; only `tx-test.sh` leaves it.

## Get it onto CapnButts

Download into a NEW EMPTY folder, then copy the toolkit to `~/outing`.

    mkdir ~/dl-outing && cd ~/dl-outing
    curl -L -o main.tar.gz \
      https://github.com/jjveleber/CheekyMarine/archive/refs/heads/main.tar.gz
    tar -xzf main.tar.gz
    cp -r CheekyMarine-main/tools/outing ~/outing

Then run everything from `~/outing`. Uses `can-utils`, `ip` and the
installed n2kd; the PGN list is the installer's `canboat.json`.

## Commands

All run as `python3 outing.py COMMAND`. No sudo. Safe while n2kd runs.
Output is short plain text for a phone screen.

| Command | What it does |
|---|---|
| `status` | can0 mode and counters, n2kd, newest log, disk |
| `mark "text"` | timestamped note, same clock as the raw log; `--ago MIN` for an event MIN minutes ago |
| `marks` | list marks, newest last |
| `keep` | copy raw logs to `~/outing/keep`, the open one too |
| `census` | devices on the bus and what they send |
| `values` | decoded value quality, n2kd cross-check |

Examples:

    python3 outing.py status
    python3 outing.py mark "breaker on"
    python3 outing.py marks
    python3 outing.py keep
    python3 outing.py census --minutes 5
    python3 outing.py census --since-mark "breaker on"
    python3 outing.py values --since-mark "speed 05 kn" \
      --until-mark "speed 10 kn"
    python3 outing.py values --minutes 3 --ais

Window options for `census` and `values`: `--minutes N` (default 2),
`--since-mark TEXT` (newest mark containing TEXT), `--until-mark TEXT`.

Notes:

- `census` "suggested free address" only knows sources seen in its
  window. For the transmit test run it from the breaker-on mark, so
  the window covers the power cycle and every address claim.
- `values` ends with an n2kd cross-check. A one-sided mismatch can
  appear when a PGN stopped mid-window, because n2kd ages out stale
  values. That alone is not a decode fault.
- `values --ais` prints counts only (no MMSIs). AIS targets are not in
  the per-field table.
- `keep` copies every raw log, the open newest one too, and copies a
  file again when it has grown. Run it every hour or so on the water.
- Options before the command: `--rawlog DIR`, `--iface IFACE`,
  `--marks FILE`, `--pgns PATH`.
- Any problem with the raw log prints one line and exits 2. An n2kd
  problem prints one line and does not change the exit status:
  `values` skips the cross-check, `status` shows n2kd not active.
- `census` rates and load cover the part of the window that has data.
- `values` counts silence over 2 s as a gap, also at the start and the
  end of the window ("stale Ns" when a value stopped before the end),
  and lists key PGNs with no frames as "missing".

`frames`, `txbaseline` and `txcheck` are helpers that `tx-test.sh`
calls. Do not run them by hand.

## The two sudo scripts

Run by Jeremy in a terminal at the Dell keyboard. The Claude session
never answers their prompts. One exception (owner decision,
2026-12-05): the Claude session may run `tx-test.sh --auto` itself
(below). It never runs the manual mode.

- `sudo ./listen-only.sh`: put can0 back to listen-only from any state.
  Prints `can0: LISTEN-ONLY`, or `NOT listen-only. Pull the adapter USB
  cable.` (then pull it).
- `sudo ./tx-test.sh 240`: the controlled transmit test. The number is
  our source address (128 to 251), taken from the census suggestion.
  Refuses to start without sudo. Five prompts: mode switch, claim,
  then three requests. Every send needs its own Enter at the Dell
  keyboard; typed-ahead Enters are discarded. Ctrl-C, a closed
  terminal or any failed check restores listen-only. At the end it
  restores listen-only first, then prints a census of the test window,
  then `tx-test done`. If the restore fails it prints "LISTEN-ONLY
  RESTORE FAILED. PULL THE ADAPTER USB CABLE NOW." as its last line
  and stops: pull the adapter USB cable.
- `sudo -n ./tx-test.sh --auto 240`: the same test without a terminal
  or prompts, for the Claude session (FirstMate). It listens 30 s
  first and keeps every source that sent at least 3 frames as the
  baseline (none: it refuses, bus silent). It also refuses if our
  address sent anything in the baseline. Before each send it prints
  the step, the exact cansend line, then a countdown, one line a
  second: `sending in 5 s` down to `sending in 1 s`. After each step
  and again right before each send it checks as the manual mode
  does, and also that every baseline source is still heard: one
  silent longer than 10 s (or 3 times its largest baseline gap)
  stops the test ("dropped"). To stop it:
  `touch ~/outing/tx-stop` (checked every second, in countdowns and
  waits alike: stops within about a second, "stop file found"), or
  pull the adapter USB cable (instant). It prints the stop file path
  at the start and removes a stale `tx-stop`. Auto mode needs
  passwordless sudo, ON for now (owner decision, 2026-12-05); never
  pass environment variables on its sudo line. See `ANALYST.md`.
- Any abort or failure after the start writes a `tx-test abort`
  mark instead of `tx-test end`, in both modes.

## Where files go

All next to the scripts in `~/outing`, all git-ignored:

- `marks.jsonl`: the marks
- `keep/`: copies of closed raw logs
- `tx-test-<epoch>.log` and `tx-test-<epoch>-baseline.json`: transmit
  test recording and counters. Owned by the user who ran sudo and
  their group (the script gives them back), like `marks.jsonl`.
- `tx-test-<epoch>-sources.json`: auto mode baseline sources
- `tx-stop`: stops an auto mode test (delete it after)
- `findings.md`: the analyst's running list

The raw logs themselves are n2kd's, in `/var/lib/cheekymarine/rawlog`
(50 MB each, 20 kept).

## Privacy

Recordings hold the boat's track, MMSIs and device serial numbers.
Nothing leaves CapnButts except raw files moved over the home LAN with
the netcat plus tar method in the spec's "After the outing" section.
Never over the hotspot or public Wi-Fi, never to a public host. No
positions, MMSIs or serial numbers in issues or commits.

## Other files

- `ANALYST.md`: brief for the Claude session on CapnButts
- `checklists/bench.md`: bench session with a virtual can0
- `checklists/storage.md`: storage session
- `checklists/water.md`: the outing
- `checklists/captain-card.md`: one printed page for Jenny
