"""Offline tests: the DairyPlan driver on the core (core/agrigate.h) and through the Python API, on a
DpDairy.dat made up here in the layout the driver knows (../API.md; no real farm's file is in the
repository: dpdairy.py), and with the gate's capture next to it on one farm.
Run: python3 drivers/dairyplan/tests/test_dairyplan.py"""
import os, struct, sys, tempfile

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from dpdairy import COWS, dpdairy
from farm_test import Bench, Farm, drivers, ms, run, until
from agrigate import links

CAPTURE = os.path.join(os.path.dirname(__file__), "..", "..", "vc3", "tests", "autoselect.pcap")

T0, HOUR = 1_797_336_000_000, 3_600_000   # ms


class File(Bench):
    def __init__(self):
        super().__init__({"driver": "dairyplan"})

    def read(self, t, content):
        """(error, message, the animals) once the file asked for at t is this one."""
        assert self.tasks(t) == [{"do": "file", "address": "", "file": "DairyPln\\DpDairy.dat"}]
        self.answer(t + 500, 200, content)
        s = self.source()
        return s["error"], s["message"], self.get("/api/animals")["animals"]


def test_listed():
    assert {"id": "dairyplan", "name": "GEA DairyPlan C21", "reads": ["animals"], "over": "file", "port": None, "address": "optional", "login": "none", "machine": None, "setup": False, "bluetooth": None, "home": None, "farm": []} in drivers()


def test_the_herd():
    file = File()
    error, _, animals = file.read(T0, dpdairy())
    assert error is None and ms(file.source()["reads"]["animals"]["updated"]) == T0 + 500
    assert [(a["number"], a["responder"], a["group"], a["name"], a["reproduction"], a["reproductionRaw"], a["inseminationsThisLactation"]) for a in animals] == [
        ("2119", "43", "3", "BERTHA 4", "pregnant", "5", 2), ("2732", "55", "3", "CLÄRA 2", "inseminated", "4", 1),
        ("3017", "245", "3", None, "open", "0", None), ("1080", None, "1", None, "unknown", "9", None)], animals
    assert animals[0]["id"] == "2119" and animals[0]["production"] == "unknown" and animals[0]["lifeNumber"] is None
    assert file.tasks(T0 + 30 * 60_000) == []   # each read is a snapshot of the drive: once an hour


def test_another_file_is_refused():
    nameless = bytearray(dpdairy())
    struct.pack_into("<I", nameless, 0x28 + 50 * 24 + 12, 201)   # no cow table at all
    for content, why in ((b"", "too short"), (b"DairyPlan", "too short"), (dpdairy(form=8), "format 8"), (dpdairy(extra=5), "size"), (dpdairy()[:-1024 - 7], "size"),
                         (dpdairy(version=2), "version"), (dpdairy(record=880), "version"), (dpdairy(cows=[])[:0x28 + 50 * 24], "size"), (bytes(nameless), "no cow table")):
        error, message, animals = File().read(T0, content)
        assert error == "unexpected" and "not a DpDairy.dat this driver knows: " in message and why in message and animals == [], (why, message)


def test_a_refused_file_keeps_the_herd():
    file, t = File(), T0
    for content, error, count in ((dpdairy(), None, 4), (b"x" * 100, "unexpected", 4), (dpdairy(COWS[:1]), None, 1)):
        got = file.read(t, content)
        assert got[0] == error and len(got[2]) == count
        t += HOUR + 1000


def folder_with(content: bytes) -> str:
    folder = tempfile.mkdtemp()
    with open(os.path.join(folder, "DpDairy.dat"), "wb") as f:
        f.write(content)
    return folder


def test_python_reads_the_file_or_its_folder():
    folder = folder_with(dpdairy())
    for address in (os.path.join(folder, "DpDairy.dat"), folder):
        with Farm([{"driver": "dairyplan", "address": address}]) as farm:
            assert [a["number"] for a in farm.animals()] == ["2119", "2732", "3017", "1080"]
    for address, why in ((os.path.join(folder, "none"), "no DpDairy.dat at"), ("", "give its folder as the address")):
        with Farm([{"driver": "dairyplan", "address": address}]) as farm:
            s, = farm.sources()
            assert s["error"] == "unreachable" and why in s["message"], s


def test_windows_reads_a_snapshot_copy():
    """On Windows the file itself is never opened: esentutl copies it from a snapshot of the drive."""
    folder, ran = folder_with(b""), []   # the file itself: empty, so reading it would fail

    def esentutl(command, **_):
        ran.append(command)
        if len(ran) == 1:
            with open(command[5], "wb") as f:
                f.write(dpdairy())
        return type("Done", (), {"returncode": len(ran) - 1, "stdout": "Access is denied.\n"})

    name, run_, links.os.name, links.subprocess.run = links.os.name, links.subprocess.run, "nt", esentutl
    try:
        with Farm([{"driver": "dairyplan", "address": folder}]) as farm:
            assert len(farm.animals()) == 4
            assert ran[0][:4] == ["esentutl", "/y", "/vss", os.path.join(folder, "DpDairy.dat")] and ran[0][4] == "/d" and not os.path.exists(ran[0][5]), ran
            s, = farm.refresh()
            assert s["error"] == "unreachable" and "administrator" in s["message"] and "Access is denied." in s["message"], s
            assert len(farm.animals()) == 4
    finally:
        links.os.name, links.subprocess.run = name, run_


def test_the_herd_names_the_gates_cows():
    with Farm([{"driver": "dairyplan", "address": folder_with(dpdairy())}, {"name": "Gate", "driver": "vc3", "address": CAPTURE}]) as farm:
        events = until(lambda: len(farm.events()["events"]) == 6 and farm.events()["events"])[::2]   # each cow identified, and out at once
        assert [(e["machine"]["name"], e["animal"]["responder"], e["animal"]["number"], e["animal"]["name"], e["animal"]["reproduction"]) for e in events] == [
            ("Gate", "245", "3017", None, "open"), ("Gate", "43", "2119", "BERTHA 4", "pregnant"), ("Gate", "55", "2732", "CLÄRA 2", "inseminated")], events
        assert farm.machine("Gate")["animal"]["number"] == "2732" and farm.animal("2732")["at"]["name"] == "Gate"


if __name__ == "__main__":
    run(globals())
