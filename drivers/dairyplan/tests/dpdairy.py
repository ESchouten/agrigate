"""A DpDairy.dat as DairyPlan keeps it, made up: in the layout the driver knows (../API.md)."""
import struct

# the three cows of the gate's capture as DairyPlan showed them, one without a responder, one that left
COWS = [dict(number=2119, group=3, responder=43, status=5, inseminations=2, name="BERTHA 4"),
        dict(number=2732, group=3, responder=55, status=4, inseminations=1, name="CLÄRA 2"),
        dict(number=3017, group=3, responder=245),
        dict(number=1080, group=1, status=9),
        dict(),
        dict(number=163, group=1, responder=99, left=45123, name="GONE")]


def dpdairy(cows=COWS, form=7, version=1, record=872, extra=0) -> bytes:
    farm_tables, cow_tables, block, offset = 48, 16, 1024, 64
    start = 0x28 + (farm_tables + cow_tables) * 24
    d = bytearray(start + (len(cows) + 1) * block + extra)
    struct.pack_into("<IHHII", d, 4, form, farm_tables, cow_tables, start, block)
    struct.pack_into("<6I", d, 0x28 + 3 * 24, 872, 1, 0, 200, 1, 0)                      # a farm's table with the same id: not it
    struct.pack_into("<6I", d, 0x28 + (farm_tables + 2) * 24, record, 1, offset, 200, version, 0)
    for i, c in enumerate(cows, 1):
        at = start + i * block + offset
        struct.pack_into("<3I", d, at, c.get("number", 0), c.get("group", 0), c.get("responder", 0))
        struct.pack_into("<H", d, at + 0x10, c.get("status", 0))
        struct.pack_into("<H", d, at + 0x14, c.get("left", 0))
        struct.pack_into("<I", d, at + 0x1C, c.get("inseminations", 0))
        name = c.get("name", "").encode("latin-1")
        d[at + 0x68:at + 0x68 + len(name)] = name
    return bytes(d)
