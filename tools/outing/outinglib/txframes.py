"""Frames for the controlled transmit test, and the checks after each.

The NAME layout follows n2kd buildAddressClaim (n2kd/src/AddressClaim.cpp)
with n2kd's AddressClaimConfig defaults."""
from .logread import LogError, parse_line
from .status import counters_rose

UNIQUE = 0x0C4EE
MANUFACTURER = 2046
FUNCTION = 130
DEVICE_CLASS = 120
INDUSTRY = 4
PRIORITY = 6
LIVE_MIN_S = 10.0  # a baseline source silent this long has dropped
LIVE_FACTOR = 3.0  # ... or 3 x its largest baseline gap, if longer
BASELINE_MIN_FRAMES = 3


def _can_id(pgn, sa, da=0xFF):
    """n2kd makeCanId: PDU1 PGNs carry the destination in PS."""
    ps = da if (pgn >> 8) & 0xFF < 240 else pgn & 0xFF
    return (PRIORITY << 26) | (((pgn >> 16) & 1) << 24) \
        | (((pgn >> 8) & 0xFF) << 16) | (ps << 8) | sa


def _claim_payload():
    v = UNIQUE | (MANUFACTURER << 21) | (FUNCTION << 40) | (1 << 48) \
        | (DEVICE_CLASS << 49) | (INDUSTRY << 60) | (1 << 63)
    return v.to_bytes(8, "little")


def claim_frame(sa):
    return "%08X#%s" % (_can_id(60928, sa), _claim_payload().hex().upper())


def request_frame(sa, pgn):
    return "%08X#%s" % (_can_id(59904, sa), pgn.to_bytes(3, "little")
                        .hex().upper())


def frames(sa):
    return [("address claim", claim_frame(sa)),
            ("request 126996 product info", request_frame(sa, 126996)),
            ("request 126998 config info", request_frame(sa, 126998)),
            ("request 60928 address claims", request_frame(sa, 60928))]


def read_frames(log):
    """Parsed frames of the test log; bad or half-written lines skipped."""
    try:
        with open(log, encoding="ascii", errors="replace") as f:
            lines = f.readlines()
    except OSError as e:
        raise LogError("cannot read test log %s (%s)" % (log, e.strerror))
    return [fr for fr in map(parse_line, lines) if fr is not None]


def baseline_sources(frames, since, until):
    """Sources heard in at least 3 distinct seconds of [since, until],
    each mapped to its largest gap between frames (s). A one-off
    fast-packet burst is not a steady source."""
    times = {}
    for fr in frames:
        if since <= fr.ts <= until:
            times.setdefault(fr.src, []).append(fr.ts)
    out = {}
    for src, ts in sorted(times.items()):
        if len({int(t) for t in ts}) >= BASELINE_MIN_FRAMES:
            ts.sort()
            out[src] = max(b - a for a, b in zip(ts, ts[1:]))
    return out


def dropped(frames, baseline, now):
    """Baseline sources whose newest frame is older than their limit:
    a list of (source, age, limit), age and limit in seconds."""
    newest = {}
    for fr in frames:
        if fr.src in baseline:
            newest[fr.src] = max(fr.ts, newest.get(fr.src, fr.ts))
    out = []
    for src, gap in sorted(baseline.items()):
        limit = max(LIVE_MIN_S, LIVE_FACTOR * gap)
        age = now - newest.get(src, float("-inf"))
        if age > limit:
            out.append((src, age, limit))
    return out


def clock_back(frames, now, slack=1.0):
    """True when now is more than slack seconds older than the newest
    frame: the wall clock stepped back, so ages would read low."""
    newest = max((fr.ts for fr in frames), default=None)
    return newest is not None and now < newest - slack


def txcheck(log, sa, since, baseline, current):
    """Problems after a send; an empty list means go on."""
    problems = []
    ours = _claim_payload()
    for fr in read_frames(log):
        if (fr.ts >= since and fr.pgn == 60928
                and fr.src == sa and fr.data != ours):
            problems.append("address %d claimed by another device: %s"
                            % (sa, fr.data.hex().upper()))
            break
    for k in counters_rose(baseline, current):
        problems.append("%s rose: %d to %d" % (
            k, baseline["counters"].get(k, 0), current["counters"][k]))
    return problems
