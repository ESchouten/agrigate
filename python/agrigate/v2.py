"""The farm service's addresses of before the API (api/openapi.yaml), for the programs that read them:
/api/status, /api/identity/places, /api/identity/events, /api/cow/animals and /api/milk/robots, as
docs/old-addresses.md describes them. The same farm, told in the old words."""
from __future__ import annotations

from datetime import datetime

EVENTS = ("identified", "visitStarted", "visitEnded", "refused")
CONTRACTS = {"presence": "identity", "animals": "cow", "machines": "milk"}
TEXTS = ("number", "name", "lifeNumber", "workNumber", "responder", "birthDate", "group", "reproductionRaw", "calvingDate",
         "expectedCalving", "dryOffDate", "doNotBreedDate")   # "" when not known; everything else null
# what an identified animal carries from the herd, null when the herd does not know her
HERD = ("lifeNumber", "workNumber", "production", "reproduction", "lactation", "daysInMilk", "pregnantDays", "expectedCalving",
        "daysSinceInsemination", "daysSinceHeat")
NOBODY = {**dict.fromkeys(("number", "name", "responder"), ""), **dict.fromkeys(HERD)}   # a visit of an animal nobody identified


def answer(farm, path: str, query: dict) -> dict | None:
    """What an old address gives; None for any other."""
    if path == "/api/status":
        return status(farm)
    if path == "/api/identity/places":
        return {"places": places(farm)}
    if path == "/api/identity/events":
        news = farm.events(int(query.get("after") or 0), int(float(query.get("wait") or 0)))
        return {"last": news["last"], "events": [
            {"seq": e["seq"], "time": ms(e["time"]), "kind": e["kind"], "place": e["machine"], "animal": seen(e["animal"]) or NOBODY}
            for e in news["events"] if e["kind"] in EVENTS]}
    if path == "/api/milk/robots":
        return {"robots": robots(farm)}
    if path == "/api/cow/animals":
        return {"animals": [animal(a) for a in farm.animals()]}
    if path.startswith("/api/cow/animals/"):
        from urllib.parse import unquote
        return animal(farm.animal(unquote(path[len("/api/cow/animals/"):])))
    return None


def moment(time: str) -> datetime:
    return datetime.fromisoformat(time.replace("Z", "+00:00"))


def ms(time: str | None) -> int | None:
    return round(moment(time).timestamp() * 1000) if time else None


def text(time: str | None) -> str:
    """A server's time as it gave it: the farm's own, without a zone."""
    return moment(time).astimezone().strftime("%Y-%m-%dT%H:%M:%S") if time else ""


def status(farm) -> dict:
    about = farm.call("GET", "/api")
    return {"service": "agrigate farm", "version": 2, "time": ms(about["time"]), "lastEvent": about["lastEvent"], "sources": [
        {"name": s["name"] or "", "driver": s["driver"], "address": s["address"] or "", "contracts": {
            CONTRACTS[what]: {"updated": ms(r["updated"]), "error": (r["message"] or r["error"]) if r["error"] else "" if r["updated"] else "not read yet"}
            for what, r in s["reads"].items()}}
        for s in farm.sources()]}


def seen(animal: dict | None) -> dict | None:
    """An animal as a place has her."""
    if animal is None:
        return None
    known = animal["id"] is not None
    return {**{f: animal[f] or "" for f in ("number", "name", "responder")},
            **{f: (animal[f] or "" if f in TEXTS else animal[f]) if known else None for f in HERD}}


def animal(a: dict) -> dict:
    old = {f: v or "" if f in TEXTS else v for f, v in a.items() if f != "source"}
    for lists in ("inseminations", "pregnancyChecks", "heats"):
        old[lists] = [{f: v or "" for f, v in e.items()} for e in a[lists]]
    return {**old, "id": a["id"] or "", "at": {"place": a["at"]["name"], "since": ms(a["at"]["since"])} if a["at"] else None}


def reading(farm, what: str) -> dict:
    """The sources that read [what], by their id."""
    return {s["id"]: s for s in farm.sources() if what in s["reads"]}


def known_by(machine: dict, sources: dict) -> dict | None:
    """Its first source of these, with the machine's id there."""
    return next(({"id": s["id"], **{f: sources[s["source"]][f] for f in ("driver", "online", "reads")}} for s in machine["sources"] if s["source"] in sources), None)


def places(farm) -> list[dict]:
    sources, all_ = reading(farm, "presence"), []
    for m in farm.machines():
        by = known_by(m, sources) if m["identifies"] else None
        if by:
            who = seen(m["animal"])
            all_.append({"id": m["id"], "name": m["name"], "kind": m["kind"], "driver": by["driver"], "connected": by["online"],
                         "updated": ms(by["reads"]["presence"]["updated"]), "animal": who and {**who, "since": ms(m["animal"]["since"])},
                         "visitSince": ms(m["visitSince"])})
    return all_


def robots(farm) -> list[dict]:
    sources, all_ = reading(farm, "machines"), []
    for m in farm.machines():
        by = known_by(m, sources) if m["kind"] == "milkingRobot" else None
        if by:
            figures = m["milking"] or {}
            all_.append({"id": by["id"], "name": m["name"], "group": m["group"] or "", "state": "milking" if m["state"] == "working" else m["state"],
                         "raw": m["stateRaw"] or "", "since": text(m["stateSince"]), "lastVisit": text(m["lastVisit"]),
                         "alarms": [{"time": text(a["time"]), "severity": a["severity"], "code": a["code"] or "", "text": a["text"] or ""} for a in m["alarms"]],
                         "milkKg": figures.get("kg"), "milkings": figures.get("count"), "failedMilkings": figures.get("failed"),
                         "driver": by["driver"], "updated": ms(by["reads"]["machines"]["updated"])})
    return all_
