"""Interface state, recording health and the status report."""
import json
import shutil
import subprocess
import time
from pathlib import Path

from outinglib.logread import LogError, latest_ts, parse_line, raw_log_files

CAP_MB = 1000
COUNTERS = ("berr_tx", "berr_rx", "bus_error", "bus_off", "error_passive",
            "restarts", "rx_errors", "rx_dropped")


def parse_ip(json_text):
    """Reduce `ip -j -d -s link show` output to the fields we report."""
    try:
        link = json.loads(json_text)[0]
    except (ValueError, IndexError, TypeError):
        raise LogError("cannot parse ip output")
    info = link.get("linkinfo") or {}
    kind = info.get("info_kind") or "other"
    data = info.get("info_data") or {}
    xs = info.get("info_xstats") or {}
    berr = data.get("berr_counter") or {}
    rx = (link.get("stats64") or {}).get("rx") or {}
    is_can = kind == "can"
    ctrl = data.get("ctrlmode") or []
    return {
        "kind": kind,
        "state": data.get("state"),
        "listen_only": ("LISTEN-ONLY" in ctrl) if is_can else None,
        "bitrate": (data.get("bittiming") or {}).get("bitrate"),
        "counters": {
            "berr_tx": int(berr.get("tx", 0)),
            "berr_rx": int(berr.get("rx", 0)),
            "bus_error": int(xs.get("bus_error", 0)),
            "bus_off": int(xs.get("bus_off", 0)),
            "error_passive": int(xs.get("error_passive", 0)),
            "restarts": int(xs.get("restarts", 0)),
            "rx_errors": int(rx.get("errors", 0)),
            "rx_dropped": int(rx.get("dropped", 0)),
        },
    }


def read_ip(iface):
    try:
        r = subprocess.run(["ip", "-j", "-d", "-s", "link", "show", iface],
                           capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        raise LogError("interface not found: %s" % iface)
    if r.returncode != 0 or not r.stdout.strip():
        raise LogError("interface not found: %s" % iface)
    return parse_ip(r.stdout)


def counters_rose(before, after):
    return [k for k in COUNTERS
            if after["counters"].get(k, 0) > before["counters"].get(k, 0)]


def n2kd_active():
    try:
        r = subprocess.run(["systemctl", "is-active", "n2kd"],
                           capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return "inactive"
    return "active" if r.stdout.strip() == "active" else "inactive"


def require_files(rawdir):
    files = raw_log_files(rawdir)
    if not files:
        raise LogError("no raw log files in %s" % rawdir)
    return files


def recent_bytes(files, seconds=60):
    """Bytes of frame lines in the last `seconds` before the newest frame."""
    newest = latest_ts(files)
    if newest is None:
        return 0
    cutoff = newest - seconds
    total = 0
    for path in reversed(files):
        oldest = None
        try:
            with open(path, encoding="ascii", errors="replace") as f:
                for line in f:
                    fr = parse_line(line)
                    if fr is None:
                        continue
                    if oldest is None:
                        oldest = fr.ts
                    if fr.ts >= cutoff:
                        total += len(line.rstrip("\n")) + 1
        except OSError as e:
            raise LogError("raw log unreadable: %s (%s)"
                           % (path, e.strerror))
        if oldest is not None and oldest < cutoff:
            break
    return total


def _iface_lines(ip):
    if ip["kind"] == "vcan":
        return ["vcan: no controller state"]
    if ip["kind"] != "can":
        return ["iface kind: %s (no controller state)" % ip["kind"]]
    mode = "LISTEN-ONLY" if ip["listen_only"] else "NORMAL"
    lines = ["can: %s, %s, %s bit/s" % (ip["state"], mode, ip["bitrate"])]
    if ip["listen_only"] is False:
        lines.append("WARN: not listen-only")
    return lines


def _counter_lines(ip):
    rose = ["%s %d" % (k, v) for k, v in ip["counters"].items() if v]
    if not rose:
        return ["errors: none"]
    lines, cur = [], "errors:"
    for item in rose:
        if len(cur) + len(item) + 2 > 72:
            lines.append(cur)
            cur = "  "
        cur += " " + item + ","
    lines.append(cur.rstrip(","))
    return lines


def report(rawdir, iface, now=None):
    """Lines of the status report; raises LogError on bad inputs."""
    now = time.time() if now is None else now
    files = require_files(rawdir)
    ip = read_ip(iface)
    lines = _iface_lines(ip) + _counter_lines(ip)
    lines.append("n2kd: %s" % n2kd_active())
    newest = files[-1]
    try:
        size = newest.stat().st_size
        total = sum(p.stat().st_size for p in files)
    except OSError as e:
        raise LogError("raw log unreadable: %s (%s)" % (newest, e.strerror))
    lines.append("newest: %s" % newest.name)
    ts = latest_ts([newest])
    age = "no frames" if ts is None else "%.0f s ago" % (now - ts)
    lines.append("  %.1f MB, last frame %s" % (size / 1e6, age))
    lines.append("raw log dir: %.0f of %d MB" % (total / 1e6, CAP_MB))
    free = shutil.disk_usage(Path(rawdir)).free
    lines.append("disk free: %.1f GB" % (free / 1e9))
    rate = recent_bytes(files) * 60 / 1e6
    lines.append("recording rate: %.1f MB/h" % rate)
    return lines
