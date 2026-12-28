# First Outing NMEA 2000 Toolkit Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A small toolkit, copied onto CapnButts, that lets a live Claude session and Jeremy record, census and check the boat's NMEA 2000 bus in storage and on the water, run one controlled transmit test, and report back.

**Architecture:** One Python CLI (`tools/outing/outing.py`, standard library only) over a small package (`tools/outing/outinglib/`) that reads n2kd's rotating `candump -L` raw logs, decodes PGNs from canboat.json, and prints phone-sized text. Two bash scripts do the root work (mode switch, sends) and are run by Jeremy at the Dell keyboard. Checklists and an analyst brief are Markdown next to the code.

**Tech Stack:** Python 3.12+ standard library (unittest for tests), bash, iproute2 (`ip -j`), can-utils (`cansend`, `candump`), n2kd (installed, for the cross-check).

**Spec:** `docs/superpowers/specs/2026-12-03-first-outing-n2k-design.md`

## Global Constraints

- Python standard library only; nothing is installed on CapnButts (it gets software from releases only). Must run on Python 3.12 (CI, ubuntu-24.04) and 3.14 (CapnButts, Ubuntu 26.04).
- No GPL code or dependencies.
- Default raw log dir: `/var/lib/cheekymarine/rawlog` (files `n2k-NNNNNN-YYYYMMDD-HHMMSS.log`, `candump -L` lines, epoch timestamps from CLOCK_REALTIME, 50 MB each, 20 kept).
- canboat.json search order: `--pgns PATH`, then `/opt/cheekymarine/current/n2kd/usr/share/cheekymarine/canboat.json`, then `../../third_party/canboat/canboat.json` relative to `outing.py` (dev and CI).
- Default interface: `can0`, 250000 bit/s. Listen-only is the default state; only `tx-test.sh` leaves it.
- Transmit NAME is n2kd's: unique number `0x0C4EE`, manufacturer 2046, device function 130, device class 120, industry group 4, instances 0, arbitrary address capable 1, reserved bit 48 set. Claim payload bytes: `EEC4C0FF0082F1C0`.
- Claim priority 6, PGN 60928, DA 255. ISO request priority 6, PGN 59904, DA 255, 3-byte little-endian requested PGN.
- The Claude session never runs `tx-test.sh` or `listen-only.sh` and never answers their prompts. Jeremy runs them with sudo at the Dell.
- Output is plain text, lines at most 72 characters, short enough to read on a phone through Remote Control.
- No positions, MMSIs or serial numbers in anything committed (fixtures in the repo are synthetic or canboat samples).
- Never use an em-dash in any file, output string or commit message. US English.

## Review Focus

1. `can0` is a vcan (bench rehearsal) or has no CAN details: `status` still prints, says "vcan: no controller state", exits 0. Test in Task 2.
2. Raw log dir missing, empty or unreadable, or n2kd stopped: every command prints one clear line and exits 2, no traceback. Tests in Tasks 1 and 2.
3. The newest raw log line is half-written, or a line is garbage: it is skipped and counted, never crashes. Test in Task 1.
4. Fast packets interleaved from two sources on one PGN, or a frame missing: no crash, the incomplete packet is counted as dropped, the other source's packet completes. Test in Task 3.
5. Ctrl-C or any failed command in the middle of `tx-test.sh`: the trap puts `can0` back to listen-only and stops the test recording. Test in Task 5.

---

## File Structure

```
tools/outing/
  outing.py                 CLI entry: status, mark, marks, keep, census, values, frames, txcheck
  outinglib/__init__.py
  outinglib/logread.py      candump -L parsing, CAN id decode, raw log window reading
  outinglib/marks.py        marks.jsonl append/read/lookup
  outinglib/status.py       ip -j parsing, counters, n2kd and disk checks
  outinglib/pgndb.py        canboat.json loading, field decoding, NAME decoding
  outinglib/fastpacket.py   fast-packet reassembly
  outinglib/census.py       per-source census report
  outinglib/values.py       key-value stats and n2kd cross-check
  outinglib/txframes.py     address claim and ISO request frames, txcheck
  listen-only.sh            back to listen-only (sudo)
  tx-test.sh                transmit test (sudo, Enter before each send)
  README.md                 copy to CapnButts, commands
  ANALYST.md                brief for the CapnButts Claude session
  checklists/storage.md
  checklists/water.md
  checklists/captain-card.md
  checklists/bench.md
  tests/test_*.py           unittest, one file per module
  tests/fixtures/           ip -j samples, tiny synthetic logs
```

Tests run with: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v` (from the repo root). Existing fixtures used: `n2kd/tests/fixtures/garmin-airmar.log` (real canboat sample, 6026 frames, timestamps from 0.002 s), `plotter/tests/fixtures/n2k/navigating.log` (synthetic, epoch timestamps 1798056000 to 1798056959).

---

### Task 1: Raw log reading, marks, and CI

**Files:**
- Create: `tools/outing/outinglib/__init__.py`, `tools/outing/outinglib/logread.py`, `tools/outing/outinglib/marks.py`
- Create: `tools/outing/tests/test_logread.py`, `tools/outing/tests/test_marks.py`
- Modify: `.github/workflows/ci.yml` (one step in the `build` job, after "Test")

**Interfaces:**
- Produces:
  - `Frame` (dataclass, frozen): `ts: float`, `can_id: int`, `data: bytes`, `prio: int`, `pgn: int`, `src: int`, `dst: int` (255 for PDU2)
  - `parse_line(line: str) -> Frame | None` (None for blank, comment, malformed)
  - `decode_id(can_id: int) -> tuple[int, int, int, int]` returns `(prio, pgn, src, dst)`
  - `raw_log_files(rawdir: Path) -> list[Path]` sorted by sequence number
  - `read_window(paths: list[Path], start: float | None, end: float | None) -> tuple[list[Frame], int]` returns frames with `start <= ts <= end` and the count of skipped lines
  - `latest_ts(paths: list[Path]) -> float | None`
  - `class LogError(Exception)`: raised for a missing or unreadable dir, message is the one line shown to the user
  - `marks.add(path: Path, text: str, t: float | None = None) -> dict`, `marks.load(path: Path) -> list[dict]` (each `{"t": float, "text": str}`), `marks.find(marks: list[dict], query: str) -> dict` ("last" gives the newest; otherwise the newest whose text contains `query`, case-insensitive; raises `LookupError` listing the 10 newest marks when none match)

- [ ] **Step 1: Write the failing tests**

`test_logread.py`:
- `test_decode_pdu2`: `decode_id(0x09F80101) == (2, 129025, 1, 255)`
- `test_decode_pdu1`: `decode_id(0x18EAFFF0) == (6, 59904, 0xF0, 255)` and `decode_id(0x18EA23F0) == (6, 59904, 0xF0, 0x23)`
- `test_parse_line`: `parse_line("(1798056000.000000) can0 0DF50B01#0020030000D4FEFF")` gives `ts == 1798056000.0`, `pgn == 128267`, `src == 1`, `data == bytes.fromhex("0020030000D4FEFF")`
- `test_bad_lines_skipped`: a temp file with one good line, `"(1.0) can0 18EEFF01#05A0"` cut mid-hex (`"(1.0) can0 18EEFF01#05A"`), `"garbage"`, `""`; `read_window` returns 1 frame and skipped == 2 (blank lines are not counted)
- `test_window_across_rotated_files`: two temp files `n2k-000001-20261203-100000.log` (ts 1..5) and `n2k-000002-20261203-100500.log` (ts 6..10); `read_window(files, 4, 7)` returns ts `[4, 5, 6, 7]`; `raw_log_files` orders by sequence, not by name length (`n2k-000010-...` after `n2k-000002-...`)
- `test_missing_dir`: `raw_log_files(Path("/nonexistent"))` raises `LogError` whose message starts with `"raw log dir not found:"`
- `test_fixture_counts`: `read_window([garmin-airmar.log], None, None)` returns 6026 frames and 0 skipped

`test_marks.py`:
- `test_add_and_find`: add "breaker on" at t=10, "garmin on" at t=20; `find(..., "last")["text"] == "garmin on"`; `find(..., "BREAKER")["t"] == 10`
- `test_find_missing`: `find(..., "cruise")` raises `LookupError` whose message contains `"garmin on"`

- [ ] **Step 2: Run tests to verify they fail**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: FAIL (ImportError: no module `outinglib.logread`)

- [ ] **Step 3: Implement `logread.py` and `marks.py`**

`decode_id` follows n2kd's `makeCanId` in reverse: `prio = (id >> 26) & 7`, `dp = (id >> 24) & 1`, `pf = (id >> 16) & 0xFF`, `ps = (id >> 8) & 0xFF`, `src = id & 0xFF`; PDU1 (`pf < 240`): `pgn = (dp << 16) | (pf << 8)`, `dst = ps`; PDU2: `pgn = (dp << 16) | (pf << 8) | ps`, `dst = 255`. Sequence number for sorting: the digits after `n2k-` up to the next `-`. `read_window` reads files line by line (no whole-file load; files are up to 50 MB). `marks.jsonl` is one JSON object per line, appended with flush.

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: all PASS

- [ ] **Step 5: Add the CI step**

In `.github/workflows/ci.yml`, `build` job, after the "Test" step:

```yaml
      - name: Outing toolkit tests
        run: python3 -m unittest discover -s tools/outing/tests -t tools/outing -v
```

- [ ] **Step 6: Commit**

```bash
git add tools/outing .github/workflows/ci.yml
git commit -m "feat(outing): raw log reading and marks"
```

---

### Task 2: `status`, `mark`, `marks`, `keep` commands

**Files:**
- Create: `tools/outing/outing.py`, `tools/outing/outinglib/status.py`
- Create: `tools/outing/tests/test_status.py`, `tools/outing/tests/test_cli.py`
- Create: `tools/outing/tests/fixtures/ip-can-listen.json`, `ip-can-normal-errors.json`, `ip-vcan.json`

**Interfaces:**
- Consumes: Task 1 `raw_log_files`, `read_window`, `latest_ts`, `LogError`, `marks.*`
- Produces:
  - `parse_ip(json_text: str) -> dict` with keys `kind` ("can", "vcan" or other), `state` (str or None), `listen_only` (bool or None), `bitrate` (int or None), `counters` (dict with `berr_tx`, `berr_rx`, `bus_error`, `bus_off`, `error_passive`, `restarts`, `rx_errors`, `rx_dropped`; values int, missing ones 0)
  - `read_ip(iface: str) -> dict` runs `ip -j -d -s link show IFACE` and returns `parse_ip` of it; raises `LogError("interface not found: IFACE")`
  - `counters_rose(before: dict, after: dict) -> list[str]` names of counters that increased
  - `main(argv: list[str]) -> int` in `outing.py`, subcommands added by later tasks through `outinglib` functions; global options `--rawlog DIR`, `--iface IFACE`, `--marks FILE` (default `marks.jsonl` next to `outing.py`), `--pgns PATH`

Commands:
- `status`: prints interface line (kind, state, LISTEN-ONLY or NORMAL, bitrate), counters (only nonzero ones, or "errors: none"), `n2kd: active|inactive` from `systemctl is-active n2kd`, newest raw log file name, size, age of its newest frame vs wall clock, raw log dir total MB of the 1000 MB cap, free disk GB, and recording rate MB/h from the last 60 s of frames (bytes of their lines). Warns `"WARN: not listen-only"` when `listen_only` is False. For vcan prints `"vcan: no controller state"`. Exit 0, or 2 on `LogError`.
- `mark TEXT...`: appends a mark at wall-clock now, prints `"mark HH:MM:SS TEXT"` (local time).
- `marks`: lists marks, newest last, `HH:MM:SS TEXT`.
- `keep [--to DIR]`: copies raw log files that are not the newest (closed) and not already in DIR (default `keep/` next to `outing.py`); prints count and MB copied.

- [ ] **Step 1: Capture the fixtures**

`ip-vcan.json`: real output of `ip -j -d -s link show vcan0` on the dev box (after `sudo modprobe vcan; sudo ip link add vcan0 type vcan`). The two `can` fixtures are hand-written to iproute2's shape: `[{"ifname":"can0", "linkinfo":{"info_kind":"can","info_data":{"ctrlmode":["LISTEN-ONLY"],"state":"ERROR-ACTIVE","berr_counter":{"tx":0,"rx":0},"bittiming":{"bitrate":250000}},"info_xstats":{"restarts":0,"bus_error":0,"arbitration_lost":0,"error_warning":0,"error_passive":0,"bus_off":0}}, "stats64":{"rx":{"errors":0,"dropped":0}}}]`; the errors one has no `ctrlmode` list entry, `berr_counter.rx` 12, `bus_error` 3. Task 9 replaces them with real adapter captures if the shape differs.

- [ ] **Step 2: Write the failing tests**

`test_status.py`:
- `test_listen_only`: `parse_ip(ip-can-listen.json)` gives `kind == "can"`, `listen_only is True`, `bitrate == 250000`, all counters 0
- `test_errors`: `parse_ip(ip-can-normal-errors.json)` gives `listen_only is False`, `counters["berr_rx"] == 12`, `counters["bus_error"] == 3`
- `test_vcan`: `parse_ip(ip-vcan.json)` gives `kind == "vcan"`, `listen_only is None`, `bitrate is None`
- `test_counters_rose`: listen vs errors gives `["berr_rx", "bus_error"]`

`test_cli.py` (runs `outing.main([...])` with stdout captured, `read_ip` and `systemctl` patched):
- `test_status_vcan`: prints a line containing `"vcan: no controller state"`, returns 0
- `test_status_missing_rawlog`: `--rawlog /nonexistent` prints one line starting `"raw log dir not found:"`, returns 2, no traceback in output
- `test_status_warns_not_listen_only`: with the errors fixture prints `"WARN: not listen-only"`
- `test_mark_then_marks`: `mark breaker on` then `marks` lists `"breaker on"`
- `test_keep_skips_newest`: dir with three raw log files; `keep --to tmp` copies the two older ones; run again copies 0
- `test_output_width`: every line of `status` output is at most 72 characters

- [ ] **Step 3: Run tests to verify they fail**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: FAIL (no module `outinglib.status`)

- [ ] **Step 4: Implement `status.py` and `outing.py`** (argparse subcommands; `outing.py` adds `sys.path` entry for its own directory so it runs from any cwd)

- [ ] **Step 5: Run tests to verify they pass**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: all PASS

- [ ] **Step 6: Commit**

```bash
git add tools/outing
git commit -m "feat(outing): status, mark, marks and keep commands"
```

---

### Task 3: PGN database, field decoding, fast packets

**Files:**
- Create: `tools/outing/outinglib/pgndb.py`, `tools/outing/outinglib/fastpacket.py`
- Create: `tools/outing/tests/test_pgndb.py`, `tools/outing/tests/test_fastpacket.py`

**Interfaces:**
- Consumes: Task 1 `Frame`
- Produces:
  - `find_pgns(explicit: str | None) -> Path` (search order in Global Constraints; raises `LogError("canboat.json not found")`)
  - `class PgnDb`: `PgnDb.load(path: Path)`; `name(pgn: int) -> str` (canboat `Description`, or `"unknown"`); `is_fast(pgn: int) -> bool`; `is_proprietary(pgn: int) -> bool` (ranges 61184, 65280 to 65535, 126720, 130816 to 131071); `known(pgn: int) -> bool`; `decode(pgn: int, data: bytes) -> dict[str, object]` keyed by canboat field `Id`
  - `decode_name(data: bytes) -> dict` for 60928: `unique`, `manufacturer` (code), `manufacturer_name` (canboat `MANUFACTURER_CODE` lookup or `"code N"`), `function`, `device_class`, `instance`, `industry`
  - `class Reassembler`: `feed(f: Frame) -> tuple[int, int, bytes] | None` returns `(src, pgn, payload)` when a fast packet completes; attribute `dropped: int`

Decoding rules for `decode` (fields in canboat order, bit offsets from `BitOffset`, little-endian bit order): `NUMBER`, `MMSI`, `DURATION`, `DATE`, `TIME`, `PGN` and lookup types read the raw integer (`Signed` as two's complement); a raw value of all ones (unsigned) or the max positive (signed) and the `UnknownValue`/`ReservedValue`/`OutOfRangeValue` given in canboat decode to `None`; numbers scale by `Resolution` and add `Offset` when present; `LOOKUP` maps through `LookupEnumerations` to the name, else the int; `STRING_FIX` decodes ASCII, stripping trailing `0x00`, `0xFF`, spaces and `@`. Stop at the first field with a `RepeatingFieldSet` or a variable length; fields past the payload decode to `None`. Other types: the raw int, or hex for fields over 64 bits.

Fast-packet rules: frame 0 has `byte0 = seq << 5 | 0`, `byte1 = total length`, 6 data bytes; frame n has `byte0 = seq << 5 | n`, 7 data bytes. Key by `(src, pgn, seq)`. A frame n that does not follow n-1 drops that packet (`dropped += 1`). A new frame 0 for a key with a pending packet drops the pending one.

- [ ] **Step 1: Write the failing tests**

`test_pgndb.py` (loads `third_party/canboat/canboat.json`):
- `test_names`: `name(128267) == "Water Depth"`, `is_fast(126996) is True`, `is_fast(128267) is False`, `is_proprietary(130820) is True`, `name(1) == "unknown"`
- `test_depth`: `decode(128267, bytes.fromhex("0020030000D4FEFF"))` gives `depth == 8.0` (within 1e-9) and `offset == -0.3` (within 1e-9)
- `test_depth_last`: `bytes.fromhex("C80C150000D4FEFF")` gives `depth == 53.88`
- `test_position`: `decode(129025, bytes.fromhex("1054941CB76C18B7"))` gives `latitude` 47.9482896 and `longitude` -122.3136073 (within 1e-7)
- `test_not_available`: `decode(128267, bytes.fromhex("FFFFFFFFFF0000FF"))` (every 128267 frame in garmin-airmar.log, see its README) gives `depth is None` and `offset == 0.0`
- `test_name`: `decode_name(bytes.fromhex("EEC4C0FF0082F1C0"))` gives `unique == 0x0C4EE`, `manufacturer == 2046`, `function == 130`, `device_class == 120`, `industry == 4`
- `test_product_info`: a 134-byte 126996 payload built in the test (NMEA 2000 version 2100, product code 1234, Model ID `"TEST MODEL"` padded with `0xFF` to 32 bytes, software `"1.0"`, model version `"A"`, serial `"X1"`, certification 1, load equivalency 2) decodes `modelId == "TEST MODEL"` and `productCode == 1234`

`test_fastpacket.py`:
- `test_complete`: the 134-byte payload above split into 20 frames (6 + 19 x 7, padded with 0xFF) from src 5 completes once with that payload
- `test_interleaved_sources`: the same split from src 5 and src 9 interleaved frame by frame both complete
- `test_missing_frame`: drop frame 3; nothing completes, `dropped == 1`, and a following complete packet with the next seq still completes
- `test_fixture`: feeding every 129029 frame of garmin-airmar.log completes at least one packet and `dropped` is under 10% of starts

- [ ] **Step 2: Run tests to verify they fail**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: FAIL (no module `outinglib.pgndb`)

- [ ] **Step 3: Implement `pgndb.py` and `fastpacket.py`**

Field `Id`s are canboat's (checked 2026-12-03: `depth`, `offset`, `latitude`, `longitude`, `modelId`, `productCode`). When a PGN number has several canboat entries (proprietary variants), use the first with `Complete: true`, else the first.

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: all PASS

- [ ] **Step 5: Commit**

```bash
git add tools/outing
git commit -m "feat(outing): canboat field decoding and fast-packet reassembly"
```

---

### Task 4: `census` command

**Files:**
- Create: `tools/outing/outinglib/census.py`
- Create: `tools/outing/tests/test_census.py`
- Modify: `tools/outing/outing.py` (add `census`)

**Interfaces:**
- Consumes: Tasks 1 to 3
- Produces:
  - `N2KD_PGNS: frozenset[int]` = {126992, 127250, 127258, 127488, 128259, 128267, 129025, 129026, 129029, 129038, 129039, 129794, 129809, 129810, 130310, 130311, 130316}
  - `census(frames: list[Frame], db: PgnDb) -> dict` with `seconds` (float), `frames` (int), `load_pct` (float), `sources` (dict src -> {`pgns`: dict pgn -> {`count`, `hz`, `fast`}, `name`: decoded NAME or None, `product`: decoded 126996 dict or None}), `missing_n2kd` (sorted list of N2KD_PGNS not seen), `unknown` (sorted list), `proprietary` (sorted list), `free_address` (int or None), `dropped_fast` (int)
  - `format_census(c: dict, db: PgnDb) -> list[str]`

Command: `census [--minutes N | --since-mark TEXT] [--until-mark TEXT]` (default `--minutes 2`; the window ends at the newest frame in the raw logs, or at `--until-mark`; `--minutes` counts back from the end). Bus load per frame is `(67 + 8 * dlc) * 1.1` bits, summed over the window, divided by `seconds * 250000`. `free_address` is the highest address from 251 down to 128 that no frame in the window used as a source and no 60928 claimed. Output order: window and load line, then one block per source (address in decimal and hex, NAME manufacturer and function, product model and software if seen, then PGNs as `pgn name hz`), then `n2kd PGNs missing`, `unknown`, `proprietary`, `suggested free address`.

- [ ] **Step 1: Write the failing tests**

- `test_fixture_sources`: census of all of garmin-airmar.log has sources including 0x01 and 0x23, both with a decoded `name` (both send 60928 in the fixture), and source 0x23 lists 128267
- `test_rates`: a synthetic list of 129025 frames at 10 Hz over 10 s from src 1 gives `hz` 10.0 (within 0.2)
- `test_load`: 1000 frames of dlc 8 over 1 s gives `load_pct` within 1% of `1000 * (67 + 64) * 1.1 / 250000 * 100`
- `test_missing_and_unknown`: frames for 129025 and a made-up PGN 65000 give 65000 in `proprietary`, and `missing_n2kd` contains 128267
- `test_free_address`: sources 251 and 250 seen gives `free_address == 249`
- `test_product_reassembled`: the 126996 frames from Task 3 inside the window show the model `"TEST MODEL"` in the formatted output
- `test_cli_since_mark`: a mark at t=1798056500 with navigating.log as the raw log dir; `census --since-mark <text>` reports a window of 459 s (within 1 s)
- `test_cli_width`: every output line at most 72 characters

- [ ] **Step 2: Run tests to verify they fail**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: FAIL (no module `outinglib.census`)

- [ ] **Step 3: Implement `census.py` and the `census` subcommand**

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: all PASS

- [ ] **Step 5: Commit**

```bash
git add tools/outing
git commit -m "feat(outing): bus census command"
```

---

### Task 5: Transmit test: frames, `txcheck`, `listen-only.sh`, `tx-test.sh`

**Files:**
- Create: `tools/outing/outinglib/txframes.py`, `tools/outing/listen-only.sh`, `tools/outing/tx-test.sh`
- Create: `tools/outing/tests/test_txframes.py`, `tools/outing/tests/test_txscripts.py`, `tools/outing/tests/shims/{sudo,ip,cansend,candump,systemctl}`
- Modify: `tools/outing/outing.py` (add `frames`, `txcheck`)

**Interfaces:**
- Consumes: Tasks 1 to 4 (`read_ip`, `counters_rose`, `parse_line`, `decode_name`)
- Produces:
  - `claim_frame(sa: int) -> str` and `request_frame(sa: int, pgn: int) -> str`, both in `cansend` syntax `"%08X#HEX"`
  - `frames(sa: int) -> list[tuple[str, str]]`: `[("address claim", claim), ("request 126996 product info", ...), ("request 126998 config info", ...), ("request 60928 address claims", ...)]`
  - `txcheck(log: Path, sa: int, since: float, baseline: dict, current: dict) -> list[str]`: problems found; empty means go on. Problems: a 60928 from `sa` whose payload is not ours (another device took the address), any counter from `counters_rose`
  - CLI: `frames --sa N` prints one `label<TAB>frame` per line; `txcheck --log FILE --sa N --since T --baseline FILE` prints problems, exit 1 if any, else prints `"txcheck: ok"`, exit 0

`listen-only.sh` (no arguments; `IFACE` env, default `can0`): if the interface's kind is vcan, print `"vcan: mode switch skipped"` and exit 0; else `sudo ip link set IFACE down`, `sudo ip link set IFACE type can bitrate 250000 listen-only on`, `sudo ip link set IFACE up`, then confirm `ip -d link show IFACE` contains `LISTEN-ONLY` and print `"can0: LISTEN-ONLY"`; exit 1 with a message if not.

`tx-test.sh SA` (`IFACE` env default `can0`): refuses unless run from a terminal (`[ -t 0 ]`), SA is 128 to 251, and `outing.py status` shows listen-only (or vcan). Then:
1. `outing.py mark "tx-test start"`; start `candump -L IFACE > tx-test-<epoch>.log &`, remember its PID; save `ip -j -d -s link show` as the baseline file.
2. Confirm, then switch to normal mode (down, `listen-only off`, up; skipped on vcan); wait 10 s; `txcheck` with nothing sent.
3. Confirm, then `cansend` the claim; wait 1 s; `txcheck`.
4. Confirm, then each request with a 3 s wait and `txcheck` after each.
5. `outing.py census --since-mark "tx-test start"`.
6. Restore (below), `outing.py mark "tx-test end"`.

Each confirmation prints the step and the exact `cansend` line, then `read -r -p "Enter to send, Ctrl-C to abort "`. Restore runs from `trap ... EXIT INT TERM`: `listen-only.sh`, then `kill` the candump PID and `wait` it, then print the test log path. Any `txcheck` failure prints its problems and exits (the trap restores). No `pgrep` anywhere.

- [ ] **Step 1: Write the failing tests**

`test_txframes.py`:
- `test_claim`: `claim_frame(0xF0) == "18EEFFF0#EEC4C0FF0082F1C0"`
- `test_requests`: `request_frame(0xF0, 126996) == "18EAFFF0#14F001"`, `126998` gives `"18EAFFF0#16F001"`, `60928` gives `"18EAFFF0#00EE00"`
- `test_claim_matches_n2kd_name`: `decode_name` of the claim payload equals n2kd's `AddressClaimConfig` defaults (unique 0x0C4EE, manufacturer 2046, function 130, class 120, industry 4)
- `test_txcheck_contention`: a log with a 60928 from 0xF0 carrying a different payload gives one problem containing `"address 240 claimed by another device"`
- `test_txcheck_own_claim_ok`: our own claim echoed in the log gives no problems
- `test_txcheck_counters`: baseline listen fixture vs errors fixture gives problems naming `berr_rx` and `bus_error`

`test_txscripts.py` (runs the scripts with `PATH` starting at `tests/shims`; the `ip` shim answers from a state file and logs every call; `sudo` shim runs its arguments; `cansend` logs; `candump` shim writes nothing and sleeps until killed; the script under test gets a pseudo-terminal via `pty.spawn`-style helper so `[ -t 0 ]` holds):
- `test_listen_only_can`: `listen-only.sh` logs `ip link set can0 type can bitrate 250000 listen-only on` and prints `"can0: LISTEN-ONLY"`
- `test_listen_only_vcan`: with the vcan state prints `"vcan: mode switch skipped"`, no `ip link set` calls
- `test_full_run`: answering Enter at every prompt, the cansend log holds exactly the four frames from `frames(240)` in order, and the last `ip link set` call contains `listen-only on`
- `test_ctrl_c_restores`: sending SIGINT at the second prompt leaves no cansend calls after the claim, the last `ip link set` call contains `listen-only on`, and the candump shim process is gone
- `test_refuses_bad_sa`: `tx-test.sh 10` exits nonzero before any `ip link set`
- `test_refuses_without_tty`: run with stdin from `/dev/null` exits nonzero before any `ip link set`

- [ ] **Step 2: Run tests to verify they fail**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: FAIL

- [ ] **Step 3: Implement `txframes.py`, the CLI subcommands, the shims and both scripts**

`claim_frame` builds the NAME bit layout of n2kd's `buildAddressClaim` (`n2kd/src/AddressClaim.cpp`) with the Global Constraints values; CAN id from priority, PGN and SA as in n2kd's `makeCanId`. Scripts use `set -euo pipefail`. Paths inside the scripts resolve from the script's own directory.

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v` and `bash -n tools/outing/tx-test.sh tools/outing/listen-only.sh`
Expected: all PASS, no syntax errors

- [ ] **Step 5: Commit**

```bash
git add tools/outing
git commit -m "feat(outing): controlled transmit test and listen-only restore"
```

---

### Task 6: `values` command and n2kd cross-check

**Files:**
- Create: `tools/outing/outinglib/values.py`
- Create: `tools/outing/tests/test_values.py`, `tools/outing/tests/fixtures/n2kd-stdout.jsonl`
- Modify: `tools/outing/outing.py` (add `values`)

**Interfaces:**
- Consumes: Tasks 1 to 4
- Produces:
  - `KEY_FIELDS: dict[int, list[str]]`: 129025 `latitude`, `longitude`; 129026 `cog`, `sog`; 127250 `heading`; 128267 `depth`; 128259 `speedWaterReferenced`; 126992 `date`, `time`; 129033 `date`, `time`; 127508 `voltage`; 129029 `method`, `numberOfSvs`, `hdop`; 129038 and 129039 `userId`, `latitude`, `longitude`, `sog` (canboat Ids, checked 2026-12-03)
  - `value_stats(frames: list[Frame], db: PgnDb) -> dict[tuple[int, int, str], dict]` keyed `(pgn, src, field)` with `count`, `none_count`, `last`, `min`, `max`, `hz`, `gaps` (count of gaps over 2 s between frames of that pgn and src), `max_gap` (s)
  - `ais_summary(frames, db) -> dict`: `targets` (distinct MMSIs), `by_pgn` (pgn -> count), `class_b` (count of MMSIs seen only in 129039/129809/129810)
  - `n2kd_snapshot(n2kd: Path, slice_log: Path, pgns: Path) -> dict | None`: runs `n2kd --replay SLICE --stdout --speed 0 --pgns PGNS`, timeout 60 s, returns the last `"type": "vessel"` object, None if n2kd is missing or fails (prints why)
  - `cross_check(stats, snap) -> list[str]`: mismatches beyond position 1e-5 deg, sog 0.05 m/s, cog and heading 0.01 rad, depth 0.05 m, comparing n2kd's `pos`, `sog`, `cog`, `hdg`, `depth` with the newest value of the corresponding field from any source; a field n2kd has but Python does not, or the reverse, is a mismatch too

Command: `values [--minutes N | --since-mark TEXT] [--until-mark TEXT] [--ais] [--n2kd PATH]` (window rules as `census`). Prints one line per `(pgn, src, field)`: short label, source, last, min to max, Hz, `NA n` when `none_count` > 0, `gaps n (max s)` when gaps > 0. Units shown human: lat/lon degrees, sog and stw knots, cog and heading degrees, depth meters and feet. `--ais` adds the AIS summary. The cross-check writes the window to a temp `candump -L` slice, runs n2kd (default `/opt/cheekymarine/current/n2kd/usr/bin/n2kd`), prints `"n2kd agrees"` or each mismatch.

- [ ] **Step 1: Write the failing tests**

- `test_depth_stats`: navigating.log full window: `(128267, 1, "depth")` has `count == 960` (one per second, 1798056000 to 1798056959), first-frame value 8.0 and last value 53.88, `gaps == 0`
- `test_position_last`: `(129025, 1, "latitude")` `last` equals the decode of the fixture's last 129025 frame
- `test_not_available_counted`: garmin-airmar.log: every 128267 `depth` is None, so `none_count == count` and the formatted line contains `"NA"`
- `test_gap`: synthetic 128267 frames at t = 0, 1, 2, 6, 7 gives `gaps == 1`, `max_gap == 4.0`
- `test_ais_summary`: three synthetic 129039 frames from two MMSIs give `targets == 2`, `class_b == 2`
- `test_cross_check_agrees`: `cross_check` of navigating.log stats against `n2kd-stdout.jsonl` (captured once by running the dev build `n2kd --replay plotter/tests/fixtures/n2k/navigating.log --stdout --speed 0` and keeping the last vessel line) returns `[]`
- `test_cross_check_mismatch`: same with the snapshot depth changed by 1.0 m returns one mismatch naming `depth`
- `test_n2kd_missing`: `n2kd_snapshot(Path("/nonexistent"), ...)` returns None and prints `"n2kd not found"`
- `test_width`: every output line at most 72 characters

- [ ] **Step 2: Run tests to verify they fail**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: FAIL (no module `outinglib.values`)

- [ ] **Step 3: Implement `values.py` and the subcommand**

- [ ] **Step 4: Run tests to verify they pass**

Run: `python3 -m unittest discover -s tools/outing/tests -t tools/outing -v`
Expected: all PASS

- [ ] **Step 5: Commit**

```bash
git add tools/outing
git commit -m "feat(outing): values command with n2kd cross-check"
```

---

### Task 7: README, analyst brief, checklists, captain card

**Files:**
- Create: `tools/outing/README.md`, `tools/outing/ANALYST.md`, `tools/outing/checklists/storage.md`, `water.md`, `captain-card.md`, `bench.md`

Content comes from the spec; each file says which spec section it follows. No new decisions.

- `README.md`: what the toolkit is; how CapnButts gets it (download the repo tarball from GitHub `https://github.com/jjveleber/CheekyMarine/archive/refs/heads/main.tar.gz` into a new empty folder, copy `tools/outing` to `~/outing`); every command with one example; the two sudo scripts are for Jeremy only; where marks, keep and test logs go; privacy (nothing leaves CapnButts except by the home LAN method in the spec's After the outing section).
- `ANALYST.md`: brief for the Claude session on CapnButts. Its role (spec Roles); the assumptions table A1 to A12 with first responses (copied from the spec); the run order for storage and water with the marks to make; rules: never run or answer `tx-test.sh` or `listen-only.sh`, never transmit, summarize output for a phone screen instead of pasting it, mark every surprise, keep a running findings list in `~/outing/findings.md`; the end-of-session report format (spec After the outing: goals met and missed, census, assumptions held and failed, surprises with marks, power readings, files with sizes and SHA-256), sent over Remote Control to the home session `cheekymarine` only when Jeremy says they are home.
- `checklists/storage.md`: spec Storage session steps 1 to 9 as checkboxes, with the `outing.py` command and the mark text for each step, the transmit test preconditions and abort rules, and the photo points (Garmin device list before and after).
- `checklists/water.md`: spec Run of the outing steps with commands and marks.
- `captain-card.md`: spec Asks for the captain, printable on one page.
- `bench.md`: spec Before the outing step 2 as checkboxes, including the vcan rehearsal: the vcan recipe from earlier work (`sudo systemctl mask --runtime cheekymarine-can0.service`, `sudo modprobe vcan`, `sudo ip link add can0 type vcan`, `sudo ip link set can0 up`, `canplayer -l i -I navigating.log`), then every `outing.py` command, `tx-test.sh 240` answered at the keyboard, `listen-only.sh`; capture `ip -j -d -s link show can0` with the real adapter in listen-only mode for Task 9; undo (`sudo ip link del can0`, `sudo systemctl unmask --runtime cheekymarine-can0.service`).

- [ ] **Step 1: Write the six files**
- [ ] **Step 2: Check:** every command named in the files exists in `outing.py --help` or the scripts; `grep -rnP '\x{2014}' tools/outing` prints nothing
- [ ] **Step 3: Commit**

```bash
git add tools/outing
git commit -m "docs(outing): README, analyst brief, checklists and captain card"
```

---

### Task 8: Hookup doc onto main

**Files:**
- Modify: `docs/hardware/laptop-poc-hookup.md` and `.html` from draft PR #49 (branch `worktree-hardware`), in its own hardware PR per the hardware workstream rule (never in this software PR)

- [ ] **Step 1:** After the bench session (Task 9), update the doc with what the real board showed: termination switch or jumper location, terminal silkscreen, `can0` bring-up. Mark the "on arrival" checks done or corrected.
- [ ] **Step 2:** Regenerate the HTML the way the branch did, mark PR #49 ready, one independent review, Jeremy merges.

---

### Task 9: Bench rehearsal on CapnButts

Run through `CapnButts-FirstMate` (SendMessage, ask for ack), with Jeremy at the Dell for anything needing hands or sudo. After this branch merges.

- [ ] **Step 1:** FirstMate downloads and copies the toolkit per README into `~/outing`; `python3 ~/outing/outing.py --help` works.
- [ ] **Step 2:** Jeremy plugs in the adapter (no N2K connection): `status` shows `can`, LISTEN-ONLY, 250000. FirstMate saves `ip -j -d -s link show can0` and sends it back; if its shape differs from the Task 2 fixtures, replace the fixtures and fix `parse_ip` in a follow-up commit with the test updated first.
- [ ] **Step 3:** Jeremy finds the termination setting (OFF) and wires the drop per the hookup doc; notes for Task 8.
- [ ] **Step 4:** vcan rehearsal per `checklists/bench.md`: every command runs; Jeremy runs `tx-test.sh 240` end to end and once with Ctrl-C at the second prompt; `status` shows the vcan line after each.
- [ ] **Step 5:** Remote Control from Jeremy's phone over the hotspot reaches the CapnButts session.
- [ ] **Step 6:** Report on the outcome to Jeremy; the storage session is go when steps 1 to 5 pass.

---

## Build order and cut line

Tasks 1 and 2 are enough for a first storage visit (recording runs through n2kd already). Task 4 next, then Task 5 (if it is not ready, the transmit test moves to a later storage visit), then Task 6 (needed for the water only). Task 7 grows with each: write the storage checklist parts first. Tasks 8 and 9 come after the code merges.
