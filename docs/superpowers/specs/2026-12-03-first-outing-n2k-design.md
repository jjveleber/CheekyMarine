# First outing: live NMEA 2000 data gathering on the boat

Date: 2026-12-03. Status: draft for owner review.

## Intent

The boat is back. Until now every NMEA 2000 (N2K) test used someone else's bus (canboat samples) or frames we wrote by hand. The owner wants one outing to learn what the boat's own backbone actually carries, check our software against it, and measure power, so later work rests on real data instead of assumptions.

Boat time is scarce, so the outing must learn and adjust on the water: a live Claude session on CapnButts (the Dell 7320 at the helm) reads the bus while it is connected, checks what it sees against a list of assumptions, and suggests what to try next when the data does not fit. Goals are fixed; the order and depth of the work flex with what the bus shows.

## The outing

- One outing of a few hours. Lake Washington, then Lake Union (more chance of AIS targets there).
- Jenny captains. Various speeds, cruise about 21 to 23 kn, not 26.
- The owner runs the electronics: CapnButts, the adapter, a multimeter, his phone.
- Internet: the owner's phone hotspot.
- The owner photographs the backbone in storage before the outing; the connection plan comes from those photos.

## Goals, ranked

**N2K (high)**

- N1. Connect safely and record the whole outing, raw, with nothing lost.
- N2. Bus census: every source address on the bus, the PGNs each one sends, rates, bus load, error counters.
- N3. Device identity: what each source is (make, model, software version, NAME), from address claims and product information.
- N4. Data quality of what our software uses (position, COG/SOG, heading, depth, water speed, time, AIS) across speeds from idle to cruise and through turns: present or not, which source, rate, dropouts, plausibility.
- N5. A controlled transmit test: our first frames on a real bus, planned and reversible (see Transmit test).
- N6. Live behavior of n2kd and the plotter (set cheekymarine-v0.4.0) on real data at speed: does the boat icon track, any lag, any errors.

**Power (medium)**

- P1. Does the Dell hold or gain charge from the Estbuc 65 W USB-C socket charger with the plotter running for the whole outing? No "slow charger" warning? (Former Dell keep check C14.)
- P2. Battery voltage: multimeter at the helm socket vs the Garmin's displayed voltage vs any battery status PGN (127508) on the bus. Engine off, engine running.
- P3. Voltage sag at the helm socket while the engine cranks, measured if a second pair of hands is free.

**Charts (low, only if time is left)**

- C1. A few photos of the Garmin screen next to the plotter at the same spot, for issue #141. Note: our packs show lake depths blank on purpose (plan 7), so depth is not compared on the lakes.

## Non-goals

- No code changes to n2kd, the plotter or the installer on the water. Findings become issues afterwards.
- No firmware updates to the adapter or any boat device.
- No chart comparison work beyond C1.
- No new releases. CapnButts runs what set 0.4.0 installed.

## Anti-goals (failure even if everything "works")

- Anything that disturbs the Garmin network: an alarm, a device dropping off, a changed setting. The boat's own electronics come first.
- Distracting the captain. Jenny drives; requests to her are short and planned (see Asks for the captain).
- Losing the recording, or not knowing afterwards what was happening when (unmarked data).
- Transmitting outside the planned test.

## Constraints

- **Listen-only by default.** The installed `cheekymarine-can0.service` brings `can0` up at 250 kbit/s with `listen-only on`. n2kd never transmits unless started with `--claim` (it is not). Only the transmit test leaves listen-only, and only for its duration.
- **Recording already exists.** n2kd runs `--rawlog /var/lib/cheekymarine/rawlog`: rotating `candump -L` files, 50 MB each, 20 files kept (1 GB, oldest deleted first). A few hours at typical small-boat load is about 100 MB an hour, so it fits; the toolkit checks the cap and free disk in storage and again at the dock.
- **CapnButts gets software from releases only** (owner). The outing toolkit is scripts, not an install: copied into a folder in the owner's home and run from there. It uses only what is already on CapnButts: Python 3 (standard library), `can-utils`, `ip`, and the installed n2kd binary, and the PGN database the installer points n2kd at, `/opt/cheekymarine/current/n2kd/usr/share/cheekymarine/canboat.json`.
- **Hardware:** DSD TECH SH-C30G (gs_usb, isolated, termination OFF) on a cut 2 m Micro-C drop, wired per `docs/hardware/laptop-poc-hookup.md`. That doc is on the unmerged draft PR #49 (branch `worktree-hardware`) and was written before the parts arrived: the bench session checks it against the real board, and it is fixed and merged before the outing.
- **Root.** Changing `can0` mode needs sudo, which the Claude session cannot type. The owner runs anything that needs root himself, in a terminal on the Dell (owner, 2026-12-03). No sudoers changes. Update (owner, 2026-12-05): passwordless sudo stays on for the trailer session, so the Claude session can run `sudo -n ./tx-test.sh --auto SA`; a narrow sudoers rule comes later. The Dell has two USB-C ports: port 1 power, port 2 the adapter.
- **Private data stays private.** Recordings hold the boat's track, its MMSI and device serial numbers. They stay on CapnButts; nothing raw goes to the public repo or any public host.
- **No GPL** in anything we add.

## Approaches

- **A. Claude on CapnButts, at the helm (chosen by the owner).** Claude Code runs on the Dell, next to `can0` and the recordings. The owner talks to it from his phone through Remote Control while the plotter stays full screen on the Dell. Only text crosses the hotspot; if the signal drops, recording goes on and analysis resumes later.
- **B. Stream to the home dev box.** Chunks pushed over the hotspot for analysis at home. Rejected: drops data on a weak signal, needs home reachable, costs hotspot data.
- **C. Record only, analyze at home.** Rejected: gives up learning and adjusting on the water, which is the point.

## Roles

- **Owner:** connects the drop, runs the phone conversation, reads the meter, takes photos, relays asks to Jenny.
- **Jenny (captain):** drives. Receives a short list of asks (below) and says no whenever she likes.
- **CapnButts Claude session (the analyst):** runs the toolkit, keeps the timeline of marks, compares the bus to the assumptions, proposes the next step, writes the final report.
- **Home session (cheekymarine):** not on the water. Prepares the toolkit and playbook beforehand; receives the report afterwards over Remote Control.

## The toolkit (built before the outing)

Lives in the repo (path is the builder's call, for example `tools/outing/`), copied to CapnButts at the bench session. Commands, all safe to run while n2kd runs:

- **status:** `can0` state (must say LISTEN-ONLY outside the transmit test), bitrate, error counters and bus-off count (`ip -details -statistics link show can0`), n2kd running, newest raw log file and its growth, free disk.
- **census [minutes]:** reads the last N minutes of the raw log (default 2). Per source address: PGNs with names from `canboat.json`, frames per second, fast-packet or single. Bus load estimate. Highlights: PGNs n2kd uses and whether each is present, sources that sent an address claim (60928) and their decoded NAME, PGNs unknown to `canboat.json`, proprietary PGNs.
- **values [minutes]:** decoded values for the PGNs n2kd uses (position, COG/SOG, heading, depth, speed through water, time, AIS, battery), per source: latest, min, max, rate, gaps longer than 2 s, "not available" counts.
- **mark "text":** writes a timestamped note (wall clock, same clock as the raw log) to a marks file. Every phase change, speed step, turn, odd event gets a mark. The census and values commands can take a mark as the start of their window.
- **tx-test:** the transmit test script. The owner runs it himself in a terminal on the Dell (it needs sudo); it waits for him to press Enter at the Dell keyboard before each send. The Claude session never runs it and never answers its prompts (see Transmit test).
- **listen-only:** one command (sudo, owner at the Dell) that puts `can0` back to listen-only from any state. Printed on the checklist too. The faster stop is physical: pulling the adapter's USB cable ends any sending at once.

Output is short plain text sized for a phone screen; the analyst summarizes it for the owner rather than pasting it whole.

## Assumptions and what to do when they fail

The analyst checks each assumption as soon as the data allows and says which held and which failed. Each failure has a first response.

| # | Assumption | If it fails |
|---|---|---|
| A1 | Frames arrive within seconds of the bus being powered (some devices may stay silent until the Garmin chartplotter is switched on) | Check `status`: interface up, 250 kbit/s. Check adapter LEDs. Meter NET-S to NET-C at the drop end (about 12 V means the bus is powered: Garmin electronics breaker on?). Swap NET-H and NET-L at the adapter terminal (ignition off). Try another tee. |
| A2 | Error counters stay near zero, no bus-off | Unplug the drop at once. Check adapter termination is OFF and the ferrules. If errors persist with our drop removed, the bus had them before us: note it, do not reconnect. |
| A3 | Bus load is moderate (under about 50%) and the 1 GB raw log cap covers the outing | If load is high: compute hours until rotation deletes data, copy finished raw log files to a second folder as they close. |
| A4 | One GPS source sends 129025/129026/129029 | Several sources: record which one n2kd shows, compare them (position offset, rate). None: is position only on the Garmin's own network? Note which PGNs the Garmin does send. |
| A5 | Depth 128267 carries real depth (the canboat sample's did not) | "Not available" everywhere: check the Garmin's settings for sharing sounder data on NMEA 2000. Depth from a different PGN or proprietary only: record which. Dropouts only at speed: note the speed (expected above some speed). |
| A6 | Heading 127250 is present | Absent: the plotter falls back to COG. Note how COG behaves at low speed and in turns (it wanders at idle). |
| A7 | AIS appears in Lake Union (129038, 129039, 129794, 129809, 129810) | No AIS PGNs at all: is there an AIS receiver on the N2K bus, or does AIS reach the Garmin some other way (NMEA 0183, VHF on the Garmin network)? Ask the owner what the Garmin shows. |
| A8 | Time arrives (126992 or 129033) | Absent: note it; n2kd timestamps by its own clock. |
| A9 | Values are plausible: SOG matches the captain's speed, depth matches the Garmin, position on the lake | Implausible: compare against the Garmin screen at a mark; check units and the source; record the frames around the mark for later decoding. |
| A10 | The plotter keeps up at cruise speed | Lag or jumps: note the speed and time with a mark; check n2kd's publish rate vs the source rate. |
| A11 | Unknown or proprietary PGNs are few and not needed | Many, or something we need lives only in proprietary PGNs: list them by source and rate; no decoding on the water. |
| A12 | Battery status 127508 is on the bus | Absent: the P2 comparison is meter vs Garmin display only. |

Anything not on the list that surprises the owner or the analyst: mark it, record what the Garmin shows at that moment, keep going. Investigation happens at home.

## Storage session (before the outing)

The boat sits in storage, a drive away (owner, 2026-12-03). Everything that needs the bus but not the water happens there, engine off, so water time goes only to what needs the water. The owner can return as often as needed, so anything that fails or runs out of time here simply moves to another visit. It can be the same visit as the backbone photos once the bench session is done, if the photos show a free port on the spot. Internet is the phone hotspot, and the CapnButts session runs live as on the water.

Times are rough; the analyst re-plans when something takes longer.

1. Meter the boat battery first. If it is low, note it: a weak battery can make devices misbehave and skews P2.
2. Electronics breaker OFF (bus unpowered; the hand-wired drop never goes onto a live bus the first time). CapnButts runs on its own battery throughout and is not affected by boat power, which only charges it; if the helm socket is on the same breaker, charging pauses until step 3. With the plotter and n2kd running, connect the drop to the tee chosen from the photos. Mark.
3. Electronics breaker ON while CapnButts records, so every bus device that powers up with it sends its address claim (this is the power cycle; only the boat's devices cycle, CapnButts keeps running). Mark. The Garmin chartplotter does not turn on with boat power (owner, 2026-12-03); other devices may. Wait about 30 s, then meter NET-S to NET-C at the drop end to learn whether the bus is powered with the chartplotter still off, and `census` from the mark to see which devices talk without it.
4. Press the chartplotter's power button. Mark. Wait for it to finish booting; its own address claim and anything it sends (or makes other devices send) follow this mark.
5. `status`, then `census` from the breaker mark: check A1, A2, A3, and who claimed which address before and after the chartplotter came on. If A2 fails, chartplotter off, breaker off, unplug.
6. Run the bus for about 15 minutes at rest: census of everything that sends without motion (GPS fix at rest, depth on a trailer reads nothing or garbage, which is expected). A4, A6, A8, A11, A12 can be checked here; A5, A7, A9, A10 need the water.
7. Meter the helm socket and read the Garmin's voltage (P2, engine off).
8. Transmit test (below), if steps 2 to 5 went cleanly.
9. Chartplotter off, breaker off, unplug the drop, `status`. Leave the drop routed if it can stay on the boat.

**Between the storage session and the outing (at home)**

- CapnButts reports over Remote Control. The home session updates the assumptions table with what held and failed, adds what the census found (devices, PGNs, sources), and adjusts the toolkit and the water plan. Only the water-only questions stay open for the outing.

## Run of the outing

**At the dock (about 15 minutes)**

1. Connect the drop (the wiring is proven by now, so the bus may be on). `status` and `census 2`: same sources as in storage?
2. Meter the socket and read the Garmin's voltage with the engine off, then start the engine with the meter on the socket if a hand is free (P3). Mark. Read both again with the engine running (P2). `census 2` with the engine running (engine data may appear).

**Underway, Lake Washington (about 1.5 hours)**

3. Speed steps on a straight line, about 2 minutes each, with a mark at each: idle, about 5 kn, 10 kn, 15 kn, cruise (21 to 23 kn). `values` from each mark: rates, dropouts, depth at speed, SOG vs captain's speed.
4. Turns: one slow full circle and one turn at cruise, marked. Heading vs COG.
5. Watch the plotter at cruise: lag, jumps, the boat icon on the chart (A10, N6).
6. At any point, a surprise gets a mark and goes on the list.

**Lake Union (about 30 minutes)**

7. Slow run past marinas and moored commercial vessels. `values` for AIS (A7): target count, MMSIs, message types, how the plotter shows them.
8. If time is left: C1 photos.

**Back at the dock**

9. P1 reading: Dell battery level and charge state now vs at the start, any charger warning.
10. `status` one last time; note the raw log files that cover the outing. Disconnect the drop (ignition off).

## Transmit test

Purpose: learn whether our frames are accepted by the boat's bus and get each device's product information, which listen-only cannot request.

Preconditions (all of them): in the storage session, engine off; A1 and A2 held; the census found a free source address; no alarms on the Garmin; the owner says go.

The owner runs the script in a terminal on the Dell. Before each send it shows what it will send and waits for Enter at the Dell keyboard. The owner keeps a hand near the adapter's USB cable. Before step 1 and after step 7, photograph the Garmin's device list (owner, 2026-12-03: a new or lingering entry for our device is acceptable and only documented; how to clear one is a home task).

Steps:

1. Start a separate `candump -L` recording of everything for the test.
2. Choose a free address from the census (one no device used during the power cycle).
3. Switch `can0` from listen-only to normal mode (down, `listen-only off`, up). n2kd reopens by itself. Check the error counters are still zero for 10 s with nothing sent.
4. Send one ISO address claim (PGN 60928) from the chosen address, using the same NAME n2kd's `--claim` builds (unique number 0x0C4EE). Wait 1 s. If any device claims the same address or the error counters move: go to step 6.
5. Send one ISO request (PGN 59904) to all devices for Product Information (126996). Wait 3 s. Then one request for Configuration Information (126998). Wait 3 s. Then one request for address claims (60928), to get NAMEs from devices that stayed powered through the power cycle. Wait 3 s.
6. `listen-only`: back to listen-only, check `status` says LISTEN-ONLY.
7. `census` from the test mark (now in listen-only): which devices answered, decoded product info. Mark.

Abort at any step, straight to step 6: any Garmin alarm, any existing device dropping off the Garmin's list, any error counter rising, bus-off, anything the owner does not like. If step 6 itself fails or is slow, pull the adapter's USB cable.

The frame bytes are generated before the outing from n2kd's own code (`AddressClaim.cpp`) or checked against it, and rehearsed on a virtual bus at the bench session.

## Asks for the captain

A short card for Jenny, agreed at the dock:

- Hold a steady course and speed for about 2 minutes at: idle, 5, 10, 15 kn and cruise. Say when each starts.
- One slow full circle and one turn at cruise.
- A slow pass through Lake Union near moored vessels.
- She can skip any of it. Safety and her comfort come first.

## Before the outing

1. **Backbone photos (owner, in storage).** The home session turns them into a short connection plan: which tee or free port, drop routing to the helm, where the adapter sits. If there is no free port, the plan says which tee to buy.
2. **Bench session (home, no N2K connection).** On CapnButts:
   - The adapter shows up as `can0` (gs_usb) and the installed unit brings it up listen-only at 250 kbit/s.
   - Find the termination switch or jumper and set it OFF.
   - Wire the drop to the terminal per the hookup doc; check pin labels on the board.
   - Copy the toolkit; run every command against a virtual `can0` replaying the test fixtures (vcan recipe as used before), including `tx-test` and `listen-only`.
   - Remote Control from the owner's phone over the hotspot reaches the CapnButts session.
   - Print or save the checklist and the captain's card.
3. **Charge** the Dell and the phone; pack the multimeter, the USB-C cables, the adapter and drop.
4. **Storage session** (above), then the home review.

## After the outing

- At home, the CapnButts session sends its report over Remote Control to the home session (cheekymarine): goals met and missed, the census (sources, devices, PGNs, rates), which assumptions held and failed, surprises with marks, power readings, the list of recording files with sizes and SHA-256.
- Recordings stay on CapnButts. Follow-up analysis runs there on request.
- If the home session needs raw files, they move over the home LAN only, by the method another local session (Cal) has already proven with CapnButts: netcat plus tar, with a SHA256SUMS file inside the stream. CapnButts listens and the WSL dev box connects out (WSL2's default NAT networking blocks inbound connections, so the connection direction is fixed). Compress first (30 to 40 MB instead of 300 to 400 MB). Unencrypted, so home LAN only, never over the hotspot or public Wi-Fi; nothing goes to a public host. On CapnButts, in a folder holding the compressed logs: `sha256sum *.log.gz > SHA256SUMS` then `tar -c *.log.gz SHA256SUMS | nc -l -N 9417`. On the dev box, in a new empty folder: `nc <CapnButts IP> 9417 | tar -x && sha256sum -c SHA256SUMS`. Confirm the IP with `ip -4 addr` first (DHCP may change it).
- The home session turns findings into GitHub issues (no positions, MMSI or serial numbers in them).

## Schedule and build order

The outing is within a week of 2026-12-03 (owner); the storage session comes before it. Build in the order the sessions need, and stop where time runs out; each step is useful on its own:

1. `status`, `mark` and the storage checklist (recording itself already works through n2kd). Enough for a first storage visit.
2. `census`.
3. `tx-test` and `listen-only`, rehearsed on a virtual bus. If not ready for the first storage visit, the test waits for a later one (storage visits are cheap).
4. `values`, including AIS, the water checklist and the captain's card. Needed for the outing only.

The backbone photos come first: if they show no free port, a tee is ordered the same day.

## Calls made by the home session (owner may override)

- `values` decodes with the installed n2kd (`n2kd --replay FILE --stdout --speed 0` over a slice of the raw log) for the PGNs n2kd already handles, and with a small independent Python decoder (from `canboat.json`, fast packets included) for the key ones: position, COG/SOG, heading, depth, AIS position reports. Where both decode the same frames, a mismatch is itself a finding.
- Product information (126996) and address claims (60928) are decoded in Python only; n2kd does not handle them.
- The drop is connected with the bus unpowered, and switching the bus on doubles as the power cycle.
- The storage session takes over everything that does not need the water: power cycle, rest census, transmit test, engine-off voltage. Engine-running checks stay for the outing (no engine runs in storage).
- The 60928 request is part of the planned transmit test.

## Left to the builder

- Toolkit language details, file layout and output format, within the constraints above.
- Exact bench test steps for the vcan rehearsal.
- How `census` estimates bus load.
- The captain's card and checklist layout.
