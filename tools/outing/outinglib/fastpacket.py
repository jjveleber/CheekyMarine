"""NMEA 2000 fast-packet reassembly from CAN frames."""


class Reassembler:
    """Feed frames in time order; complete packets come back whole."""

    def __init__(self):
        self.dropped = 0
        # (src, pgn, seq) -> [total length, bytearray, next frame number]
        self._pending = {}

    def feed(self, f):
        """Return (src, pgn, payload) when a packet completes, else None."""
        if not f.data:
            return None
        seq, n = f.data[0] >> 5, f.data[0] & 0x1F
        key = (f.src, f.pgn, seq)
        if n == 0:
            if len(f.data) < 2:
                return None
            for k in [k for k in self._pending if k[:2] == key[:2]]:
                del self._pending[k]
                self.dropped += 1
            self._pending[key] = [f.data[1], bytearray(f.data[2:]), 1]
        else:
            p = self._pending.get(key)
            if p is None:
                return None
            if n != p[2]:
                del self._pending[key]
                self.dropped += 1
                return None
            p[1].extend(f.data[1:])
            p[2] += 1
        total, buf, _ = self._pending[key]
        if len(buf) >= total:
            del self._pending[key]
            return f.src, f.pgn, bytes(buf[:total])
        return None
