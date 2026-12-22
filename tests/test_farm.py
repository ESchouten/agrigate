"""Offline tests of the core (core/src/Farm.cpp): what several sources know, put together into one farm.
Run: python3 tests/test_farm.py"""
import ctypes, json, locale, os, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "drivers"), str(ROOT / "drivers" / "dairyplan" / "tests")]
from farm_test import Bench, lib, run, taken
from test_dairyplan import dpdairy

T0 = 1_795_430_000_000   # ms
ROBOT = {"driver": "astronaut", "address": "10.4.1.101", "name": "Robot 1"}
SERVER = {"driver": "t4c", "address": "10.4.1.1", "password": "key"}
HERD = {"driver": "dairyplan"}


def cow(responder, number, name):
    data = struct.pack("<II", responder, number) + name.encode("utf-16-le") + b"\0\0"
    return struct.pack("<IHHHH", 0xD156, 0x116, 3, 1, len(data)) + data


def overview(*robots):
    """T4C's list of robots: (id, name, the last cow's number, when)."""
    return {"data": [{"id": id, "name": name, "robotStatus": 1, "aniUserNumber": number, "lastProcessTime": when} for id, name, number, when in robots]}


def serve(farm, source, t, answers):
    """Answers everything the source asks at t: by the end of the url, else with nothing."""
    while asked := [task for task in farm.tasks(t, source) if task["do"] == "request"]:
        farm.answer(t, 200, next((a for path, a in answers.items() if asked[0]["url"].endswith(path)), {"data": []}), source)


def test_a_robot_and_its_server_are_one_machine():
    farm = Bench(SERVER, ROBOT)
    farm.opened(T0, 1)
    farm.received(T0, cow(1000015, 15, "DINA 1"), 1)
    robots = {"overviews": overview((101, "Robot 1", 7, "2026-11-22T10:00:00"), (102, "Robot 2", 8, "2026-11-22T10:00:00")),
              "101/detail": {"data": {"astronautKpis": [{"numberOfMilking": 162}]}}}
    serve(farm, 0, T0, robots)
    one, two = farm.machines()
    assert (one["id"], one["name"], one["stateRaw"], one["milking"]["count"], one["animal"]["number"]) == ("10.4.1.101", "Robot 1", "1", 162, "15")
    assert one["sources"] == [{"source": "astronaut", "id": "10.4.1.101"}, {"source": "t4c", "id": "101"}]
    assert (two["id"], two["identifies"], two["sources"]) == ("102", True, [{"source": "t4c", "id": "102"}])
    for key in ("10.4.1.101", "Robot%201", "101"):   # by its own address, its name and what the server calls it
        assert farm.get("/api/machines/" + key)["id"] == "10.4.1.101"
    # the server names the same cow later: the robot's own word goes first, and she is not told twice
    robots["overviews"] = overview((101, "Robot 1", 15, "2026-11-22T10:05:00"), (102, "Robot 2", 41, "2026-11-22T10:05:00"))
    farm.received(T0 + 20_000, cow(1000015, 15, "DINA 1"), 1)
    serve(farm, 0, T0 + 20_000, robots)
    assert farm.events() == [("identified", "10.4.1.101", "15", T0), ("identified", "10.4.1.101", "15", T0 + 20_000), ("identified", "102", "41", T0 + 20_000)]
    # the robot no longer says anything: then the server's word is what there is
    robots["overviews"] = overview((101, "Robot 1", 77, "2026-11-22T10:30:00"), (102, "Robot 2", 41, "2026-11-22T10:05:00"))
    farm.tasks(T0 + 60_000, 1)
    serve(farm, 0, T0 + 60_000, robots)
    assert farm.events()[3:] == [("identified", "10.4.1.101", "77", T0 + 60_000)] and farm.machines()[0]["animal"]["number"] == "77"


def test_machines_of_one_name_but_another_kind_or_no_name():
    farm = Bench({**ROBOT, "name": ""}, {**ROBOT, "address": "10.4.1.102", "name": ""}, {"driver": "vc3", "name": "Robot 1"}, ROBOT)
    farm.opened(T0, 2)
    farm.received(T0, struct.pack("<HQIHBHHBBI", 27, 0, 0, 9, 1, 1, 5, 0x87, 3, 8) + b"\x02\x60\x070245\r", 2)
    assert [(m["id"], m["name"], m["kind"]) for m in farm.machines()] == [
        ("10.4.1.101", "10.4.1.101", "milkingRobot"), ("10.4.1.102", "10.4.1.102", "milkingRobot"),
        ("10.4.1.101@astronaut-3", "Robot 1", "milkingRobot"), ("1:4", "Robot 1", "gate")]   # one id twice: the second says whose it is


def test_a_cow_is_where_she_was_read_last():
    farm = Bench(ROBOT, {**ROBOT, "address": "10.4.1.102", "name": "Robot 2"}, HERD)
    farm.opened(T0, 0), farm.opened(T0, 1), farm.tasks(T0, 2)
    farm.answer(T0, 200, dpdairy(), 2)
    farm.received(T0 + 1000, cow(43, 2119, "BERTHA 4"), 0)
    assert farm.get("/api/animals/2119")["at"] == {"id": "10.4.1.101", "name": "Robot 1", "kind": "milkingRobot", "since": "2026-11-23T10:33:21.000Z"}
    farm.received(T0 + 61_000, cow(43, 2119, "BERTHA 4"), 1)   # she walked through to the next one
    assert farm.get("/api/animals/2119")["at"]["name"] == "Robot 2"
    assert [m["animal"] and m["animal"]["name"] for m in farm.machines()] == ["BERTHA 4", "BERTHA 4"]   # each robot still says whom it read last


def test_a_responder_that_is_another_animals_number():   # FULLSENSE: collars with short numbers
    farm = Bench(HERD)
    farm.tasks(T0)
    farm.answer(T0, 200, dpdairy([dict(number=15, responder=41, name="DINA"), dict(number=41, responder=7, name="JANNA")]))
    assert farm.get("/api/animals/41")["name"] == "JANNA" and farm.get("/api/animals/7")["name"] == "JANNA" and farm.get("/api/animals/15")["name"] == "DINA"


def test_events_are_numbered_upwards_also_after_a_restart():
    last = 0
    for start in (T0, T0 + 60_000):
        farm = Bench(ROBOT)
        farm.opened(start)
        for i in range(3):
            farm.received(start + i, cow(1000 + i, 1 + i, "A"))
        numbers = [e["seq"] for e in farm.get(f"/api/events?after={last}")["events"]]
        assert len(numbers) == 3 and numbers == sorted(set(numbers)) and numbers[0] > last
        last = numbers[-1]
    for i in range(1200):   # the last thousand are kept
        farm.received(start + 1000 + i, cow(5000 + i, i, "B"))
    assert len(farm.get("/api/events")["events"]) == 1000


def test_one_tag_tells_what_is_new():
    farm = Bench(ROBOT, HERD)
    farm.opened(T0, 0), farm.tasks(T0, 1)
    was = farm.get("/api")["tags"]

    def new():
        """What of the farm says something else than the last time, as the tags have it; each is the tag the thing itself carries."""
        nonlocal was
        now, then = farm.get("/api")["tags"], was
        assert now == {what: farm.get("/api/" + what)["tag"] for what in now}
        was = now
        return [what for what in now if now[what] != then[what]]

    farm.answer(T0, 200, dpdairy(), 1)
    assert new() == ["animals", "sources"]
    farm.received(T0 + 1000, cow(43, 2119, "BERTHA 4"), 0)
    assert new() == ["machines", "animals", "sources"]   # where she is, and that the robot tells
    farm.received(T0 + 2000, cow(43, 2119, "BERTHA 4"), 0)   # still she
    assert new() == [] and farm.get(f"/api?tag={farm.get('/api')['tag']}")["tags"] == was


def test_a_source_that_does_not_answer_is_left_alone_for_a_while():
    farm = Bench({**SERVER, "read": ["machines"]})
    asked, t = [], T0
    while t < T0 + 1_500_000:
        for task in farm.tasks(t):
            asked.append((t - T0) // 1000)
            farm.answer(t, 0, b"no route")
        t += 1000
    assert asked == [0, 10, 30, 70, 150, 310, 610, 910, 1210], asked   # twice as long each time, at most 5 minutes
    assert farm.source()["message"] == "no answer from http://10.4.1.1:6969: no route"


def test_what_is_not_there():
    farm = Bench(ROBOT)
    for method, path, status in (("GET", "/api/machine", 404), ("GET", "/api/machines/x", 404), ("DELETE", "/api/machines", 404), ("GET", "/", 404), ("GET", "", 404),
                                 ("GET", "/api/machines/a/b/c", 404), ("POST", "/api/sources/astronaut/setup", 400), ("POST", "/api/sources/x/setup", 404)):
        got = ctypes.c_int32()
        answer = json.loads(taken(lib().agrigate_call(farm.farm, method.encode(), path.encode(), b"", ctypes.byref(got))))
        assert got.value == status and answer["error"] and answer["message"], (method, path, answer)


def test_a_number_is_the_same_on_every_computer():
    """In an app the core writes numbers as Java's locale does, unless it sees to that itself: a Dutch one writes 1834,5."""
    if sys.platform == "linux":   # it has only the locales somebody installed
        os.environ["LOCPATH"] = folder = tempfile.mkdtemp()
        subprocess.run(["localedef", "-i", "nl_NL", "-f", "UTF-8", folder + "/nl_NL.UTF-8"], check=False)   # exits 1 for a warning
    locale.setlocale(locale.LC_NUMERIC, "nl-NL" if sys.platform == "win32" else "nl_NL.UTF-8")
    try:
        assert locale.localeconv()["decimal_point"] == ","
        farm = Bench(SERVER)
        serve(farm, 0, T0, {"overviews": overview((101, "Robot 1", 7, "2026-11-22T10:00:00")), "101/detail": {"data": {"astronautKpis": [{"totalMilkProduced": 1834.5}]}}})
        assert farm.machines()[0]["milking"]["kg"] == 1834.5
    finally:
        locale.setlocale(locale.LC_NUMERIC, "C")


if __name__ == "__main__":
    run(globals())
