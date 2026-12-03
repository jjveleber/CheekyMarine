"""Timestamped marks kept in a JSON-lines file.

load() skips malformed lines so one bad line never blocks marking."""
import json
import time
from pathlib import Path


def add(path, text, t=None):
    mark = {"t": time.time() if t is None else float(t), "text": text}
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "a", encoding="utf-8") as f:
        f.write(json.dumps(mark) + "\n")
        f.flush()
    return mark


def load(path):
    path = Path(path)
    if not path.exists():
        return []
    out = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            try:
                mark = json.loads(line)
                float(mark["t"])
                str(mark["text"])
            except (ValueError, TypeError, KeyError):
                continue  # half-written or foreign line: skip it
            out.append(mark)
    return out


def find(marks, query):
    """Newest mark, or newest whose text contains query (any case)."""
    ordered = sorted(marks, key=lambda m: m["t"])
    if query == "last":
        if ordered:
            return ordered[-1]
    else:
        q = query.lower()
        for m in reversed(ordered):
            if q in m["text"].lower():
                return m
    recent = ", ".join(repr(m["text"]) for m in reversed(ordered[-10:]))
    raise LookupError("no mark matches %r; newest marks: %s"
                      % (query, recent or "none"))
