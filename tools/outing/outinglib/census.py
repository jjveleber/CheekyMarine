"""Bus census: who is on the NMEA 2000 bus, what they send."""
import textwrap
import time

from .fastpacket import Reassembler
from .pgndb import decode_name

N2KD_PGNS = frozenset([
    126992, 127250, 127258, 127488, 128259, 128267, 129025, 129026,
    129029, 129038, 129039, 129794, 129809, 129810, 130310, 130311,
    130316])
_NAME, _PRODUCT = 60928, 126996


def census(frames, db, window=None):
    """Summarize frames; window is (start, end) or None for the span.
    Rates and load use the part of the window that has data."""
    frames = sorted(frames, key=lambda f: f.ts)
    if window is None:
        window = (frames[0].ts, frames[-1].ts) if frames else (0.0, 0.0)
    if frames:
        window = (max(window[0], frames[0].ts), window[1])
    seconds = max(window[1] - window[0], 0.0)
    sources = {}
    bits = 0.0
    asm = Reassembler()
    for f in frames:
        bits += (67 + 8 * len(f.data)) * 1.1
        s = sources.setdefault(
            f.src, {"pgns": {}, "name": None, "product": None})
        e = s["pgns"].setdefault(f.pgn, {"count": 0, "fast": False})
        if not (db.is_fast(f.pgn) and f.data and f.data[0] & 0x1F):
            e["count"] += 1  # fast packets count once, on frame 0
        if f.pgn == _NAME and len(f.data) >= 8:
            s["name"] = decode_name(f.data, db)
        if db.is_fast(f.pgn):
            e["fast"] = True
            done = asm.feed(f)
            if done and done[1] == _PRODUCT:
                s["product"] = db.decode(_PRODUCT, done[2])
    for s in sources.values():
        for e in s["pgns"].values():
            e["hz"] = e["count"] / seconds if seconds else 0.0
    seen = {p for s in sources.values() for p in s["pgns"]}
    used = set(sources) | {f.dst for f in frames if f.dst != 255}
    return {
        "seconds": seconds,
        "frames": len(frames),
        "start": window[0],
        "end": window[1],
        "load_pct": bits / (seconds * 250000) * 100 if seconds else 0.0,
        "sources": sources,
        "missing_n2kd": sorted(N2KD_PGNS - seen),
        "unknown": sorted(p for p in seen if not db.known(p)
                          and not db.is_proprietary(p)),
        "proprietary": sorted(p for p in seen if db.is_proprietary(p)),
        "free_address": next(
            (a for a in range(251, 127, -1) if a not in used), None),
        "dropped_fast": asm.dropped,
    }


def _clock(t):
    return time.strftime("%H:%M:%S", time.localtime(t))


def _list(label, items):
    text = "%s: %s" % (label, " ".join(str(i) for i in items) or "none")
    return textwrap.wrap(text, 72, subsequent_indent="  ")


def format_census(c, db):
    out = ["%s to %s (%.0f s), %d frames, load %.1f%%"
           % (_clock(c["start"]), _clock(c["end"]), c["seconds"],
              c["frames"], c["load_pct"])]
    if c["dropped_fast"]:
        out.append("dropped fast packets: %d" % c["dropped_fast"])
    for src in sorted(c["sources"]):
        s = c["sources"][src]
        head = "src %d (0x%02X)" % (src, src)
        if s["name"]:
            head += " %s fn %d" % (s["name"]["manufacturer_name"],
                                   s["name"]["function"])
        out.append(head[:72])
        p = s["product"]
        if p:
            out.append(("  model %s, sw %s" % (
                p.get("modelId"), p.get("softwareVersionCode")))[:72])
        for pgn in sorted(s["pgns"]):
            e = s["pgns"][pgn]
            out.append(("  %d %s %.1f Hz" % (pgn, db.name(pgn), e["hz"]))
                       [:72])
    out += _list("n2kd PGNs missing", c["missing_n2kd"])
    out += _list("unknown", c["unknown"])
    out += _list("proprietary", c["proprietary"])
    fa = c["free_address"]
    out.append("suggested free address: %s"
               % ("none" if fa is None else "%d (0x%02X)" % (fa, fa)))
    return out
