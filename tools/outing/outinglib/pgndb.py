"""canboat PGN database: names, fast-packet flags and field decoding."""
import json
from pathlib import Path

from .logread import LogError

_INSTALLED = Path("/opt/cheekymarine/current/n2kd/usr/share/"
                  "cheekymarine/canboat.json")
_DEV = (Path(__file__).resolve().parents[1]
        / "../../third_party/canboat/canboat.json")

_SCALED = ("NUMBER", "DURATION", "TIME", "DATE")
_RAW_INT = ("NUMBER", "MMSI", "DURATION", "DATE", "TIME", "PGN",
            "LOOKUP", "INDIRECT_LOOKUP", "BITLOOKUP", "ADDRESS",
            "FIELD_INDEX", "DECIMAL")
_VARIABLE = ("STRING_LAU", "STRING_LZ", "VARIABLE", "DYNAMIC_FIELD_KEY",
             "DYNAMIC_FIELD_LENGTH", "DYNAMIC_FIELD_VALUE")


def find_pgns(explicit):
    """Path to canboat.json: explicit, installed, then repo copy."""
    cands = [Path(explicit)] if explicit else [_INSTALLED, _DEV]
    for c in cands:
        if c.is_file():
            return c
    raise LogError("canboat.json not found")


def _in_ranges(pgn):
    return (pgn == 61184 or 65280 <= pgn <= 65535 or pgn == 126720
            or 130816 <= pgn <= 131071)


def _text(raw):
    return raw.decode("ascii", errors="replace").rstrip(
        "\x00\xff \t@").replace("�", "")


class PgnDb:
    def __init__(self, data):
        self._pgns = {}
        for p in data["PGNs"]:
            cur = self._pgns.get(p["PGN"])
            if cur is None or (p.get("Complete") and not cur.get("Complete")):
                self._pgns[p["PGN"]] = p
        self._enums = {e["Name"]: {v["Value"]: v["Name"]
                                   for v in e.get("EnumValues", [])}
                       for e in data["LookupEnumerations"]}

    @classmethod
    def load(cls, path):
        try:
            with open(path, encoding="utf-8") as f:
                return cls(json.load(f))
        except (OSError, ValueError, KeyError) as e:
            raise LogError("canboat.json unreadable: %s (%s)" % (path, e))

    def known(self, pgn):
        p = self._pgns.get(pgn)
        return p is not None and not p.get("Fallback")

    def name(self, pgn):
        return self._pgns[pgn]["Description"] if self.known(pgn) \
            else "unknown"

    def is_fast(self, pgn):
        p = self._pgns.get(pgn)
        return p is not None and p.get("Type") == "Fast"

    def is_proprietary(self, pgn):
        return _in_ranges(pgn)

    def manufacturer_name(self, code):
        return self._enums.get("MANUFACTURER_CODE", {}).get(
            code, "code %d" % code)

    def decode(self, pgn, data):
        """Decode leading fixed fields; keyed by canboat field Id."""
        p = self._pgns.get(pgn)
        out = {}
        if p is None:
            return out
        stops = {p[k] for k in p if k.startswith("RepeatingFieldSet")
                 and k.endswith("StartField")}
        for f in p.get("Fields", []):
            ftype = f["FieldType"]
            if (f["Order"] in stops or f.get("BitLengthVariable")
                    or ftype in _VARIABLE or not f.get("BitLength")):
                break
            if ftype in ("RESERVED", "SPARE"):
                continue
            out[f["Id"]] = self._field(f, data)
        return out

    def _field(self, f, data):
        bits, off = f["BitLength"], f["BitOffset"]
        if off + bits > len(data) * 8:
            return None
        if off % 8 == 0 and bits % 8 == 0:
            chunk = data[off // 8:off // 8 + bits // 8]
        else:
            chunk = None
        ftype = f["FieldType"]
        if ftype == "STRING_FIX":
            return _text(chunk) if chunk is not None else None
        if bits > 64:
            return chunk.hex() if chunk is not None else None
        raw = (int.from_bytes(data, "little") >> off) & ((1 << bits) - 1)
        if ftype not in _RAW_INT:
            return raw
        if f.get("Signed") and raw >> (bits - 1):
            raw -= 1 << bits
        if self._missing(f, raw, bits):
            return None
        if ftype == "LOOKUP":
            return self._enums.get(f.get("LookupEnumeration"),
                                   {}).get(raw, raw)
        if ftype in _SCALED:
            res = f.get("Resolution", 1)
            if res == 1 and "Offset" not in f:
                return raw
            return round(raw * res + f.get("Offset", 0), 12)
        return raw

    @staticmethod
    def _missing(f, raw, bits):
        if bits < 2:
            return False
        for k in ("UnknownValue", "ReservedValue", "OutOfRangeValue"):
            if f.get(k) == raw:
                return True
        top = (1 << (bits - 1)) - 1 if f.get("Signed") else (1 << bits) - 1
        return raw == top


def decode_name(data, db=None):
    """Split an ISO address claim NAME (PGN 60928 payload)."""
    v = int.from_bytes(data[:8].ljust(8, b"\xff"), "little")
    mfr = (v >> 21) & 0x7FF
    return {
        "unique": v & 0x1FFFFF,
        "manufacturer": mfr,
        "manufacturer_name": (db.manufacturer_name(mfr) if db
                              else "code %d" % mfr),
        "instance": (v >> 32) & 0xFF,
        "function": (v >> 40) & 0xFF,
        "device_class": (v >> 49) & 0x7F,
        "industry": (v >> 60) & 7,
    }
