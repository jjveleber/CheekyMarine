# Bench session checklist

Follows the spec "First outing: live NMEA 2000 data gathering on the
boat", section "Before the outing", step 2 (bench session). At home,
no N2K connection. On CapnButts.

## Adapter

- [ ] The adapter shows up as `can0` (gs_usb).
      `ip -details link show can0`
- [ ] The installed unit brought it up listen-only at 250 kbit/s.
      `python3 outing.py status` says LISTEN-ONLY, 250000 bit/s.
- [ ] Find the termination switch or jumper. Set it OFF.
- [ ] Wire the drop to the terminal per
      `docs/hardware/laptop-poc-hookup.md`. Check pin labels on the
      board against the doc. Fix the doc if they differ.
- [ ] Capture for Task 9, real adapter, listen-only:
      `ip -j -d -s link show can0 > ~/outing/can0-listen.json`

## Toolkit

- [ ] Toolkit copied to `~/outing` (see `README.md`).
- [ ] Remote Control from the owner's phone over the hotspot reaches
      the CapnButts session.
- [ ] Checklists and the captain card printed or saved.

## Virtual bus rehearsal

Make a vcan named can0 (real adapter unplugged). No mask: the unit
lives in /etc/systemd/system, so `systemctl mask --runtime` does
nothing. The udev rule starts `cheekymarine-can0.service` when can0
appears; on a vcan its bitrate step fails and leaves can0 down, so
bring it up again after the add.

- [ ] `sudo modprobe vcan`
- [ ] `sudo ip link add can0 type vcan`
- [ ] `sudo ip link set can0 up` (again if `ip link show can0` says
      DOWN a moment later)
- [ ] Replay the fixture (any `candump -L` log, for example the
      plotter's `navigating.log`) in a second terminal:
      `canplayer -l i -I navigating.log`
- [ ] Raw log must be growing: n2kd running and recording to its
      default raw log dir (`sudo ./tx-test.sh` reads that dir). For
      another folder, give the commands `--rawlog DIR` and run the
      test as `sudo OUTING_RAWLOG=DIR ./tx-test.sh 240`.
- [ ] Every command:
      `python3 outing.py status` (vcan: no controller state)
      `python3 outing.py mark "bench"`
      `python3 outing.py marks`
      `python3 outing.py keep`
      `python3 outing.py census --minutes 2`
      `python3 outing.py census --since-mark "bench"`
      `python3 outing.py values --minutes 2`
      `python3 outing.py values --minutes 2 --ais`
- [ ] `sudo ./tx-test.sh 240`, answered at the keyboard: five Enters.
      Try Ctrl-C at a prompt once: it must print the restore lines.
- [ ] Auto mode depends on passwordless sudo, ON for now (owner
      decision, 2026-12-05; a narrow sudoers rule comes later). The
      Claude session never passes environment variables on the sudo
      line (no `TX_*`, no `VAR=value`). If `sudo -n` refuses, nothing
      was sent: it stops and tells Jeremy.
- [ ] Auto mode, run by the Claude session as on the boat (owner
      decision, 2026-12-05), with `canplayer` still replaying:
      `sudo -n ./tx-test.sh --auto 240`. Must show the stop file
      path, the baseline
      sources, a `sending in 5 s` to `sending in 1 s` countdown
      before each of the four sends, `live:` and `txcheck: ok`
      before and after each, then the restore, census and
      `tx-test done`.
- [ ] Auto stop: run it again; during a countdown,
      `touch ~/outing/tx-stop`. Must print "stop file found" within
      about a second, restore and send nothing more. Then
      `rm ~/outing/tx-stop`. Once more, touching it during the 10 s
      wait after the mode switch: same, within about a second.
- [ ] Auto silent bus: stop `canplayer`, run it again. Must refuse
      (bus silent, A1 not met) and send nothing. Restart `canplayer`.
- [ ] `sudo ./listen-only.sh` (on vcan: "vcan: mode switch skipped").

## Undo

- [ ] Stop `canplayer` (Ctrl-C).
- [ ] `sudo ip link del can0`
- [ ] Plug the adapter in again; `python3 outing.py status` says
      LISTEN-ONLY.
- [ ] The vcan runs left `tx-test start`, `tx-test end` and
      `tx-test abort` marks and `tx-test-*` files in `~/outing`:
      delete them.
- [ ] Delete bench marks from `marks.jsonl` if you do not want them in
      the outing timeline.
