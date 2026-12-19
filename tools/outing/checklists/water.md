# Water checklist

Real-use trip: the owner drives as usual, the bus is recorded from the
dock to the end. No drills, no power tests. Run commands in `~/outing`.
The CapnButts analyst runs `census` and `values` on its own as the trip
goes and marks what it sees; the owner marks only what the analyst
cannot see (leaving the dock, a stop, anything odd).

## Before plugging in (CapnButts, at home or the dock)

- [ ] Remove any fake bus left from bench tests: stop `canplayer`,
      delete the vcan `can0` (`sudo ip link delete can0` only if
      `ip -details link show can0` says `vcan`). The adapter's udev
      rule starts `cheekymarine-can0.service` when it is plugged in.
      If a fake `can0` stays, the adapter comes up as `can1` and the
      plotter shows the replay, not the boat.
- [ ] Plotter release installed (set from GitHub releases only).

## At the dock

- [ ] 1. Garmin chartplotter ON first (with it off, the GPS repeats its
      address claim about 1600 times a second in listen-only).
- [ ] 2. Connect the drop to the new tee. VHF 215 stays connected.
      `python3 outing.py mark "dock connected"`
      `python3 outing.py status` (LISTEN-ONLY, 250 kbit/s, errors 0)
      `python3 outing.py census --minutes 2` (VHF 215 present? AIS?)
- [ ] 3. Ask the devices to report (engine off, Garmin on, owner at the
      Dell keyboard, hand near the adapter USB cable):
      `sudo ./tx-test.sh SA` with a free SA from the census (251 was
      free last time). Abort rules as in the spec, section Transmit
      test. After it: `python3 outing.py status` says LISTEN-ONLY.
- [ ] 4. Start the engine.
      `python3 outing.py mark "engine running"`

## Underway

- [ ] Drive as usual. Owner marks: `python3 outing.py mark "text"`
      (or tell the analyst and it marks). Late mark for something a
      few minutes ago: `python3 outing.py mark --ago 3 "text"`.
- [ ] Every hour or so: `python3 outing.py keep` (copies the log files,
      the open one too).

## Back at the dock

- [ ] 5. `python3 outing.py mark "end dock"`
- [ ] 6. `python3 outing.py status`, then `python3 outing.py keep`.
      Disconnect the drop (ignition off).
- [ ] Home: tell the analyst "we are home" to get the report sent.

If anything goes wrong: unplug the drop, `python3 outing.py status`.
Nothing is sent on the bus except step 3.
