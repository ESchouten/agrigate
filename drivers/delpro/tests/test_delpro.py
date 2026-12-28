"""Offline tests: the DelPro driver through the Python API, against a gateway that answers in the shape
of a real one (every number, name and id here is made up).
Run: python3 drivers/delpro/tests/test_delpro.py"""
import os, sys, threading
from html import escape
from xml.etree import ElementTree

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Bench, FakeFarm, Farm, closed_address, drivers, ms, run, until

PATH = "/GatewaySoapService"
T0 = ms("2026-12-01T12:00:00Z")
NEVER, LONG_AGO = "0001-01-01T00:00:00Z", "1754-01-01T00:00:00Z"
TEMPURI = "{http://tempuri.org/}"


def id(n):
    return f"0000000a-0000-4000-8000-{n:012d}"


def device(n, name, kind="VmsMilkingStationDevice", type="MS", active="true"):
    return {"ObjectGuid": id(n), "ObjectId": str(n), "Name": name, "Active": active, "ObjectType": kind, "DeviceType": type}


def cow(n, name, lactation, status, calved=NEVER, inseminated=NEVER, heat=NEVER, expected=NEVER, dried=NEVER, drying="false", exited="false"):
    return {"ObjectGuid": id(1000 + n), "Number": str(n), "Name": name, "TransponderID": f"528000000{n:06d}", "Group": "2", "LactationNumber": str(lactation),
            "ReproductionStatus": status, "LastLactationChangeDate": calved, "LastInseminationDate": inseminated, "LastHeatDate": heat, "ExpectedCalvingDate": expected,
            "LastDryOffDate": dried, "BirthDate": "2021-03-09T23:00:00Z", "IsDryingOff": drying, "IsExited": exited}


class Delpro:
    """The gateway: its objects, and which of them are new or changed."""

    def __init__(self):
        self.objects = {
            "MilkingDevice": [device(1, "VMS 1"), device(2, "VMS 2")],
            "Animal": [cow(11, "Anna", 2, "Bred", "2026-07-04", "2026-10-09T22:00:00.010Z", "2026-10-09T22:00:00.007Z"),
                       cow(12, "Berta & Zoë", 3, "Pregnant", "2025-12-01", "2026-06-13T22:00:00.010Z", expected="2027-03-22T23:00:00.010Z")],
            "DeviceEvent": []}
        self.news, self.asked, self.unknown = [], [], ()   # [unknown]: what an older one does not have
        self.answers = None   # so many, then it is gone

    def happened(self, robot, animal, what, when, category="General"):
        n = len(self.objects["DeviceEvent"]) + 5000
        self.objects["DeviceEvent"].append({"ObjectGuid": id(n), "Animal": id(1000 + animal), "Category": category, "Device": id(robot).upper(), "DeviceEventId": what,
                                            "EventDateTime": f"2026-12-01T{when}Z"})
        self.new("DeviceEvent", n, robot)
        return n

    def new(self, kind, n, parent=0):
        self.news.append({"ObjectType": kind, "Action": "Updated", "ObjectId": id(n).upper(), "ParentId": id(parent)})

    def answer(self, body):
        """To one request, as (status, text)."""
        if self.answers is not None:
            if not self.answers:
                return 0, "gone"
            self.answers -= 1
        call, = ElementTree.fromstring(body)[0]
        assert call.tag == TEMPURI + "GetData", call.tag
        wanted, = ElementTree.fromstring(call.findtext(TEMPURI + "xmlData"))
        kind, names, ids = wanted.get("name"), [p.get("name") for p in wanted.findall("property")], [v.text for v in wanted.iter("value")]
        self.asked.append((kind, len(ids)))
        if missing := next((n for n in names if n in self.unknown), None):
            return self.wrong(f"ObjectMapping: Property '{missing}' is not defined.")
        if kind == "DataNotification":
            last = wanted.findtext("where/lastKnownNotification")
            all_ = [("DataNotification", n) for n in (self.news[int(last) + 900:] if last else [])] + [("LastNotification", {"Number": str(len(self.news) - 900)})]
        else:
            all_ = [(kind, {n: o[n] for n in names}) for o in self.objects[kind] if not ids or o["ObjectGuid"] in ids]
        return self.said("<ddmData>\r\n" + "".join(f'  <object name="{k}">\r\n' + "".join(self.property(*p) for p in o.items()) + "  </object>\r\n" for k, o in all_) + "</ddmData>")

    @staticmethod
    def property(name, value):
        kind = {"Group": ' objectType="AnimalGroup"', "Animal": ' objectType="Animal"'}.get(name, "")
        text = escape(value).encode("ascii", "xmlcharrefreplace").decode()
        return f'    <property name="{name}"{kind}>{text}</property>\r\n' if value else f'    <property name="{name}"{kind} />\r\n'

    @staticmethod
    def said(xml):
        return 200, ('<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body><GetDataResponse xmlns="http://tempuri.org/"><GetDataResult>'
                     + escape('<?xml version="1.0" encoding="utf-8"?>\r\n' + xml, quote=False) + "</GetDataResult></GetDataResponse></s:Body></s:Envelope>")

    @classmethod
    def wrong(cls, why):
        return cls.said(f'<Error type="GetData" id="0"><message error="GatewayException">{escape(why)}</message></Error>')


def farm_of(server, *read, t=T0):
    """A farm that has read all of it once."""
    farm = Bench({"driver": "delpro", "address": "192.168.1.10", **({"read": read} if read else {})})
    ask(farm, server, t)
    return farm


def ask(farm, server, t):
    """Everything it asks at t, answered."""
    while tasks := farm.tasks(t):
        for task in tasks:
            status, text = server.answer(task["body"])
            farm.answer(t, status, text.encode())


def notes(farm):
    return [e["message"] for e in farm.get("/api/sources/delpro/log")["entries"] if e["kind"] == "note"]


def test_driver():
    assert {"id": "delpro", "name": "DeLaval DelPro", "reads": ["machines", "animals", "presence"], "over": "http", "port": 28080, "address": "required",
            "login": "none", "machine": None, "setup": False, "bluetooth": None, "home": None, "farm": []} in drivers()


def test_how_it_asks():
    """Only ever GetData, that changes nothing (Delpro.answer takes nothing else either), as a client of its own."""
    clients = set()
    for address, url in (("192.168.1.10", "http://192.168.1.10:28080"), ("delpro.local:81/", "http://delpro.local:81"), ("https://delpro.local", "https://delpro.local:28080")):
        task, = Bench({"driver": "delpro", "address": address}).tasks(T0)
        assert (task["do"], task["method"], task["url"]) == ("request", "POST", url + PATH)
        assert task["headers"] == {"Content-Type": "text/xml; charset=utf-8", "SOAPAction": '"http://tempuri.org/IGatewayService/GetData"'}
        call, = ElementTree.fromstring(task["body"])[0]
        assert [(e.tag.removeprefix(TEMPURI), e.text) for e in call][1:3] == [("user", "Vms"), ("password", None)]
        clients.add(call.findtext(TEMPURI + "clientId"))
    assert len(clients) == 3 and all(len(c) == 36 and c[14] == "4" for c in clients)


def test_robots():
    server = Delpro()
    server.objects["MilkingDevice"] += [device(3, "VMS 3", active="false"), device(4, "Stand 4", "MilkingPoint", "MP")]
    farm = farm_of(server)
    assert [(m["id"], m["name"], m["kind"], m["state"], m["animal"], m["identifies"]) for m in farm.machines()] == [
        ("delpro.1", "VMS 1", "milkingRobot", "unknown", None, True), ("delpro.2", "VMS 2", "milkingRobot", "unknown", None, True)]
    ask(farm, server, T0 + 300_000)
    assert notes(farm) == ["left out, not a milking robot: Stand 4 (MilkingPoint)"]   # once


def test_herd():
    server = Delpro()
    server.objects["Animal"] += [
        cow(13, "Clara", 4, "Dry", "2025-11-21", "2026-03-01T23:00:00.010Z", expected="2026-12-09T23:00:00.010Z", dried="2026-10-19T22:00:00Z", drying="true"),
        cow(14, "", 0, "Heifer", LONG_AGO), cow(15, "Dora", 6, "DoNotBreed", "2026-11-24"), cow(16, "Gone", 5, "Open", "2026-01-01", exited="true"), cow(0, "Unknown", 0, "Unknown")]
    animals = {a["number"]: a for a in farm_of(server).get("/api/animals")["animals"]}
    assert list(animals) == ["11", "12", "13", "14", "15"]

    def of(number, *fields):
        return tuple(animals[number][f] for f in fields)
    assert of("11", "id", "name", "responder", "group", "birthDate", "lifeNumber") == (id(1011), "Anna", "528000000000011", "2", "2021-03-10", None)
    assert of("11", "production", "lactation", "calvingDate", "daysInMilk", "dryOffDate") == ("milking", 2, "2026-07-04", 150, None)
    # a day is told by the moment it starts here, and some milliseconds
    assert of("11", "reproduction", "reproductionRaw", "daysSinceInsemination", "daysSinceHeat", "pregnantDays", "inseminationsThisLactation") == ("inseminated", "Bred", 52, 52, None, None)
    assert [i["date"] for i in animals["11"]["inseminations"]] == [h["date"] for h in animals["11"]["heats"]] == ["2026-10-10"]
    assert of("12", "name", "reproduction", "pregnantDays", "expectedCalving", "daysInMilk") == ("Berta & Zoë", "pregnant", 170, "2027-03-23", 365)
    assert of("13", "production", "reproduction", "expectedCalving", "dryOffDate", "daysInMilk") == ("dry", "pregnant", "2026-12-10", "2026-10-20", None)
    assert of("14", "name", "production", "reproduction", "lactation", "calvingDate", "daysInMilk") == (None, "young", "open", 0, None, None)
    assert of("15", "production", "reproduction", "daysInMilk") == ("milking", "doNotBreed", 7)


def test_an_older_server():
    """What it does not have of an animal is left out; what the robots ask themselves it always has."""
    server = Delpro()
    server.unknown = ("BirthDate", "IsDryingOff")
    farm = farm_of(server, "animals")
    assert [(a["number"], a["birthDate"], a["calvingDate"]) for a in farm.get("/api/animals")["animals"]] == [("11", None, "2026-07-04"), ("12", None, "2025-12-01")]
    assert len(server.asked) == 3 and len(notes(farm)) == 2 and "'BirthDate'" in notes(farm)[0]
    ask(farm, server, T0 + 300_000)
    assert len(server.asked) == 4   # it knows by then
    server.unknown = ("Number",)
    ask(farm, server, T0 + 600_000)
    assert (farm.source()["error"], len(farm.get("/api/animals")["animals"])) == ("unexpected", 2)   # what was known stays


def test_visits():
    server = Delpro()
    server.happened(1, 12, "10001", "11:59:00.000")   # before it was first asked: old
    farm = farm_of(server)
    assert farm.events() == []
    server.happened(1, 11, "1010001", "12:00:03.300", "Milking")   # told in another order than it was
    server.happened(1, 11, "10001", "12:00:03.200")
    server.new("DeviceEvent", 9999, 77)        # of something else than a robot
    server.new("GatePassingEvent", 9998, 1)
    ask(farm, server, T0 + 5_000)
    robot = farm.machines()[0]
    assert (robot["state"], robot["animal"]["number"], robot["animal"]["name"], robot["animal"]["responder"]) == ("working", "11", "Anna", "528000000000011")
    ask(farm, server, T0 + 15_000)
    assert farm.events() == [("identified", "delpro.1", "11", T0 + 3_200), ("visitStarted", "delpro.1", "11", T0 + 3_300)]
    server.happened(1, 11, "10002", "12:07:00.000")
    for when in ("12:07:01.000", "12:07:02.000"):
        server.happened(1, 11, "1010099", when, "Milking")
    server.objects["Animal"][1]["Name"] = "Berta 2"   # changed since the herd was read
    server.new("Animal", 1012)
    server.happened(1, 12, "10001", "12:07:30.000")
    ask(farm, server, T0 + 452_000)
    assert farm.events()[2:] == [("visitEnded", "delpro.1", "11", T0 + 420_000), ("identified", "delpro.1", "12", T0 + 450_000)]
    robot = farm.machines()[0]
    assert (robot["state"], robot["animal"]["name"]) == ("unknown", "Berta 2")
    assert notes(farm) == ["VMS 1: passed over, an event 1010099 (Milking)"]   # once


def test_two_robots_and_an_entry_that_was_missed():
    server = Delpro()
    farm = farm_of(server, "presence")
    assert server.asked == [("MilkingDevice", 0), ("DataNotification", 0)]   # not the herd, for this
    server.happened(1, 11, "10001", "12:00:01.000")
    server.happened(2, 12, "1010001", "12:00:02.000")
    server.happened(1, 11, "1010001", "12:00:03.000")
    ask(farm, server, T0 + 5_000)
    ask(farm, server, T0 + 15_000)
    assert farm.events() == [("identified", "delpro.1", "11", T0 + 1_000), ("identified", "delpro.2", "12", T0 + 2_000),
                             ("visitStarted", "delpro.1", "11", T0 + 3_000), ("visitStarted", "delpro.2", "12", T0 + 2_000)]
    assert server.asked[3:5] == [("DeviceEvent", 3), ("Animal", 2)]


def test_a_cow_delpro_does_not_know():
    server = Delpro()
    server.objects["Animal"].append(cow(0, "Unknown", 0, "Unknown"))
    farm = farm_of(server)
    server.happened(1, 0, "10001", "12:00:01.000")
    server.happened(1, 0, "10002", "12:00:09.000")
    ask(farm, server, T0 + 10_000)
    assert farm.events() == [("visitEnded", "delpro.1", None, T0 + 9_000)] and notes(farm) == ["VMS 1: a cow that DelPro does not know"]


def test_told_once():
    """Also when the gateway has news of an event more than once."""
    server = Delpro()
    farm = farm_of(server)
    events = [server.happened(1, 11, "10001", "12:00:01.000"), server.happened(1, 11, "1010001", "12:00:02.000"), server.happened(1, 11, "10002", "12:00:04.000")]
    for t in (5_000, 20_000):
        ask(farm, server, T0 + t)
        for n in events + events:
            server.new("DeviceEvent", n, 1)
    ask(farm, server, T0 + 40_000)
    assert [e[0] for e in farm.events()] == ["identified", "visitStarted", "visitEnded"]


def test_gone_halfway():
    """The server is away after it told that there is news: nothing is lost."""
    server = Delpro()
    farm = farm_of(server, "presence")
    server.happened(1, 11, "10001", "12:00:01.000")
    for answers, t in ((1, 5_000), (2, 60_000)):   # gone at the event; at the cow
        server.answers = answers
        ask(farm, server, T0 + t)
        assert farm.source()["error"] == "unreachable" and farm.events() == []
    server.answers = None
    ask(farm, server, T0 + 300_000)
    assert farm.source()["online"] and farm.events() == [("identified", "delpro.1", "11", T0 + 1_000)]


def test_after_a_long_time():
    """Much news at once is asked for in parts, and told in its order."""
    server = Delpro()
    server.objects["Animal"] += [cow(n, f"Cow {n}", 1, "Open") for n in range(100, 220)]
    farm = farm_of(server, "presence")
    for n in reversed(range(100, 220)):
        server.happened(1, n, "10001", f"12:{(n - 100) // 60:02d}:{(n - 100) % 60:02d}.000")
    server.asked.clear()
    ask(farm, server, T0 + 200_000)
    assert [a for a in server.asked if a[1]] == [("DeviceEvent", 50), ("DeviceEvent", 50), ("DeviceEvent", 20), ("Animal", 50), ("Animal", 50), ("Animal", 20)]
    assert [e[2] for e in farm.events()] == [str(n) for n in range(100, 220)]


def test_the_server_lost_count():
    """It does not know the news any more that was the last: from now on, then."""
    server = Delpro()
    farm = farm_of(server, "presence")
    task, = farm.tasks(T0 + 5_000)
    assert "&lt;lastKnownNotification&gt;" in task["body"]
    farm.answer(T0 + 5_000, 200, Delpro.wrong("Notification expired")[1].encode())
    assert (farm.source()["error"], farm.source()["message"]) == ("unexpected", "DataNotification: HTTP 200, Notification expired")
    server.happened(1, 12, "10001", "12:00:04.000")
    ask(farm, server, T0 + 10_000)
    server.happened(1, 11, "10001", "12:00:14.000")
    ask(farm, server, T0 + 15_000)
    assert farm.source()["error"] is None and [e[2] for e in farm.events()] == ["11"]


def test_what_goes_wrong():
    fault = '<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body><s:Fault><faultstring xml:lang="en-US">Out of &lt;memory&gt;</faultstring></s:Fault></s:Body></s:Envelope>'
    for status, text, error, message in (
            (500, fault, "unexpected", "MilkingDevice: HTTP 500, Out of <memory>"), (200, "<html>A router</html>", "unexpected", "MilkingDevice: HTTP 200, not an answer of DelPro"),
            (200, "", "unexpected", "MilkingDevice: HTTP 200, not an answer of DelPro"), (401, "", "loginRejected", "MilkingDevice: HTTP 401, not an answer of DelPro"),
            (0, "no route", "unreachable", "no answer from http://192.168.1.10:28080/GatewaySoapService: no route")):
        farm = Bench({"driver": "delpro", "address": "192.168.1.10", "read": ["machines"]})
        farm.tasks(T0)
        farm.answer(T0, status, text.encode())
        assert (farm.source()["error"], farm.source()["message"]) == (error, message), farm.source()


def test_over_http():
    server = Delpro()
    http = FakeFarm("POST " + PATH, {"POST " + PATH: server.answer})
    with Farm([{"driver": "delpro", "address": http.address}]) as farm:
        assert farm.sources()[0]["error"] is None and [m["name"] for m in farm.machines()] == ["VMS 1", "VMS 2"] and len(farm.animals()) == 2
        news = []
        follower = threading.Thread(target=lambda: news.extend(farm.follow(0)))
        follower.start()
        server.happened(2, 12, "10001", "12:00:01.000")
        farm.refresh()
        until(lambda: news)
    follower.join(5)
    assert [(e["kind"], e["machine"]["name"], e["animal"]["name"]) for e in news] == [("identified", "VMS 2", "Berta & Zoë")]
    with Farm([{"driver": "delpro", "address": closed_address()}]) as farm:
        assert farm.sources()[0]["error"] == "unreachable"


if __name__ == "__main__":
    run(globals())
