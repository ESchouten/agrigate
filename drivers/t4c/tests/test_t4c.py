"""Offline tests: the T4C driver through the Python API, against a server that answers as the
T4C API description says. Run: python3 drivers/t4c/tests/test_t4c.py"""
import os, sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import FakeFarm, Farm, closed_address, drivers, run, until

LOGIN = "POST /t4capi/login/secure"
ROBOTS = "GET /t4capi/astronaut/overviews"


def answer(data):
    return {"data": data, "serverEror": None, "executionTime": 3, "apiVersion": "v1"}


def server() -> FakeFarm:
    farm = FakeFarm(LOGIN)

    def login(body):
        if body != {"userName": "erik", "password": "geheim"}:
            return {"data": None, "serverEror": {"code": 401, "message": "Invalid user name or password"}}
        return answer({"userId": 7, "defaultHerdId": 1, "languageId": 2, "languageCode": "nl", "countryId": 31, "cultureId": 19,
                       "farmName": "De Hoeve", "accessToken": {"token": farm.token, "expiresIn": 3600.0}, "refreshToken": "r"})

    farm.routes = {
        LOGIN: login,
        ROBOTS: answer([
            {"id": 101, "name": "Robot 1", "barnName": "Stal één", "lastProcessTime": "2026-11-22T15:01:10", "visitResult": 1, "aniUserNumber": 412, "robotStatus": 3},
            {"id": 102, "name": "Robot 2", "barnName": None, "lastProcessTime": "2026-11-22T14:58:00", "visitResult": 2, "aniUserNumber": 88, "robotStatus": 1}]),
        "GET /t4capi/alarms/astronaut/101": answer([
            {"devId": "101", "devName": "Robot 1", "devAddress": "1", "indicationId": "5012", "type": "2",
             "creationDate": "2026-11-22T14:40:00", "description": "Melkbeker \"LV\" niet aangesloten"}]),
        "GET /t4capi/alarms/astronaut/102": answer([]),
        "GET /t4capi/astronaut/101/detail": answer({
            "id": "101", "astronautKpis": [{"totalMilkProduced": 1834.5, "separeted": 12.0, "numberOfMilking": 162, "freeTime": 11.5}],
            "failedMilkingKpi": {"totalFailedMilkingCount": 4, "isAttention": False, "cowCount": 3}}),
        "GET /t4capi/astronaut/102/detail": answer({"id": "102", "astronautKpis": [], "failedMilkingKpi": None}),
    }
    return farm


def source(server, password="geheim", read=("machines",)):
    return {"driver": "t4c", "address": server if isinstance(server, str) else server.address, "user": "erik", "password": password, "read": list(read)}


def machines(server):
    with Farm([source(server)]) as farm:
        assert farm.sources()[0]["error"] is None, farm.sources()
        return farm.machines()


def failure(server, **more):
    """What is wrong when it cannot be read: (error, message)."""
    with Farm([source(server, **more)]) as farm:
        assert farm.machines() == []
        s, = farm.sources()
        assert s["reads"]["machines"]["error"] == s["error"] and not s["online"] or s["error"] == "unexpected"
        return s["error"], s["message"]


def test_driver_is_listed():
    assert {"id": "t4c", "name": "Lely T4C", "reads": ["machines", "animals", "presence"], "over": "http", "port": 6969, "address": "required", "login": "userOrKey", "machine": None, "setup": False, "bluetooth": None, "home": None, "farm": []} in drivers()


def test_only_what_is_wanted_is_read():
    # e.g. the robots themselves tell which cow is where: the server is not asked that as well
    for read, overviews in (({"read": ["machines", "presence"]}, 2), ({"read": ["machines"]}, 1)):
        t4c, wanted = server(), source("", read=())
        del wanted["read"]
        with Farm([{**wanted, "address": t4c.address, **read}]) as farm:
            assert list(farm.sources()[0]["reads"]) == (["machines", "presence"] if overviews == 2 else ["machines"])
        assert t4c.count(ROBOTS) == overviews, read
    for wrong in ("clean", "robots"):
        try:
            Farm([source(t4c, read=[wrong])])
            assert False
        except ValueError as e:
            assert f"does not read {wrong}" in str(e)


def test_robots_alarms_and_figures():
    one, two = machines(server())
    assert (one["id"], one["name"], one["kind"], one["group"], one["online"]) == ("t4c.101", "Robot 1", "milkingRobot", "Stal één", True)
    alarm, = one["alarms"]
    assert (alarm["severity"], alarm["code"], alarm["text"]) == ("unknown", "5012", "Melkbeker \"LV\" niet aangesloten")
    assert one["milking"] == {"kg": 1834.5, "count": 162, "failed": 4}
    assert (two["group"], two["alarms"], two["milking"]) == (None, [], {"kg": None, "count": None, "failed": None})


def test_what_a_real_server_reports_newest_first():
    from datetime import datetime
    t4c = server()
    t4c.routes["GET /t4capi/alarms/astronaut/102"] = answer([
        {"DevId": "102", "IndicationId": code, "Type": what, "CreationDate": when} for code, what, when in (
            ("13", "Attention", "30-12-26 18:51:58"), ("79", "Pulse Alarm", "31-12-26 08:26:27"), ("97", "Report", "30-12-26 07:50:37"),
            ("307", "Alarm", "31-12-26 02:23:16"), ("4", "Attentie", "31-12-26 01:26:29"))])
    alarms = machines(t4c)[1]["alarms"]
    assert [(a["code"], a["severity"], a["text"]) for a in alarms] == [
        ("79", "error", None), ("307", "error", None), ("4", "unknown", None), ("13", "warning", None), ("97", "info", None)]
    assert datetime.fromisoformat(alarms[0]["time"].replace("Z", "+00:00")) == datetime(2026, 12, 31, 8, 26, 27).astimezone()


def test_the_servers_times_are_the_farms_own():
    from datetime import datetime
    one = machines(server())[0]
    for told, given in ((one["lastVisit"], "2026-11-22T15:01:10"), (one["alarms"][0]["time"], "2026-11-22T14:40:00")):
        assert told.endswith("Z") and datetime.fromisoformat(told.replace("Z", "+00:00")) == datetime.fromisoformat(given).astimezone()


def test_state_is_unknown_with_the_servers_number():
    # what the server's status numbers mean is not known yet
    assert [(m["state"], m["stateRaw"]) for m in machines(server())] == [("unknown", "3"), ("unknown", "1")]


def test_only_reads():
    t4c = server()
    machines(t4c)
    assert [k for k, _ in t4c.asked if not k.startswith("GET ")] == [LOGIN]


def test_requests_carry_the_login():
    t4c = server()
    machines(t4c)
    headers = {k.lower(): v for k, v in t4c.asked[-1][1].items()}
    assert headers["authorization"] == "Bearer login-1" and (headers["userid"], headers["herdid"], headers["languagecode"]) == ("7", "1", "nl")


def test_wrong_password():
    error, message = failure(server(), password="fout")
    assert error == "loginRejected" and "Invalid user name" in message


def test_one_login_for_many_reads_and_a_new_one_when_it_ran_out():
    t4c = server()
    with Farm([source(t4c)]) as farm:
        farm.refresh()
        assert t4c.count(LOGIN) == 1 and t4c.count(ROBOTS) == 2
        t4c.token = "login-2"   # the server forgot the first
        assert farm.refresh()[0]["error"] is None and len(farm.machines()) == 2 and t4c.count(LOGIN) == 2


def test_a_login_the_server_does_not_take_ends_the_read():
    t4c = server()
    login = t4c.routes[LOGIN]

    def not_taken(body):
        answer = login(body)
        answer["data"]["accessToken"]["token"] = "not-taken"
        return answer

    t4c.routes[LOGIN] = not_taken
    assert failure(t4c)[0] == "loginRejected" and t4c.count(LOGIN) == 2   # one new login, then it gives up


def test_no_server():
    error, message = failure(closed_address())
    assert error == "unreachable" and "no answer from http://127.0.0.1:" in message


def test_a_server_that_goes_away_leaves_what_it_said():
    t4c = server()
    with Farm([source(t4c)]) as farm:
        before = farm.sources()[0]["reads"]["machines"]["updated"]
        t4c.server.shutdown(); t4c.server.server_close()
        s, = farm.refresh()
        assert s["error"] == "unreachable" and not s["online"] and s["reads"]["machines"]["updated"] == before
        assert [(m["name"], m["online"]) for m in farm.machines()] == [("Robot 1", False), ("Robot 2", False)]


def test_a_missing_detail_is_left_out():
    t4c = server()
    t4c.routes["GET /t4capi/astronaut/101/detail"] = (500, "boom")
    with Farm([source(t4c)]) as farm:
        one, read = farm.machine("Robot 1"), farm.sources()[0]["reads"]["machines"]
        assert one["milking"] is None and len(one["alarms"]) == 1 and read["error"] is None and "astronaut/101/detail: HTTP 500" in read["message"]


def test_a_recording_leaves_the_login_out():
    t4c, recording = server(), []
    with Farm([source(t4c)], recording=recording):
        pass
    assert len(recording) == 6 and recording[1]["answer"]["data"][0]["name"] == "Robot 1"
    assert "login-1" not in str(recording) and "geheim" not in str(recording)


def test_no_robot_list_fails():
    for wrong in ((500, ""), (200, "<html>login</html>")):
        t4c = server()
        t4c.routes[ROBOTS] = wrong
        assert failure(t4c)[0] == "unexpected"


def test_a_new_state_and_a_new_alarm_are_events():
    t4c = server()
    with Farm([source(t4c)]) as farm:
        assert farm.events()["events"] == []   # what was so already is no news
        t4c.routes["GET /t4capi/alarms/astronaut/102"] = answer([{"indicationId": "7", "creationDate": "2026-11-22T16:00:00", "description": "Vacuum"}])
        farm.refresh()
        event, = farm.events()["events"]
        assert (event["kind"], event["machine"], event["alarm"]["text"], event["animal"]) == (
            "alarm", {"id": "t4c.102", "name": "Robot 2", "kind": "milkingRobot"}, "Vacuum", None)
        farm.refresh()   # still there: once
        assert farm.events()["last"] == event["seq"]


def test_following():
    t4c = server()
    with Farm([source(t4c)]) as farm:
        import threading
        news = []
        follower = threading.Thread(target=lambda: news.extend(farm.follow(0)))
        follower.start()
        t4c.routes["GET /t4capi/alarms/astronaut/102"] = answer([{"indicationId": "7", "creationDate": "2026-11-22T16:00:00", "description": "Vacuum"}])
        farm.refresh()
        until(lambda: news)
    follower.join(5)   # it ends with the farm
    assert not follower.is_alive() and [e["kind"] for e in news] == ["alarm"]


if __name__ == "__main__":
    run(globals())
