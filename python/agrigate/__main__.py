"""The command line of a farm's machines and animals.

    agrigate drivers                                 which kinds of source there are
    agrigate scan                                    the manure robots in Bluetooth reach
    agrigate show     SOURCE...                      everything the sources know now
    agrigate follow   SOURCE...                      what happens, as it happens (Ctrl+C stops)

    agrigate start    A SOURCE...                    a manure robot's route: it really drives
    agrigate check    A SOURCE...                    everything of a start but the start
    agrigate stop     SOURCE...                      a safety stop of the route that runs
    agrigate answer   yes|no SOURCE...               the robot asks whether to finish that route
    agrigate schedule on|off SOURCE...               whether it runs its routes by itself
    agrigate routes   SOURCE...                      reads what its routes consist of
    agrigate panel    SOURCE...                      its own panel: display and keys

    agrigate serve    farm.json                      the farm service: the same over HTTP (docs/farm.md)
    agrigate setup    SOURCE USER                    make a server's own user for Agrigate

A SOURCE is a driver and its address, or a farm that is read elsewhere:
    discovery  discovery:00:12:FF:A0:80:01           a manure robot: the nearest, or this one (a Mac: its name); asks its PIN
    t4c://10.4.1.1                                   asks the farm's licence key
    t4c://reader@192.168.1.10                        or asks the password of a user of that server
    astronaut://10.4.1.101                           a milking robot itself
    vc3  dairyplan  dairyplan:D:\\Stal                on this computer itself; its folder, if it is not found
    http://192.168.1.5:8099                          a farm service (token: --token or AGRIGATE_TOKEN)
    farm.json                                        the settings of one
Several sources are one farm: `agrigate follow vc3 dairyplan` names the cows at the gate from the herd.
A PIN, password or key can also come from AGRIGATE_PASSWORD.
"""
from __future__ import annotations

import argparse
import getpass
import json
import os
import sys
import threading
import time
from datetime import datetime

from . import links
from .farm import Api, Farm, FarmError, drivers

ASKS = {"pin": "PIN of the robot: ", "token": "Token of {address} (empty: none): ", "user": "Password of {user}: ", "userOrKey": "Licence key of {address}: "}
# what the commands for one machine take besides the source, and what the machine is told
TELL = {"start": ("A, B, C or D", "routes/{}/start"), "check": ("A, B, C or D", "routes/{}/check"), "stop": (None, "stop"),
        "answer": ("yes or no", "answer/{}"), "schedule": ("on or off", "schedule/{}"), "routes": (None, "routes/read"), "panel": (None, "panel/open")}
KEYS = {"u": "up", "d": "down", "e": "enter", "s": "startStop", "b": "back", "p": "prog", "1": "soft1", "2": "soft2", "3": "soft3"}


def source(text: str) -> dict:
    """"t4c://reader@10.4.1.1" as the settings have it, its password asked for (or AGRIGATE_PASSWORD)."""
    kind, _, rest = text.partition(":")
    user, _, address = rest.removeprefix("//").rpartition("@")
    known = next((d for d in drivers() if d["id"] == kind), None)
    if not known:
        raise ValueError(f"no driver '{kind}': one of " + ", ".join(d["id"] for d in drivers()))
    password = ""
    if known["login"] != "none":
        password = os.environ.get("AGRIGATE_PASSWORD") or getpass.getpass(ASKS["user" if user else known["login"]].format(user=user, address=address))
    # spoken to over Bluetooth only when there is something to say
    return {"driver": kind, "address": address, "user": user, "password": password, **({"refreshSeconds": 0} if known["over"] == "bluetooth" else {})}


def settings(path: str) -> dict:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def farm_of(args, recording: list | None = None) -> Api:
    first = args.source[0]
    if first.startswith(("http://", "https://")):
        return Farm.at(first, args.token or os.environ.get("AGRIGATE_TOKEN", ""))
    if first.endswith(".json"):
        return Farm(settings(first).get("sources", []), recording=recording)
    return Farm([source(s) for s in args.source], recording=recording)


def who(animal: dict | None) -> str:
    if not animal:
        return "-"
    number = animal["number"] or (f"responder {animal['responder']}" if animal["responder"] else "?")
    return f"{number} {animal['name'] or ''}".rstrip()


def known(value) -> str:
    return "-" if value is None else f"{value:g}" if isinstance(value, float) else str(value)


def show_machine(m: dict) -> None:
    state = m["state"] if m["state"] != "unknown" or not m["stateRaw"] else f"unknown ({m['stateRaw']})"
    c, milked = m["cleaning"], f"milkings {known(m['milking']['count']):>5}   " if m["milking"] else ""
    print(f"{m['name']:18} {m['kind']:14} {state:14} {milked}{who(m['animal']) if m['identifies'] else ''}".rstrip())
    for a in m["alarms"]:
        print(f"    {a['time'] or '':24}  {a['severity']:8} {a['text'] or a['code']}")
    if c:
        schedule = {True: "on", False: "off", None: "-"}[c["schedule"]]
        print(f"    schedule {schedule}, next run {known(c['nextRun'])}, battery {known(c['batteryVolt'])} V" + (f", drives {c['route']}" if c["route"] else ""))
        if c["asks"]:
            print("    it asks whether to finish the route: agrigate answer yes|no")
        for r in c["routes"]:
            if r["name"] or r["runs"]:
                print(f"    {r['id']}  {r['runs'] or '':12} {r['name'] or ''}".rstrip())


def show(farm: Api) -> None:
    for s in farm.sources():
        print(f"{s['name'] or s['id']}: " + (s["message"] or s["error"] if s["error"] else "ok"))
        for what, read in s["reads"].items():
            if read["message"] and not read["error"]:
                print(f"    {what} left out: {read['message']}")
    machines, animals = farm.machines(), farm.animals()
    if machines:
        print()
    for m in machines:
        show_machine(m)
    if animals:
        print()
    for a in animals:
        last = a["inseminations"][-1]["date"] if a["inseminations"] else None
        print(f"{known(a['number']):>6} {known(a['name']):18} {known(a['lifeNumber']):16} {a['production']:8} {a['reproduction']:12} "
              f"lactation {known(a['lactation']):>2}  day {known(a['daysInMilk']):>4}  inseminated {known(last)}")


def told(e: dict) -> str:
    at = datetime.fromisoformat(e["time"].replace("Z", "+00:00")).astimezone()
    what = f"{e['state']}" if e["kind"] == "state" else e["alarm"]["text"] or e["alarm"]["code"] if e["kind"] == "alarm" else who(e["animal"])
    return f"{at:%H:%M:%S}  {e['kind']:12} {e['machine']['name']:18} {what}"


def tell(farm: Api, args) -> None:
    """One of the commands for one machine (TELL)."""
    can = args.command if args.command != "check" else "start"
    able = [m for m in farm.machines() if can in m["can"] and args.machine in ("", m["id"], m["name"])]
    if len(able) != 1:
        raise ValueError(f"no machine{' ' + args.machine if args.machine else ''} that can do that" if not able else "--machine: " + " or ".join(m["name"] for m in able))
    name = able[0]["id"]
    print("on its way (a first connection to a robot takes some minutes)", file=sys.stderr)
    now = farm.command(name, TELL[args.command][1].format(getattr(args, "what", "")))
    if args.command == "panel":
        panel(farm, name)
    else:
        show_machine(now)


def panel(farm: Api, machine: str) -> None:
    """Its display, and the keys that are typed, until q."""
    print("  ".join(f"{k} {v}" for k, v in KEYS.items()) + "  q quit    (then Enter)", file=sys.stderr)

    def look() -> None:
        try:
            shown = farm.panel(machine)
            while shown["state"] != "closed":
                print(f"\n{shown['screen'] or 'connecting'}\n> {shown['highlighted'] or ''}", flush=True)
                tag = shown["tag"]
                while shown["tag"] == tag:
                    shown = farm.panel(machine, tag, 10)
            why = "the panel is closed"
        except FarmError as e:
            why = e
        if not farm.closed:
            print(f"agrigate: {why}", file=sys.stderr)
    threading.Thread(target=look, daemon=True).start()
    for line in sys.stdin:
        key = line.strip()
        if key == "q":
            return
        try:
            if key:
                farm.command(machine, "panel/" + KEYS.get(key, key))
        except FarmError as e:
            print(e, file=sys.stderr)


def scan() -> None:
    for d in drivers():
        for found in links.nearby(d["bluetooth"]) if d["bluetooth"] else []:
            print(f"{d['id']}:{found['address']}  {found['name'] or '?':20} {found['signal']} dBm")


def serve(path: str) -> None:
    from .server import Server
    server = Server(settings(path))
    print(f"farm service on http://{server.server_address[0]}:{server.server_port}" + ("" if server.token else " (no token: this computer only)"), flush=True)
    try:
        while True:
            time.sleep(3600)
    finally:
        server.close()


def setup(args) -> None:
    new = getpass.getpass(f"New password for {args.user}: ")
    if new != getpass.getpass("Again: "):
        raise ValueError("the passwords differ")
    with Farm([{**source(args.source), "read": []}]) as farm:
        farm.setup(farm.sources()[0]["id"], args.user, new)
    print(f"made: {args.user} reads from now on")


def look(args, recording: list | None) -> None:
    """The commands about a whole farm."""
    with farm_of(args, recording) as farm:
        if args.command in TELL:
            return tell(farm, args)
        if args.command == "follow":
            for event in farm.follow():
                print(json.dumps(event, ensure_ascii=False) if args.json else told(event), flush=True)
            return
        for m in farm.machines():
            if "refresh" in m["can"] and not m["updated"]:
                try:
                    farm.command(m["id"], "refresh")
                except FarmError:
                    pass   # its source says what is wrong
        if args.json:
            print(json.dumps({"sources": farm.sources(), "machines": farm.machines(), "animals": farm.animals()}, indent=1, ensure_ascii=False))
        else:
            show(farm)


def main() -> int:
    ap = argparse.ArgumentParser(prog="agrigate", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = ap.add_subparsers(dest="command", required=True, metavar="COMMAND")
    commands.add_parser("drivers")
    commands.add_parser("scan")
    for name in ("show", "follow", *TELL):
        c = commands.add_parser(name)
        takes = TELL.get(name, (None,))[0]
        if takes:
            c.add_argument("what", help=takes)
        c.add_argument("source", nargs="+", metavar="SOURCE")
        c.add_argument("--token", default="", help="of a farm service")
        if name in TELL:
            c.add_argument("--machine", default="", metavar="NAME", help="when there are more of them")
        else:
            c.add_argument("--json", action="store_true", help="as the API gives it (api/openapi.yaml)")
            c.add_argument("--record", metavar="FILE", help="save everything the sources say, logins left out")
    commands.add_parser("serve").add_argument("settings", metavar="farm.json")
    c = commands.add_parser("setup")
    c.add_argument("source", metavar="SOURCE", help="with a user who may make users")
    c.add_argument("user", metavar="USER", help="the new one")
    args = ap.parse_args()
    recording = [] if getattr(args, "record", None) else None
    try:
        if args.command == "drivers":
            for d in drivers():
                print(f"{d['id']:12} {d['name']:18} {d['over']:10} {', '.join(d['reads'])}")
        elif args.command == "scan":
            scan()
        elif args.command == "serve":
            serve(args.settings)
        elif args.command == "setup":
            setup(args)
        else:
            look(args, recording)
    except (FarmError, ValueError, OSError) as e:
        print(f"agrigate: {e}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        pass
    finally:
        if recording is not None:
            with open(args.record, "w", encoding="utf-8") as f:
                json.dump(recording, f, indent=1, ensure_ascii=False)
            print(f"saved {len(recording)} answers in {args.record}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
