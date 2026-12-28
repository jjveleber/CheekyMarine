"""Value quality: what the bus reports, and a check against n2kd."""
import json
import math
import os
import subprocess
import tempfile
import textwrap
from pathlib import Path

from .fastpacket import Reassembler

KEY_FIELDS = {
    129025: ["latitude", "longitude"],
    129026: ["cog", "sog"],
    127250: ["heading", "variation", "reference"],
    128267: ["depth"],
    128259: ["speedWaterReferenced"],
    126992: ["date", "time"],
    129033: ["date", "time"],
    127508: ["voltage"],
    129029: ["method", "numberOfSvs", "hdop"],
    129038: ["userId", "latitude", "longitude", "sog"],
    129039: ["userId", "latitude", "longitude", "sog"],
}
AIS_PGNS = (129038, 129039, 129794, 129809, 129810)
_CLASS_B = (129039, 129809, 129810)
DEFAULT_N2KD = Path("/opt/cheekymarine/current/n2kd/usr/bin/n2kd")
GAP_S = 2.0
_KN = 1943.84449 / 1000  # knots per m/s
_FT = 3.280839895  # feet per m
_DEG = 180 / math.pi
_NEEDED = set(KEY_FIELDS) | set(AIS_PGNS)


def _payloads(frames, db):
    """Yield (ts, src, pgn, payload); fast packets come back whole."""
    asm = Reassembler()
    for f in sorted(frames, key=lambda f: f.ts):
        if f.pgn not in _NEEDED:
            continue
        if db.is_fast(f.pgn):
            done = asm.feed(f)
            if done:
                yield f.ts, done[0], done[1], done[2]
        else:
            yield f.ts, f.src, f.pgn, f.data


def value_stats(frames, db, window=None):
    """Per (pgn, src, field) stats. With window (start, end), silence
    over GAP_S at either end counts as a gap ("stale" for the end); the
    window starts no earlier than the first frame of any kind."""
    frames = list(frames)
    stats = {}
    seen = {}  # (pgn, src) -> [first ts, last ts, count, gaps, max gap]
    for ts, src, pgn, data in _payloads(frames, db):
        if pgn not in KEY_FIELDS:
            continue
        s = seen.setdefault((pgn, src), [ts, ts, 0, 0, 0.0])
        gap = ts - s[1]
        if s[2] and gap > GAP_S:
            s[3] += 1
            s[4] = max(s[4], gap)
        s[1] = ts
        s[2] += 1
        got = db.decode(pgn, data)
        for field in KEY_FIELDS[pgn]:
            e = stats.setdefault((pgn, src, field), {
                "count": 0, "none_count": 0, "last": None,
                "last_ts": None, "min": None, "max": None})
            e["count"] += 1
            v = got.get(field)
            if v is None:
                e["none_count"] += 1
                continue
            e["last"], e["last_ts"] = v, ts
            if isinstance(v, (int, float)) and not isinstance(v, bool):
                e["min"] = v if e["min"] is None else min(e["min"], v)
                e["max"] = v if e["max"] is None else max(e["max"], v)
    if window is not None and frames:
        start = max(window[0], min(f.ts for f in frames))
        for s in seen.values():
            for gap in (s[0] - start, window[1] - s[1]):
                if gap > GAP_S:
                    s[3] += 1
                    s[4] = max(s[4], gap)
    for (pgn, src, field), e in stats.items():
        first, last, count, gaps, max_gap = seen[(pgn, src)]
        e["hz"] = (count - 1) / (last - first) if last > first else 0.0
        e["gaps"], e["max_gap"] = gaps, max_gap
        e["stale"] = 0.0
        if window is not None and window[1] - last > GAP_S:
            e["stale"] = window[1] - last
    return stats


def ais_summary(frames, db):
    by_pgn = {}
    mmsis = {}  # mmsi -> set of pgns
    for _, _, pgn, data in _payloads(frames, db):
        if pgn not in AIS_PGNS:
            continue
        by_pgn[pgn] = by_pgn.get(pgn, 0) + 1
        uid = db.decode(pgn, data).get("userId")
        if uid is not None:
            mmsis.setdefault(uid, set()).add(pgn)
    return {
        "targets": len(mmsis),
        "by_pgn": by_pgn,
        "class_b": sum(1 for p in mmsis.values() if p <= set(_CLASS_B)),
    }


def n2kd_snapshot(n2kd, slice_log, pgns):
    """Last vessel object n2kd prints for the slice, or None."""
    n2kd = Path(n2kd)
    if not n2kd.is_file():
        print("n2kd not found: %s" % n2kd)
        return None
    with tempfile.TemporaryFile() as out:
        return _run_n2kd(n2kd, slice_log, pgns, out)


def _run_n2kd(n2kd, slice_log, pgns, out):
    try:
        r = subprocess.run(
            [str(n2kd), "--replay", str(slice_log), "--stdout",
             "--speed", "0", "--pgns", str(pgns)],
            stdout=out, stderr=subprocess.DEVNULL, timeout=60)
    except subprocess.TimeoutExpired:
        print("n2kd timed out after 60 s")
        return None
    except OSError as e:
        print("n2kd failed to start: %s" % e.strerror)
        return None
    if r.returncode != 0:
        print("n2kd failed: exit %d" % r.returncode)
        return None
    out.seek(0)
    snap = None
    for line in out:
        if b'"vessel"' in line:
            try:
                obj = json.loads(line)
            except ValueError:
                continue
            if obj.get("type") == "vessel":
                snap = obj
    if snap is None:
        print("n2kd printed no vessel data")
    return snap


def _newest(stats, field):
    best = None
    for (pgn, _, f), e in stats.items():
        if pgn not in AIS_PGNS and f == field and (
                e["last_ts"] is not None) and (
                best is None or e["last_ts"] > best[0]):
            best = (e["last_ts"], e["last"])
    return None if best is None else best[1]


def _angle(a, b):
    d = abs(a - b) % (2 * math.pi)
    return min(d, 2 * math.pi - d)


def cross_check(stats, snap):
    """Mismatches between Python values and an n2kd vessel snapshot."""
    pos = snap.get("pos") or {}
    checks = [
        ("lat", pos.get("lat"), _newest(stats, "latitude"), 1e-5,
         lambda a, b: abs(a - b)),
        ("lon", pos.get("lon"), _newest(stats, "longitude"), 1e-5,
         lambda a, b: abs(a - b)),
        ("sog", snap.get("sog"), _newest(stats, "sog"), 0.05,
         lambda a, b: abs(a - b)),
        ("cog", snap.get("cog"), _newest(stats, "cog"), 0.01, _angle),
        ("heading", snap.get("hdg"), _newest(stats, "heading"), 0.01,
         _angle),
        ("depth", snap.get("depth"), _newest(stats, "depth"), 0.05,
         lambda a, b: abs(a - b)),
    ]
    out = []
    for name, theirs, ours, tol, diff in checks:
        if theirs is None and ours is None:
            continue
        if theirs is None or ours is None:
            out.append("%s: n2kd %s, toolkit %s" % (
                name, "NA" if theirs is None else theirs,
                "NA" if ours is None else ours))
        elif diff(theirs, ours) > tol:
            out.append("%s: n2kd %s, toolkit %s" % (name, theirs, ours))
    return out


def write_slice(frames, path):
    """Write frames as a candump -L file."""
    with open(path, "w", encoding="ascii") as f:
        for fr in sorted(frames, key=lambda f: f.ts):
            f.write("(%.6f) can0 %08X#%s\n"
                    % (fr.ts, fr.can_id, fr.data.hex().upper()))


def _num(v, nd):
    return "%.*f" % (nd, v)


def _show(field, v):
    """(value text, unit text) in human units."""
    if field in ("latitude", "longitude"):
        return _num(v, 5), ""
    if field in ("sog", "speedWaterReferenced"):
        return _num(v * _KN, 1), "kn"
    if field in ("cog", "heading"):
        return _num(v * _DEG % 360, 0), "deg"
    if field == "variation":
        return "%+.1f" % (v * _DEG), "deg"
    if field == "depth":
        return _num(v, 1), "m"
    if field == "voltage":
        return _num(v, 2), "V"
    return (_num(v, 1) if isinstance(v, float) else str(v)), ""


_LABEL = {"latitude": "lat", "longitude": "lon", "speedWaterReferenced":
          "stw", "numberOfSvs": "svs", "heading": "hdg",
          "variation": "var", "reference": "hdg ref"}


def format_values(stats):
    """One line per (pgn, src, field); AIS targets are not listed."""
    out = []
    for (pgn, src, field) in sorted(stats):
        if pgn in AIS_PGNS:
            continue
        e = stats[(pgn, src, field)]
        label = _LABEL.get(field, field)
        if pgn in (126992, 129033):
            label = "%s%s" % (field, "" if pgn == 126992 else "2")
        if e["last"] is None:
            body = "NA"
        else:
            v, u = _show(field, e["last"])
            body = v + u
            if field == "depth":
                body += " %sft" % _num(e["last"] * _FT, 0)
            if e["min"] is not None and e["min"] != e["max"]:
                lo, _ = _show(field, e["min"])
                hi, _ = _show(field, e["max"])
                body += " (%s..%s)" % (lo, hi)
        line = "%-9s s%-3d %s %.1fHz" % (label, src, body, e["hz"])
        tail = ""
        if e["none_count"]:
            tail += " NA %d" % e["none_count"]
        if e["gaps"]:
            tail += " gaps %d (%.0fs)" % (e["gaps"], e["max_gap"])
        if e.get("stale"):
            tail += " stale %.0fs" % e["stale"]
        if len(line + tail) <= 72:
            out.append(line + tail)
        else:  # keep the quality text, move it to its own line
            out += [line[:72], ("    " + tail.strip())[:72]]
    return out


def format_missing(stats):
    """Key PGNs (AIS aside) with no frames in the window."""
    seen = {pgn for pgn, _, _ in stats}
    gone = sorted(p for p in KEY_FIELDS
                  if p not in AIS_PGNS and p not in seen)
    return textwrap.wrap("missing: %s" % (" ".join(map(str, gone))
                                          or "none"),
                         72, subsequent_indent="  ")


def format_ais(summary):
    parts = ["%d:%d" % (p, n) for p, n in sorted(summary["by_pgn"].items())]
    return ["AIS targets %d, class B %d" % (summary["targets"],
                                            summary["class_b"]),
            ("AIS msgs " + " ".join(parts) if parts
             else "AIS msgs none")[:72]]


def temp_slice(frames):
    """Write frames to a temp file; the caller deletes it."""
    fd, name = tempfile.mkstemp(suffix=".log")
    os.close(fd)
    write_slice(frames, name)
    return Path(name)
