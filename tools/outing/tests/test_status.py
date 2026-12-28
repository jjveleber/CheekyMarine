import unittest
from pathlib import Path

from outinglib.status import counters_rose, parse_ip

FIX = Path(__file__).parent / "fixtures"


def load(name):
    return (FIX / name).read_text()


class ParseIpTest(unittest.TestCase):
    def test_listen_only(self):
        d = parse_ip(load("ip-can-listen.json"))
        self.assertEqual(d["kind"], "can")
        self.assertIs(d["listen_only"], True)
        self.assertEqual(d["bitrate"], 250000)
        self.assertEqual(d["state"], "ERROR-ACTIVE")
        self.assertTrue(all(v == 0 for v in d["counters"].values()))
        self.assertEqual(len(d["counters"]), 8)

    def test_errors(self):
        d = parse_ip(load("ip-can-normal-errors.json"))
        self.assertIs(d["listen_only"], False)
        self.assertEqual(d["counters"]["berr_rx"], 12)
        self.assertEqual(d["counters"]["bus_error"], 3)

    def test_vcan(self):
        d = parse_ip(load("ip-vcan.json"))
        self.assertEqual(d["kind"], "vcan")
        self.assertIsNone(d["listen_only"])
        self.assertIsNone(d["bitrate"])
        self.assertIsNone(d["state"])
        self.assertTrue(all(v == 0 for v in d["counters"].values()))

    def test_counters_rose(self):
        a = parse_ip(load("ip-can-listen.json"))
        b = parse_ip(load("ip-can-normal-errors.json"))
        self.assertEqual(counters_rose(a, b), ["berr_rx", "bus_error"])
        self.assertEqual(counters_rose(b, a), [])


if __name__ == "__main__":
    unittest.main()
