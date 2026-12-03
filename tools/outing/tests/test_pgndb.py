import unittest
from pathlib import Path

from outinglib.pgndb import PgnDb, _text, decode_name

CANBOAT = (Path(__file__).resolve().parents[3]
           / "third_party/canboat/canboat.json")


def product_info():
    def s(text, n=32):
        return text.encode("ascii").ljust(n, b"\xff")
    return (int(2100).to_bytes(2, "little") + (1234).to_bytes(2, "little")
            + s("TEST MODEL") + s("1.0") + s("A") + s("X1")
            + bytes([1, 2]))


class TextTest(unittest.TestCase):
    def test_padding_mixes(self):
        self.assertEqual(_text(b"ABC\x00\xff\xff"), "ABC")
        self.assertEqual(_text(b"ABC  \xff\xff"), "ABC")
        self.assertEqual(_text(b"AB@\xff"), "AB")
        self.assertEqual(_text(b"AB@ \x00\xff"), "AB")

    def test_non_ascii_marked(self):
        self.assertEqual(_text(b"Garm\xe9"), "Garm\ufffd")
        self.assertEqual(_text(b"A\xffB"), "A\ufffdB")


class PgnDbTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.db = PgnDb.load(CANBOAT)

    def test_names(self):
        self.assertEqual(self.db.name(128267), "Water Depth")
        self.assertTrue(self.db.is_fast(126996))
        self.assertFalse(self.db.is_fast(128267))
        self.assertTrue(self.db.is_proprietary(130820))
        self.assertEqual(self.db.name(1), "unknown")
        self.assertFalse(self.db.known(1))
        self.assertTrue(self.db.known(128267))

    def test_depth(self):
        d = self.db.decode(128267, bytes.fromhex("0020030000D4FEFF"))
        self.assertAlmostEqual(d["depth"], 8.0, delta=1e-9)
        self.assertAlmostEqual(d["offset"], -0.3, delta=1e-9)

    def test_depth_last(self):
        d = self.db.decode(128267, bytes.fromhex("C80C150000D4FEFF"))
        self.assertAlmostEqual(d["depth"], 53.88, delta=1e-9)

    def test_position(self):
        d = self.db.decode(129025, bytes.fromhex("1054941CB76C18B7"))
        self.assertAlmostEqual(d["latitude"], 47.9482896, delta=1e-7)
        self.assertAlmostEqual(d["longitude"], -122.3136073, delta=1e-7)

    def test_not_available(self):
        d = self.db.decode(128267, bytes.fromhex("FFFFFFFFFF0000FF"))
        self.assertIsNone(d["depth"])
        self.assertEqual(d["offset"], 0.0)

    def test_short_payload(self):
        d = self.db.decode(128267, bytes.fromhex("00200300"))
        self.assertIsNone(d["depth"])
        self.assertIsNone(d["offset"])

    def test_name(self):
        n = decode_name(bytes.fromhex("EEC4C0FF0082F1C0"))
        self.assertEqual(n["unique"], 0x0C4EE)
        self.assertEqual(n["manufacturer"], 2046)
        self.assertEqual(n["manufacturer_name"], "code 2046")
        self.assertEqual(n["function"], 130)
        self.assertEqual(n["device_class"], 120)
        self.assertEqual(n["industry"], 4)
        self.assertEqual(n["instance"], 0)

    def test_product_info(self):
        payload = product_info()
        self.assertEqual(len(payload), 134)
        d = self.db.decode(126996, payload)
        self.assertEqual(d["modelId"], "TEST MODEL")
        self.assertEqual(d["productCode"], 1234)
        self.assertEqual(d["softwareVersionCode"], "1.0")
