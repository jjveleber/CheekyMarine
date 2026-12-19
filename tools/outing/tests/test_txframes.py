import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import outing
from outinglib import status
from outinglib.pgndb import decode_name
from outinglib.logread import parse_line
from outinglib.txframes import (baseline_sources, claim_frame, dropped,
                                clock_back,
                                frames, request_frame, txcheck)

FIX = Path(__file__).parent / "fixtures"
OURS = "18EEFFF0#EEC4C0FF0082F1C0"


def ip(name):
    return status.parse_ip((FIX / name).read_text())


class FramesTest(unittest.TestCase):
    def test_claim(self):
        self.assertEqual(claim_frame(0xF0), OURS)

    def test_requests(self):
        self.assertEqual(request_frame(0xF0, 126996), "18EAFFF0#14F001")
        self.assertEqual(request_frame(0xF0, 126998), "18EAFFF0#16F001")
        self.assertEqual(request_frame(0xF0, 60928), "18EAFFF0#00EE00")

    def test_claim_matches_n2kd_name(self):
        name = decode_name(bytes.fromhex(claim_frame(0xF0).split("#")[1]))
        self.assertEqual(name["unique"], 0x0C4EE)
        self.assertEqual(name["manufacturer"], 2046)
        self.assertEqual(name["function"], 130)
        self.assertEqual(name["device_class"], 120)
        self.assertEqual(name["industry"], 4)

    def test_frames_order(self):
        got = frames(240)
        self.assertEqual([f for _, f in got], [
            OURS, "18EAFFF0#14F001", "18EAFFF0#16F001",
            "18EAFFF0#00EE00"])
        self.assertEqual(got[0][0], "address claim")

    def test_other_sa(self):
        self.assertEqual(claim_frame(0x80), "18EEFF80#EEC4C0FF0082F1C0")


class TxcheckTest(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.log = Path(d.name) / "t.log"
        self.listen = ip("ip-can-listen.json")

    def check(self, text, since=100.0, cur=None):
        self.log.write_text(text)
        return txcheck(self.log, 240, since, self.listen,
                       cur or self.listen)

    def test_contention(self):
        probs = self.check("(101.0) can0 18EEFFF0#0102030405060708\n")
        self.assertEqual(len(probs), 1)
        self.assertIn("address 240 claimed by another device", probs[0])

    def test_own_claim_ok(self):
        self.assertEqual(
            self.check("(101.0) can0 18EEFFF0#EEC4C0FF0082F1C0\n"), [])

    def test_old_frame_ignored(self):
        self.assertEqual(
            self.check("(50.0) can0 18EEFFF0#0102030405060708\n"), [])

    def test_other_source_ignored(self):
        self.assertEqual(
            self.check("(101.0) can0 18EEFF10#0102030405060708\n"), [])

    def test_foreign_claim_after_earlier_check_is_caught(self):
        # since is the start of the test, not the last send
        probs = self.check(
            "(100.5) can0 18EEFFF0#EEC4C0FF0082F1C0\n"
            "(130.0) can0 18EEFFF0#0102030405060708\n", since=100.0)
        self.assertEqual(len(probs), 1)

    def test_counters(self):
        probs = self.check("", cur=ip("ip-can-normal-errors.json"))
        text = "\n".join(probs)
        self.assertIn("berr_rx", text)
        self.assertIn("bus_error", text)


def beat(src, start, end, step):
    """Synthetic frames from one source, every step seconds."""
    out = []
    t = start
    while t <= end + 1e-9:
        out.append(parse_line("(%.3f) can0 09F801%02X#0102030405060708"
                              % (t, src)))
        t += step
    return out


class LiveTest(unittest.TestCase):
    def test_baseline_gap(self):
        fr = beat(0x23, 100.0, 110.0, 1.0)
        base = baseline_sources(fr, 100.0, 130.0)
        self.assertEqual(list(base), [0x23])
        self.assertAlmostEqual(base[0x23], 1.0)

    def test_baseline_ignores_frames_outside_period(self):
        fr = beat(0x23, 90.0, 99.0, 1.0) + beat(0x23, 131.0, 140.0, 1.0)
        self.assertEqual(baseline_sources(fr, 100.0, 130.0), {})

    def test_fewer_than_three_frames_ignored(self):
        fr = beat(0x23, 100.0, 101.0, 1.0) + beat(0x40, 100.0, 102.0, 1.0)
        self.assertEqual(list(baseline_sources(fr, 100.0, 130.0)), [0x40])

    def test_steady_source_ok(self):
        fr = beat(0x23, 100.0, 160.0, 1.0)
        base = baseline_sources(fr, 100.0, 130.0)
        self.assertEqual(dropped(fr, base, 161.0), [])

    def test_silent_source_dropped(self):
        fr = beat(0x23, 100.0, 140.0, 1.0)
        base = baseline_sources(fr, 100.0, 130.0)
        self.assertEqual(dropped(fr, base, 150.5),
                         [(0x23, 10.5, 10.0)])
        self.assertEqual(dropped(fr, base, 149.5), [])

    def test_slow_source_not_falsely_dropped(self):
        # 3 frames 10 s apart: limit is 3 x 10 s, not the 10 s floor
        fr = beat(0x23, 100.0, 120.0, 10.0)
        base = baseline_sources(fr, 100.0, 130.0)
        self.assertEqual(dropped(fr, base, 145.0), [])
        got = dropped(fr, base, 151.0)
        self.assertEqual([(s, lim) for s, _, lim in got], [(0x23, 30.0)])

    def test_only_baseline_sources_checked(self):
        fr = beat(0x23, 100.0, 160.0, 1.0) + beat(0x40, 140.0, 141.0, 0.5)
        base = baseline_sources(fr, 100.0, 130.0)
        self.assertEqual(dropped(fr, base, 161.0), [])


    def test_burst_not_a_baseline_source(self):
        # one fast-packet reply: 20 frames within 20 ms (M4)
        fr = beat(0x23, 100.0, 100.019, 0.001)
        self.assertEqual(baseline_sources(fr, 100.0, 130.0), {})

    def test_clock_back(self):
        fr = beat(0x23, 100.0, 140.0, 1.0)
        self.assertFalse(clock_back(fr, 140.5))
        self.assertFalse(clock_back(fr, 139.5))
        self.assertTrue(clock_back(fr, 138.5))
        self.assertFalse(clock_back([], 1.0))


class CliTest(unittest.TestCase):
    def run_cli(self, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = outing.main(list(argv))
        return rc, out.getvalue()

    def test_frames_cli(self):
        rc, out = self.run_cli("frames", "--sa", "240")
        self.assertEqual(rc, 0)
        lines = out.splitlines()
        self.assertEqual(lines[0], "address claim\t" + OURS)
        self.assertEqual(len(lines), 4)

    def txcheck_cli(self, current, log_text, *extra):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        log = Path(d.name) / "t.log"
        log.write_text(log_text)
        cur = status.parse_ip((FIX / current).read_text())
        with mock.patch("outinglib.status.read_ip", return_value=cur):
            return self.run_cli(
                "txcheck", "--log", str(log), "--sa", "240",
                "--since", "100",
                "--baseline", str(FIX / "ip-can-listen.json"), *extra)

    def test_txcheck_ok(self):
        rc, out = self.txcheck_cli("ip-can-listen.json", "")
        self.assertEqual((rc, out), (0, "txcheck: ok\n"))

    def test_txcheck_problem(self):
        rc, out = self.txcheck_cli("ip-can-normal-errors.json", "")
        self.assertEqual(rc, 1)
        self.assertIn("bus_error", out)
        self.assertNotIn("txcheck: ok", out)

    def test_txcheck_live_dropped(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        live = Path(d.name) / "live.json"
        live.write_text('{"35": 1.0, "64": 1.0}')
        log = "".join("(%.1f) can0 09F801%02X#01\n" % (t, s)
                      for t in (100.0, 101.0, 102.0) for s in (35, 64))
        log += "(115.0) can0 09F80140#01\n"
        with mock.patch("time.time", return_value=120.0):
            rc, out = self.txcheck_cli("ip-can-listen.json", log,
                                       "--live", str(live))
        self.assertEqual(rc, 1)
        self.assertIn("source 35 (0x23) dropped: silent 18.0 s", out)
        self.assertNotIn("source 64", out)
        self.assertTrue(all(len(x) <= 72 for x in out.splitlines()))

    def test_txcheck_live_ok(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        live = Path(d.name) / "live.json"
        live.write_text('{"35": 1.0}')
        with mock.patch("time.time", return_value=105.0):
            rc, out = self.txcheck_cli(
                "ip-can-listen.json", "(101.0) can0 09F80123#01\n",
                "--live", str(live))
        self.assertEqual(rc, 0, out)
        self.assertIn("live: all 1 baseline sources heard", out)
        self.assertTrue(out.endswith("txcheck: ok\n"))

    def baseline_cli(self, log_text, *extra):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        log = Path(d.name) / "t.log"
        log.write_text(log_text)
        out_file = Path(d.name) / "live.json"
        rc, out = self.run_cli("txbaseline", "--log", str(log),
                               "--since", "100", "--until", "130",
                               "--out", str(out_file), *extra)
        return rc, out, out_file

    def test_txbaseline_writes_sources(self):
        log = "".join("(%.1f) can0 09F80123#01\n" % t
                      for t in (101.0, 103.0, 104.0))
        rc, out, f = self.baseline_cli(log)
        self.assertEqual(rc, 0, out)
        self.assertEqual(json.loads(f.read_text()), {"35": 2.0})
        self.assertIn("35 (0x23)", out)
        self.assertTrue(all(len(x) <= 72 for x in out.splitlines()))

    def test_txbaseline_refuses_our_address(self):
        log = "".join("(%.1f) can0 09F801%02X#01\n" % (t, s)
                      for t in (101.0, 102.0, 103.0) for s in (35, 240))
        rc, out, f = self.baseline_cli(log, "--sa", "240")
        self.assertEqual(rc, 1, out)
        self.assertIn("address 240 (0xF0) heard in baseline", out)
        self.assertFalse(f.exists())

    def test_txbaseline_one_frame_from_our_address_refuses(self):
        log = "".join("(%.1f) can0 09F80123#01\n" % t
                      for t in (101.0, 102.0, 103.0))
        log += "(104.0) can0 09F801F0#01\n"
        rc, out, f = self.baseline_cli(log, "--sa", "240")
        self.assertEqual(rc, 1, out)
        self.assertIn("heard in baseline", out)

    def test_txbaseline_leaves_our_address_out(self):
        # frames from SA outside the period: not in the liveness set
        log = "".join("(%.1f) can0 09F801%02X#01\n" % (t, s)
                      for t in (101.0, 102.0, 103.0) for s in (35,))
        log += "".join("(%.1f) can0 09F801F0#01\n" % t
                       for t in (131.0, 132.0, 133.0))
        rc, out, f = self.baseline_cli(log, "--sa", "240")
        self.assertEqual(rc, 0, out)
        self.assertEqual(json.loads(f.read_text()), {"35": 1.0})

    def test_txbaseline_silent_bus(self):
        rc, out, f = self.baseline_cli("(101.0) can0 09F80123#01\n")
        self.assertEqual(rc, 1)
        self.assertIn("bus silent", out)
        self.assertFalse(f.exists())

    def test_txcheck_missing_baseline(self):
        rc, out = self.run_cli("txcheck", "--log", "/x", "--sa", "240",
                               "--since", "1", "--baseline", "/nope")
        self.assertEqual(rc, 2)


if __name__ == "__main__":
    unittest.main()
