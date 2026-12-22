# The API: a farm's machines and animals

One API for every machine and animal on a farm, whatever make they are and however they are
reached. It answers three questions:

- **What is every machine doing?** `GET /api/machines`: the milking robots and gates, their state,
  alarms, figures, and which animal is in them now.
- **What does the farm know of an animal?** `GET /api/animals`: numbers, lactation, reproduction,
  inseminations, and where she was read last.
- **What happens?** `GET /api/events`: an animal identified, a visit, a refusal, a new state, an
  alarm, the moment it happens.

And it passes on what a machine that takes commands is told: `POST /api/machines/Barn/routes/A/start`
([below](#tell-a-machine-what-to-do)). Most only tell: their `can` is empty.

[`api/openapi.yaml`](../api/openapi.yaml) describes every address and field, for people and for
tools that make a client or a page of it.

## Who answers it

The same API, wherever you ask:

| | Address | Token |
|---|---|---|
| [Agrigate Farm](farm.md), the program that is always on | `http://<computer>:8099` | the access code in its settings |
| [The app](app.md#from-everywhere-on-the-farm) on a computer | `http://agrigate-clean-1a2b.local:8080` | its access code (Settings > Web page and API) |
| [The buttons](buttons.md#with-wifi) on a manure robot | `http://agrigate-clean-1a2b.local` | the robot's PIN |
| Python, C and C++, without a network | | |

Every request carries the token: `Authorization: Bearer <token>`. It is plain HTTP: use it on the farm
network only, never forward the port to the internet.

## Use it

Over HTTP:

```bash
curl -H "Authorization: Bearer $TOKEN" http://192.168.1.5:8099/api/machines
```

```json
{"machines": [
  {"id": "10.4.1.102", "name": "Robot 2", "kind": "milkingRobot", "group": "Stal 1",
   "online": true, "updated": "2026-12-21T18:30:05.250Z",
   "state": "working", "stateRaw": "3", "stateSince": null, "alarms": [],
   "identifies": true,
   "animal": {"number": "73", "name": "JANNA 4", "responder": "1000073", "reproduction": "pregnant",
              "daysInMilk": 232, "...": "her herd record", "since": "2026-12-21T18:28:51.042Z"},
   "visitSince": "2026-12-21T18:29:30.870Z", "lastVisit": "2026-12-21T18:28:51.042Z",
   "milking": {"kg": 790.0, "count": 103, "failed": 1},
   "cleaning": null, "can": [], "running": null, "lastCommand": null,
   "sources": [{"source": "astronaut-2", "id": "10.4.1.102"}, {"source": "t4c", "id": "102"}]}],
 "tag": "5f0c2a9e"}
```

To follow what happens, keep one request open at a time: it is answered as soon as there is
something.

```
after = GET /api                                 ->  "lastEvent"
loop:   GET /api/events?after=<after>&wait=30    ->  handle "events", after = "last"
```

```json
{"events": [
  {"seq": 1798223331042, "time": "2026-12-21T18:28:51.042Z", "kind": "identified",
   "machine": {"id": "10.4.1.102", "name": "Robot 2", "kind": "milkingRobot"},
   "animal": {"number": "73", "name": "JANNA 4", "responder": "1000073", "...": "her herd record"},
   "state": null, "alarm": null}],
 "last": 1798223331042}
```

A screen that shows the machines asks for them with the `tag` of what it shows: it is answered as soon
as there is something else to show: `GET /api/machines?tag=5f0c2a9e&wait=30`.

In Python the same, on a farm service or without one:

```python
from agrigate import Farm

farm = Farm.at("http://192.168.1.5:8099", token)            # a farm service

with Farm([{"driver": "t4c", "address": "10.4.1.1", "password": licence_key},
           {"driver": "astronaut", "address": "10.4.1.101", "name": "Robot 1"}]) as farm:   # or read it here
    for machine in farm.machines():
        print(machine["name"], machine["state"], machine["animal"])
    print(farm.animal("73")["reproduction"])
    for event in farm.follow():
        print(event["kind"], event["machine"]["name"], event["animal"])
```

In C and C++ it is one function, `agrigate_call(farm, "GET", "/api/machines", ...)`:
[`core/agrigate.h`](../core/agrigate.h).

Good to know:

- A machine that two sources know, by the same name and kind, is one machine: a robot tells which
  cow is in it, the farm's server adds its figures. Where both tell which cow it is, the robot's own
  word goes first.
- An animal at a machine or in an event carries her herd record, so a program that follows cows
  usually needs only `/api/events`. A source that only reads responders gets her number and name
  from the herd too.
- `animal` stays until the next one is identified: few machines say when an animal leaves (a cow a
  robot refuses walks on without a word). `since` tells how old it is. With a passage from one robot
  to the next, the first also identifies the cows that walk through.
- `visitStarted` has the start as its `time` but comes about 10 seconds later: by then it is sure
  whose visit it is.
- When a source does not answer, what it said before stays, with `online` false; `/api/sources`
  tells what is wrong.

## Tell a machine what to do

A manure robot has what it shows in `cleaning` and what it takes in `can`:

```json
{"id": "00:12:FF:A0:80:01", "name": "Barn", "kind": "manureRobot", "state": "idle", "online": true, "...": "",
 "cleaning": {"schedule": true, "nextRun": "21:00", "nextRunAt": "2026-12-21T20:00:12.000Z", "route": null, "activity": null,
              "batteryVolt": 13.5, "asks": null, "language": "en", "routes": [{"id": "A", "name": "Feed alley", "runs": "1 2 3"}, "..."]},
 "can": ["refresh", "start", "stop", "schedule", "answer", "routes", "panel", "manual"], "running": null, "lastCommand": null}
```

| `POST /api/machines/Barn/...` | |
|---|---|
| `routes/A/start` | Starts the route, with the robot's own safety steps |
| `routes/A/check` | Everything of that but the start: the robot is put back |
| `routes/A/button` | What a button for the route does: starts it, or stops the one that runs |
| `stop` | A safety stop. The robot may then ask whether to finish the route: `"asks": "finishRoute"` |
| `answer/yes`, `answer/no` | A person's answer to that: drive on, or end the route |
| `schedule/on`, `schedule/off` | Whether it runs its routes by itself, on its own times |
| `refresh` | Reads it now: it is let go between commands, so what it shows is as old as `updated` |
| `routes/read` | Reads what its routes consist of |
| `manual/on`, `manual/charger`, `manual/off` | Driving it by hand, with the keys of its panel: only for a person who can see it |
| `cancel` | Calls off what is `running`, until the route starts |

The answer comes when it is done, with the machine as it is then: `{"done": "started", "machine": {..}}`.
A command that is refused did nothing on the robot: `{"error": "busy", "message": "..."}`.

Who does not want to wait for it asks with `?wait=0`, which is answered at once (HTTP 202). The machine tells
how it goes, with every step it takes and how many of those are done, and afterwards what became of it, also
to who did not give the command:

```json
"running": {"what": "routes/A/start", "steps": ["connect", "logIn", "read", "scheduleOff", "menu", "select", "start", "answer"],
            "done": 4, "progress": null, "cancellable": true}

"lastCommand": {"what": "routes/A/start", "done": "started", "error": null, "message": null, "at": "2026-12-21T18:41:07.310Z"}
```

For whatever has no command there is the robot's own panel. `POST .../panel/open` opens it, and `panel/close`
closes it again; `GET .../panel` is its display and `POST .../panel/<key>` one of its keys. It also closes when
nobody asks for it any more. The [description](../api/openapi.yaml) tells how a key is held.

```python
with Farm([{"driver": "discovery", "password": "<the robot's PIN>", "name": "Barn", "refreshSeconds": 0}]) as farm:
    farm.start("Barn", "A")
    farm.schedule("Barn", on=False)
```

## What each driver gives

| Driver | Machines | Which animal is where | Animals |
|---|---|---|---|
| `discovery` | the state (`assistance`: it asks something), schedule, next run, battery, routes; commands | | |
| `agrigate` | as the other one has them | as the other one has it | as the other one has them |
| `t4c` | alarms and figures; `state` is `unknown` with the server's number in `stateRaw` | the last cow each robot dealt with, by number, as often as it is asked | everything; `workNumber` is empty (in the Netherlands it is usually the last four digits before the check digit of the life number) |
| `fullsense` | the state, the last alarm (which may be over) and the figures of the last 24 hours | as it happens, by number and name. A cow let go without being milked is a `visitEnded` without an animal: the server does not say which | no group, sires or expected calving; day counts counted by the driver |
| `astronaut` | | as it happens: number, name, responder, visits and refusals | |
| `vc3` | | as it happens, by responder; a gate is known by its first cow | |
| `dairyplan` | | | number, name, group, responder, reproduction, number of inseminations |

The makes behind the drivers are on the [front page](../README.md#what-it-can-read-and-control). A new make
is a new driver ([drivers.md](drivers.md)); this API stays the same.

Programs written for the addresses of before keep working: [old-addresses.md](old-addresses.md).
