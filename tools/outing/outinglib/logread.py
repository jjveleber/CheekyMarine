"""Read n2kd raw logs (candump -L lines, rotated files)."""
import re
from dataclasses import dataclass
from pathlib import Path

DEFAULT_RAWDIR = Path("/var/lib/cheekymarine/rawlog")

_LINE = re.compile(
    r"^\((\d+(?:\.\d+)?)\)\s+\S+\s+([0-9A-Fa-f]{8})#([0-9A-Fa-f]*)$")
_FILE = re.compile(r"^n2k-(\d+)-")


class LogError(Exception):
    """Raw log problem; the message is the one line shown to the user."""


@dataclass(frozen=True)
class Frame:
    ts: float
    can_id: int
    data: bytes
    prio: int
    pgn: int
    src: int
    dst: int


def decode_id(can_id):
    """Return (prio, pgn, src, dst) from a 29-bit CAN id."""
    prio = (can_id >> 26) & 7
    dp = (can_id >> 24) & 1
    pf = (can_id >> 16) & 0xFF
    ps = (can_id >> 8) & 0xFF
    src = can_id & 0xFF
    if pf < 240:
        return prio, (dp << 16) | (pf << 8), src, ps
    return prio, (dp << 16) | (pf << 8) | ps, src, 255


def parse_line(line):
    """Parse one candump -L line; None for blank, comment or malformed."""
    m = _LINE.match(line.strip())
    if not m or len(m.group(3)) % 2 or len(m.group(3)) > 16:
        return None
    can_id = int(m.group(2), 16)
    prio, pgn, src, dst = decode_id(can_id)
    return Frame(float(m.group(1)), can_id, bytes.fromhex(m.group(3)),
                 prio, pgn, src, dst)


def raw_log_files(rawdir):
    """Raw log files in rawdir, ordered by sequence number."""
    rawdir = Path(rawdir)
    if not rawdir.is_dir():
        raise LogError("raw log dir not found: %s" % rawdir)
    try:
        names = [p for p in rawdir.iterdir() if _FILE.match(p.name)]
    except OSError as e:
        raise LogError("raw log dir unreadable: %s (%s)"
                       % (rawdir, e.strerror))
    return sorted(names, key=lambda p: int(_FILE.match(p.name).group(1)))


def _lines(path):
    try:
        with open(path, encoding="ascii", errors="replace") as f:
            yield from f
    except OSError as e:
        raise LogError("raw log unreadable: %s (%s)" % (path, e.strerror))


def read_window(paths, start, end):
    """Frames with start <= ts <= end, and the count of skipped lines.

    Blank and comment lines are ignored; malformed lines are counted.
    """
    frames = []
    skipped = 0
    for path in paths:
        for line in _lines(path):
            text = line.strip()
            if not text or text.startswith("#"):
                continue
            f = parse_line(text)
            if f is None:
                skipped += 1
            elif ((start is None or f.ts >= start)
                  and (end is None or f.ts <= end)):
                frames.append(f)
    return frames, skipped


def latest_ts(paths):
    """Timestamp of the newest parsable frame, or None."""
    for path in reversed(list(paths)):
        newest = None
        for line in _lines(path):
            f = parse_line(line)
            if f is not None:
                newest = f.ts
        if newest is not None:
            return newest
    return None
