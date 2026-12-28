import unittest
from pathlib import Path

from outinglib.fastpacket import Reassembler
from outinglib.logread import Frame, decode_id, parse_line
from tests.test_pgndb import product_info

FIXTURE = (Path(__file__).resolve().parents[3]
           / "n2kd/tests/fixtures/garmin-airmar.log")
PGN = 126996


def frames(payload, src, seq, pgn=PGN):
    """Fast-packet frames for payload."""
    chunks = [payload[:6]]
    rest = payload[6:]
    chunks += [rest[i:i + 7] for i in range(0, len(rest), 7)]
    out = []
    for n, c in enumerate(chunks):
        head = bytes([seq << 5 | n])
        if n == 0:
            head += bytes([len(payload)])
        data = (head + c).ljust(8, b"\xff")
        can_id = (6 << 26) | (pgn << 8) | src
        prio, p, s, dst = decode_id(can_id)
        out.append(Frame(0.0, can_id, data, prio, p, s, dst))
    return out


class FastPacketTest(unittest.TestCase):
    def test_complete(self):
        fs = frames(product_info(), 5, 1)
        self.assertEqual(len(fs), 20)
        r = Reassembler()
        got = [r.feed(f) for f in fs]
        self.assertEqual(got[:-1], [None] * 19)
        self.assertEqual(got[-1], (5, PGN, product_info()))
        self.assertEqual(r.dropped, 0)

    def test_interleaved_sources(self):
        a = frames(product_info(), 5, 1)
        b = frames(product_info(), 9, 2)
        r = Reassembler()
        done = []
        for fa, fb in zip(a, b):
            for f in (fa, fb):
                x = r.feed(f)
                if x:
                    done.append(x)
        self.assertEqual(sorted(d[0] for d in done), [5, 9])
        self.assertTrue(all(d[2] == product_info() for d in done))

    def test_missing_frame(self):
        fs = frames(product_info(), 5, 1)
        del fs[3]
        r = Reassembler()
        self.assertEqual([r.feed(f) for f in fs], [None] * 19)
        self.assertEqual(r.dropped, 1)
        got = [r.feed(f) for f in frames(product_info(), 5, 2)]
        self.assertEqual(got[-1], (5, PGN, product_info()))

    def test_new_start_drops_pending(self):
        r = Reassembler()
        for f in frames(product_info(), 5, 1)[:4]:
            r.feed(f)
        got = [r.feed(f) for f in frames(product_info(), 5, 2)]
        self.assertEqual(r.dropped, 1)
        self.assertEqual(got[-1], (5, PGN, product_info()))

    def test_orphan_frame_ignored(self):
        r = Reassembler()
        self.assertIsNone(r.feed(frames(product_info(), 5, 1)[5]))
        self.assertEqual(r.dropped, 0)

    def test_fixture(self):
        r = Reassembler()
        starts = done = 0
        for line in FIXTURE.read_text().splitlines():
            f = parse_line(line)
            if f is None or f.pgn != 129029:
                continue
            if f.data[0] & 0x1F == 0:
                starts += 1
            if r.feed(f):
                done += 1
        self.assertGreaterEqual(done, 1)
        self.assertLess(r.dropped, starts * 0.1)
