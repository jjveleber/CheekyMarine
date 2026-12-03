import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import outing
from outinglib import status
from outinglib.pgndb import decode_name
from outinglib.txframes import (claim_frame, frames, request_frame,
                                txcheck)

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

    def txcheck_cli(self, current, log_text):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        log = Path(d.name) / "t.log"
        log.write_text(log_text)
        cur = status.parse_ip((FIX / current).read_text())
        with mock.patch("outinglib.status.read_ip", return_value=cur):
            return self.run_cli(
                "txcheck", "--log", str(log), "--sa", "240",
                "--since", "100",
                "--baseline", str(FIX / "ip-can-listen.json"))

    def test_txcheck_ok(self):
        rc, out = self.txcheck_cli("ip-can-listen.json", "")
        self.assertEqual((rc, out), (0, "txcheck: ok\n"))

    def test_txcheck_problem(self):
        rc, out = self.txcheck_cli("ip-can-normal-errors.json", "")
        self.assertEqual(rc, 1)
        self.assertIn("bus_error", out)
        self.assertNotIn("txcheck: ok", out)

    def test_txcheck_missing_baseline(self):
        rc, out = self.run_cli("txcheck", "--log", "/x", "--sa", "240",
                               "--since", "1", "--baseline", "/nope")
        self.assertEqual(rc, 2)


if __name__ == "__main__":
    unittest.main()
