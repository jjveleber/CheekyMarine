#!/usr/bin/env python3
"""Outing toolkit: read n2kd raw logs on the boat laptop (stdlib only).

Add a subcommand: write `register_X(sub)` and `run_X(args)` here (or in
outinglib), then add one line to COMMANDS. Subcommands that take a time
window call `add_window_options(parser)`.
"""
import argparse
import json
import os
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from outinglib import (census, marks, pgndb, status, txframes,  # noqa: E402
                       values)
from outinglib.logread import DEFAULT_RAWDIR, LogError  # noqa: E402
from outinglib.window import add_window_options, resolve_window  # noqa: E402


def hms(t):
    return time.strftime("%H:%M:%S", time.localtime(t))


def register_status(sub):
    sub.add_parser("status", help="interface and recording health")


def run_status(args):
    for line in status.report(args.rawlog, args.iface):
        print(line)
    return 0


def register_mark(sub):
    p = sub.add_parser("mark", help="add a timestamped mark")
    p.add_argument("--ago", type=float, default=0.0, metavar="MIN",
                   help="the event was MIN minutes ago")
    p.add_argument("text", nargs="+")


def run_mark(args):
    if not 0 <= args.ago <= 24 * 60:
        raise LogError("--ago must be 0 to 1440 minutes")
    try:
        m = marks.add(args.marks, " ".join(args.text),
                      time.time() - args.ago * 60)
    except OSError as e:
        raise LogError("cannot write marks file %s (%s)"
                       % (args.marks, e.strerror))
    print("mark %s %s" % (hms(m["t"]), m["text"]))
    return 0


def register_marks(sub):
    sub.add_parser("marks", help="list marks, newest last")


def run_marks(args):
    try:
        loaded = marks.load(args.marks)
    except OSError as e:
        raise LogError("cannot read marks file %s (%s)"
                       % (args.marks, e.strerror))
    for m in sorted(loaded, key=lambda m: m["t"]):
        print("%s %s" % (hms(m["t"]), m["text"]))
    return 0


def register_keep(sub):
    p = sub.add_parser("keep", help="copy raw logs aside, newest too")
    p.add_argument("--to", dest="keep_dir", metavar="DIR",
                   default=str(HERE / "keep"))


def run_keep(args):
    files = status.require_files(args.rawlog)
    dest = Path(args.keep_dir)
    try:
        dest.mkdir(parents=True, exist_ok=True)
        count = size = 0
        for p in files:
            target = dest / p.name
            if not (target.is_file()
                    and target.stat().st_size == p.stat().st_size):
                part = target.with_name(target.name + ".part")
                try:
                    shutil.copy2(p, part)
                    os.replace(part, target)
                except OSError:
                    part.unlink(missing_ok=True)
                    raise
                count += 1
                size += p.stat().st_size
    except OSError as e:
        raise LogError("keep failed: %s" % e)
    print("copied %d files, %.1f MB to %s (newest still open)"
          % (count, size / 1e6, dest))
    return 0


def register_census(sub):
    add_window_options(sub.add_parser(
        "census", help="devices on the bus and what they send"))


def run_census(args):
    db = pgndb.PgnDb.load(pgndb.find_pgns(args.pgns))
    frames, start, end = resolve_window(args)
    for line in census.format_census(
            census.census(frames, db, (start, end)), db):
        print(line)
    return 0


def register_values(sub):
    p = sub.add_parser("values", help="value quality and n2kd check")
    add_window_options(p)
    p.add_argument("--ais", action="store_true", help="AIS summary")
    p.add_argument("--n2kd", metavar="PATH",
                   default=str(values.DEFAULT_N2KD))


def run_values(args):
    path = pgndb.find_pgns(args.pgns)
    db = pgndb.PgnDb.load(path)
    frames, start, end = resolve_window(args)
    start = max(start, min(f.ts for f in frames))  # as census does
    stats = values.value_stats(frames, db, (start, end))
    print("%s to %s (%.0f s)" % (hms(start), hms(end), end - start))
    for line in values.format_values(stats) or ["no key values"]:
        print(line)
    for line in values.format_missing(stats):
        print(line)
    if args.ais:
        for line in values.format_ais(values.ais_summary(frames, db)):
            print(line)
    sl = values.temp_slice(frames)
    try:
        snap = values.n2kd_snapshot(Path(args.n2kd), sl, path)
    finally:
        sl.unlink(missing_ok=True)
    if snap is not None:
        bad = values.cross_check(stats, snap)
        print("n2kd mismatches:" if bad else "n2kd agrees")
        for line in bad:
            print("  " + line)
    return 0


def register_frames(sub):
    p = sub.add_parser("frames", help="transmit test frames (cansend)")
    p.add_argument("--sa", type=int, required=True, metavar="N")


def run_frames(args):
    for label, frame in txframes.frames(args.sa):
        print("%s\t%s" % (label, frame))
    return 0


def register_txcheck(sub):
    p = sub.add_parser("txcheck", help="check the bus after a send")
    p.add_argument("--log", required=True, metavar="FILE")
    p.add_argument("--sa", type=int, required=True, metavar="N")
    p.add_argument("--since", type=float, required=True, metavar="T")
    p.add_argument("--baseline", required=True, metavar="FILE")
    p.add_argument("--live", metavar="FILE",
                   help="txbaseline sources: abort if one goes silent")


def read_live(path):
    try:
        text = Path(path).read_text()
    except OSError as e:
        raise LogError("cannot read sources %s (%s)" % (path, e.strerror))
    return {int(k): float(v) for k, v in json.loads(text).items()}


def run_txcheck(args):
    try:
        text = Path(args.baseline).read_text()
    except OSError as e:
        raise LogError("cannot read baseline %s (%s)"
                       % (args.baseline, e.strerror))
    problems = txframes.txcheck(
        Path(args.log), args.sa, args.since, status.parse_ip(text),
        status.read_ip(args.iface))
    if args.live:
        live = read_live(args.live)
        frames = txframes.read_frames(Path(args.log))
        now = time.time()
        if txframes.clock_back(frames, now):
            problems.append("clock stepped back: ages unreliable")
        gone = txframes.dropped(frames, live, now)
        for src, age, limit in gone:
            problems.append("source %d (0x%02X) dropped: silent %.1f s, "
                            "limit %.1f s" % (src, src, age, limit))
        if not gone:
            print("live: all %d baseline sources heard" % len(live))
    for line in problems:
        print(line)
    if problems:
        return 1
    print("txcheck: ok")
    return 0


def register_txbaseline(sub):
    p = sub.add_parser("txbaseline",
                       help="sources heard before the transmit test")
    p.add_argument("--log", required=True, metavar="FILE")
    p.add_argument("--since", type=float, required=True, metavar="T")
    p.add_argument("--until", type=float, required=True, metavar="T")
    p.add_argument("--out", required=True, metavar="FILE")
    p.add_argument("--sa", type=int, metavar="N",
                   help="our address: refuse if heard, never a source")


def run_txbaseline(args):
    frames = txframes.read_frames(Path(args.log))
    if args.sa is not None and any(
            fr.src == args.sa and args.since <= fr.ts <= args.until
            for fr in frames):
        print("address %d (0x%02X) heard in baseline, pick another"
              % (args.sa, args.sa))
        return 1
    found = txframes.baseline_sources(frames, args.since, args.until)
    found.pop(args.sa, None)
    if not found:
        print("baseline: no source heard in %d distinct seconds of %.0f s"
              % (txframes.BASELINE_MIN_FRAMES, args.until - args.since))
        print("bus silent, A1 not met")
        return 1
    try:
        Path(args.out).write_text(json.dumps(
            {str(k): round(v, 3) for k, v in found.items()}) + "\n")
    except OSError as e:
        raise LogError("cannot write sources %s (%s)"
                       % (args.out, e.strerror))
    print("baseline: %d sources" % len(found))
    for src, gap in found.items():
        print("  source %d (0x%02X): largest gap %.1f s" % (src, src, gap))
    return 0


# name -> (register, run); a new subcommand is one line here.
COMMANDS = {
    "status": (register_status, run_status),
    "mark": (register_mark, run_mark),
    "marks": (register_marks, run_marks),
    "keep": (register_keep, run_keep),
    "census": (register_census, run_census),
    "values": (register_values, run_values),
    "frames": (register_frames, run_frames),
    "txcheck": (register_txcheck, run_txcheck),
    "txbaseline": (register_txbaseline, run_txbaseline),
}


def build_parser():
    p = argparse.ArgumentParser(prog="outing.py")
    p.add_argument("--rawlog", default=str(DEFAULT_RAWDIR), metavar="DIR")
    p.add_argument("--iface", default="can0", metavar="IFACE")
    p.add_argument("--marks", default=str(HERE / "marks.jsonl"),
                   metavar="FILE")
    p.add_argument("--pgns", metavar="PATH", help="canboat.json path")
    sub = p.add_subparsers(dest="command", required=True)
    for register, _ in COMMANDS.values():
        register(sub)
    return p


def main(argv):
    args = build_parser().parse_args(argv)
    try:
        return COMMANDS[args.command][1](args)
    except LogError as e:
        print(e)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
