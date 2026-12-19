"""Offline tests: the DairyPlan driver through the C API (core/session_c.h, cow_c.h) and the
Python API, on a DpDairy.dat made up here in the layout the driver knows (../API.md; no real
farm's file is in the repository), and with the gate's capture next to it in the farm service.
Run: python3 drivers/dairyplan/tests/test_dairyplan.py"""
import json, os, struct, sys, tempfile, time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Session, SessionError, drivers, run  # noqa: builds the library and points the Python API at it
from agrigate import session as host
from agrigate.core import text
from agrigate.farm_server import FarmService
from agrigate.session import OK, UNEXPECTED, UNREACHABLE, _lib

CAPTURE = os.path.join(os.path.dirname(__file__), "..", "..", "vc3", "tests", "autoselect.pcap")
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


def read(content: bytes):
    """(result, error, the animals) of a read that is handed this file."""
    L = _lib()
    s = L.session_open(b"dairyplan", b"", b"", b"")
    try:
        L.session_tick(s, 1_797_336_000_000)
        assert L.cow_read(s) == OK and L.session_result(s) == 100   # waits for the file
        L.session_incoming(s, content, len(content), 1_797_336_000_500)
        herd = json.loads(text(L.cow_json, s))
        assert (herd["updated"] == 1_797_336_000_500) == (L.session_result(s) == OK)
        return L.session_result(s), text(L.session_last_error, s), herd["animals"]
    finally:
        L.session_close(s)


def test_listed():
    d = next(d for d in drivers() if d["id"] == "dairyplan")
    assert d["contracts"] == ["cow"] and d["links"] == [{"kind": "file", "file": "DairyPln\\DpDairy.dat"}], d


def test_the_herd():
    result, error, animals = read(dpdairy())
    assert result == OK and not error
    assert [(a["number"], a["responder"], a["group"], a["name"], a["reproduction"], a["reproductionRaw"], a["inseminationsThisLactation"]) for a in animals] == [
        ("2119", "43", "3", "BERTHA 4", "pregnant", "5", 2), ("2732", "55", "3", "CLÄRA 2", "inseminated", "4", 1),
        ("3017", "245", "3", "", "open", "0", None), ("1080", "", "1", "", "unknown", "9", None)], animals
    assert animals[0]["id"] == "2119" and animals[0]["production"] == "unknown" and animals[0]["lifeNumber"] == ""


def test_another_file_is_refused():
    for content, why in ((b"", None), (b"DairyPlan", "format ?"), (dpdairy(form=8), "format 8"), (dpdairy(extra=5), "size"), (dpdairy()[:-1024 - 7], "size"),
                         (dpdairy(version=2), "version"), (dpdairy(record=880), "version"), (dpdairy(cows=[])[:0x28 + 50 * 24], "size")):
        result, error, animals = read(content)
        if why is None:   # nothing handed in: the read still waits
            assert result == 100, result
            continue
        assert result == UNEXPECTED and why in error and animals == [], (why, result, error)
    d = bytearray(dpdairy())
    struct.pack_into("<I", d, 0x28 + 50 * 24 + 12, 201)   # no cow table at all
    assert read(bytes(d))[:2] == (UNEXPECTED, "not a DpDairy.dat this driver knows: no cow table")


def test_a_refused_file_keeps_the_herd():
    L = _lib()
    s = L.session_open(b"dairyplan", b"", b"", b"")
    for content, result, count in ((dpdairy(), OK, 4), (b"x" * 100, UNEXPECTED, 4), (dpdairy(COWS[:1]), OK, 1)):
        assert L.cow_read(s) == OK
        L.session_incoming(s, content, len(content), 1)
        assert L.session_result(s) == result and len(json.loads(text(L.cow_json, s))["animals"]) == count
    L.session_close(s)


def test_python_reads_the_file_or_its_folder():
    folder = tempfile.mkdtemp()
    path = os.path.join(folder, "DpDairy.dat")
    with open(path, "wb") as f:
        f.write(dpdairy())
    for address in (path, folder):
        with Session("dairyplan", address) as herd:
            assert [a["number"] for a in herd.cow()["animals"]] == ["2119", "2732", "3017", "1080"]
    for address, why in ((os.path.join(folder, "none"), "no DpDairy.dat at"), ("", "give its folder as the address")):
        with Session("dairyplan", address) as herd:
            try:
                herd.cow()
            except SessionError as e:
                assert e.result == UNREACHABLE and why in str(e), e
            else:
                raise AssertionError("no error")


def test_windows_reads_a_snapshot_copy():
    """On Windows the file itself is never opened: esentutl copies it from a snapshot of the drive."""
    folder = tempfile.mkdtemp()
    path = os.path.join(folder, "DpDairy.dat")
    open(path, "wb").close()   # the file itself: empty, so reading it would fail
    ran = []

    def esentutl(command, **_):
        ran.append(command)
        if len(ran) == 1:
            with open(command[5], "wb") as f:
                f.write(dpdairy())
        return type("Done", (), {"returncode": len(ran) - 1, "stdout": "Access is denied.\n"})

    name, run_, host.os.name, host.subprocess.run = host.os.name, host.subprocess.run, "nt", esentutl
    try:
        with Session("dairyplan", folder) as herd:
            assert len(herd.cow()["animals"]) == 4
            assert ran[0][:4] == ["esentutl", "/y", "/vss", path] and ran[0][4] == "/d" and not os.path.exists(ran[0][5]), ran
            try:
                herd.cow()
            except SessionError as e:
                assert e.result == UNREACHABLE and "administrator" in str(e) and "Access is denied." in str(e), e
            else:
                raise AssertionError("no error")
    finally:
        host.os.name, host.subprocess.run = name, run_


def test_the_farm_service_names_the_gates_cows():
    folder = tempfile.mkdtemp()
    with open(os.path.join(folder, "DpDairy.dat"), "wb") as f:
        f.write(dpdairy())
    service = FarmService({"sources": [{"driver": "dairyplan", "address": folder}, {"name": "Gate", "driver": "vc3", "address": CAPTURE}]})
    try:
        deadline = time.time() + 10
        while service.events()["last"] < 3 and time.time() < deadline:
            time.sleep(0.05)
        assert [(e["place"]["name"], e["animal"]["responder"], e["animal"]["number"], e["animal"]["name"], e["animal"]["reproduction"]) for e in service.events()["events"]] == [
            ("Gate", "245", "3017", "", "open"), ("Gate", "43", "2119", "BERTHA 4", "pregnant"), ("Gate", "55", "2732", "CLÄRA 2", "inseminated")], service.events()
        place, = service.places_json()["places"]
        assert (place["kind"], place["animal"]["number"]) == ("gate", "2732"), place
        assert next(a for a in service.animals_json()["animals"] if a["number"] == "2732")["at"]["place"] == "Gate"
        status = {s["driver"]: s["contracts"] for s in service.status_json()["sources"]}
        assert status["dairyplan"]["cow"]["updated"] and not status["dairyplan"]["cow"]["error"], status
    finally:
        service.close()


if __name__ == "__main__":
    run(globals())
