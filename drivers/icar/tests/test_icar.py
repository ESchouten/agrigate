"""Offline tests: the ICAR ADE driver through the Python API, against servers that answer as the standard
has it (github.com/adewg/ICAR, 1.5), each with its own way in what the standard leaves open.
Run: python3 drivers/icar/tests/test_icar.py"""
import os, sys, time
from datetime import datetime, timedelta, timezone
from urllib.parse import parse_qs, quote, urlsplit

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Bench, FakeFarm, Farm, drivers, ms, run

FARM = "/locations/nl.ubn/1234567/"
T0 = ms("2026-12-01T12:00:00Z")


def iso(t):
    return datetime.fromtimestamp(t, timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def days_ago(n):
    return (datetime.now(timezone.utc) - timedelta(days=n)).strftime("%Y-%m-%dT08:00:00Z")


def cow(life, number, name, others=(), **more):
    return {"resourceType": "icarAnimalCoreResource", "meta": {"modified": "2026-11-20T10:00:00Z"}, "identifier": {"id": life, "scheme": "eu.bovine"},
            "alternativeIdentifiers": [{"id": id, "scheme": scheme} for id, scheme in others],
            "specie": "Cattle", "gender": "Female", "birthDate": "2020-02-29T23:00:00Z", "managementTag": number, "name": name, "status": "Alive", **more}


def of(id, scheme="eu.bovine", **more):
    return {"id": "e", "animal": {"id": id, "scheme": scheme}, **more}


def at(id, when, **more):
    return of(id, eventDateTime=when, **more)


def visit(start, kg, complete=True, device=None, box=None, kind="Automated"):
    fields = {"milkingComplete": complete, "milkingDeviceId": device, "milkingBoxNumber": box, "milkingType": kind}
    return of("NL100000001", milkingStartingDateTime=start, milkingMilkWeight={"unitCode": "KGM", "value": kg}, **{k: v for k, v in fields.items() if v is not None})


class Server(FakeFarm):
    """lists: {"animals": [...]}, of the farm, given out in pages of at most `size`. `first`: the number of its
    first page; `links`: it links to the next page rather than counting them."""

    def __init__(self, lists, size=100, first=1, links=False, farms=({"identifier": {"id": "1234567", "scheme": "nl.ubn"}, "name": "De Hoeve"},)):
        super().__init__(None)
        self.lists, self.size, self.first, self.links, self.farms, self.token = lists, size, first, links, farms, "t-1"

    def route(self, key):
        url = urlsplit(key.removeprefix("GET "))
        if url.path == "/locations" and self.farms is not None:
            return {"view": {}, "member": list(self.farms)}
        name = url.path.removeprefix(FARM)
        if name not in self.lists:
            return 404, '{"errors": [{"status": 404}]}'
        all, query = self.lists[name], parse_qs(url.query)
        page = int(query.get("currentPage", [self.first])[0])
        size = min(self.size, int(query.get("pageSize", [self.size])[0]))
        from_, pages = (page - self.first) * size, -(-len(all) // size)
        view = {"totalItems": len(all), "totalPages": pages, "pageSize": size, "currentPage": page}
        if self.links:
            view = {"next": f"https://elsewhere.example{url.path}?currentPage={page + 1}&pageSize={size}"} if page - self.first + 1 < pages else {}
        return {"view": view, "member": all[from_:from_ + size]}


def herd():
    return {
        "animals": [cow("NL 100000001", "15", "DINA", [("276000312312345", "std.iso.11785"), ("7", "farm.id")], lactationStatus="Lactating", reproductionStatus="Pregnant"),
                    cow("NL100000002", "41", "JANNA", [("15", "farm.id")], lactationStatus="Early", reproductionStatus="Inseminated"),   # another cow's number
                    cow("NL100000003", "99", "WEG", status="OffFarm"),
                    cow("NL100000004", "3055", "GLORIA", lactationStatus="Dry", reproductionStatus="Open")],
        "lactations": [of("NL 100000001", beginDate=days_ago(400), parity=5), of("NL 100000001", beginDate=days_ago(160), parity=6), of("NL100000002", beginDate=days_ago(100), parity=2)],
        "inseminations": [at("NL 100000001", days_ago(90), inseminationType="RunWithBull"),
                          at("NL 100000001", days_ago(67), inseminationType="Insemination", sireOfficialName="3-95890", sireIdentifiers=[{"id": "FI000013718337-8", "scheme": "fi.animal-id"}]),
                          at("NL100000002", days_ago(10), inseminationType="Insemination", doItYourself=True), at("NL999", days_ago(1))],
        "pregnancy-checks": [of("7", "farm.id", eventDateTime=days_ago(30), result="Pregnant"), of("15", "farm.id", eventDateTime="2026-01-05T14:12:09Z", result="Empty")],
        "heats": [at("NL100000002", days_ago(10), heatDetectionMethod="Collar")],
        "do-not-breeds": [at("NL100000004", days_ago(20), doNotBreed=False), at("NL100000004", days_ago(50), doNotBreed=True)],
        "gestations": [of("NL 100000001", expectedCalvingDate="2027-06-01T22:00:00Z"), of("NL100000004", expectedCalvingDate="2025-06-01T22:00:00Z")],
    }


def source(server, read=("machines", "animals"), path="", user="", password="t-1", scheme=""):
    return {"driver": "icar", "address": scheme + server.address + path, "user": user, "password": password, "read": list(read)}


def test_driver_is_listed():
    assert {"id": "icar", "name": "ICAR ADE", "reads": ["machines", "animals"], "over": "http", "port": None, "address": "required",
            "login": "userOrKey", "machine": None, "setup": False, "bluetooth": None, "home": None, "farm": []} in drivers()


def check_herd(server):
    with Farm([source(server, read=["animals"])]) as f:
        assert f.sources()[0]["error"] is None, f.sources()
        dina, janna, gloria = f.animals()   # not the one that left the farm
    assert (dina["id"], dina["number"], dina["name"], dina["lifeNumber"], dina["responder"], dina["birthDate"]) == \
        ("NL 100000001", "15", "DINA", "NL 100000001", "276000312312345", "2020-03-01")
    assert (dina["production"], dina["reproduction"], dina["reproductionRaw"], dina["lactation"], dina["daysInMilk"]) == ("milking", "pregnant", "Pregnant", 6, 160)
    assert (dina["calvingDate"], dina["expectedCalving"], dina["pregnantDays"], dina["inseminationsThisLactation"]) == (days_ago(160)[:10], "2027-06-02", 67, 2)
    assert [(i["date"], i["type"], i["sireName"], i["sireLifeNumber"]) for i in dina["inseminations"]] == \
        [(days_ago(90)[:10], "bull", None, None), (days_ago(67)[:10], "ai", "3-95890", "FI 000013718337-8")]
    assert dina["pregnancyChecks"] == [{"date": days_ago(30)[:10], "result": "pregnant"}]   # she was named by another of her numbers
    assert janna["pregnancyChecks"] == [{"date": "2026-01-05", "result": "notPregnant"}]     # a moment, not a farm's midnight
    assert (janna["production"], janna["lactation"], janna["heats"], janna["inseminations"][0]["type"]) == ("milking", 2, [{"date": days_ago(10)[:10], "method": "activity"}], "diy")
    assert (gloria["production"], gloria["lactation"], gloria["reproduction"], gloria["doNotBreedDate"], gloria["expectedCalving"]) == ("young", 0, "open", None, None)


def test_the_herd():
    check_herd(Server(herd()))


def test_pages_however_a_server_has_them():
    for server in (Server(herd(), size=1), Server(herd(), size=2, first=0), Server(herd(), size=1, links=True), Server(herd(), size=2, first=0, links=True)):
        check_herd(server)
        assert not [k for k, _ in server.asked if "elsewhere" in k]


def test_a_server_without_end():
    server = Server(herd())
    server.route = lambda key: {"view": {}, "member": server.farms} if key == "GET /locations" else {"view": {"next": "?currentPage=1"}, "member": server.lists["animals"]}
    with Farm([source(server, read=["animals"])]) as f:
        assert "no end" in f.sources()[0]["message"] and f.animals() == []


def test_only_the_animals():   # what a server does not have is noted, and stays unknown
    server = Server({"animals": [cow("NL100000001", None, "DINA")]})
    with Farm([source(server)]) as f:
        dina, = f.animals()
        assert (dina["number"], dina["production"], dina["lactation"], dina["reproduction"], dina["calvingDate"]) == (None, "unknown", None, "unknown", None)
        reads = f.sources()[0]["reads"]
        assert reads["animals"]["error"] is None and "lactations?pageSize=100: HTTP 404" in reads["animals"]["message"]
        assert reads["machines"]["error"] is None and "milking-visits" in reads["machines"]["message"] and f.machines() == []


def test_the_milking_robots():
    now = time.time()
    lists = {"devices": [{"id": "d-1", "name": "Robot links"}, {"id": "d-9"}], "milking-visits": [
        visit(iso(now - 3600), 10.5, device="d-1", box="1"), visit(iso(now - 600), 0.4, complete=False, device="d-1", box="2"),
        visit(iso(now - 900), 8, complete=None, box="Robot 2"), visit(iso(now - 800), 9, box="Robot 2"), visit(iso(now - 2 * 86400), 9, device="d-1"),   # changed lately, milked two days ago
        visit(iso(now - 60), 12, device="stall 4", kind="Manual"), visit(iso(now - 60), 12)]}
    server = Server(lists, size=2, first=0)
    with Farm([source(server, read=["machines"])]) as f:
        two, one = f.machines()
        assert (one["id"], one["name"], one["kind"], one["state"], one["milking"]) == ("icar.d-1", "Robot links", "milkingRobot", "unknown", {"kg": 10.9, "count": 1, "failed": 1})
        assert ms(one["lastVisit"]) == int(now - 600) * 1000
        assert (two["id"], two["name"], two["milking"]) == ("icar.Robot 2", "Robot 2", {"kg": 17, "count": 1, "failed": 1})   # a server that leaves out what is false
        lists["milking-visits"] = [visit(iso(now - 300), 7, complete=None, device="d-1")]
        f.refresh()
        assert [m["milking"] for m in f.machines()] == [{"kg": 0, "count": 0, "failed": 0}, {"kg": 7, "count": 1, "failed": None}]   # it does not say of any
        lists["milking-visits"] = []   # nothing for a day: they are still there
        f.refresh()
        assert [(m["id"], m["milking"]["count"], m["lastVisit"] is None) for m in f.machines()] == [("icar.Robot 2", 0, False), ("icar.d-1", 0, False)]
        del lists["milking-visits"]    # an answer that is not there: what was known stays
        assert f.refresh()[0]["error"] == "unexpected" and len(f.machines()) == 2
    asked = [k for k, _ in server.asked if "milking-visits" in k][0]
    since = datetime.strptime(asked.split("meta-modified-from=")[1], "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc).timestamp()
    assert abs(since - (now - 86400)) < 5


def test_which_farm():
    farms = [{"identifier": {"id": "34/123/1234", "scheme": "uk.cph"}, "name": "Hill"}, {"identifier": {"id": "1234567", "scheme": "nl.ubn"}}]
    for given, message in ((farms, "/locations/uk.cph/34%2F123%2F1234 (Hill) /locations/nl.ubn/1234567"), ([], "no farm"), (None, "HTTP 404: give the farm in the address")):
        server = Server(herd(), farms=given)
        with Farm([source(server, read=["animals"])]) as f:
            assert f.sources()[0]["error"] == "unexpected" and message in f.sources()[0]["message"], f.sources()
        with Farm([source(server, read=["animals"], path=FARM)]) as f:   # the address says it
            assert len(f.animals()) == 3 and server.count("GET /locations") == 1


def first_request(address, **login):
    b = Bench({"driver": "icar", "address": address, "read": ["animals"], **login})
    task = b.tasks(T0)[0]
    return task["url"], task["headers"].get("Authorization")


def test_the_address():
    for address, url in (("192.168.1.5", "http://192.168.1.5/locations"), ("192.168.1.5:9000/", "http://192.168.1.5:9000/locations"),
                         ("https://api.example.com/icar", "https://api.example.com/icar/locations"),
                         ("http://localhost:9000/locations/fi.farmid/example farm", "http://localhost:9000/locations/fi.farmid/example%20farm/animals?pageSize=100")):
        assert first_request(address)[0] == url
    b = Bench({"driver": "fullsense", "address": "https://farm.example/a:b", "user": "u", "password": "p", "read": ["animals"]})
    assert b.tasks(T0)[0]["url"] == "https://farm.example:12080/a:b/api/Authentication/Authenticate"   # the port goes before a path


def test_the_login():
    assert first_request("a")[1] is None
    assert first_request("a", password="t-1")[1] == "Bearer t-1"
    for password, sent in (("p", "dTpw"), ("pw", "dTpwdw=="), ("pwd", "dTpwd2Q="), ("é", "dTrDqQ==")):
        assert first_request("a", user="u", password=password)[1] == "Basic " + sent
    with Farm([source(Server(herd()), password="fout")]) as f:
        assert f.sources()[0]["error"] == "loginRejected"


def test_only_asks():
    server = Server(herd())
    with Farm([source(server)]) as f:
        f.animals()
    assert server.asked and all(k.startswith("GET ") for k, _ in server.asked) and quote(FARM) == FARM


if __name__ == "__main__":
    run(globals())
