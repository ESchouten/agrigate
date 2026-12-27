"""Offline tests: the FULLSENSE driver through the Python API, against a server that answers as a
real one does (the form of its answers; the farm is made up). Run: python3 drivers/fullsense/tests/test_fullsense.py"""
import base64, hashlib, json, math, os, queue, sys, time
from datetime import datetime, timedelta, timezone

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Bench, FakeFarm, Farm, FarmError, drivers, lib, ms, run, until

LOGIN = "POST /api/Authentication/Authenticate"
ROBOTS = "GET /api/Location/GetLocations?locationType=1"
NONE = "00000000-0000-0000-0000-000000000000"


def location(n, status=NONE, alarm=NONE, group="Groep 1"):
    return {"id": f"0000000{n}-aaaa-bbbb-cccc-000000000000", "locationType": 1, "description": f"Robot n\u00b0 {n} \U0001F404",
            "locationIndex": n, "locationGroup": {"id": "g1", "name": group} if group else None,
            "currentStatusRecordingId": status, "currentMerlinAlarmId": alarm, "currentMilkRecordingId": None}


def status(display, start="2026-11-22T14:30:00.067605"):   # UTC, though it does not say so
    return {"id": "s", "locationId": "l", "start": start, "end": None, "operationStatus": 1, "status": 7, "displayStatus": display}


def server() -> FakeFarm:
    farm = FakeFarm(LOGIN)
    farm.routes = {
        LOGIN: lambda body: {"token": farm.token, "refreshToken": "r", "expiration": "2026-11-22T17:00:00Z", "isApplication": False}
        if body == {"userName": "erik", "password": "geheim"} else (401, ""),
        ROBOTS: [
            location(1, status="s-1"), location(2, status="s-2", alarm="a-2"), location(3, group=None)],
        "GET /api/MerlinStatus/GetMerlinStatus?merlinStatusId=s-1": status(4),
        "GET /api/MerlinStatus/GetMerlinStatus?merlinStatusId=s-2": status(5, start="2026-11-22T14:12:00.5"),
        "GET /api/MerlinAlarm/GetMerlinAlarm?merlinAlarmId=a-2": {
            "timestamp": "2026-11-22T14:12:00.896094", "locationId": "l", "locationDescription": None,
            "alarmClass": 4, "alarmCode": 16, "animalNumber": None, "animalId": "c-1", "milkRecordingId": "m-0"},
    }
    return farm


FARM = f"/ICAR/locations/fw.farmIdentifier/{NONE}/"
DAY = 86400


def iso(t: float) -> str:
    return datetime.fromtimestamp(t, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def days_ago(n: int) -> str:   # a day's date, as the server gives it at 08:00 UTC
    return (datetime.now(timezone.utc) - timedelta(days=n)).strftime("%Y-%m-%dT08:00:00Z")


def cow(guid, number, name, life, tag="", lactation="Lactating", reproduction="Pregnant", status="Alive", born="2020-02-29T23:00:00Z"):   # a day: the farm's midnight, in UTC
    others = [{"id": id, "scheme": scheme} for id, scheme in ((tag, "fw.tagType1"), (life, "fw.registrationNumber")) if id]
    return {"meta": {"modified": "2026-11-20T10:00:00Z"}, "identifier": {"id": guid, "scheme": "fw.animalIdentifier"},
            "alternativeIdentifiers": others, "specie": "Cattle", "gender": "Female",
            "birthDate": born, "managementTag": number, "name": name, "status": status, "healthStatus": "Healthy",
            "lactationStatus": lactation, "reproductionStatus": reproduction}


def event(guid, when, **more):
    return {"meta": {}, "animal": {"id": guid, "scheme": "fw.animalIdentifier"}, "eventDateTime": when, **more}


def members(*items):
    return {"view": {"totalItems": len(items), "totalPages": 1, "pageSize": len(items), "currentPage": 1}, "member": list(items)}


def robot(n):   # its name, which a milking calls its box number
    return location(n)["description"]


def visit(box, start, kg, complete=True, unit="KGM"):
    return {"meta": {}, "animal": {"id": "c-1", "scheme": "fw.animalIdentifier"}, "milkingStartingDateTime": start,
            "milkingDuration": {"unitCode": "SEC", "value": 301}, "milkingType": "Automated", "milkingMilkWeight": {"unitCode": unit, "value": kg},
            "milkingComplete": complete, "milkingBoxNumber": box}


def with_icar(farm: FakeFarm) -> FakeFarm:
    farm.routes.update({
        "GET /ICAR/locations": members({"meta": {}, "identifier": {"id": NONE, "scheme": "fw.farmIdentifier"}, "name": "Boerderij", "timeZoneId": "Etc/UTC"}),
        "GET " + FARM + "animals": members(
            cow("c-1", "15", "DINA", "\t NL 1000 0000 1 ", tag="41"),   # her responder is another cow's number
            cow("c-2", "41", "JANNA", "NL100000002", tag="7", reproduction="Inseminated"),
            cow("c-3", "3055", "GLORIA", "", lactation="Dry", reproduction="Open", born="2025-05-17T22:00:00Z"),
            cow("c-4", "99", "WEG", "NL 100000004", status="OffFarm")),
        "GET " + FARM + "parturitions": members(event("c-1", days_ago(400)), event("c-1", days_ago(160)), event("c-9", days_ago(3))),
        "GET " + FARM + "inseminations": members(event("c-1", days_ago(90), id="i1"), event("c-1", days_ago(67), id="i2"), event("c-2", days_ago(10), id="i3")),
        "GET " + FARM + "pregnancy-checks": members(event("c-1", days_ago(30), result="Multiple"), event("c-2", days_ago(200), result="Empty")),
        "GET " + FARM + "heats": members(event("c-1", days_ago(88), heatDetectionMethod="Other"), event("c-2", days_ago(10), heatDetectionMethod="Visual")),
        "GET " + FARM + "drying-offs": members(event("c-1", days_ago(220), id="l1")),
        "GET " + FARM + "do-not-breeds": members(event("c-2", days_ago(300), doNotBreed=False)),
        "GET " + FARM + "lactations": members(
            {"meta": {}, "id": "l1", "animal": {"id": "c-1", "scheme": "fw.animalIdentifier"}, "beginDate": days_ago(400), "endDate": days_ago(220), "parity": 5, "lactationLength": 180},
            {"meta": {}, "id": "l2", "animal": {"id": "c-1", "scheme": "fw.animalIdentifier"}, "beginDate": days_ago(160), "parity": 6, "lactationLength": 160},
            {"meta": {}, "id": "l3", "animal": {"id": "c-2", "scheme": "fw.animalIdentifier"}, "beginDate": days_ago(100), "parity": 2, "lactationLength": 100}),
    })
    return farm


def source(server, user="erik", password="geheim", read=("machines",)):
    return {"driver": "fullsense", "address": server.address, "user": user, "password": password, "read": list(read)}


def read(server):
    with Farm([source(server)]) as farm:
        assert farm.sources()[0]["error"] is None, farm.sources()
        return farm.machines()


def test_driver_is_listed():
    assert {"id": "fullsense", "name": "Fullwood FULLSENSE", "reads": ["machines", "animals", "presence"], "over": "http", "port": 12080, "address": "required", "login": "user", "machine": None, "setup": True, "bluetooth": None, "home": None, "farm": []} in drivers()
    assert [d["id"] for d in drivers() if d["setup"]] == ["fullsense"]


def test_robots_states_and_alarm():
    one, two, three = read(server())
    assert (one["name"], one["group"], one["state"], one["stateRaw"], one["stateSince"]) == \
        ("Robot n\u00b0 1 \U0001F404", "Groep 1", "working", "Milking", "2026-11-22T14:30:00.067Z")
    assert one["alarms"] == [] and one["milking"] is None
    assert (two["state"], two["stateRaw"]) == ("assistance", "WaitingForAssistance")
    assert two["alarms"] == [{"time": "2026-11-22T14:12:00.896Z", "severity": "warning", "code": "ArmAssistRequest", "text": "Arm assist request"}]
    assert (three["group"], three["state"], three["stateRaw"], three["stateSince"]) == (None, "unknown", None, None)   # no status recording


def test_every_state_of_the_server_has_a_word():
    names = ["Emergency", "Alarm", "WaitingForCow", "Milking", "WaitingForAssistance", "Cleaning", "Paused", "Offline", "Idle", "Releasing"]
    states = ["emergency", "alarm", "idle", "working", "assistance", "cleaning", "paused", "offline", "idle", "working"]
    for number, (name, state) in enumerate(zip(names, states), 1):
        for given in (number, name):   # a server may give the number or the name
            farm = server()
            farm.routes["GET /api/MerlinStatus/GetMerlinStatus?merlinStatusId=s-1"] = status(given)
            robot = read(farm)[0]
            assert (robot["state"], robot["stateRaw"]) == (state, name)
    farm = server()
    farm.routes["GET /api/MerlinStatus/GetMerlinStatus?merlinStatusId=s-1"] = status(42)
    assert read(farm)[0]["state"] == "unknown"


def test_alarm_codes_and_no_alarm():
    farm = server()
    alarm = farm.routes["GET /api/MerlinAlarm/GetMerlinAlarm?merlinAlarmId=a-2"]
    for code, cls, expect in ((113, 3, ("error", "MerlinNotCleaning")), (99, 0, ("info", "MilkpumpSpeedLow")), (98, 1, ("warning", "98")),
                              ("VacuumPump", "Warning", ("warning", "VacuumPump")), (500, 5, ("unknown", "500"))):
        alarm.update(alarmCode=code, alarmClass=cls)
        got = read(farm)[1]["alarms"][0]
        assert (got["severity"], got["code"]) == expect
    alarm.update(alarmCode=0)
    assert read(farm)[1]["alarms"] == []


def test_only_reads_and_never_the_robots_own_calls():
    farm = with_icar(server())
    with Farm([source(farm, read=["machines", "animals", "presence"])]) as f:
        assert len(f.machines()) == 3 and len(f.animals()) == 3
    assert [k for k, _ in farm.asked if not k.startswith("GET ")] == [LOGIN]
    assert not [k for k, _ in farm.asked if "/device/" in k]


def test_wrong_password():
    with Farm([source(server(), password="fout")]) as f:
        assert f.sources()[0]["error"] == "loginRejected" and f.machines() == []


def test_a_new_login_when_it_ran_out():
    farm = server()
    with Farm([source(farm)]) as f:
        farm.token = "login-2"
        assert f.refresh()[0]["error"] is None and len(f.machines()) == 3 and farm.count(LOGIN) == 2


def test_a_missing_status_is_left_out():
    farm = server()
    del farm.routes["GET /api/MerlinStatus/GetMerlinStatus?merlinStatusId=s-1"]
    with Farm([source(farm)]) as f:
        assert [m["state"] for m in f.machines()] == ["unknown", "assistance", "unknown"]
        assert "HTTP 404" in f.sources()[0]["reads"]["machines"]["message"]


def test_the_figures_of_the_last_24_hours():
    farm, now = with_icar(server()), time.time()
    farm.routes["GET " + FARM + "milking-visits?pageSize=100&currentPage=1&*"] = {
        "view": {"totalItems": 6, "totalPages": 2, "pageSize": 3, "currentPage": 1},
        "member": [visit(robot(1), iso(now - 3600), 10.5), visit(robot(1), iso(now - 600), 0.4, complete=False), visit(robot(2), iso(now - 7200), 12000, unit="GRM")]}
    farm.routes["GET " + FARM + "milking-visits?pageSize=100&currentPage=2&*"] = {
        "view": {"totalItems": 6, "totalPages": 2, "pageSize": 3, "currentPage": 2},
        "member": [visit(robot(1), iso(now - 2 * DAY), 9.0),   # changed lately, milked two days ago
                   visit(robot(9), iso(now - 60), 9.0),          # a box the server did not list
                   visit(robot(1), iso(now - 300), 8.25)]}
    one, two, three = read(farm)
    assert one["milking"] == {"kg": 19.15, "count": 2, "failed": 1} and ms(one["lastVisit"]) == int(now - 300) * 1000
    assert two["milking"] == {"kg": 12, "count": 1, "failed": 0}
    assert three["milking"] == {"kg": 0, "count": 0, "failed": 0} and three["lastVisit"] is None
    asked = [k for k, _ in farm.asked if "milking-visits" in k][0]
    since = datetime.strptime(asked.split("meta-modified-from=")[1], "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc).timestamp()
    assert abs(since - (now - DAY)) < 5


def test_two_robots_with_one_name_have_no_figures():
    farm, now = with_icar(server()), time.time()
    farm.routes[ROBOTS][1]["description"] = robot(1)
    farm.routes["GET " + FARM + "milking-visits?pageSize=100&currentPage=1&*"] = members(visit(robot(1), iso(now - 600), 10.5), visit(robot(3), iso(now - 900), 7.5))
    assert [(m["milking"], ms(m["lastVisit"])) for m in read(farm)] == [(None, None), (None, None), ({"kg": 7.5, "count": 1, "failed": 0}, int(now - 900) * 1000)]


def test_the_herd_from_icar():
    farm = with_icar(server())
    with Farm([source(farm, read=["animals"])]) as f:
        herd = f.animals()
    assert [a["number"] for a in herd] == ["15", "41", "3055"]   # not the one that left the farm
    dina, janna, gloria = herd
    assert (dina["id"], dina["name"], dina["lifeNumber"], dina["birthDate"]) == ("c-1", "DINA", "NL 100000001", "2020-03-01")
    assert (janna["lifeNumber"], gloria["birthDate"]) == ("NL 100000002", "2025-05-18")
    assert [a["responder"] for a in herd] == ["41", "7", None]
    assert (dina["production"], dina["reproduction"], dina["reproductionRaw"], dina["lactation"]) == ("milking", "pregnant", "Pregnant", 6)
    assert (dina["calvingDate"], dina["dryOffDate"]) == (days_ago(160)[:10], days_ago(220)[:10])
    assert (dina["daysInMilk"], dina["pregnantDays"], dina["daysSinceInsemination"], dina["daysSinceHeat"], dina["inseminationsThisLactation"]) == (160, 67, 67, 88, 2)
    assert [i["date"] for i in dina["inseminations"]] == [days_ago(90)[:10], days_ago(67)[:10]]
    assert dina["pregnancyChecks"] == [{"date": days_ago(30)[:10], "result": "pregnant"}]
    assert dina["heats"] == [{"date": days_ago(88)[:10], "method": "unknown"}]
    assert (janna["reproduction"], janna["doNotBreedDate"], janna["lactation"], janna["daysInMilk"]) == ("inseminated", None, 2, 100)
    assert (gloria["production"], gloria["lactation"], gloria["lifeNumber"], gloria["daysInMilk"]) == ("young", 0, None, None)


def test_no_icar_for_this_user():
    farm = server()
    farm.routes["GET /ICAR/locations"] = (403, "")   # a user of the type "Gebruiker", not "Programma"
    with Farm([source(farm, read=["machines", "animals"])]) as f:
        source_, = f.sources()
        assert source_["error"] is None and '403: only a user of the type "Programma"' in source_["reads"]["animals"]["message"]   # left out, and said
        assert f.animals() == [] and f.machines()[0]["state"] == "working"   # the robots still are


def test_a_herd_that_fails_otherwise_is_an_error():
    farm = with_icar(server())
    with Farm([source(farm, read=["animals"])]) as f:
        farm.routes["GET /ICAR/locations"] = (500, "")
        assert f.refresh()[0]["error"] == "unexpected" and len(f.animals()) == 3   # what was read before stays


def recording(number, name, start, decision=0, finished=False):   # the cow without her tags; the time without its "Z"
    return {"id": "m", "animalId": "c", "locationId": "l", "milkingStartTime": iso(start)[:-1] + ".719963", "isFinished": finished, "merlinDecision": decision,
            "destination": 0, "endOfMilkingStatus": 3, "animal": {"id": "c", "animalNumber": number, "name": name, "tags": [], "tagNumbers": ""}}


def kinds(f):
    return [(e["kind"], e["animal"] and e["animal"]["number"]) for e in f.events()["events"]]


def test_which_cow_is_in_a_robot():
    farm, now = server(), time.time()
    robots = farm.routes[ROBOTS]
    robots[0]["currentMilkRecordingId"] = "m-1"
    farm.routes["GET /api/Milking/GetMilkRecording?id=m-1"] = recording(15, "DINA", now - 60)
    with Farm([source(farm, read=["presence"])]) as f:
        machines = f.machines()
        assert [(m["name"], m["kind"], m["identifies"]) for m in machines] == [(f"Robot n° {n} 🐄", "milkingRobot", True) for n in (1, 2, 3)]
        start, animal = int(now - 60) * 1000, machines[0]["animal"]
        assert (animal["number"], animal["name"], animal["responder"], ms(animal["since"]) // 1000 * 1000) == ("15", "DINA", None, start)
        assert ms(machines[0]["visitSince"]) // 1000 * 1000 == start and machines[0]["state"] == "working" and machines[1]["animal"] is None
        assert kinds(f) == [("identified", "15"), ("visitStarted", "15")] and ms(f.events()["events"][1]["time"]) // 1000 * 1000 == start
        f.refresh()   # nothing new
        assert len(kinds(f)) == 2
        farm.routes["GET /api/Milking/GetMilkRecording?id=m-1"] = recording(15, "DINA", now - 60, finished=True)
        f.refresh()
        assert kinds(f)[2:] == [("visitEnded", "15")] and f.machines()[0]["visitSince"] is None
        robots[0]["currentMilkRecordingId"] = "m-2"   # the next cow, sent away: not her time yet
        farm.routes["GET /api/Milking/GetMilkRecording?id=m-2"] = recording(41, "JANNA", math.ceil(time.time()) + 1, decision="NotAllowed")
        f.refresh()
        robots[0]["currentMilkRecordingId"] = None
        f.refresh()
        assert kinds(f)[3:] == [("identified", "41"), ("refused", "41")]
        assert f.machines()[0]["animal"]["number"] == "41"


def test_a_milking_done_between_two_reads():
    farm, now = server(), time.time()
    farm.routes[ROBOTS][1]["currentMilkRecordingId"] = "m-3"
    farm.routes["GET /api/Milking/GetMilkRecording?id=m-3"] = recording(7, "ROOS", now - 600, finished=True)
    with Farm([source(farm, read=["presence"])]) as f:
        f.refresh()
        assert [(e["kind"], e["machine"]["id"].removeprefix("fullsense.")[:8]) for e in f.events()["events"]] == [("identified", "00000002"), ("visitStarted", "00000002"), ("visitEnded", "00000002")]


class Hub:
    """The server's live messages (/StatusHub) as a real one sends them: JSON in a text, with a capital to
    each name, and every text ends in 0x1E. Keeps what was sent to it."""
    END = "\x1e"

    def __init__(self, farm, opens=True):
        self.got, self.out, self.opened = [], queue.Queue(), 0
        farm.streams["GET /StatusHub"] = self.serve if opens else (lambda handler: handler.send_error(404))

    def serve(self, handler):
        self.opened += 1
        accept = base64.b64encode(hashlib.sha1((handler.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest())
        handler.connection.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + b"\r\n\r\n")
        first, size = handler.rfile.read(2)
        assert first == 0x81 and size & 0x80   # one whole text, masked as a client has to
        mask, data = handler.rfile.read(4), handler.rfile.read(size & 0x7F)
        self.got.append(bytes(b ^ mask[i % 4] for i, b in enumerate(data)).decode())
        self.tell("{}")
        while (text := self.out.get()) is not None:
            data = text.encode()
            size = bytes([len(data)]) if len(data) < 126 else b"\x7e" + len(data).to_bytes(2, "big")
            handler.connection.sendall(b"\x81" + size + data)

    def tell(self, *texts):
        self.out.put("".join(t + self.END for t in texts))

    def drop(self):
        self.out.put(None)


def told(name, n, **fields):
    id = location(n)["id"]
    return json.dumps({"type": 1, "target": f"{name}UpdateMessageEntity{id}", "arguments": [json.dumps({"LocationId": id, **fields})]})


def told_status(n, code, display=3):
    return told("Status", n, Start="2026-12-01T05:00:00.1234567Z", OperationStatus=1, Status=code, DisplayStatus=display)


def told_milking(n, number, name, kg=None):
    return told("Milking", n, ExpectedYield=9.5, CurrentYield=kg, Destination=-1, AnimalId="c",
                Animal={"AnimalNumber": number, "Name": name, "Tags": [], "TagNumbers": "", "Id": "c"})


def listening(farm, hub):
    """A farm that the server tells by itself which cow is where: what was so before is asked once more."""
    f = Farm([source(farm, read=["presence"])])
    until(lambda: hub.got and farm.count(ROBOTS) == 2)
    f.ready()
    return f


def test_the_server_tells_which_cow_is_let_go():
    farm = server()
    hub = Hub(farm)
    with listening(farm, hub) as f:
        asked = len(farm.asked)
        hub.tell(told_status(1, 5), told_status(1, 6), told_status(1, 6))
        hub.tell(told_status(1, 7), told_milking(1, 15, "DINA"))
        until(lambda: f.machines()[0]["visitSince"])
        assert f.machines()[0]["animal"]["number"] == "15" and f.machines()[0]["name"] == robot(1)
        hub.tell(told_milking(1, 15, "DINA", 4.2), '{"type":6}', told_status(1, 8, 5), told_status(1, 7), told_milking(1, 15, "DINA", 9.1))
        hub.tell(told_status(1, 10, 10))
        hub.tell(told_milking(1, 15, "DINA", 9.3), told_status(1, 0, 9), told_status(1, 4), told_milking(1, 15, "DINA", 9.3))   # still of the cow let go
        hub.tell(told_status(1, 5), told_status(1, 6), told_status(1, 10, 10), told_status(1, 10, 10))   # a cow that was not milked
        hub.tell(told_status(1, 5), told_status(1, 6), told_status(1, 7), told_milking(1, 15, "DINA"), told_status(1, 10, 10))   # and the first one again
        until(lambda: sum(k == "visitEnded" for k, _ in kinds(f)) == 3)
        assert [e for e in kinds(f) if e[0] != "identified"] == [
            ("visitStarted", "15"), ("visitEnded", "15"), ("visitEnded", None), ("visitStarted", "15"), ("visitEnded", "15")]
        assert {e["machine"]["id"].removeprefix("fullsense.")[:8] for e in f.events()["events"]} == {"00000001"}
        assert len(farm.asked) == asked   # all of it without a question
    assert hub.got == ['{"protocol":"json","version":1}\x1e'] and hub.opened == 1


def test_a_cow_in_the_robot_before_the_server_told():
    farm, now = server(), time.time()
    hub = Hub(farm)
    farm.routes[ROBOTS][0]["currentMilkRecordingId"] = "m-1"
    farm.routes["GET /api/Milking/GetMilkRecording?id=m-1"] = recording(15, "DINA", now - 60)
    with listening(farm, hub) as f:
        hub.tell(told_milking(1, 15, "DINA", 3.0), told_status(1, 10, 10))
        until(lambda: not f.machines()[0]["visitSince"])
        assert kinds(f) == [("identified", "15"), ("visitStarted", "15"), ("visitEnded", "15")]


def test_asked_again_when_the_server_stops_telling():
    farm = server()
    hub = Hub(farm)
    with listening(farm, hub) as f:
        hub.tell(told_status(1, 7), told_milking(1, 15, "DINA"))
        until(lambda: f.machines()[0]["visitSince"])
        farm.routes[ROBOTS][0]["currentMilkRecordingId"] = "m-1"   # the same milking, by the server's clock
        farm.routes["GET /api/Milking/GetMilkRecording?id=m-1"] = recording(15, "DINA", time.time() + 3)
        hub.drop()
        until(lambda: farm.count("GET /api/Milking/GetMilkRecording?id=m-1") == 1)
        assert farm.count(ROBOTS) == 3 and kinds(f) == [("identified", "15")]   # its start is told after 10 s
        farm.routes["GET /api/Milking/GetMilkRecording?id=m-1"] = recording(15, "DINA", time.time() + 3, finished=True)
        until(lambda: len(kinds(f)) == 3, 15)
        assert kinds(f) == [("identified", "15"), ("visitStarted", "15"), ("visitEnded", "15")]


def test_a_server_that_does_not_tell_is_asked():
    farm = server()
    Hub(farm, opens=False)
    with Farm([source(farm, read=["presence"])]) as f:
        until(lambda: farm.count("GET /StatusHub"))
        time.sleep(1.5)
        assert farm.count("GET /StatusHub") == 1 and farm.count(ROBOTS) == 1   # not again and again
        f.refresh()
        assert farm.count(ROBOTS) == 2 and f.sources()[0]["error"] is None


def test_nothing_but_hello_and_still_here_is_sent():
    b = Bench({"driver": "fullsense", "address": "fullsense.test", "user": "erik", "password": "geheim", "read": ["presence"]})
    login, = b.tasks(1000)   # no line before there is a login
    assert login["url"] == "http://fullsense.test:12080/api/Authentication/Authenticate"
    b.answer(1000, 200, {"token": "t-1"})
    line = next(task for task in b.tasks(1000) if task["do"] == "open")["line"]
    assert line == {"kind": "websocket", "url": "ws://fullsense.test:12080/StatusHub", "headers": {"Authorization": "Bearer t-1"}}
    lib().agrigate_opened(b.farm, 0, 1000)
    sent = []
    for t in range(1000, 62000, 100):
        sent += [(t, said) for said in b.sent(t)]
        if t % 15000 == 1000:
            b.received(t, b"{}\x1e" if t == 1000 else b'{"type":6}\x1e')
    assert sent[0] == (1000, b'{"protocol":"json","version":1}\x1e')
    assert sent[1:] == [(1000 + 15000 * i, b'{"type":6}\x1e') for i in range(1, 5)]   # the server hangs up after 30 s without
    assert b.source(62000)["online"]
    assert {"do": "close"} in b.tasks(61000 + 41000)   # silent for 40 s: gone, whatever the connection says


def setup_server(users=()):
    """A server with user management: the administrator erik, and what the setup makes."""
    farm, made = server(), {}
    accounts = {"erik": "geheim"}

    def login(body):
        ok = accounts.get(body["userName"]) == body["password"]
        return {"token": farm.token, "refreshToken": "r", "expiration": "2026-11-26T20:00:00Z", "shouldChangePassword": False,
                "isApplication": body["userName"] != "erik"} if ok else (400, '{"title": "Invalid credentials"}')

    def save(body):
        made["user"] = body
        accounts[body["userName"]] = body["oneTimePassword"]
        return 200, ""

    def change(body):
        if accounts.get(body["userName"]) != body["password"]:
            return 400, '{"title": "Wrong password"}'
        accounts[body["userName"]] = body["newPassword"]
        return 200, ""

    farm.routes.update({LOGIN: login, "GET /api/Settings/GetRoles": ["User", "Application"],
                        "GET /api/Settings/GetUsers": [{"id": "u-1", "isActive": True, "userName": "erik", "role": "User"}, *users],
                        "POST /api/Settings/SaveUser": save, "POST /api/Authentication/ChangeUserPassword": change})
    return farm, made


def set_up(farm, password="eigen-wachtwoord"):
    with Farm([source(farm, read=[])]) as f:
        f.setup("fullsense", "Agrigate", password)


def test_setup_makes_the_program_user():
    farm, made = setup_server()
    set_up(farm)
    user = made["user"]
    assert (user["userName"], user["role"], user["isActive"]) == ("Agrigate", "Application", True) and "id" not in user
    assert user["oneTimePassword"] != "eigen-wachtwoord"   # used once, then changed to the user's own
    with Farm([source(farm, "Agrigate", "eigen-wachtwoord")]) as f:
        assert len(f.machines()) == 3
    writes = [k for k, _ in farm.asked if not k.startswith("GET ") and k != LOGIN]
    assert writes == ["POST /api/Settings/SaveUser", "POST /api/Authentication/ChangeUserPassword"]


def test_setup_again_gives_the_user_a_new_password():
    farm, made = setup_server([{"id": "u-7", "isActive": True, "userName": "Agrigate", "role": "Application"}])
    set_up(farm, "nieuw")
    assert made["user"]["id"] == "u-7"


def test_setup_without_a_program_role():
    farm, made = setup_server()
    farm.routes["GET /api/Settings/GetRoles"] = ["User"]
    try:
        set_up(farm)
        assert False
    except FarmError as e:
        assert e.error == "unexpected" and "(User)" in str(e)
    assert not made


if __name__ == "__main__":
    run(globals())
