"""Offline tests: the CRV driver against a made-up CRV, that answers as the real one does (its login too: the proof,
the cookies and the tokens are checked) and that never leaves this computer. The clock is the test's own.
The animals here are made up. Run: python3 drivers/crv/tests/test_crv.py"""
import base64, hashlib, json, os, sys, tempfile, threading, urllib.parse
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from farm_test import Bench, Farm, drivers, ms, run, taken
from agrigate import links

AT = "https://crv.test"   # in the place of both of CRV's servers
T0 = ms("2026-12-20T06:00:00Z")
MINUTE, HOUR, DAY = 60_000, 3_600_000, 86_400_000
USER, PASSWORD = "farmer@example.com", "a pass&word=1"
PLACE = {"id": "00000", "type": "UBN", "name": "De Hoeve", "countryCode": "NL", "ubn": {"locationNumber": "0000000"}}
LANDING = "https://crvbedrijf.nl/analysis/"
LOGIN_PAGE = '<html><form id="kc-form-login" onsubmit="x()" action="{}" method="post"><input name="username"></form></html>'


def event(kind, date):
    return {"eventType": kind, "eventDate": date}


def jwt(**claims):
    return ".".join(base64.urlsafe_b64encode(part).decode().rstrip("=") for part in (b'{"alg": "RS256"}', json.dumps(claims).encode(), b"signed"))


class Crv:
    """What is asked of it is answered at once; it says itself what is wrong with a question."""

    def __init__(self):
        self.password, self.page = PASSWORD, LOGIN_PAGE
        self.asked, self.state, self.challenge = [], None, None   # (when, method, path)
        self.tokens, self.access = 0, None                        # refresh-<n> is good, and no other
        self.customer = "NL_000000"                               # what its login says of who it is
        self.places = [PLACE, {**PLACE, "id": "00001", "type": "REARING", "ubn": {"locationNumber": "0000001"}}]
        self.broken = {}                                          # path (or its end): the status it gives instead
        self.animals = [
            {"id": 1, "number": "15", "name": "DINA 1", "identificationNumber": "NL 100000001", "birthDate": "2021-01-12", "currentParity": 3, "status": "PREGNANT", "isMilking": True},
            {"id": 2, "number": "41", "name": "JANNA 2", "identificationNumber": "NL 100000002", "birthDate": "2023-05-15", "currentParity": 1, "status": "INSEMINATION", "isMilking": True, "isDoNotBreed": False},
            {"id": 3, "number": "7", "name": "GLORIA 3", "identificationNumber": "NL 100000003", "birthDate": "2020-05-18", "currentParity": 4, "status": "DRY", "isDryCow": True},
            {"id": 4, "number": None, "name": None, "identificationNumber": "NL 100000004", "shortIdentificationNumber": "0004", "birthDate": "2026-05-18", "currentParity": 0, "status": None, "isYoungStock": True},
            {"id": 5, "number": "99", "name": "GONE 5", "identificationNumber": "NL 100000005", "birthDate": "2019-05-18", "currentParity": 4, "status": "OPEN", "isDeparted": True}]
        self.states = [
            {"animalId": 1, "state": "PREGNANT", "parity": 3, "lastCalvingDate": "2026-06-13", "lastHeatDate": "2026-08-27", "lastInseminationDate": "2026-09-16", "inseminationCount": 2,
             "inseminationSource": "KI", "expectedCalvingDate": "2027-06-23", "sireName": "GERRIT"},
            {"animalId": 2, "state": "INSEMINATION", "parity": 1, "lastCalvingDate": "2026-09-11", "lastHeatDate": "2026-12-01", "lastInseminationDate": "2026-12-01", "inseminationCount": 1,
             "inseminationSource": "DHZ", "expectedCalvingDate": "2027-09-07", "sireName": None},
            {"animalId": 3, "state": "DRY", "parity": 4, "lastCalvingDate": "2026-01-20", "lastHeatDate": None, "lastInseminationDate": "2026-04-05", "inseminationCount": 1,
             "inseminationSource": "KI", "expectedCalvingDate": "2027-01-10", "sireName": "GERRIT"}]
        self.inseminations = [
            {"animalId": 1, "fertilityCatalogEvents": [{**event("INSEMINATION", "2026-08-27"), "detailText": "PIET", "detailTextExtra": "11111"},
                                                       {**event("INSEMINATION", "2026-09-16"), "detailText": "GERRIT", "detailTextExtra": "39943"}]},
            {"animalId": 77, "fertilityCatalogEvents": [{**event("INSEMINATION", "2026-08-27"), "detailText": "PIET", "detailTextExtra": "11111"}]}]
        self.dry = [{"animalId": 1, "dryOffDate": "2026-04-20", "calvingDate": "2026-06-13"}]
        self.events = {
            "1": [event("BIRTH", "2021-01-12"), event("CALVING", "2025-06-30"), event("CALVING", "2026-06-13"), event("DRY_OFF", "2026-04-20"), event("HEAT", "2026-08-06"), event("HEAT", "2026-08-27"),
                  event("INSEMINATION", "2025-09-01"), event("INSEMINATION", "2026-08-27"), event("INSEMINATION", "2026-09-16"), event("NOT_PREGNANT", "2026-09-15"), event("PREGNANT", "2026-10-22"),
                  event("EXPECTED_CALVING", "2027-06-23")],
            "2": [event("CALVING", "2026-09-11"), event("HEAT", "2026-12-01"), event("INSEMINATION", "2026-12-01")],
            "3": [event("CALVING", "2026-01-20"), event("INSEMINATION", "2026-04-05"), event("DOUBT", "2026-05-10"), event("PREGNANT", "2026-05-20"), event("DRY_OFF", "2026-11-15")]}

    def answer(self, t, task):
        url = urllib.parse.urlsplit(task["url"])
        assert task["url"].startswith(AT) and task["headers"]["User-Agent"] == "Agrigate", task
        path, query = url.path, dict(urllib.parse.parse_qsl(url.query, keep_blank_values=True))
        self.today = datetime.fromtimestamp(t / 1000, timezone.utc).date().isoformat()
        self.asked.append((t, task["method"], path.rpartition("/")[2]))
        login = "/auth/" in path or path.endswith("helixs-token")
        assert bool(task.get("secret")) == login   # not for a recording; the herd may be
        for part, status in self.broken.items():
            if path.endswith(part):
                return status, b"" if status else b"no route to https://crv.test/x?customerNumber=NL_000000, sorry"
        return (self.let_in if login else self.tell)(task, path, query)

    def whole(self, task, status=200, location="", cookies=(), body=""):
        assert task["whole"]
        return status, {"location": location, "cookies": list(cookies), "body": body}

    def let_in(self, task, path, query):
        headers, form = task["headers"], dict(urllib.parse.parse_qsl(task["body"], keep_blank_values=True))
        if path == "/auth/realms/CRV/protocol/openid-connect/auth":
            assert (task["method"], query["client_id"], query["redirect_uri"], query["response_type"], query["response_mode"], query["scope"], query["code_challenge_method"]) == (
                "GET", "public-analysis-app", LANDING, "code", "fragment", "openid", "S256")
            assert len(query["state"]) == 43 and query["state"] not in (self.state, query["nonce"])
            self.state, self.challenge = query["state"], query["code_challenge"]
            return self.whole(task, 200, cookies=["AUTH_SESSION_ID=abc.1; Version=1; Path=/auth/realms/CRV/; Secure; HttpOnly", "KC_RESTART=e30=; Path=/"],
                              body=self.page.format(AT + "/auth/realms/CRV/login-actions/authenticate?session_code=s1&amp;execution=e1&amp;tab_id=t1"))
        if path == "/auth/realms/CRV/login-actions/authenticate":
            assert (task["method"], query, headers["Cookie"]) == ("POST", {"session_code": "s1", "execution": "e1", "tab_id": "t1"}, "AUTH_SESSION_ID=abc.1; KC_RESTART=e30=")
            assert headers["Content-Type"] == "application/x-www-form-urlencoded" and (form["username"], form["rememberMe"], form["credentialId"]) == (USER, "on", "")
            if form["password"] != self.password:
                return self.whole(task, 200, body=self.page.format("again") + "Invalid username or password.")
            return self.whole(task, 302, location=f"{LANDING}#state={self.state}&session_state=q&code=c0de.1-a")
        if path == "/auth/realms/CRV/protocol/openid-connect/token":
            assert task["method"] == "POST" and form["client_id"] == "public-analysis-app" and "whole" not in task and "Cookie" not in headers
            if form["grant_type"] == "authorization_code":
                proof = base64.urlsafe_b64encode(hashlib.sha256(form["code_verifier"].encode()).digest()).decode().rstrip("=")
                assert (form["code"], form["redirect_uri"], proof) == ("c0de.1-a", LANDING, self.challenge)
            elif form["refresh_token"] != f"refresh-{self.tokens}":
                return 400, {"error": "invalid_grant"}
            self.tokens += 1
            self.access = f"access-{self.tokens}"
            return 200, {"access_token": self.access, "id_token": jwt(name="José", customer_number=self.customer), "expires_in": 7200, "refresh_token": f"refresh-{self.tokens}", "refresh_expires_in": 1209600}
        assert path == "/analysis/api/registration/helixs-token" and query == {"customerNumber": "NL_000000"}
        assert (headers["Authorization"], headers["X-CustomerNumber"]) == ("Bearer " + self.access, "NL_000000")
        return 200, "helixs-1"

    def tell(self, task, path, query):
        assert (task["method"], task["body"], "whole" in task) == ("GET", "", False)
        headers = task["headers"]
        assert (headers["Authorization"], headers["helixs-token"], headers["X-CustomerNumber"], query.pop("customerNumber")) == ("Bearer " + self.access, "helixs-1", "NL_000000", "NL_000000")
        what = path.removeprefix("/analysis/api/")
        if what == "me":
            assert query == {}
            return 200, {"customer": {"name": "De Hoeve", "marketCountryCode": "NL"}, "locations": self.places, "subscriptions": []}
        if what == "herd/animals":
            assert query == {"locationId": "00000", "locationNumberType": "UBN", "locationNumber": "0000000", "referenceDate": self.today}
            return 200, self.animals
        if what == "fertility/fertility-animals":
            assert query == {"locationId": "00000", "farmType": "all"}
            return 200, self.states
        if what == "fertility/fertility-events":
            assert query["animalIdentificationNumber"] == f"NL 1{int(query['animalId']):08}"
            return 200, self.events.get(query["animalId"], [])
        assert query == {"locationId": "00000"}
        return 200, {"fertility/gestational-events": self.inseminations, "fertility/dry-periods": self.dry}[what]


class Host:
    """What the program around it does, which keeps what it is given for when it starts again."""

    def __init__(self, crv, **settings):
        self.crv, self.settings, self.t = crv, {"driver": "crv", "address": AT, "user": USER, "password": PASSWORD, **settings}, T0
        self.logins, self.takes, self.others = [], 100, []
        self.start()

    def start(self):
        self.farm = Bench(self.settings, **({"refreshSeconds": 0} if self.settings.get("never") else {}))
        return self

    def step(self):
        """What there is to do now: whether that was a question."""
        for task in self.farm.tasks(self.t):
            if task["do"] == "request":
                began = self.t
                status, body = self.crv.answer(self.t, task)
                self.t += self.takes
                self.farm.answer(self.t, status, body)
                return began
            if task["do"] == "login":
                self.logins.append(task["login"])
                self.settings = {**self.settings, "login": task["login"], "password": ""}
            elif task["do"] == "store":
                self.settings = {**self.settings, "stored": task["stored"]}
            else:
                self.others.append(task)

    def run(self, ms_):
        """So much time goes by, in larger steps the longer nothing goes on: what CRV was asked."""
        before, end, last = len(self.crv.asked), self.t + ms_, self.t
        while self.t < end:
            if self.step() is not None:
                last = self.t
            else:
                self.t = min(self.t + max(1000, (self.t - last) // 10), end)
        self.step()
        return [path for _, _, path in self.crv.asked[before:]]

    def day(self):
        """The day after: what CRV was asked in its round."""
        self.t += DAY
        return self.run(5 * MINUTE)

    def animals(self):
        return {a["lifeNumber"][-1]: a for a in self.farm.get("/api/animals")["animals"]}

    def source(self):
        s = self.farm.source()
        return s["error"], s["message"]

    def refresh(self):
        self.farm.get("/api/refresh?wait=0", method="POST")


AGAIN = ["token", "helixs-token", "me"]
LOGIN = ["auth", "authenticate", *AGAIN]
HERD = ["animals", "fertility-animals", "gestational-events", "dry-periods"]
ROUND = HERD + ["fertility-events"] * 3


def test_listed():
    assert {"id": "crv", "name": "CRV", "reads": ["animals"], "over": "http", "port": None, "address": "optional", "login": "user", "machine": None, "setup": False, "bluetooth": None,
            "home": "https://crvbedrijf.nl", "farm": ["customerNumber", "ubn"]} in drivers()


def test_the_herd():
    host = Host(Crv())
    assert host.run(5 * MINUTE) == LOGIN + ROUND
    assert host.source() == (None, None)
    a = host.animals()
    assert sorted(a) == ["1", "2", "3", "4"]   # who is gone is not in the herd
    dina, janna, gloria, calf = (a[n] for n in "1234")
    assert (dina["number"], dina["name"], dina["lifeNumber"], dina["birthDate"], dina["responder"], dina["group"]) == ("15", "DINA 1", "NL 100000001", "2021-01-12", None, None)
    assert (dina["production"], dina["reproduction"], dina["reproductionRaw"], dina["lactation"]) == ("milking", "pregnant", "PREGNANT", 3)
    assert (dina["calvingDate"], dina["expectedCalving"], dina["dryOffDate"]) == ("2026-06-13", "2027-06-23", "2026-04-20")
    assert (dina["daysInMilk"], dina["pregnantDays"], dina["daysSinceInsemination"], dina["daysSinceHeat"], dina["inseminationsThisLactation"]) == (190, 95, 95, 115, 2)
    assert [(n["date"], n["type"], n["sireName"], n["sireCode"]) for n in dina["inseminations"]] == [
        ("2025-09-01", "unknown", None, None), ("2026-08-27", "unknown", "PIET", "11111"), ("2026-09-16", "ai", "GERRIT", "39943")]
    assert dina["pregnancyChecks"] == [{"date": "2026-09-15", "result": "notPregnant"}, {"date": "2026-10-22", "result": "pregnant"}]
    assert [h["date"] for h in dina["heats"]] == ["2026-08-06", "2026-08-27"]
    # inseminated: what CRV expects then is not a calving yet
    assert (janna["reproduction"], janna["expectedCalving"], janna["pregnantDays"], janna["daysSinceInsemination"], janna["inseminations"][0]["type"]) == ("inseminated", None, None, 19, "diy")
    # dry: she is so for the calving that is expected
    assert (gloria["production"], gloria["reproduction"], gloria["reproductionRaw"], gloria["expectedCalving"], gloria["dryOffDate"]) == ("dry", "pregnant", "DRY", "2027-01-10", "2026-11-15")
    assert [c["result"] for c in gloria["pregnancyChecks"]] == ["unknown", "pregnant"] and gloria["heats"] == []
    assert (calf["number"], calf["production"], calf["reproduction"], calf["lactation"], calf["inseminations"]) == ("0004", "young", "unknown", 0, [])   # not given a number: that of the ear tag


def test_the_number_of_an_ear_tag():
    def numbers(*short):
        crv = Crv()
        crv.animals += [{**crv.animals[3], "id": 6 + i, "identificationNumber": f"NL 20000000{6 + i}", "shortIdentificationNumber": s} for i, s in enumerate(short)]
        host = Host(crv)
        host.run(5 * MINUTE)
        return [host.animals()[n]["number"] for n in ("1", "4", *(str(6 + i) for i in range(len(short))))]
    assert numbers("0005", "0099") == ["15", "0004", "0005", "0099"]
    assert numbers("15", None) == ["15", "0004", None, None]    # another cow has it already
    assert numbers("0004") == ["15", None, None]                # two with the same


def test_one_question_at_a_time_with_a_pause_after_each():
    crv = Crv()
    host = Host(crv)
    host.run(5 * MINUTE)
    times = [t for t, _, _ in crv.asked]
    assert times[0] >= T0 + 5000 and all(b - a >= 5000 + host.takes for a, b in zip(times, times[1:]))
    assert {method for _, method, path in crv.asked if path not in ("authenticate", "token")} == {"GET"}
    # it takes long to answer: then it is left alone for longer
    crv = Crv()
    host = Host(crv)
    host.takes = 20_000
    host.run(20 * MINUTE)
    times = [t for t, _, _ in crv.asked]
    assert len(times) == len(LOGIN + ROUND) and all(b - a >= 60_000 for a, b in zip(times, times[1:]))


def test_the_password_is_needed_once():
    host = Host(Crv())
    host.run(5 * MINUTE)
    assert host.settings["password"] == "" and len(host.logins) == 1
    kept = json.loads(host.logins[0])
    assert (kept["token"], kept["user"]) == ("refresh-1", USER) and 0 < ms(kept["until"]) - T0 - 14 * DAY < MINUTE
    assert PASSWORD not in json.dumps([host.settings, host.others])
    # each day a new token, that is kept before anything else is asked
    assert host.day()[:3] == AGAIN
    assert [json.loads(l)["token"] for l in host.logins] == ["refresh-1", "refresh-2"]
    # and also after the program started again
    host.start()
    assert host.day()[:3] == AGAIN and json.loads(host.logins[-1])["token"] == "refresh-3"
    # it was away for too long: that is known without asking, and what there was is still there
    host.t += 15 * DAY
    host.start()
    assert host.run(HOUR) == [] and host.source() == ("loginRejected", "the login with CRV has expired: give the password again")
    assert host.logins[-1] == "" and len(host.animals()) == 4
    # the password again
    host.settings["password"] = PASSWORD
    host.start()
    assert host.run(5 * MINUTE)[:5] == LOGIN and host.source() == (None, None)


def test_a_new_token_is_kept_when_the_program_ends():
    host = Host(Crv())
    host.run(5 * MINUTE)
    host.t += DAY
    host.start()
    while not (asked := [task for task in host.farm.tasks(host.t) if task["do"] == "request"]):
        host.t += 1000
    host.farm.stop()   # just then
    assert host.farm.tasks(host.t) == []
    host.farm.answer(host.t, *host.crv.answer(host.t, asked[0]))
    login, end = host.farm.tasks(host.t)
    assert (login["do"], json.loads(login["login"])["token"], end) == ("login", "refresh-2", {"do": "end"})


def test_a_login_that_is_refused_is_not_tried_again():
    crv = Crv()
    crv.password = "another"
    host = Host(crv)
    assert host.run(2 * DAY) == ["auth", "authenticate"]
    assert host.source() == ("loginRejected", "CRV does not know this e-mail address with this password")
    assert host.settings["password"] == "" and PASSWORD not in host.logins[0]
    host.refresh()
    assert host.run(HOUR) == []
    # a farm without a screen has it in its settings still, and starts again: not the same again that day
    host = Host(crv)
    host.run(HOUR)
    refused = host.settings["login"]
    assert Host(crv, login=refused).run(HOUR) == []
    assert Host(crv, login=refused, password="another").run(5 * MINUTE)[:3] == LOGIN[:3]
    host = Host(crv, login=refused)
    host.t += DAY + HOUR
    assert host.run(HOUR) == ["auth", "authenticate"]
    # the token is refused: with a password there still, one login; without it the user is asked
    for password, asked in ((PASSWORD, ["token", *LOGIN[:4]]), ("", ["token"])):
        crv = Crv()
        host = Host(crv, password=password, login=json.dumps({"user": USER, "token": "taken back", "until": None}))
        assert host.run(5 * MINUTE)[:5] == asked and (host.source()[0] is None) == bool(password)
    # somebody else's token
    assert Host(Crv(), login=json.dumps({"user": "other@example.com", "token": "refresh-0", "until": None})).run(MINUTE)[:5] == LOGIN


def test_what_the_login_page_may_say_besides():
    def said(page="", location="", status=200):
        crv = Crv()
        whole = crv.whole
        crv.whole = lambda task, *a, **k: whole(task, status, location=location, body=page) if task["method"] == "POST" else whole(task, *a, **k)
        host = Host(crv)
        assert host.run(HOUR) == ["auth", "authenticate"]
        return host.source(), host.settings["password"]
    assert said('<form id="kc-otp-login-form">') == (("loginRejected", "CRV asks for a code as well, which Agrigate cannot give yet"), "")
    assert said(location=AT + "/auth/realms/CRV/login-actions/required-action", status=302)[0] == ("loginRejected", "CRV wants to ask you something first: log in once at crvbedrijf.nl, then try again")
    assert said(location=LANDING + "#state=other&code=stolen", status=302)[0][0] == "loginRejected"   # not the login that was begun here
    assert said("<h1>Closed for a day</h1>") == (("unexpected", "the login page of CRV is not the one that is known"), PASSWORD)
    # the password goes to CRV's own login only
    for action in ("https://elsewhere.test/auth/realms/CRV/login-actions/authenticate", "/other", "https://crv.test.elsewhere.test/auth/realms/CRV/login-actions/authenticate"):
        crv = Crv()
        crv.page = f'<form id="kc-form-login" action="{action}">'
        host = Host(crv)
        assert host.run(HOUR) == ["auth"] and host.source()[0] == "unexpected"


def test_the_herd_is_there_at_once_the_next_time():
    host = Host(Crv())
    host.run(5 * MINUTE)
    before, updated = host.animals(), host.farm.source()["reads"]["animals"]["updated"]
    host.t += HOUR
    host.start()
    assert host.animals() == before and host.farm.source()["reads"]["animals"]["updated"] == updated   # before anything was asked
    assert host.run(20 * HOUR) == [] and host.source() == (None, None)   # the day is not over
    assert host.farm.source()["reads"]["animals"]["updated"] == updated   # when CRV said so, not when it was looked at
    host.t += DAY
    host.start()
    host.crv.broken["token"] = 0   # no internet: the days count on
    assert host.run(HOUR)[:1] == ["token"] and host.animals()["1"]["daysInMilk"] == 191 + 1
    # another farm's herd is not this one's
    for other in ({"farm": {"customerNumber": "NL_000001"}}, {"farm": {"ubn": "0000002"}}, {"user": "other@example.com"}):
        assert Host(Crv(), stored=host.settings["stored"], **other).animals() == {}
    assert len(Host(Crv(), stored=host.settings["stored"], farm={"customerNumber": "nl_000000", "ubn": "0000000"}).animals()) == 4


def test_what_was_read_is_stored_on_the_way():
    def until(host, asked):   # and there the program ends
        while len(host.crv.asked) < len(asked):
            host.run(1000)
        return host.start()
    # the herd is there before the rest is asked for
    host = until(Host(Crv()), LOGIN + HERD)
    assert len(host.animals()) == 4 and host.animals()["1"]["pregnancyChecks"] == []
    assert host.run(5 * MINUTE) == [*AGAIN, "gestational-events", "dry-periods"] + ["fertility-events"] * 3
    assert len(host.animals()["1"]["pregnancyChecks"]) == 2
    # and the cows are stored by ten
    crv = Crv()
    crv.animals += [{**crv.animals[1], "id": n, "identificationNumber": f"NL 1{n:08}"} for n in range(20, 32)]
    crv.states += [{**crv.states[1], "animalId": n} for n in range(20, 32)]
    host = until(Host(crv), LOGIN + HERD + ["fertility-events"] * 12)
    assert host.run(5 * MINUTE) == AGAIN + ["fertility-events"] * (15 - 10)


def test_a_day():
    crv = Crv()
    host = Host(crv)
    host.run(5 * MINUTE)
    # nothing changed: the lists, and one cow whose turn it is
    assert host.day() == [*AGAIN, *HERD, "fertility-events"]
    # one is in calf now, another has a calf
    crv.states[1].update(state="PREGNANT")
    crv.events["2"].append(event("PREGNANT", "2026-12-21"))
    crv.states[2].update(state="OPEN", parity=5, lastCalvingDate="2026-12-21", inseminationCount=0, expectedCalvingDate=None)
    crv.animals[2].update(status="OPEN", currentParity=5, isDryCow=False, isMilking=True)
    crv.events["3"].append(event("CALVING", "2026-12-21"))
    assert host.day().count("fertility-events") in (2, 3)   # and the one whose turn it is, when that is another
    a = host.animals()
    assert (a["2"]["reproduction"], a["2"]["expectedCalving"], a["2"]["pregnancyChecks"]) == ("pregnant", "2027-09-07", [{"date": "2026-12-21", "result": "pregnant"}])
    assert (a["3"]["production"], a["3"]["reproduction"], a["3"]["lactation"], a["3"]["calvingDate"], a["3"]["expectedCalving"], a["3"]["pregnantDays"], a["3"]["inseminationsThisLactation"]) == (
        "milking", "open", 5, "2026-12-21", None, None, 0)
    # each cow has her turn: a mistake that was taken back goes away
    crv.events["1"] = [e for e in crv.events["1"] if e != event("HEAT", "2026-08-06")]
    for _ in range(3):
        host.day()
    assert [h["date"] for h in host.animals()["1"]["heats"]] == ["2026-08-27"]


def test_asked_for_by_a_person():
    host = Host(Crv())
    host.run(5 * MINUTE)
    host.refresh()
    assert host.run(5 * MINUTE) == []   # it was read just now
    host.run(HOUR)
    host.refresh()
    assert host.run(5 * MINUTE) == HERD + ["fertility-events"]   # the token is good for two hours
    # a farm that is read only when it is asked to: everything in one read
    host = Host(Crv(), never=True)
    assert host.run(HOUR) == []
    host.refresh()
    assert host.run(HOUR) == LOGIN + ROUND and len(host.animals()) == 4


def test_crv_that_is_not_there():
    crv = Crv()
    host = Host(crv)
    crv.broken["auth"] = 0
    host.run(HOUR)
    assert host.source() == ("unreachable", "no answer from CRV: no route to https://crv.test/x, sorry")   # without the farm's number
    assert 3 <= len(crv.asked) <= 8 and host.settings["password"] == PASSWORD
    crv.broken.clear()
    host.run(2 * HOUR)
    assert host.source() == (None, None)
    # in the middle of a round: it goes on with the same login, and what there is stays
    crv.broken["fertility-animals"] = 503
    host.day()
    assert host.source() == ("unreachable", "no answer from CRV: fertility/fertility-animals: HTTP 503") and len(host.animals()) == 4
    assert [json.loads(l)["token"] for l in host.logins][-1] != "refresh-1" and crv.asked[-1][2] == "fertility-animals"


def test_crv_that_says_no():
    crv = Crv()
    host = Host(crv)
    crv.broken["herd/animals"] = 403
    assert host.run(20 * HOUR) == LOGIN + ["animals"]
    assert host.source() == ("unexpected", "herd/animals: HTTP 403: CRV does not give this login the farm's data")
    host.refresh()   # the user did something about it
    crv.broken.clear()
    assert host.run(5 * MINUTE)[-3:] == ["fertility-events"] * 3 and host.source() == (None, None)
    # an empty herd is a wrong number, not a farm without cows: what there was stays
    crv.animals = []
    host.day()
    assert host.source() == ("unexpected", "CRV gives no animals for UBN 0000000") and len(host.animals()) == 4


def test_which_farm_it_is():
    def said(farm=None, places=None, **has):
        crv = Crv()
        crv.places = crv.places if places is None else places
        for what, value in has.items():
            setattr(crv, what, value)
        host = Host(crv, farm=farm or {})
        return host, host.run(MINUTE), host.source()
    # the farmer has two with cows: which one is his to say, and then it is that one
    two = [{**PLACE, "id": "00002", "name": None, "ubn": {"locationNumber": "0000002"}}, PLACE]
    host, asked, (error, message) = said(places=two)
    assert asked == LOGIN and (error, message) == ("unexpected", "CRV has several places with this login, fill in the UBN of the one with the cows: 0000002, 0000000 (De Hoeve)")
    assert host.settings["password"] == "" and host.run(20 * HOUR) == []   # logged in it is
    host.settings["farm"] = {"ubn": "000 0000"}
    host.start()
    assert host.run(5 * MINUTE) == AGAIN + ROUND and len(host.animals()) == 4
    assert said({"ubn": "0000009"}, two)[2][1] == "CRV does not have this UBN with this login, but: 0000002, 0000000 (De Hoeve)"
    assert said(places=[])[1:] == (LOGIN, ("unexpected", "CRV knows no place with cattle for this login"))
    # the customer number: CRV's own word, or what is on a letter
    assert said(customer=None)[1:] == (LOGIN[:3], ("unexpected", "CRV does not say which customer number this login has: fill it in"))
    assert said({"customerNumber": "000000"}, customer="NL_999999")[2] == (None, None)
    # it cannot say so this time: the place of the day before
    host, _, _ = said()
    host.run(5 * MINUTE)
    host.crv.broken["/me"] = 404
    assert host.day() == [*AGAIN, *HERD, "fertility-events"] and host.source() == (None, None)
    assert said(broken={"/me": 404})[2] == ("unexpected", "me: HTTP 404")


def test_a_part_that_is_not_there():
    crv = Crv()
    host = Host(crv)
    crv.broken["dry-periods"] = 404
    assert host.run(5 * MINUTE) == LOGIN + ROUND
    animals = host.farm.source()["reads"]["animals"]
    assert animals["error"] is None and host.animals()["1"]["dryOffDate"] == "2026-04-20"   # her own events say so too
    # one cow's events: she is left out this day; two in a row, and CRV is left alone for a while
    crv = Crv()
    host = Host(crv)
    crv.events["1"] = None
    tell = crv.tell
    crv.tell = lambda task, path, query: (500, b"") if query.get("animalId") == "1" else tell(task, path, query)
    assert host.run(5 * MINUTE) == LOGIN + ROUND and host.source() == (None, None)
    assert host.animals()["1"]["inseminations"][-1]["sireCode"] == "39943" and host.animals()["2"]["heats"]
    crv = Crv()
    host = Host(crv)
    crv.broken["fertility-events"] = 500
    assert host.run(80_000)[-2:] == ["fertility-events"] * 2 and host.source()[0] == "unreachable"


def test_what_a_program_in_python_keeps():
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(302)
            for name, value in (("Location", "/elsewhere#code=1"), ("Set-Cookie", "a=1; Path=/"), ("Set-Cookie", "b=2; Expires=Thu, 24 Dec 2026 10:00:00 GMT"), ("Content-Length", "2")):
                self.send_header(name, value)
            self.end_headers()
            self.wfile.write(b"no")

        def log_message(self, *a):
            pass
    server = HTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    ask = {"method": "GET", "url": f"http://127.0.0.1:{server.server_port}/x", "headers": {}, "body": "", "timeoutMs": 5000}
    status, said = links.request({**ask, "whole": True})
    assert (status, json.loads(said)) == (302, {"location": "/elsewhere#code=1", "cookies": ["a=1; Path=/", "b=2; Expires=Thu, 24 Dec 2026 10:00:00 GMT"], "body": "no"})
    assert links.request(ask) == (302, b"no")

    before, links.KEPT = links.KEPT, Path(tempfile.mkdtemp()) / "agrigate" / "kept.json"
    try:
        host = Host(Crv())
        host.run(5 * MINUTE)
        today = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.000Z")
        fresh = {**host.settings["stored"], "round": today, "lists": today}
        tasks = [{"do": "login", "login": host.logins[0]}, {"do": "store", "stored": fresh}, {"do": "request", "secret": True, **ask}, {"do": "request", **ask}, {"do": "end"}]
        recording, answered = [], threading.Semaphore(0)

        def tell(what, *args):
            if what == "answer":
                return answered.release()
            if len(tasks) == 1:   # the end, once both were answered
                answered.acquire(), answered.acquire()
            return json.dumps(tasks.pop(0))
        links.taken = str
        links.Carrier(tell, "crv " + AT, recording, "crv/herd.json").join()
        assert len(recording) == 1   # a secret is not in it
        assert links.kept("crv " + AT)["login"] == host.logins[0] and links.stored("crv/herd.json") == fresh
        links.taken = taken
        # the next time the herd is there at once, and nothing is asked: it was read today
        with Farm([{"driver": "crv", "address": AT, "user": USER}]) as farm:
            assert farm.sources()[0]["error"] is None and farm.animal("15")["expectedCalving"] == "2027-06-23"
    finally:
        links.KEPT, links.taken = before, taken
        server.shutdown()


if __name__ == "__main__":
    run(globals())
