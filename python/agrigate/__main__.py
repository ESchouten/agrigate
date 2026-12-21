"""The command line of a farm's machines and animals.

    agrigate drivers                                 which kinds of source there are
    agrigate show   SOURCE...                        everything the sources know now
    agrigate follow SOURCE...                        what happens, as it happens (Ctrl+C stops)
    agrigate serve  farm.json                        the farm service: the same over HTTP (docs/farm/API.md)
    agrigate setup  SOURCE USER                      make a server's own user for Agrigate

A SOURCE is a driver and its address, or a farm that is read elsewhere:
    t4c://10.4.1.1                                   asks the farm's licence key
    t4c://erik@192.168.1.10                          asks erik's password
    astronaut://10.4.1.101                           a robot itself
    vc3  dairyplan  dairyplan:D:\\Stal                on this computer itself; its folder, if it is not found
    http://192.168.1.5:8099                          a farm service (token: --token or AGRIGATE_TOKEN)
    farm.json                                        the settings of one
Several sources are one farm: `agrigate follow vc3 dairyplan` names the cows at the gate from the herd.
"""
from __future__ import annotations

import argparse
import getpass
import json
import os
import sys
import time
from datetime import datetime

from .farm import Api, Farm, FarmError, drivers


def source(text: str) -> dict:
    """"t4c://erik@10.4.1.1" as the settings have it, its password asked for (or AGRIGATE_PASSWORD)."""
    kind, _, rest = text.partition(":")
    rest = rest[2:] if rest.startswith("//") else rest
    user, at, address = rest.rpartition("@")
    known = next((d for d in drivers() if d["id"] == kind), None)
    if not known:
        raise ValueError(f"no driver '{kind}': one of " + ", ".join(d["id"] for d in drivers()))
    password = ""
    if known["over"] == "http":
        password = os.environ.get("AGRIGATE_PASSWORD") or getpass.getpass(f"Password of {user}: " if at else f"Licence key of {address}: ")
    return {"driver": kind, "address": address, "user": user, "password": password}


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
        state = m["state"] if m["state"] != "unknown" or not m["stateRaw"] else f"unknown ({m['stateRaw']})"
        print(f"{m['name']:18} {m['kind']:14} {state:14} milkings {known((m['milking'] or {}).get('count')):>5}   {who(m['animal'])}")
        for a in m["alarms"]:
            print(f"    {a['time'] or '':24}  {a['severity']:8} {a['text'] or a['code']}")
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


def main() -> int:
    ap = argparse.ArgumentParser(prog="agrigate", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = ap.add_subparsers(dest="command", required=True, metavar="COMMAND")
    commands.add_parser("drivers")
    for name in ("show", "follow"):
        c = commands.add_parser(name)
        c.add_argument("source", nargs="+", metavar="SOURCE")
        c.add_argument("--token", default="", help="of a farm service")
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
                print(f"{d['id']:12} {d['name']:18} {d['over']:8} {', '.join(d['reads'])}")
        elif args.command == "serve":
            serve(args.settings)
        elif args.command == "setup":
            setup(args)
        else:
            with farm_of(args, recording) as farm:
                if args.command == "show" and args.json:
                    print(json.dumps({"sources": farm.sources(), "machines": farm.machines(), "animals": farm.animals()}, indent=1, ensure_ascii=False))
                elif args.command == "show":
                    show(farm)
                else:
                    for event in farm.follow():
                        print(json.dumps(event, ensure_ascii=False) if args.json else told(event), flush=True)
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
