# Water checklist

Follows the spec "First outing: live NMEA 2000 data gathering on the
boat", section "Run of the outing". Run commands in `~/outing`.
Jenny captains. Plotter stays full screen.

## At the dock (about 15 minutes)

- [ ] 1. Connect the drop.
      `python3 outing.py mark "dock engine off"`
      `python3 outing.py status`
      `python3 outing.py census --minutes 2`
      Same sources as in storage?
- [ ] 2. Meter the helm socket and read the Garmin voltage, engine off.
      Dell battery level and charge state (P1 start).
      Meter on the socket, start the engine if a hand is free (P3).
      `python3 outing.py mark "engine start"`
      Read both again, engine running (P2).
      `python3 outing.py mark "engine running"`
      `python3 outing.py census --minutes 2`

## Lake Washington (about 1.5 hours)

- [ ] 3. Speed steps, straight line, about 2 minutes each. Make the
      marks one at a time, at the start of each step, then check rates, dropouts, depth, SOG vs the
      captain's speed:
      `python3 outing.py mark "speed idle"`
      `python3 outing.py mark "speed 05 kn"`
      `python3 outing.py mark "speed 10 kn"`
      `python3 outing.py mark "speed 15 kn"`
      `python3 outing.py mark "speed cruise"` (21 to 23 kn)
      `python3 outing.py values --since-mark "speed 05 kn"`
      `--until-mark "speed 10 kn"` (add to the same command)
      (same pattern for each step)
- [ ] 4. Turns: one slow full circle, one turn at cruise.
      `python3 outing.py mark "circle slow"`
      `python3 outing.py mark "turn at cruise"`
      Heading vs COG.
- [ ] 5. Watch the plotter at cruise: lag, jumps, boat icon (A10, N6).
- [ ] 6. Any surprise: `python3 outing.py mark "surprise: what"` and
      note what the Garmin shows.
- [ ] If bus load is high: `python3 outing.py keep` as files close.

## Lake Union (about 30 minutes)

- [ ] 7. Slow pass near marinas and moored vessels.
      `python3 outing.py mark "lake union"`
      `python3 outing.py values --since-mark "lake union" --ais`
      (A7: target count, message types; how the plotter shows them.)
- [ ] 8. Time left? A few photos of the Garmin screen next to the
      plotter at the same spot (C1).

## Back at the dock

- [ ] 9. P1: Dell battery level and charge state now vs start; any
      slow-charger warning.
      `python3 outing.py mark "end dock"`
- [ ] 10. `python3 outing.py status`, then `python3 outing.py keep`.
      Note the raw log files that cover the outing.
      Disconnect the drop (ignition off).
- [ ] Home: tell the analyst "we are home" to get the report sent.

If anything goes wrong: unplug the drop, `python3 outing.py status`.
Transmit test is NOT part of the water run.
