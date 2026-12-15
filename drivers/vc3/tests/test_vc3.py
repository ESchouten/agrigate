"""Offline tests: the VC3 driver through the C API (core/session_c.h, identity_c.h), fed with a
capture from a real farm (autoselect.pcap: the 4-channel FTDI adapter of a DairyPlan computer, an
Autoselect 5000 on channel 4, three cows through the gate), and once through the Python API, which
plays the file back. Run: python3 drivers/vc3/tests/test_vc3.py"""
import json, os, struct, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Session, SessionError, run  # noqa: builds the library and points the Python API at it
from agrigate.core import text
from agrigate.session import OK, UNREACHABLE, _lib

CAPTURE = os.path.join(os.path.dirname(__file__), "autoselect.pcap")
HUB = "\\\\.\\USBPcap1"
T0 = 1_797_336_000_000   # ms
COWS = ["245", "43", "55"]   # the responders DairyPlan showed for the three cows


class Bus:
    """A session that is handed the capture as a pipe would give it: in pieces that end anywhere."""

    def __init__(self, address):
        self.L = _lib()
        self.s = self.L.session_open(b"vc3", address.encode(), b"", b"")
        data = open(CAPTURE, "rb").read()
        self.hear(data[:10], 0)
        self.hear(data[10:24], 0)   # the stream's header, then its packets at their own times
        at = 24
        while at < len(data):
            sec, usec, length, _ = struct.unpack_from("<IIII", data, at)
            record, self.end = data[at:at + 16 + length], sec * 1000 + usec // 1000
            self.hear(record[:7], self.end)
            self.hear(record[7:], self.end)
            at += len(record)

    def hear(self, piece, ms):
        self.L.session_incoming(self.s, piece, len(piece), T0 + ms)

    def read(self, later=0):
        """(result, the places) at the capture's end, or so many ms after it."""
        self.L.session_tick(self.s, T0 + self.end + later)
        assert self.L.identity_read(self.s) == OK
        return self.L.session_result(self.s), json.loads(text(self.L.identity_json, self.s))["places"]

    def events(self):
        return [(e["kind"], e["place"], e["animal"]["responder"], round((e["time"] - T0) / 1000))
                for e in json.loads(text(self.L.identity_events_json, self.s, 0))["events"]]


def test_the_gates_channel():
    gate = HUB + ":4"
    bus = Bus(gate)
    result, places = bus.read()
    assert result == OK, result
    assert [(p["id"], p["kind"], p["animal"]["responder"], p["animal"]["number"]) for p in places] == [(gate, "gate", "55", "")], places
    assert bus.events() == [("identified", gate, r, t) for r, t in zip(COWS, (79, 99, 119))], bus.events()
    assert bus.read(later=11_000)[0] == UNREACHABLE   # the capture stopped


def test_a_channel_without_cows():
    bus = Bus(HUB + ":3")   # the parlour's recognition: it answers, but nobody is milking
    result, places = bus.read()
    assert result == OK, result
    assert [(p["id"], p["kind"], p["animal"]) for p in places] == [(HUB + ":3", "gate", None)], places
    assert bus.events() == []
    assert Bus(HUB + ":1").read()[0] == UNREACHABLE   # the milking places: silent


def test_no_channel_shows_where_cows_are_read():
    bus = Bus(HUB)
    result, places = bus.read()
    assert result == OK, result
    assert [(p["id"], p["kind"], p["animal"]["responder"]) for p in places] == [(HUB + ":4", "unknown", "55")], places
    assert [e[2] for e in bus.events()] == COWS


def test_not_a_capture():
    L = _lib()
    s = L.session_open(b"vc3", HUB.encode(), b"", b"")
    L.session_incoming(s, b"Q" * 64, 64, T0)
    L.session_tick(s, T0 + 100)
    assert L.identity_read(s) == OK and L.session_result(s) == UNREACHABLE


def test_python_plays_a_file_back():
    seen = []
    with Session("vc3", CAPTURE + ":4", on_event=lambda _s, e: seen.append(e["animal"]["responder"])) as gate:
        deadline = time.time() + 10
        while len(seen) < 3 and time.time() < deadline:
            time.sleep(0.05)
        assert seen == COWS, seen
        assert gate.identity()["places"][0]["kind"] == "gate"


def test_without_usbpcap():
    try:
        Session("vc3", HUB + ":4")   # this computer has no USBPcap
    except SessionError as e:
        assert e.result == UNREACHABLE and "USBPcap is not installed" in str(e), e
    else:
        raise AssertionError("no error")


if __name__ == "__main__":
    run(globals())
