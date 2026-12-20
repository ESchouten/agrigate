"""Offline tests: the VC3 driver through the C API (core/session_c.h, identity_c.h), fed with
captures from a real farm: the 4-channel FTDI adapter of a DairyPlan computer on root hub 1, with
an Autoselect 5000 on channel 4. autoselect.pcap: three cows through the gate, nobody milking.
milking.pcap: while milking, the parlour's recognition (channel 3) and the milking places (1 and 2)
talking too, and a USB disk on the same hub. And through the Python API, which plays a file back
or starts USBPcapCMD (here one made up for the test).
Run: python3 drivers/vc3/tests/test_vc3.py"""
import json, os, stat, struct, sys, tempfile, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Session, SessionError, run  # noqa: builds the library and points the Python API at it
from agrigate import session as host
from agrigate.core import text
from agrigate.session import OK, UNREACHABLE, _lib

CAPTURE = os.path.join(os.path.dirname(__file__), "autoselect.pcap")
MILKING = os.path.join(os.path.dirname(__file__), "milking.pcap")
T0 = 1_797_336_000_000   # ms
GATE = "1:4"   # root hub 1, channel 4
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


class Bus:
    def __init__(self, capture=CAPTURE):
        self.L, self.at = _lib(), 0
        self.s = self.L.session_open(b"vc3", b"", b"", b"")
        self.left = list(packets(capture))

    def hear(self, until=lambda: False):
        """Hands in the capture's packets, up to the end or until `until()`."""
        while self.left and not until():
            self.at, packet = self.left.pop(0)
            self.L.session_incoming(self.s, packet, len(packet), T0 + self.at)
        return self

    def say(self, endpoint, said, transfer=3):
        packet = usb(endpoint, said, transfer)
        self.L.session_incoming(self.s, packet, len(packet), T0 + self.at)
        return self

    def read(self, later=0):
        """(result, the places) now, or so many ms later."""
        self.L.session_tick(self.s, T0 + self.at + later)
        assert self.L.identity_read(self.s) == OK
        return self.L.session_result(self.s), json.loads(text(self.L.identity_json, self.s))["places"]

    def events(self):
        return [(e["kind"], e["place"], e["animal"]["responder"], round((e["time"] - T0) / 1000))
                for e in json.loads(text(self.L.identity_events_json, self.s, 0))["events"]]


def test_a_gate_is_known_by_its_first_cow():
    bus = Bus()
    assert bus.read()[0] == UNREACHABLE   # nothing captured yet
    result, places = bus.hear(until=lambda: bus.at > 100).read()
    assert result == OK and places == [], places   # the adapter is heard, no cow yet
    result, places = bus.hear(until=bus.events).read()
    assert result == OK and [(p["id"], p["kind"], p["animal"]["responder"]) for p in places] == [(GATE, "gate", "245")], places
    result, places = bus.hear().read()
    assert result == OK and [(p["id"], p["kind"], p["animal"]["responder"], p["animal"]["number"]) for p in places] == [(GATE, "gate", "55", "")], places
    assert bus.events() == [("identified", GATE, r, t) for r, t in zip(COWS, (79, 99, 119))], bus.events()
    assert bus.read(later=11_000)[0] == UNREACHABLE   # the capture stopped


def test_while_milking_only_the_gate_tells_cows():
    """The parlour's recognition sends its own telegrams (the place, then the responder: 14801059,
    15011459000000000725) and DairyPlan answers each one; the gate's cows are 247 (twice, answered)
    and 9816 (18 digits, not answered)."""
    bus = Bus(MILKING).hear()
    result, places = bus.read()
    assert result == OK and [(p["id"], p["kind"], p["animal"]["responder"]) for p in places] == [(GATE, "gate", "247")], places
    assert bus.events() == [("identified", GATE, r, t) for r, t in (("247", 7), ("9816", 23), ("247", 54))], bus.events()


def test_other_usb_traffic_and_other_telegrams():
    bus = Bus()
    for packet in (b"", b"Q" * 26, bytes(27) + b"\x07" + b"0245\r"):   # too short; not from a device
        bus.L.session_incoming(bus.s, packet, len(packet), T0)
    bus.say(0x81, b"\x070245\r", transfer=1)   # an interrupt transfer
    bus.say(0x82, b"\x070245\r")               # an even endpoint: not the adapter's
    assert bus.read()[0] == UNREACHABLE and bus.events() == []
    for said in (b"\x070000\r", b"\x0702451\r", b"\x0715024753\r", b"\x070245Q", b"\x07" + b"0245" * 20 + b"\r", b"\x06000000Q", b"0245\r"):
        bus.say(0x83, said)   # no cow; not a gate's length; the parlour's; cut off; too long; DairyPlan's command; no start
    assert bus.read() == (OK, []) and bus.events() == []
    bus.say(0x83, b"QS").say(0x83, b"S\x0702").say(0x83, b"45").say(0x83, b"\rQ")   # a telegram over several packets
    assert bus.events() == [("identified", "1:2", "245", 0)], bus.events()


def test_python_plays_a_file_back():
    seen = []
    with Session("vc3", CAPTURE, on_event=lambda _s, e: seen.append(e["animal"]["responder"])) as bus:
        wait(lambda: len(seen) == 3)
        assert seen == COWS, seen
        places, error = bus.latest("identity")   # what the farm service asks
        assert not error and [(p["id"], p["kind"]) for p in places["places"]] == [(GATE, "gate")], (places, error)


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
    again, host.STREAM_AGAIN = host.STREAM_AGAIN, (0.3, 1)
    try:
        seen, started = [], time.time()
        with Session("vc3", "", on_event=lambda _s, e: seen.append((e["place"], e["animal"]["responder"]))) as bus:
            wait(lambda: "stopped" in bus.latest("identity")[1])   # the capture that stopped says why, and is started again
            assert "USBPcapCMD stopped (\\\\.\\USBPcap2): Access is denied." in bus.latest("identity")[1], bus.latest("identity")
            wait(lambda: len(seen) == 3)
            assert bus.latest("identity")[1] == ""
            assert seen == [("2:4", r) for r in COWS], seen
            assert bus.identity()["places"][0]["kind"] == "gate"
        assert time.time() - started < 10   # closing stopped both captures
        os.remove(f.name)
        try:
            Session("vc3", "")   # no USBPcap on this computer
        except SessionError as e:
            assert e.result == UNREACHABLE and "USBPcap is not installed" in str(e), e
        else:
            raise AssertionError("no error")
    finally:
        os.environ["PATH"], host.STREAM_AGAIN = path, again


def wait(done):
    deadline = time.time() + 10
    while not done() and time.time() < deadline:
        time.sleep(0.05)


if __name__ == "__main__":
    run(globals())
