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


def message(id, data):
    return struct.pack("<IHHHH", 0xD156, id, 3, 1, len(data)) + data


def cow(responder, number, name):
    return message(0x116, struct.pack("<II", responder, number) + name.encode("utf-16-le") + b"\0\0")


def overview(*robots):
    """T4C's list of robots: (id, name, the last cow's number, when)."""
    return {"data": [{"id": id, "name": name, "robotStatus": 1, "aniUserNumber": number, "lastProcessTime": when} for id, name, number, when in robots]}


def serve(farm, source, t, answers):
    """Answers everything the source asks at t: by the end of the url, else with nothing."""
    while asked := [task for task in farm.tasks(t, source) if task["do"] == "request"]:
        farm.answer(t, 200, next((a for path, a in answers.items() if asked[0]["url"].endswith(path)), {"data": []}), source)


def test_a_robot_and_its_server_are_one_machine():
    farm = Bench(SERVER, ROBOT, same={"t4c.101": "astronaut"})
    farm.opened(T0, 1)
    farm.received(T0, cow(1000015, 15, "DINA 1"), 1)
    robots = {"overviews": overview((101, "Robot 1", 7, "2026-11-22T10:00:00"), (102, "Robot 2", 8, "2026-11-22T10:00:00")),
              "101/detail": {"data": {"astronautKpis": [{"numberOfMilking": 162}]}}}
    serve(farm, 0, T0, robots)
    one, two = farm.machines()
    assert (one["id"], one["name"], one["stateRaw"], one["milking"]["count"], one["animal"]["number"]) == ("astronaut", "Robot 1", "1", 162, "15")
    assert one["sources"] == [{"source": "astronaut", "id": "astronaut"}, {"source": "t4c", "id": "101"}]
    assert (two["id"], two["identifies"], two["sources"]) == ("t4c.102", True, [{"source": "t4c", "id": "102"}])
    assert farm.get("/api/machines/astronaut") == farm.get("/api/machines/Robot%201")
    # the server names the same cow later: the robot's own word goes first, and she is not told twice
    robots["overviews"] = overview((101, "Robot 1", 15, "2026-11-22T10:05:00"), (102, "Robot 2", 41, "2026-11-22T10:05:00"))
    farm.received(T0 + 20_000, cow(1000015, 15, "DINA 1"), 1)
    serve(farm, 0, T0 + 20_000, robots)
    assert farm.events() == [("identified", "astronaut", "15", T0), ("identified", "astronaut", "15", T0 + 20_000), ("identified", "t4c.102", "41", T0 + 20_000)]
    # the robot no longer says anything: then the server's word is what there is
    robots["overviews"] = overview((101, "Robot 1", 77, "2026-11-22T10:30:00"), (102, "Robot 2", 41, "2026-11-22T10:05:00"))
    farm.tasks(T0 + 60_000, 1)
    serve(farm, 0, T0 + 60_000, robots)
    assert farm.events()[3:] == [("identified", "astronaut", "77", T0 + 60_000)] and farm.machines()[0]["animal"]["number"] == "77"


def test_the_server_ends_a_visit_that_the_robot_says_nothing_of():
    """As on a real farm (31 December 2026): of a heifer that gets used to the robot it only says who she is.
    The server tells every cow once she is done, some of them twice."""
    farm = Bench(SERVER, ROBOT, same={"t4c.101": "astronaut"})
    farm.opened(T0, 1)
    when = iter(range(100))

    def server(t, number):
        farm.received(t, message(0x13B, b"\0"), 1)   # the robot is there
        serve(farm, 0, t, {"overviews": overview((101, "Robot 1", number, f"2026-11-22T10:00:{next(when):02}"))})

    def robot(t, data):
        farm.received(t, data, 1)
        farm.tasks(t, 1)

    def new():
        nonlocal known
        known, before = farm.events(), known
        return [(kind, number, (t - T0) // 1000) for kind, _, number, t in known[len(before):]]

    known = []
    server(T0, 9)
    robot(T0 + 10_000, cow(1003055, 3055, "GLORIA 3"))
    server(T0 + 15_000, 9)            # still about the one before her
    server(T0 + 196_000, 3055)
    server(T0 + 237_000, 3055)        # and once she has walked out
    assert new() == [("identified", "3055", 10), ("visitEnded", "3055", 196)]
    robot(T0 + 250_000, cow(1003055, 3055, "GLORIA 3"))   # she comes back at once
    server(T0 + 255_000, 3055)        # may be about her visit before
    assert new() == [("identified", "3055", 250)]
    server(T0 + 430_000, 3055)
    assert new() == [("visitEnded", "3055", 430)]
    # a refusal and a milking the robot tells itself
    robot(T0 + 500_000, cow(1000015, 15, "DINA 1"))
    robot(T0 + 511_000, message(0x3F7, bytes(6) + struct.pack("<HI", 18, 1000015) + bytes(18)))
    server(T0 + 513_000, 15)
    server(T0 + 560_000, 15)
    assert new() == [("identified", "15", 500), ("refused", "15", 511)]
    robot(T0 + 600_000, cow(1000041, 41, "JANNA 2"))
    robot(T0 + 600_000, message(0x002, bytes(38)))
    server(T0 + 890_000, 41)          # a few seconds before the robot
    robot(T0 + 896_000, message(0x402, bytes([1, 0, 0, 0])))
    server(T0 + 930_000, 41)
    assert new() == [("identified", "41", 600), ("visitStarted", "41", 600), ("visitEnded", "41", 896)]


def test_a_machine_keeps_its_id():
    """Whatever its address and name become, and whether the source it had it of is still there."""
    def robot(*sources, **settings):
        farm = Bench(*sources, **settings)
        if SERVER in sources:
            serve(farm, sources.index(SERVER), T0, {"overviews": overview((101, "Stal links", 7, "2026-11-22T10:00:00"))})
        return [(m["id"], m["name"]) for m in farm.machines()]
    own, same = {**ROBOT, "id": "r1"}, {"r1": "t4c.101"}
    assert robot(SERVER) == [("t4c.101", "Stal links")]
    assert robot(SERVER, own, same=same) == [("t4c.101", "Robot 1")]
    assert robot(SERVER, {**own, "name": "", "address": "10.4.1.7"}, same=same) == [("t4c.101", "Stal links")]
    assert robot(own, same=same) == [("t4c.101", "Robot 1")]
    assert robot(own, SERVER, same={"t4c.101": "r1"}) == robot(own) == [("r1", "Robot 1")]


def test_a_name_does_not_make_one_machine_of_two():
    farm = Bench({**ROBOT, "name": ""}, {**ROBOT, "address": "10.4.1.102"}, {"driver": "vc3", "name": "Gate"}, ROBOT)
    farm.opened(T0, 2)

    def telegram(endpoint):
        farm.received(T0, struct.pack("<HQIHBHHBBI", 27, 0, 0, 9, 1, 1, 5, endpoint, 3, 8) + b"\x02\x60\x070245\r", 2)
        return [(m["id"], m["name"]) for m in farm.machines()]
    robots = [("astronaut", "Lely Astronaut"), ("astronaut-2", "Robot 1"), ("astronaut-3", "Robot 1")]
    assert telegram(0x87) == [*robots, ("vc3.1:4", "Gate")]
    assert telegram(0x85) == [*robots, ("vc3.1:4", "Gate 1:4"), ("vc3.1:3", "Gate 1:3")]
    status = ctypes.c_int32()   # which of the two is not for the farm to choose
    taken(lib().agrigate_call(farm.farm, b"GET", b"/api/machines/Robot%201", b"", ctypes.byref(status)))
    assert status.value == 404 and farm.get("/api/machines/astronaut-3")["name"] == "Robot 1"


def test_ids_that_would_not_be_of_one_machine():
    for sources, id in (([ROBOT, {**ROBOT, "id": "astronaut"}], "astronaut"), ([{**ROBOT, "id": "a.b"}], "a.b")):
        error = ctypes.c_void_p()
        assert not lib().agrigate_open(json.dumps({"sources": sources}).encode(), ctypes.byref(error)) and f"'{id}'" in taken(error.value)


def test_a_cow_is_where_she_was_read_last():
    farm = Bench(ROBOT, {**ROBOT, "address": "10.4.1.102", "name": "Robot 2"}, HERD)
    farm.opened(T0, 0), farm.opened(T0, 1), farm.tasks(T0, 2)
    farm.answer(T0, 200, dpdairy(), 2)
    farm.received(T0 + 1000, cow(43, 2119, "BERTHA 4"), 0)
    assert farm.get("/api/animals/2119")["at"] == {"id": "astronaut", "name": "Robot 1", "kind": "milkingRobot", "since": "2026-11-23T10:33:21.000Z"}
    farm.received(T0 + 61_000, cow(43, 2119, "BERTHA 4"), 1)   # she walked through to the next one
    assert farm.get("/api/animals/2119")["at"]["name"] == "Robot 2"
    assert [m["animal"] and m["animal"]["name"] for m in farm.machines()] == ["BERTHA 4", "BERTHA 4"]   # each robot still says whom it read last


def test_a_responder_that_is_another_animals_number():   # FULLSENSE: collars with short numbers
    farm = Bench(HERD)
    farm.tasks(T0)
    farm.answer(T0, 200, dpdairy([dict(number=15, responder=41, name="DINA"), dict(number=41, responder=7, name="JANNA")]))
    assert farm.get("/api/animals/41")["name"] == "JANNA" and farm.get("/api/animals/7")["name"] == "JANNA" and farm.get("/api/animals/15")["name"] == "DINA"


def test_a_herd_completed_by_another_source():   # CRV knows the inseminations, the robot's server who is in the barn
    def known(life, **more):
        return {"id": life[-1], "number": "9" + life[-1], "lifeNumber": life, **more}
    stored = {"user": "farmer@example.com", "customerNumber": "NL_000000", "ubn": "0000000", "locationId": "00000", "read": "2026-11-23T04:00:00.000Z", "round": "2026-11-23T04:00:00.000Z", "lists": "2026-11-23T04:00:00.000Z", "animals": [
        known("NL 100000001", name="D. 1", production="dry", reproduction="pregnant", expectedCalving="2027-06-23", pregnantDays=67, dryOffDate="2026-04-20", daysSinceInsemination=67,
              inseminations=[{"date": "2026-09-16", "type": "ai", "sireName": "GERRIT", "sireCode": "39943"}, {"date": "2026-08-27", "type": "diy", "sireName": "PIET", "sireCode": "11111"}],
              pregnancyChecks=[{"date": "2026-10-22", "result": "pregnant"}]),
        known("NL 100000002", reproduction="pregnant", expectedCalving="2027-08-30", pregnantDays=3),
        known("NL 100000009", name="YOUNG 9", production="young")]}
    crv = {"driver": "crv", "user": "farmer@example.com", "login": "{}", "stored": stored}
    farm = Bench(crv, SERVER)
    assert [(a["number"], a["source"]) for a in farm.get("/api/animals")["animals"]] == [("91", "crv"), ("92", "crv"), ("99", "crv")]   # the server did not answer yet
    tag = farm.get("/api")["tags"]["animals"]
    serve(farm, 1, T0, {
        "v2/herds": {"data": [{"herdName": "Barn", "ucnNumber": "12345"}]},
        "Animals/active": {"data": [{"id": 4, "lifeNumber": "NL 100000001", "name": "DINA 1", "userNumber": 15, "responderNumber": "1000015"},
                                    {"id": 7, "lifeNumber": "NL 100000002", "name": "JANNA 2", "userNumber": 41, "responderNumber": "1000041"},
                                    {"id": 8, "lifeNumber": "", "name": "NEW 3", "userNumber": 91, "responderNumber": "1000091"}]},
        "status?animalIds=4&animalIds=7&animalIds=8": {"data": [{"animalId": 4, "productionStatus": "In Lactation", "productionStatusId": 1, "lactationNumber": 6},
                                                                 {"animalId": 7, "reproductionStatus": "Open", "reproductionStatusId": 1, "productionStatus": "In Lactation", "lactationNumber": 2}]}})
    animals = farm.get("/api/animals")["animals"]
    # each animal once; the server's word goes first, CRV has what it does not say
    assert [(a["number"], a["name"], a["source"]) for a in animals] == [("15", "DINA 1", "t4c"), ("41", "JANNA 2", "t4c"), ("91", "NEW 3", "t4c"), ("99", "YOUNG 9", "crv")]
    dina, janna = animals[:2]
    assert farm.get("/api")["tags"]["animals"] != tag
    assert (dina["id"], dina["responder"], dina["production"], dina["lactation"]) == ("4", "1000015", "milking", 6)
    assert (dina["reproduction"], dina["expectedCalving"], dina["pregnantDays"], dina["dryOffDate"], dina["daysSinceInsemination"]) == ("pregnant", "2027-06-23", 67, "2026-04-20", 67)
    assert [(n["date"], n["type"], n["sireName"]) for n in dina["inseminations"]] == [("2026-08-27", "diy", "PIET"), ("2026-09-16", "ai", "GERRIT")] and len(dina["pregnancyChecks"]) == 1
    # who is open at the server has no calving to expect, whatever CRV thought
    assert (janna["reproduction"], janna["expectedCalving"], janna["pregnantDays"]) == ("open", None, None)
    # by a number, the server's animal first; and a cow at a robot with all that is known of her
    assert farm.get("/api/animals/91")["name"] == "NEW 3" and farm.get("/api/animals/NL%20100000001")["source"] == "t4c"
    farm = Bench(crv, HERD, ROBOT)
    farm.tasks(T0, 1), farm.answer(T0, 200, dpdairy([dict(number=91, responder=1000015, status=5, name="DINA"), dict(number=15, responder=1000016, name="OTHER")]), 1)   # it has no life numbers
    assert [(a["number"], a["source"]) for a in farm.get("/api/animals")["animals"]] == [("91", "dairyplan"), ("15", "dairyplan"), ("92", "crv"), ("99", "crv")]
    farm.opened(T0, 2), farm.received(T0 + 1000, cow(1000015, 91, "DINA"), 2)
    assert farm.machines()[0]["animal"]["expectedCalving"] == "2027-06-23"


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


def log(farm, source, after=0):
    """A source's log, as its words that say something."""
    return [tuple(v for v in (e["kind"], e["what"], e["count"], e["error"], e["machine"] and e["machine"]["id"], e["animal"] and (e["animal"]["number"], e["animal"]["responder"])) if v)
            for e in farm.get(f"/api/sources/{source}/log?after={after}")["entries"]]


def test_what_became_of_a_source():
    farm = Bench(ROBOT, HERD)
    farm.opened(T0)
    assert log(farm, "astronaut") == []   # it had no time to say anything yet
    farm.received(T0, cow(245, 3017, "DINA 1"))
    farm.tasks(T0 + 100)
    farm.tasks(T0 + 200, 1)
    farm.answer(T0 + 200, 0, b"no such file", 1)
    farm.tasks(T0 + 300, 1)
    assert log(farm, "astronaut") == [("online",), ("identified", "astronaut", ("3017", "245"))]
    assert log(farm, "dairyplan") == [("offline", "unreachable")]
    # the same trouble again is no news, another one is; then the herd is there
    t, herd = T0 + 3_600_000, dpdairy([{"number": 3017, "name": "DINA 1", "responder": 245}])
    for status, body in ((0, b"no such file"), (0, b"no administrator"), (200, b"nothing"), (200, herd), (200, herd)):
        farm.tasks(t, 1)
        farm.answer(t, status, body, 1)
        farm.tasks(t + 100, 1)
        t += 3_600_000
    entries = farm.get("/api/sources/dairyplan/log")["entries"]
    assert [(e["kind"], e["message"]) for e in entries][:2] == [("offline", "no such file"), ("offline", "no administrator")]
    assert log(farm, "dairyplan")[2:] == [("online",), ("failed", "animals", "unexpected"), ("read", "animals", 1)], log(farm, "dairyplan")
    assert log(farm, "dairyplan", after=entries[-2]["seq"]) == [("read", "animals", 1)]
    # silent, and back: one of each
    farm.tasks(t)
    farm.tasks(t + 1000)
    farm.received(t + 2000, cow(245, 3017, "DINA 1"))
    farm.tasks(t + 2000)
    assert log(farm, "astronaut")[2:] == [("offline", "unreachable"), ("online",), ("identified", "astronaut", ("3017", "245"))], log(farm, "astronaut")


def test_a_log_keeps_its_troubles():
    """Cows do not push out why the source was away."""
    farm = Bench(ROBOT, keepLog=10)
    farm.opened(T0)
    for i in range(50):
        farm.received(T0 + i * 1000, cow(1000 + i, i + 1, f"COW {i}"))
        farm.tasks(T0 + i * 1000)
    kept = log(farm, "astronaut")
    assert len(kept) == 10 and kept[0] == ("online",) and kept[-1][-1] == ("50", "1049"), kept
    none = Bench(ROBOT, keepLog=0)
    status = ctypes.c_int32()
    taken(lib().agrigate_call(none.farm, b"GET", b"/api/sources/astronaut/log", b"", ctypes.byref(status)))
    assert status.value == 404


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
