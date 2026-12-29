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

**It stays.** From Agrigate 2.0 on this API only grows: no address, field or word in it goes away or comes to
mean something else, and every change is held against the last release before it goes in. What is new comes next
to it, such as a new kind of machine or event, so a program passes over what it does not know.

## Who answers it

The same API, wherever you ask:

| | Address | Token |
|---|---|---|
| [The app](farm.md) on a computer that is always on | `http://agrigate-1a2b.local:8099`, or its own address | its access code (Settings > Web page and API); without one it only answers that computer |
| [The buttons](buttons.md#with-wifi) on a manure robot | `http://agrigate-1a2b.local` | the robot's PIN |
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
  {"id": "t4c.102", "name": "Robot 2", "kind": "milkingRobot", "group": "Stal 1",
   "online": true, "updated": "2026-12-21T18:30:05.250Z",
   "state": "unknown", "stateRaw": "3", "stateSince": null, "language": null,
   "alarms": [], "asks": null, "batteryVolt": null,
   "identifies": true,
   "animal": {"number": "73", "name": "JANNA 4", "responder": "1000073", "reproduction": "pregnant",
              "daysInMilk": 232, "...": "her herd record", "since": "2026-12-21T18:28:51.042Z"},
   "visitSince": "2026-12-21T18:29:30.870Z", "lastVisit": "2026-12-21T18:28:51.042Z",
   "milking": {"kg": 790.0, "count": 103, "failed": 1},
   "driving": null, "can": [], "running": null, "lastCommand": null,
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
   "machine": {"id": "t4c.102", "name": "Robot 2", "kind": "milkingRobot"},
   "animal": {"number": "73", "name": "JANNA 4", "responder": "1000073", "...": "her herd record"},
   "state": null, "alarm": null}],
 "last": 1798223331042}
```

A screen that shows the machines asks for them with the `tag` of what it shows: it is answered as soon
as there is something else to show: `GET /api/machines?tag=5f0c2a9e&wait=30`.

In Python the same, asked over the network or without one:

```python
from agrigate import Farm

farm = Farm.at("http://192.168.1.5:8099", token)            # the app on another computer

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

- **A machine's `id` is its own** and stays the same, whatever its name or address becomes: remember a machine
  by that. It is the `id` of its source for a source that is one machine itself (`astronaut-2`), and begins with it
  for one of a server's (`t4c.102`). In an address its name does too, as long as no other machine has it.
- **A machine that two sources know** is one machine once the farm says that it is the same: in the app the choice
  "Same machine as" at the connection, else `same` in [the settings](farm.md#without-a-screen). A robot then tells
  which cow is in it, and the farm's server adds its figures. Where both tell which cow it is, the robot's own
  word goes first.
- An animal at a machine or in an event carries her herd record, so a program that follows cows
  usually needs only `/api/events`. A source that only reads responders gets her number and name
  from the herd too.
- `animal` stays until the next one is identified: few machines say when an animal leaves (a cow a
  robot refuses walks on without a word). `since` tells how old it is. With a passage from one robot
  to the next, the first also identifies the cows that walk through.
- `visitStarted` has the start as its `time` but comes about 10 seconds later: by then it is sure
  whose visit it is.
- A cow walks through a gate, so there an `identified` comes with a `visitEnded` of the same `time`.
- When a source does not answer, what it said before stays, with `online` false; `/api/sources`
  tells what is wrong.
- **Why something shows, or does not**, is in the log of its source, `/api/sources/<id>/log`: when it answered and
  when not, what was read of it, every animal it told of, and what of it was passed over. It holds the last 500
  entries, until Agrigate starts again. Those of another Agrigate's own sources are at
  `/api/sources/<id>/sources/<id there>/log`. The buttons keep none of their robot, but one of what they did
  themselves: `/api/device` there, `/api/sources/<id>/device` here.

## Tell a machine what to do

What a machine takes is in `can`. One that drives, such as a manure robot, has its routes and its schedule in
`driving`:

```json
{"id": "discovery", "name": "Barn", "kind": "manureRobot", "state": "idle", "online": true, "asks": null, "batteryVolt": 13.5, "...": "",
 "driving": {"schedule": true, "nextRun": "21:00", "nextRunAt": "2026-12-21T20:00:12.000Z", "route": null, "step": null, "stepSince": null, "stepTakes": null,
             "routes": [{"id": "A", "name": "Feed alley", "runs": "1 2 3"}, "..."]},
 "can": ["refresh", "start", "stop", "schedule", "answer", "routes", "steps", "change", "runs", "names", "panel", "manual"], "running": null, "lastCommand": null}
```

| `POST /api/machines/Barn/...` | |
|---|---|
| `routes/A/start` | Starts the route, with the robot's own safety steps |
| `routes/A/check` | Everything of that but the start: the robot is put back |
| `routes/A/button` | What a button for the route does: starts it, or stops the one that runs |
| `stop` | A safety stop. The robot may then ask a person whether to finish the route: `"asks": "finishRoute"` |
| `answer/yes`, `answer/no` | A person's answer to that: drive on, or end the route |
| `schedule/on`, `schedule/off` | Whether it runs its routes by itself, on its own times |
| `refresh` | Reads it now: it is let go between commands, so what it shows is as old as `updated` |
| `routes/read` | Reads what its routes consist of |
| `routes/steps/read` | Reads the robot's own routes, those that A to D are made of, step by step: `GET .../routes/steps` has them then |
| `routes/steps/change` | With `{"route": 1, "step": 4, "from": 3.0, "distance": 2.95}`: how far that step goes, in meters. Only for a person who then sees the robot drive it |
| `routes/A/name` | With `{"name": "Feed alley"}`: what the farm calls that route, for everyone who asks here. The robot is not told |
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
| `discovery` | the state (`assistance`: it asks something), schedule, next run, battery, routes, the log of its runs; commands | | |
| `agrigate` | as the other one has them | as the other one has it | as the other one has them |
| `t4c` | alarms and figures; `state` is `unknown` with the server's number in `stateRaw` | the last cow each robot dealt with, by number, as often as it is asked | everything; `workNumber` is empty (in the Netherlands it is usually the last four digits before the check digit of the life number) |
| `fullsense` | the state, the last alarm (which may be over) and the figures of the last 24 hours | as it happens, by number and name. A cow let go without being milked is a `visitEnded` without an animal: the server does not say which | no group, sires or expected calving; day counts counted by the driver |
| `delpro` | the VMS robots: `working` while one milks; no alarms or figures | as it happens (asked every 5 seconds): number, name, responder and visits. A cow let go without being milked is a `visitEnded` without an animal | no life number; of inseminations and heats only the last; day counts counted by the driver |
| `astronaut` | | as it happens: number, name, responder, visits and refusals | |
| `vc3` | | as it happens, by responder, and out at once; a gate is known by its first cow | |
| `dairyplan` | | | number, name, group, responder, reproduction, number of inseminations |
| `crv` | | | life number, number, name, birth date, production, reproduction, lactation, calvings, inseminations with the bulls, pregnancy checks, heats, dry-off; no responder or group. Next to another source it completes that one's animals ([how](../drivers/crv/API.md#next-to-another-source)) |
| `icar` | the milking robots that milked since it was started, and their figures of the last 24 hours; no state or alarms | | what the server has of the standard; no group; day counts counted by the driver |

The makes behind the drivers are on the [front page](../README.md#what-it-can-read-and-control). A new make
is a new driver ([drivers.md](drivers.md)); this API stays the same.
