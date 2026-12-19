import contextlib
import dataclasses
import io
import json
import os
import stat
import tempfile
import unittest
from pathlib import Path

import outing
from outinglib import values
from outinglib.logread import parse_line, read_window
from outinglib.pgndb import PgnDb
from tests.test_census import GARMIN, NAV, fr, run
from tests.test_fastpacket import frames as fast_frames
from tests.test_pgndb import CANBOAT

SNAP = Path(__file__).resolve().parent / "fixtures" / "n2kd-stdout.jsonl"


def load(path):
    return read_window([path], None, None)[0]


def depth(ts):
    # depth 1.00 m, offset 0, range NA (resolution 0.01)
    return fr(ts, 128267, 1, bytes([0, 100, 0, 0, 0, 0, 0xFF, 0xFF]))


def ais(ts, pgn, mmsi, seq):
    payload = bytearray(51)
    payload[1:5] = mmsi.to_bytes(4, "little")
    out = []
    for f in fast_frames(bytes(payload), 7, seq, pgn):
        out.append(dataclasses.replace(f, ts=ts))
    return out


def heading(ts, deg, var_deg, ref):
    # 127250: sid, heading, deviation NA, variation, reference (0 True)
    h = round(deg / 57.29577951308232 / 0.0001)
    v = round(var_deg / 57.29577951308232 / 0.0001) & 0xFFFF
    data = bytes([0]) + h.to_bytes(2, "little") + b"\xff\x7f" \
        + v.to_bytes(2, "little") + bytes([0xFC | ref])
    return fr(ts, 127250, 3, data)


class ValuesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = PgnDb.load(CANBOAT)
        cls.nav = load(NAV)
        cls.stats = values.value_stats(cls.nav, cls.db)

    def test_depth_stats(self):
        e = self.stats[(128267, 1, "depth")]
        self.assertEqual(e["count"], 960)
        self.assertEqual(e["gaps"], 0)
        first = next(f for f in self.nav if f.pgn == 128267)
        self.assertEqual(self.db.decode(128267, first.data)["depth"], 8.0)
        self.assertEqual(e["last"], 53.88)

    def test_position_last(self):
        last = [f for f in self.nav if f.pgn == 129025][-1]
        want = self.db.decode(129025, last.data)["latitude"]
        self.assertEqual(
            self.stats[(129025, 1, "latitude")]["last"], want)

    def test_not_available_counted(self):
        stats = values.value_stats(load(GARMIN), self.db)
        e = stats[(128267, 35, "depth")]
        self.assertEqual(e["none_count"], e["count"])
        self.assertTrue(e["count"] > 0)
        lines = values.format_values(stats)
        self.assertTrue(any("depth" in l and "NA" in l for l in lines))

    def test_gap(self):
        fs = [depth(t) for t in (0, 1, 2, 6, 7)]
        e = values.value_stats(fs, self.db)[(128267, 1, "depth")]
        self.assertEqual(e["gaps"], 1)
        self.assertEqual(e["max_gap"], 4.0)

    def test_trailing_dropout_is_a_gap(self):
        # depth stops 60 s into a 120 s window and never comes back
        fs = [depth(t) for t in range(61)]
        e = values.value_stats(fs, self.db, (0.0, 120.0))[
            (128267, 1, "depth")]
        self.assertEqual(e["gaps"], 1)
        self.assertEqual(e["max_gap"], 60.0)
        self.assertEqual(e["stale"], 60.0)
        line = values.format_values(
            values.value_stats(fs, self.db, (0.0, 120.0)))[0]
        self.assertIn("gaps 1 (60s)", line)
        self.assertIn("stale 60s", line)

    def test_leading_dropout_is_a_gap(self):
        fs = [depth(t) for t in range(30, 61)] + [fr(0.0, 129025, 1)]
        e = values.value_stats(fs, self.db, (0.0, 60.0))[
            (128267, 1, "depth")]
        self.assertEqual(e["gaps"], 1)
        self.assertEqual(e["max_gap"], 30.0)

    def test_window_before_data_is_not_a_gap(self):
        # window opens before the logs start: no leading gap
        fs = [depth(t) for t in range(100, 161)]
        e = values.value_stats(fs, self.db, (0.0, 160.0))[
            (128267, 1, "depth")]
        self.assertEqual(e["gaps"], 0)
        self.assertEqual(e["stale"], 0.0)

    def test_heading_reference_and_variation(self):
        fs = [heading(t, 342.3, 15.4, 0) for t in range(3)]
        lines = values.format_values(values.value_stats(fs, self.db))
        text = "\n".join(lines)
        self.assertIn("hdg ref   s3   True", text)
        self.assertIn("var       s3   +15.4deg", text)
        self.assertIn("hdg       s3   342deg", text)
        west = [heading(t, 90, -3.2, 1) for t in range(3)]
        text = "\n".join(values.format_values(
            values.value_stats(west, self.db)))
        self.assertIn("hdg ref   s3   Magnetic", text)
        self.assertIn("var       s3   -3.2deg", text)

    def test_missing_key_pgns(self):
        fs = [depth(t) for t in range(3)]
        lines = values.format_missing(values.value_stats(fs, self.db))
        text = " ".join(lines)
        self.assertTrue(text.startswith("missing: "))
        for pgn in (129025, 129026, 127250, 128259, 126992):
            self.assertIn(str(pgn), text)
        self.assertNotIn("128267", text)
        for pgn in values.AIS_PGNS:
            self.assertNotIn(str(pgn), text)
        self.assertTrue(all(len(l) <= 72 for l in lines), lines)

    def test_missing_none(self):
        stats = {(p, 1, f[0]): {} for p, f in values.KEY_FIELDS.items()}
        self.assertEqual(values.format_missing(stats), ["missing: none"])

    def test_ais_summary(self):
        fs = (ais(1, 129039, 111111111, 1) + ais(2, 129039, 111111111, 2)
              + ais(3, 129039, 222222222, 3))
        s = values.ais_summary(fs, self.db)
        self.assertEqual(s["targets"], 2)
        self.assertEqual(s["class_b"], 2)
        self.assertEqual(s["by_pgn"], {129039: 3})
        text = "\n".join(values.format_ais(s))
        self.assertNotIn("1111", text)

    def test_ais_not_listed(self):
        fs = ais(1, 129039, 111111111, 1)
        stats = values.value_stats(fs, self.db)
        self.assertEqual(values.format_values(stats), [])

    def test_cross_check_agrees(self):
        snap = json.loads(SNAP.read_text())
        self.assertEqual(values.cross_check(self.stats, snap), [])

    def test_cross_check_mismatch(self):
        snap = json.loads(SNAP.read_text())
        snap["depth"] += 1.0
        bad = values.cross_check(self.stats, snap)
        self.assertEqual(len(bad), 1)
        self.assertIn("depth", bad[0])

    def test_cross_check_one_sided(self):
        snap = json.loads(SNAP.read_text())
        snap["hdg"] = None
        bad = values.cross_check(self.stats, snap)
        self.assertEqual(len(bad), 1)
        self.assertIn("heading", bad[0])

    def test_n2kd_missing(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            got = values.n2kd_snapshot(
                Path("/nonexistent"), Path("x"), CANBOAT)
        self.assertIsNone(got)
        self.assertIn("n2kd not found", out.getvalue())

    def _fake(self, body):
        d = tempfile.mkdtemp()
        self.addCleanup(lambda: __import__("shutil").rmtree(d))
        p = Path(d) / "n2kd"
        p.write_text("#!/bin/sh\n" + body)
        p.chmod(p.stat().st_mode | stat.S_IXUSR)
        return p

    def test_n2kd_snapshot_runs(self):
        fake = self._fake("echo '{\"type\":\"vessel\",\"depth\":1.5}'\n"
                          "echo '{\"type\":\"ais\"}'\n")
        got = values.n2kd_snapshot(fake, Path("x"), CANBOAT)
        self.assertEqual(got["depth"], 1.5)

    def test_n2kd_failure_one_line(self):
        fake = self._fake("exit 3\n")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            got = values.n2kd_snapshot(fake, Path("x"), CANBOAT)
        self.assertIsNone(got)
        self.assertEqual(len(out.getvalue().splitlines()), 1)

    def test_stw_knots(self):
        data = bytes([0, 100, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF])
        fs = [fr(t, 128259, 1, data) for t in (0, 1)]
        stats = values.value_stats(fs, self.db)
        self.assertEqual(
            stats[(128259, 1, "speedWaterReferenced")]["last"], 1.0)
        line = values.format_values(stats)[0]
        self.assertIn("1.9kn", line)

    def test_cross_check_ignores_ais(self):
        def ent(v, ts):
            return {"last": v, "last_ts": ts}
        stats = {
            (129025, 1, "latitude"): ent(47.0, 1),
            (129025, 1, "longitude"): ent(-122.0, 1),
            (129026, 1, "sog"): ent(5.0, 1),
            (129039, 7, "latitude"): ent(10.0, 5),
            (129039, 7, "longitude"): ent(-100.0, 5),
            (129039, 7, "sog"): ent(9.0, 5),
        }
        snap = {"pos": {"lat": 47.0, "lon": -122.0}, "sog": 5.0}
        self.assertEqual(values.cross_check(stats, snap), [])

    def test_long_line_keeps_quality_text(self):
        stats = {(129025, 1, "longitude"): {
            "count": 100, "none_count": 12, "last": -122.44438,
            "last_ts": 1, "min": -122.99999, "max": -122.00001,
            "hz": 10.0, "gaps": 12, "max_gap": 123.0}}
        lines = values.format_values(stats)
        self.assertTrue(len(lines) > 1)
        text = "\n".join(lines)
        self.assertIn("NA 12", text)
        self.assertIn("gaps 12 (123s)", text)
        self.assertTrue(all(len(l) <= 72 for l in lines), lines)

    def test_width(self):
        lines = values.format_values(self.stats)
        stats = values.value_stats(load(GARMIN), self.db)
        lines += values.format_values(stats)
        lines += values.format_ais(values.ais_summary(self.nav, self.db))
        self.assertTrue(lines)
        self.assertTrue(all(len(l) <= 72 for l in lines), lines)

    def test_command(self):
        d = tempfile.mkdtemp()
        self.addCleanup(lambda: __import__("shutil").rmtree(d))
        raw = Path(d) / "n2k-000001-20261203-000000.log"
        raw.write_text(NAV.read_text())
        rc, text = run("--rawlog", d, "--pgns", str(CANBOAT), "values",
                       "--minutes", "20", "--ais", "--n2kd",
                       "/nonexistent")
        self.assertEqual(rc, 0)
        self.assertIn("depth", text)
        self.assertIn("n2kd not found", text)
        self.assertIn("AIS targets", text)
        self.assertIn("missing: ", text)
        self.assertTrue(all(len(l) <= 72 for l in text.splitlines()))
