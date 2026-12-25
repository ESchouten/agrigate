"""Offline tests: the VC3 driver on the core (core/agrigate.h), fed with captures from a real farm: the
4-channel FTDI adapter of a DairyPlan computer on root hub 1, with an Autoselect 5000 on channel 4.
autoselect.pcap: three cows through the gate, nobody milking. milking.pcap: while milking, the
parlour's recognition (channel 3) and the milking places (1 and 2) talking too, and a USB disk on
the same hub. And through the Python API, which plays a file back or starts USBPcapCMD (here one
made up for the test). Run: python3 drivers/vc3/tests/test_vc3.py"""
import os, stat, struct, sys, tempfile, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Bench, Farm, run, until

CAPTURE = os.path.join(os.path.dirname(__file__), "autoselect.pcap")
MILKING = os.path.join(os.path.dirname(__file__), "milking.pcap")
T0 = 1_797_336_000_000   # ms
GATE = "vc3.1:4"   # root hub 1, channel 4
COWS = ["245", "43", "55"]   # the responders DairyPlan showed for the three cows


def packets(capture):
    """(ms into the capture, the USB packet) for each packet of the capture."""
    data, at = open(capture, "rb").read(), 24
    while at < len(data):
        sec, usec, length, _ = struct.unpack_from("<IIII", data, at)
        yield sec * 1000 + usec // 1000, data[at + 16:at + 16 + length]
        at += 16 + length


def usb(endpoint, said, transfer=3):
    """A USB packet as USBPcap makes it: from device 5 on root hub 1, an FTDI's 2 status bytes before what it read."""
    return struct.pack("<HQIHBHHBBI", 27, 0, 0, 9, 1, 1, 5, endpoint, transfer, 2 + len(said)) + b"\x02\x60" + said


class Bus(Bench):
    def __init__(self, capture=CAPTURE):
        super().__init__({"driver": "vc3"})
        self.opened(T0)
        self.at, self.left = 0, list(packets(capture))

    def hear(self, until=lambda: False):
        """Hands in the capture's packets, up to the end or until `until()`."""
        while self.left and not until():
            self.at, packet = self.left.pop(0)
            self.received(T0 + self.at, packet)
        return self

    def say(self, endpoint, said, transfer=3):
        self.received(T0 + self.at, usb(endpoint, said, transfer))
        return self

    def gates(self, later=0):
        """(whether it is there, its gates as (id, kind, the last cow's responder)) now, or so many ms later."""
        machines = self.machines(T0 + self.at + later)
        return self.source()["online"], [(m["id"], m["kind"], m["animal"] and m["animal"]["responder"]) for m in machines]

    def cows(self):
        return [(machine, responder, round((t - T0) / 1000)) for kind, machine, responder, t in self.events() if kind == "identified"]


def test_a_gate_is_known_by_its_first_cow():
    bus = Bus()
    assert bus.gates() == (False, [])   # nothing captured yet
    assert bus.hear(until=lambda: bus.at > 100).gates() == (True, [])   # the adapter is heard, no cow yet
    assert bus.hear(until=bus.events).gates() == (True, [(GATE, "gate", "245")])
    assert bus.hear().gates() == (True, [(GATE, "gate", "55")])
    assert bus.cows() == [(GATE, r, t) for r, t in zip(COWS, (79, 99, 119))], bus.cows()
    assert not bus.gates(later=11_000)[0]   # the capture stopped


def test_a_cow_at_a_gate_is_out_at_once():
    bus = Bus().hear()
    told = bus.events()
    assert [kind for kind, *_ in told] == ["identified", "visitEnded"] * 3, told
    assert [e[1:] for e in told[::2]] == [e[1:] for e in told[1::2]], told   # the same cow at the same moment


def test_while_milking_only_the_gate_tells_cows():
    """The parlour's recognition sends its own telegrams (the place, then the responder: 14801059,
    15011459000000000725) and DairyPlan answers each one; the gate's cows are 247 (twice, answered)
    and 9816 (18 digits, not answered)."""
    bus = Bus(MILKING).hear()
    assert bus.gates() == (True, [(GATE, "gate", "247")])
    assert bus.cows() == [(GATE, r, t) for r, t in (("247", 7), ("9816", 23), ("247", 54))], bus.cows()
    # what is passed over is in the log, once for each form
    said = [e["message"] or e["animal"]["responder"] for e in bus.get("/api/sources/vc3/log")["entries"] if e["kind"] in ("note", "identified")]
    assert said == ["1:3: telegrams of 8 digits, not a gate's (14801059)", "247", "1:3: telegrams of 20 digits, not a gate's (15011459000000000725)", "9816", "247"], said


def test_other_usb_traffic_and_other_telegrams():
    bus = Bus()
    for packet in (b"", b"Q" * 26, bytes(27) + b"\x07" + b"0245\r"):   # too short; not from a device
        bus.received(T0, packet)
    bus.say(0x81, b"\x070245\r", transfer=1)   # an interrupt transfer
    bus.say(0x82, b"\x070245\r")               # an even endpoint: not the adapter's
    assert bus.gates() == (False, []) and bus.events() == []
    for said in (b"\x070000\r", b"\x0702451\r", b"\x0715024753\r", b"\x070245Q", b"\x07" + b"0245" * 20 + b"\r", b"\x06000000Q", b"0245\r"):
        bus.say(0x83, said)   # no cow; not a gate's length; the parlour's; cut off; too long; DairyPlan's command; no start
    assert bus.gates() == (True, []) and bus.events() == []
    assert [e["message"] for e in bus.get("/api/sources/vc3/log")["entries"] if e["kind"] == "note"][0] == "1:2: a telegram without a responder (0000)"
    bus.say(0x83, b"QS").say(0x83, b"S\x0702").say(0x83, b"45").say(0x83, b"\rQ")   # a telegram over several packets
    assert bus.cows() == [("vc3.1:2", "245", 0)], bus.cows()


def seen(farm):
    return [(e["machine"]["id"], e["animal"]["responder"]) for e in farm.events()["events"] if e["kind"] == "identified"]


def test_python_plays_a_file_back():
    with Farm([{"driver": "vc3", "address": CAPTURE, "name": "Gate"}]) as farm:
        until(lambda: len(seen(farm)) == 3)
        assert seen(farm) == [(GATE, r) for r in COWS]
        gate, = farm.machines()
        assert (gate["id"], gate["name"], gate["kind"], gate["online"]) == (GATE, "Gate", "gate", True)


def test_python_reads_every_root_hub():
    """Without an address: USBPcapCMD is asked for the root hubs and started for each. This one
    has the adapter on hub 2 and nothing on hub 1, and runs until it is stopped."""
    folder = tempfile.mkdtemp()
    with open(os.path.join(folder, "USBPcapCMD"), "w") as f:
        f.write(f"""#!{sys.executable}
import os, sys, time
out = sys.stdout.buffer
if "--extcap-interfaces" in sys.argv:
    print("extcap {{version=1.5.4.0}}")
    for n in (1, 2):
        print("interface {{value=\\\\\\\\.\\\\USBPcap%d}}{{display=USBPcap%d}}" % (n, n))
else:
    assert sys.argv[1:] == ["-d", sys.argv[2], "-A", "-s", "256", "-b", "4096", "-o", "-"], sys.argv
    if sys.argv[2].endswith("2") and not os.path.exists({folder!r} + "/ran"):   # the first time: no administrator
        open({folder!r} + "/ran", "w").close()
        sys.exit("Access is denied.")
    data = bytearray(open({CAPTURE!r}, "rb").read())
    at = 24
    while at < len(data):
        data[at + 16 + 17] = 2   # the packet's root hub
        at += 16 + int.from_bytes(data[at + 8:at + 12], "little")
    out.write(data if sys.argv[2].endswith("2") else data[:24])
    out.flush()
    time.sleep(60)
""")
    os.chmod(f.name, os.stat(f.name).st_mode | stat.S_IEXEC)
    path, os.environ["PATH"] = os.environ["PATH"], folder + os.pathsep + os.environ["PATH"]
    try:
        started, farm = time.time(), Farm([{"driver": "vc3"}])
        why = until(lambda: farm.sources()[0]["message"].partition(": ")[2])   # the capture that stopped says why
        assert why == "USBPcapCMD stopped (\\\\.\\USBPcap2): Access is denied.", why
        farm.refresh()   # it is started again, at once when that is asked
        until(lambda: len(seen(farm)) == 3)
        assert seen(farm) == [("vc3.2:4", r) for r in COWS] and farm.sources()[0]["error"] is None
        farm.close()
        assert time.time() - started < 10   # closing stopped both captures
        os.remove(f.name)
        with Farm([{"driver": "vc3"}]) as farm:   # no USBPcap on this computer
            assert "USBPcap is not installed" in farm.sources()[0]["message"]
    finally:
        os.environ["PATH"] = path


if __name__ == "__main__":
    run(globals())
