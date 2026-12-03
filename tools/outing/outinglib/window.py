"""Time window selection shared by commands that read the raw logs."""
import time

from . import marks
from .logread import LogError, latest_ts, read_window
from .status import require_files


def add_window_options(p):
    g = p.add_mutually_exclusive_group()
    g.add_argument("--minutes", type=float, metavar="N",
                   help="last N minutes (default 2)")
    g.add_argument("--since-mark", metavar="TEXT",
                   help="start at the newest mark containing TEXT")
    p.add_argument("--until-mark", metavar="TEXT",
                   help="end at the newest mark containing TEXT")


def _mark_time(path, query):
    try:
        return marks.find(marks.load(path), query)["t"]
    except LookupError as e:
        raise LogError(str(e).replace("\n", " "))
    except OSError as e:
        raise LogError("cannot read marks file %s (%s)"
                       % (path, e.strerror))


def resolve_window(args):
    """Return (frames, start, end) for the window the options select."""
    files = require_files(args.rawlog)
    if args.until_mark:
        end = _mark_time(args.marks, args.until_mark)
    else:
        end = latest_ts(files)
        if end is None:
            raise LogError("no frames in raw logs in %s" % args.rawlog)
    if args.since_mark:
        start = _mark_time(args.marks, args.since_mark)
    else:
        start = end - 60 * (2 if args.minutes is None else args.minutes)
    if start > end:
        if args.since_mark and not args.until_mark:
            raise LogError("no frames since mark '%s' (newest frame %s)"
                           % (args.since_mark,
                              time.strftime("%H:%M:%S",
                                            time.localtime(end))))
        raise LogError("window is empty: start is after end")
    frames, _ = read_window(files, start, end)
    if not frames:
        raise LogError("no frames in the window (%.0f s)" % (end - start))
    return frames, start, end
