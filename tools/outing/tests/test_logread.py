import tempfile
import unittest
from pathlib import Path

from outinglib.logread import (LogError, decode_id, parse_line,
                               raw_log_files, read_window)

FIXTURE = (Path(__file__).resolve().parents[3]
           / "n2kd/tests/fixtures/garmin-airmar.log")


def write_log(d, name, tss):
    p = Path(d) / name
    p.write_text("".join(
        "(%d.000000) can0 09F80101#0102030405060708\n" % t for t in tss))
    return p


class LogReadTest(unittest.TestCase):
    def test_decode_pdu2(self):
        self.assertEqual(decode_id(0x09F80101), (2, 129025, 1, 255))

    def test_decode_pdu1(self):
        self.assertEqual(decode_id(0x18EAFFF0), (6, 59904, 0xF0, 255))
        self.assertEqual(decode_id(0x18EA23F0), (6, 59904, 0xF0, 0x23))

    def test_parse_line(self):
        f = parse_line("(1798056000.000000) can0 0DF50B01#0020030000D4FEFF")
        self.assertEqual(f.ts, 1798056000.0)
        self.assertEqual(f.pgn, 128267)
        self.assertEqual(f.src, 1)
        self.assertEqual(f.data, bytes.fromhex("0020030000D4FEFF"))

    def test_bad_lines_skipped(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "n2k-000001-20261203-100000.log"
            p.write_text("(1.0) can0 18EEFF01#05A0\n"
                         "(1.0) can0 18EEFF01#05A\n"
                         "garbage\n"
                         "\n")
            frames, skipped = read_window([p], None, None)
        self.assertEqual(len(frames), 1)
        self.assertEqual(skipped, 2)

    def test_window_across_rotated_files(self):
        with tempfile.TemporaryDirectory() as d:
            a = write_log(d, "n2k-000001-20261203-100000.log", range(1, 6))
            b = write_log(d, "n2k-000002-20261203-100500.log", range(6, 11))
            files = raw_log_files(Path(d))
            self.assertEqual(files, [a, b])
            frames, skipped = read_window(files, 4, 7)
        self.assertEqual([f.ts for f in frames], [4, 5, 6, 7])
        self.assertEqual(skipped, 0)

    def test_sequence_not_name_length(self):
        with tempfile.TemporaryDirectory() as d:
            b = write_log(d, "n2k-000010-20261203-110000.log", [1])
            a = write_log(d, "n2k-000002-20261203-100500.log", [1])
            self.assertEqual(raw_log_files(Path(d)), [a, b])

    def test_missing_dir(self):
        with self.assertRaises(LogError) as cm:
            raw_log_files(Path("/nonexistent"))
        self.assertTrue(
            str(cm.exception).startswith("raw log dir not found:"))

    def test_fixture_counts(self):
        frames, skipped = read_window([FIXTURE], None, None)
        self.assertEqual(len(frames), 6026)
        self.assertEqual(skipped, 0)


if __name__ == "__main__":
    unittest.main()
