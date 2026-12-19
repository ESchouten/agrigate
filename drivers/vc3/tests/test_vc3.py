"""Offline tests: the VC3 driver through the C API (core/session_c.h, identity_c.h), fed with a
capture from a real farm (autoselect.pcap: the 4-channel FTDI adapter of a DairyPlan computer on
root hub 1, an Autoselect 5000 on channel 4, three cows through the gate), and through the Python
API, which plays the file back or starts USBPcapCMD (here one made up for the test).
Run: python3 drivers/vc3/tests/test_vc3.py"""
import json, os, stat, struct, sys, tempfile, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Session, SessionError, run  # noqa: builds the library and points the Python API at it
from agrigate.core import text
from agrigate import session as host
from agrigate.session import OK, UNREACHABLE, _lib

CAPTURE = os.path.join(os.path.dirname(__file__), "autoselect.pcap")
T0 = 1_797_336_000_000   # ms
GATE = "1:4"   # root hub 1, channel 4
COWS = ["245", "43", "55"]   # the responders DairyPlan showed for the three cows


def packets():
    """(ms into the capture, the USB packet) for each packet of the capture."""
    data, at = open(CAPTURE, "rb").read(), 24
    while at < len(data):
        sec, usec, length, _ = struct.unpack_from("<IIII", data, at)
        yield sec * 1000 + usec // 1000, data[at + 16:at + 16 + length]
        at += 16 + length


class Bus:
    def __init__(self, address=""):
        self.L, self.at = _lib(), 0
        self.s = self.L.session_open(b"vc3", address.encode(), b"", b"")
        self.left = list(packets())

    def hear(self, until=lambda: False):
        """Hands in the capture's packets, up to the end or until `until()`."""
        while self.left and not until():
            self.at, packet = self.left.pop(0)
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


def test_the_gate_is_found_as_cows_pass():
    bus = Bus()
    assert bus.read()[0] == UNREACHABLE   # nothing captured yet
    result, places = bus.hear(until=bus.events).read()   # the first cow, before DairyPlan's answer to it
    assert result == OK and [(p["id"], p["kind"], p["animal"]["responder"]) for p in places] == [(GATE, "unknown", "245")], places
    result, places = bus.hear().read()
    assert result == OK and [(p["id"], p["kind"], p["animal"]["responder"], p["animal"]["number"]) for p in places] == [(GATE, "gate", "55", "")], places
    assert bus.events() == [("identified", GATE, r, t) for r, t in zip(COWS, (79, 99, 119))], bus.events()
    assert bus.read(later=11_000)[0] == UNREACHABLE   # the capture stopped


def test_the_gates_channel_given():
    bus = Bus("\\\\.\\USBPcap1:4")
    result, places = bus.hear(until=lambda: bus.at > 100).read()   # a gate from the start, before its first cow
    assert result == OK and [(p["id"], p["kind"], p["animal"]) for p in places] == [(GATE, "gate", None)], places
    assert [e[2] for e in bus.hear().events()] == COWS
    idle = Bus(":3").hear()   # the parlour's recognition: it answers, but nobody is milking
    assert idle.read()[0] == OK and idle.events() == []
    assert Bus(":1").hear().read()[0] == UNREACHABLE   # the milking places: silent


def test_other_usb_traffic():
    bus = Bus()
    for packet in (b"", b"Q" * 26, bytes(27) + b"\x07" + b"0245\r",                      # too short; not from a device
                   struct.pack("<HQIHBHHBBI", 27, 0, 0, 9, 1, 1, 5, 0x81, 1, 8) + b"\x02\x60\x070245\r"):   # an interrupt transfer
        bus.L.session_incoming(bus.s, packet, len(packet), T0)
    assert bus.read()[0] == UNREACHABLE and bus.events() == []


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
