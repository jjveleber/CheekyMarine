import contextlib
import io
import shutil
import tempfile
import unittest
from pathlib import Path

import outing
from outinglib import census as cen
from outinglib.logread import Frame, decode_id, parse_line
from outinglib.pgndb import PgnDb
from tests.test_fastpacket import frames as fast_frames
from tests.test_pgndb import CANBOAT, product_info

ROOT = Path(__file__).resolve().parents[3]
GARMIN = ROOT / "n2kd/tests/fixtures/garmin-airmar.log"
NAV = ROOT / "plotter/tests/fixtures/n2k/navigating.log"


def fr(ts, pgn, src, data=b"\x00" * 8):
    can_id = (6 << 26) | (pgn << 8) | src
    if pgn < 0xF000:
        can_id = (6 << 26) | ((pgn >> 8) << 16) | 0xFF00 | src
    prio, p, s, dst = decode_id(can_id)
    return Frame(ts, can_id, data, prio, p, s, dst)


def run(*argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = outing.main(list(argv))
    return rc, out.getvalue()


class CensusTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = PgnDb.load(CANBOAT)

    def test_fixture_sources(self):
        with open(GARMIN) as f:
            fs = [parse_line(x) for x in f]
        c = cen.census([x for x in fs if x], self.db)
        for s in (0x01, 0x23):
            self.assertIn(s, c["sources"])
            self.assertIsNotNone(c["sources"][s]["name"])
        self.assertIn(128267, c["sources"][0x23]["pgns"])

    def test_rates(self):
        fs = [fr(i * 0.1, 129025, 1) for i in range(100)]
        c = cen.census(fs, self.db)
        self.assertAlmostEqual(c["sources"][1]["pgns"][129025]["hz"],
                               10.0, delta=0.2)

    def test_load(self):
        fs = [fr(i / 1000, 129025, 1) for i in range(1000)]
        c = cen.census(fs, self.db)
        want = 1000 * (67 + 64) * 1.1 / 250000 * 100
        self.assertAlmostEqual(c["load_pct"], want, delta=want * 0.01)

    def test_missing_and_unknown(self):
        fs = [fr(0.0, 129025, 1), fr(1.0, 65000, 1), fr(2.0, 65300, 1)]
        c = cen.census(fs, self.db)
        self.assertIn(128267, c["missing_n2kd"])
        self.assertNotIn(129025, c["missing_n2kd"])
        # 65000 is outside canboat's proprietary ranges, so it is
        # "unknown"; 65300 is the proprietary one.
        self.assertIn(65000, c["unknown"])
        self.assertIn(65300, c["proprietary"])

    def test_free_address(self):
        fs = [fr(0.0, 129025, 251), fr(1.0, 129025, 250)]
        self.assertEqual(cen.census(fs, self.db)["free_address"], 249)

    def test_free_address_skips_pdu1_destination(self):
        # 59904 is PDU1: a request from 1 to 251 means 251 is in use.
        can_id = (6 << 26) | (0xEA << 16) | (251 << 8) | 1
        prio, p, s, dst = decode_id(can_id)
        fs = [Frame(0.0, can_id, b"\x00\xEE\x00", prio, p, s, dst),
              fr(1.0, 129025, 250)]
        self.assertEqual(cen.census(fs, self.db)["free_address"], 249)

    def test_fewer_data_than_window(self):
        # 2 minutes of 1 Hz data, 5 minute window: rate over the data.
        fs = [fr(180.0 + i, 129025, 1) for i in range(121)]
        c = cen.census(fs, self.db, (0.0, 300.0))
        self.assertAlmostEqual(c["seconds"], 120.0)
        self.assertAlmostEqual(c["sources"][1]["pgns"][129025]["hz"],
                               121 / 120, delta=0.01)
        want = 121 * (67 + 64) * 1.1 / 250000 * 100 / 120
        self.assertAlmostEqual(c["load_pct"], want, delta=want * 0.01)

    def test_free_address_none(self):
        fs = [fr(i, 129025, a) for i, a in enumerate(range(128, 252))]
        self.assertIsNone(cen.census(fs, self.db)["free_address"])

    def test_product_reassembled(self):
        fs = fast_frames(product_info(), 5, 1)
        fs = [fr(i * 0.01, 126996, 5, f.data) for i, f in enumerate(fs)]
        c = cen.census(fs, self.db)
        text = "\n".join(cen.format_census(c, self.db))
        self.assertIn("TEST MODEL", text)

    def test_product_newest_wins(self):
        old = product_info().replace(b"TEST MODEL", b"OLD MODEL ")
        fs = []
        for t, p in ((0, old), (5, product_info())):
            for i, f in enumerate(fast_frames(p, 5, 1)):
                fs.append(fr(t + i * 0.01, 126996, 5, f.data))
        c = cen.census(fs, self.db)
        self.assertEqual(c["sources"][5]["product"]["modelId"],
                         "TEST MODEL")

    def test_name_newest_wins(self):
        a = bytes.fromhex("05A0BE1C00A0A0C0")
        b = bytes.fromhex("9FB9E310008278C0")
        fs = [fr(0.0, 60928, 7, a), fr(1.0, 60928, 7, b)]
        c = cen.census(fs, self.db)
        self.assertEqual(c["sources"][7]["name"]["unique"],
                         int.from_bytes(b, "little") & 0x1FFFFF)


class CliTest(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.tmp = Path(d.name)
        self.raw = self.tmp / "raw"
        self.raw.mkdir()
        shutil.copy(NAV, self.raw / "n2k-000001-20261203-100000.log")
        self.marks = str(self.tmp / "marks.jsonl")

    def args(self, *more):
        return ("--rawlog", str(self.raw), "--marks", self.marks,
                "--pgns", str(CANBOAT)) + more

    def test_cli_since_mark(self):
        run(*self.args("mark", "start"))
        from outinglib import marks
        marks.add(self.marks, "dock", t=1798056500)
        rc, out = run(*self.args("census", "--since-mark", "dock"))
        self.assertEqual(rc, 0)
        self.assertIn("459 s", out.splitlines()[0])

    def test_cli_width(self):
        rc, out = run(*self.args("census", "--minutes", "5"))
        self.assertEqual(rc, 0)
        for line in out.splitlines():
            self.assertLessEqual(len(line), 72, line)
        self.assertNotIn(chr(0x2014), out)

    def test_mark_not_found(self):
        rc, out = run(*self.args("census", "--since-mark", "nope"))
        self.assertEqual(rc, 2)
        self.assertEqual(len(out.strip().splitlines()), 1)

    def test_empty_window(self):
        from outinglib import marks
        marks.add(self.marks, "late", t=1798059999)
        rc, out = run(*self.args("census", "--since-mark", "late"))
        self.assertEqual(rc, 2)
        self.assertEqual(len(out.strip().splitlines()), 1)
        self.assertIn("no frames since mark 'late' (newest frame ", out)
        self.assertNotIn("start is after end", out)

    def test_both_options_rejected(self):
        with self.assertRaises(SystemExit), \
                contextlib.redirect_stderr(io.StringIO()):
            run(*self.args("census", "--minutes", "1",
                           "--since-mark", "x"))


if __name__ == "__main__":
    unittest.main()
