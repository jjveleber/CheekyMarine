import contextlib
import io
import json
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

import outing
from outinglib import status

FIX = Path(__file__).parent / "fixtures"


def run(*argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = outing.main(list(argv))
    return rc, out.getvalue()


class CliTest(unittest.TestCase):
    def setUp(self):
        self._d = tempfile.TemporaryDirectory()
        self.addCleanup(self._d.cleanup)
        self.tmp = Path(self._d.name)
        self.raw = self.tmp / "raw"
        self.raw.mkdir()
        now = time.time()
        for i in range(3):
            lines = "".join(
                "(%.6f) can0 19F51200#0102030405060708\n"
                % (now - 100 + i * 10 + j) for j in range(3))
            (self.raw / ("n2k-%06d-20261203-10%02d00.log" % (i + 1, i))
             ).write_text(lines)
        self.marks = str(self.tmp / "marks.jsonl")

    def ip(self, name):
        text = (FIX / name).read_text()
        return mock.patch("outinglib.status.read_ip",
                          side_effect=lambda iface: status.parse_ip(text))

    def args(self, *more):
        return ("--rawlog", str(self.raw), "--marks", self.marks) + more

    def run_status(self, fixture="ip-can-listen.json"):
        with self.ip(fixture), mock.patch(
                "outinglib.status.n2kd_active", return_value="active"):
            return run(*self.args("status"))

    def test_status_vcan(self):
        rc, out = self.run_status("ip-vcan.json")
        self.assertEqual(rc, 0)
        self.assertIn("vcan: no controller state", out)

    def test_status_listen_only(self):
        rc, out = self.run_status()
        self.assertEqual(rc, 0)
        self.assertIn("LISTEN-ONLY", out)
        self.assertIn("250000", out)
        self.assertIn("errors: none", out)
        self.assertIn("n2kd: active", out)
        self.assertIn("n2k-000003-", out)
        self.assertNotIn("WARN", out)

    def test_status_missing_rawlog(self):
        with self.ip("ip-can-listen.json"):
            rc, out = run("--rawlog", "/nonexistent", "status")
        self.assertEqual(rc, 2)
        self.assertTrue(out.startswith("raw log dir not found:"))
        self.assertEqual(len(out.splitlines()), 1)
        self.assertNotIn("Traceback", out)

    def test_status_empty_rawlog(self):
        empty = self.tmp / "empty"
        empty.mkdir()
        with self.ip("ip-can-listen.json"):
            rc, out = run("--rawlog", str(empty), "status")
        self.assertEqual(rc, 2)
        self.assertEqual(len(out.splitlines()), 1)
        self.assertIn("no raw log files", out)

    def test_status_iface_missing(self):
        from outinglib.logread import LogError
        with mock.patch("outinglib.status.read_ip",
                        side_effect=LogError("interface not found: can0")):
            rc, out = run(*self.args("status"))
        self.assertEqual(rc, 2)
        self.assertEqual(out.strip(), "interface not found: can0")

    def test_status_warns_not_listen_only(self):
        rc, out = self.run_status("ip-can-normal-errors.json")
        self.assertEqual(rc, 0)
        self.assertIn("WARN: not listen-only", out)
        self.assertIn("berr_rx 12", out)
        self.assertIn("bus_error 3", out)

    def test_mark_then_marks(self):
        rc, out = run(*self.args("mark", "breaker", "on"))
        self.assertEqual(rc, 0)
        self.assertRegex(out, r"^mark \d\d:\d\d:\d\d breaker on\n$")
        rc, out = run(*self.args("marks"))
        self.assertEqual(rc, 0)
        self.assertRegex(out, r"^\d\d:\d\d:\d\d breaker on\n$")

    def test_keep_copies_open_newest(self):
        dest = self.tmp / "keepdir"
        newest = "n2k-000003-20261203-100200.log"
        rc, out = run(*self.args("keep", "--to", str(dest)))
        self.assertEqual(rc, 0)
        self.assertIn("copied 3 files", out)
        self.assertIn("(newest still open)", out)
        self.assertEqual((dest / newest).read_bytes(),
                         (self.raw / newest).read_bytes())
        rc, out = run(*self.args("keep", "--to", str(dest)))
        self.assertIn("copied 0 files", out)
        with open(self.raw / newest, "a") as f:
            f.write("(1796300000.000000) can0 09F80103#0011223344556677\n")
        rc, out = run(*self.args("keep", "--to", str(dest)))
        self.assertIn("copied 1 files", out)
        self.assertEqual((dest / newest).read_bytes(),
                         (self.raw / newest).read_bytes())

    def test_mark_ago(self):
        before = time.time()
        rc, out = run(*self.args("mark", "--ago", "2", "left", "dock"))
        self.assertEqual(rc, 0)
        self.assertIn("left dock", out)
        t = json.loads(Path(self.marks).read_text())["t"]
        self.assertAlmostEqual(t, before - 120, delta=5)

    def test_mark_ago_refuses_negative(self):
        rc, out = run(*self.args("mark", "--ago", "-1", "x"))
        self.assertNotEqual(rc, 0)
        self.assertFalse(Path(self.marks).exists())

    def test_marks_survives_bad_line(self):
        Path(self.marks).write_text(
            '{"t": 1, "text": "good"}\n{"t": 2, "te', encoding="utf-8")
        rc, out = run(*self.args("marks"))
        self.assertEqual(rc, 0)
        self.assertIn("good", out)
        self.assertNotIn("Traceback", out)

    def test_mark_unwritable(self):
        bad = str(self.tmp / "afile" / "marks.jsonl")
        (self.tmp / "afile").write_text("x")
        rc, out = run("--marks", bad, "mark", "hi")
        self.assertEqual(rc, 2)
        self.assertEqual(len(out.splitlines()), 1)
        self.assertNotIn("Traceback", out)

    def test_keep_failed_copy_not_kept(self):
        dest = self.tmp / "keepdir"

        def short_copy(src, dst, *a, **k):
            Path(dst).write_bytes(b"short")
            raise OSError(28, "No space left on device")

        with mock.patch("outing.shutil.copy2", side_effect=short_copy):
            rc, out = run(*self.args("keep", "--to", str(dest)))
        self.assertEqual(rc, 2)
        self.assertEqual(len(out.splitlines()), 1)
        self.assertEqual([p for p in dest.iterdir()
                          if p.suffix == ".log"], [])
        rc, out = run(*self.args("keep", "--to", str(dest)))
        self.assertIn("copied 3 files", out)
        for p in dest.glob("*.log"):
            self.assertEqual(p.stat().st_size,
                             (self.raw / p.name).stat().st_size)

    def test_keep_replaces_short_file(self):
        dest = self.tmp / "keepdir"
        dest.mkdir()
        (dest / "n2k-000001-20261203-100000.log").write_bytes(b"short")
        rc, out = run(*self.args("keep", "--to", str(dest)))
        self.assertIn("copied 3 files", out)

    def test_keep_missing_rawlog(self):
        rc, out = run("--rawlog", "/nonexistent", "keep")
        self.assertEqual(rc, 2)
        self.assertNotIn("Traceback", out)

    def test_output_width(self):
        for fx in ("ip-can-normal-errors.json", "ip-vcan.json"):
            rc, out = self.run_status(fx)
            for line in out.splitlines():
                self.assertLessEqual(len(line), 72, line)


if __name__ == "__main__":
    unittest.main()
