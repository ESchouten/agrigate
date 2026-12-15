"""Offline tests: the DairyPlan driver through the C API (core/session_c.h, identity_c.h), fed with
a capture from a real farm (autoselect.pcap: a DairyPlan computer's 4-channel FTDI adapter, an
Autoselect 5000 on channel 4, three cows through the gate), and once through the Python API, which
plays the file back. Run: python3 drivers/dairyplan/tests/test_dairyplan.py"""
import json, os, struct, sys, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Session, run  # noqa: builds the library and points the Python API at it
from agrigate.core import text
from agrigate.session import OK, UNREACHABLE, _lib

CAPTURE = os.path.join(os.path.dirname(__file__), "autoselect.pcap")
T0 = 1_797_336_000_000   # ms
GATE = "1-4"   # USB device 1, channel 4
COWS = ["245", "43", "55"]   # the responders DairyPlan showed for the three cows


def records(path):
    """The capture's packets: (time in s, raw pcap record), after its global header."""
    data = open(path, "rb").read()
    at, out = 24, []
    while at < len(data):
        sec, usec, length, _ = struct.unpack_from("<IIII", data, at)
        out.append((sec + usec / 1e6, data[at:at + 16 + length]))
        at += 16 + length
    return data[:24], out


def open_session():
    L = _lib()
    return L, L.session_open(b"dairyplan", b"\\\\.\\USBPcap1", b"", b"")


def read(L, s, t):
    L.session_tick(s, t)
    assert L.identity_read(s) == OK
    return L.session_result(s), json.loads(text(L.identity_json, s))


def events(L, s):
    return json.loads(text(L.identity_events_json, s, 0))["events"]


def test_three_cows_through_the_gate():
    L, s = open_session()
    header, packets = records(CAPTURE)
    L.session_incoming(s, header, len(header), T0)
    for t, r in packets:   # in pieces as a pipe gives them: each record split in two
        for piece in (r[:7], r[7:]):
            L.session_incoming(s, piece, len(piece), T0 + int(t * 1000))
    end = T0 + int(packets[-1][0] * 1000)
    result, now = read(L, s, end)
    assert result == OK, result
    assert [(p["id"], p["kind"]) for p in now["places"]] == [("1-3", "gate"), (GATE, "gate")], now["places"]
    assert now["places"][1]["animal"]["responder"] == "55"
    got = [(e["kind"], e["place"], e["animal"]["responder"]) for e in events(L, s)]
    assert got == [("identified", GATE, r) for r in COWS], got
    assert [round((e["time"] - T0) / 1000) for e in events(L, s)] == [79, 99, 119]
    assert read(L, s, end + 11_000)[0] == UNREACHABLE   # the capture stopped
    L.session_close(s)


def test_not_a_capture():
    L, s = open_session()
    junk = b"Q" * 64
    L.session_incoming(s, junk, len(junk), T0)
    assert read(L, s, T0 + 100)[0] == UNREACHABLE
    L.session_close(s)


def test_python_plays_a_file_back():
    seen = []
    with Session("dairyplan", CAPTURE, on_event=lambda _s, e: seen.append(e["animal"]["responder"])) as gate:
        deadline = time.time() + 10
        while len(seen) < 3 and time.time() < deadline:
            time.sleep(0.05)
        assert seen == COWS, seen
        assert gate.identity()["places"][1]["animal"]["responder"] == "55"


if __name__ == "__main__":
    run(globals())
