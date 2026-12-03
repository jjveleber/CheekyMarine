"""Frames for the controlled transmit test, and the checks after each.

The NAME layout follows n2kd buildAddressClaim (n2kd/src/AddressClaim.cpp)
with n2kd's AddressClaimConfig defaults."""
from .logread import LogError, parse_line
from .status import counters_rose

UNIQUE = 0x0C4EE
MANUFACTURER = 2046
FUNCTION = 130
DEVICE_CLASS = 120
INDUSTRY = 4
PRIORITY = 6


def _can_id(pgn, sa, da=0xFF):
    """n2kd makeCanId: PDU1 PGNs carry the destination in PS."""
    ps = da if (pgn >> 8) & 0xFF < 240 else pgn & 0xFF
    return (PRIORITY << 26) | (((pgn >> 16) & 1) << 24) \
        | (((pgn >> 8) & 0xFF) << 16) | (ps << 8) | sa


def _claim_payload():
    v = UNIQUE | (MANUFACTURER << 21) | (FUNCTION << 40) | (1 << 48) \
        | (DEVICE_CLASS << 49) | (INDUSTRY << 60) | (1 << 63)
    return v.to_bytes(8, "little")


def claim_frame(sa):
    return "%08X#%s" % (_can_id(60928, sa), _claim_payload().hex().upper())


def request_frame(sa, pgn):
    return "%08X#%s" % (_can_id(59904, sa), pgn.to_bytes(3, "little")
                        .hex().upper())


def frames(sa):
    return [("address claim", claim_frame(sa)),
            ("request 126996 product info", request_frame(sa, 126996)),
            ("request 126998 config info", request_frame(sa, 126998)),
            ("request 60928 address claims", request_frame(sa, 60928))]


def txcheck(log, sa, since, baseline, current):
    """Problems after a send; an empty list means go on."""
    problems = []
    ours = _claim_payload()
    try:
        with open(log, encoding="ascii", errors="replace") as f:
            lines = f.readlines()
    except OSError as e:
        raise LogError("cannot read test log %s (%s)" % (log, e.strerror))
    for line in lines:
        fr = parse_line(line)
        if (fr is not None and fr.ts >= since and fr.pgn == 60928
                and fr.src == sa and fr.data != ours):
            problems.append("address %d claimed by another device: %s"
                            % (sa, fr.data.hex().upper()))
            break
    for k in counters_rose(baseline, current):
        problems.append("%s rose: %d to %d" % (
            k, baseline["counters"].get(k, 0), current["counters"][k]))
    return problems
