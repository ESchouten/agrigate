# The farm service's addresses of before

The farm service answers these next to [its API](API.md), so that a program that reads them keeps
working. A new program uses the API: it says the same and more. Everything is `GET` with the same
token; times are milliseconds since 1970-01-01 UTC, dates are `YYYY-MM-DD`, and what is not known
is `null` (numbers) or `""` (text).

| Before | Now |
|---|---|
| `/api/identity/events` | `/api/events` (`place` is `machine`; also states and alarms) |
| `/api/identity/places` | `/api/machines` that have `identifies` |
| `/api/cow/animals[/<key>]` | `/api/animals[/<key>]` |
| `/api/milk/robots` | `/api/machines` (`milkKg`, `milkings`, `failedMilkings` are `milking`: `kg`, `count`, `failed`; the state `milking` is `working`) |
| `/api/status` | `/api` and `/api/sources` |
| in the settings: `"contracts": ["milk", "cow", "identity"]` | `"read": ["machines", "animals", "presence"]` |

### `GET /api/identity/events?after=<seq>&wait=<seconds>`

What happened at all places in one row, oldest first, with `seq` > `after`: an animal identified,
and at a place that says so, a visit started or ended or an animal refused. With `wait` (at most 60)
the answer waits until there is one, so a client sees a cow the moment she is identified with one
request open at a time:

```
after = 0
loop:  GET /api/identity/events?after=<after>&wait=30   ->  handle "events", after = "last"
```

```json
{"events": [
  {"seq": 1, "time": 1795437955042, "kind": "identified",
   "place": {"id": "10.4.1.102", "name": "Robot 2", "kind": "milkingRobot"},
   "animal": {"number": "73", "name": "JANNA 4", "responder": "1000073",
              "lifeNumber": "NL 100000073", "workNumber": "", "production": "milking",
              "reproduction": "pregnant", "lactation": 5, "daysInMilk": 232, "pregnantDays": 77,
              "expectedCalving": "2027-06-14", "daysSinceInsemination": 77, "daysSinceHeat": 98}},
  {"seq": 2, "time": 1795437994870, "kind": "visitStarted",
   "place": {"id": "10.4.1.102", "name": "Robot 2", "kind": "milkingRobot"},
   "animal": {"number": "73", "name": "JANNA 4", "...": "the same fields"}},
  {"seq": 3, "time": 1795438351002, "kind": "visitEnded", "place": {"...": "..."}, "animal": {"number": "73", "...": "..."}}
 ],
 "last": 3}
```

- `kind`: `identified` (the place read the animal's responder), `visitStarted` (the place started
  serving her; at a milking robot the milking started: the animal is the one identified closest to
  that moment, so not a cow walking past to the next robot), `visitEnded` (the place is done and
  lets the animal out; she may still be there for some seconds), `refused` (the place does not
  serve her; at a milking robot she came before her milking was due). A place that does not say
  only gives `identified`.
- `visitStarted` comes about 10 seconds after the start, with the start as its `time`.
- `place.kind`: `milkingRobot`, `feedingStation`, `gate` or `unknown`. A client that wants only
  one kind filters on it; one that does not care never has to look.
- `animal.number`, `name` and `responder` come from the place; the rest from the herd (`null`
  when the herd does not know the animal or no source serves the herd). A place that only reads
  responders (`vc3`) gets `number` and `name` from the herd too.
- The service keeps the last 1000 events. `seq` rises with gaps, also when the service starts
  again.

### `GET /api/identity/places`

Every place with the animal identified there last:

```json
{"places": [
  {"id": "10.4.1.102", "name": "Robot 2", "kind": "milkingRobot", "driver": "astronaut",
   "connected": true, "updated": 1795437955121,
   "animal": {"number": "73", "name": "JANNA 4", "responder": "1000073", "since": 1795437955042,
              "lifeNumber": "NL 100000073", "workNumber": "", "production": "milking",
              "reproduction": "pregnant", "lactation": 5, "daysInMilk": 232, "pregnantDays": 77,
              "expectedCalving": "2027-06-14", "daysSinceInsemination": 77, "daysSinceHeat": 98},
   "visitSince": 1795437994870}
]}
```

- `connected`: the source answers or tells (a robot that tells by itself said something in the last
  10 seconds); `updated`: when it last did.
- `animal` stays until the next one is identified: a place does not always say when an animal leaves
  (a cow a robot refuses walks on without a word). `since` tells how old it is.
- With a passage from one robot to the next, the first robot also identifies the cows that walk
  through, so such a cow appears at robot 1 and a minute later at robot 2. When robot 1 starts
  milking, its `animal` is the cow in its box again.
- `visitSince`: the place serves the animal right now (a robot: milks her), from `visitStarted` to
  `visitEnded`; `null` otherwise, and always at a place that does not say so.

### `GET /api/cow/animals` and `GET /api/cow/animals/<number | responder | life number>`

The herd, plus `at`: `{"place", "since"}` when the animal is the one a place identified last, else
`null`.

```json
{"animals": [
  {"id": "4", "number": "15", "name": "DINA 1", "lifeNumber": "NL 100000015", "workNumber": "",
   "responder": "1000015", "birthDate": "2019-01-12", "group": "Melkvee 1",
   "production": "milking", "reproduction": "pregnant", "reproductionRaw": "Pregnant",
   "lactation": 6, "daysInMilk": 162, "calvingDate": "2026-06-14", "pregnantDays": 67,
   "expectedCalving": "2027-06-24", "dryOffDate": "2026-04-20", "daysSinceInsemination": 67,
   "daysSinceHeat": 88, "inseminationsThisLactation": 2, "doNotBreedDate": "",
   "inseminations": [{"date": "2026-09-17", "sireName": "GERRIT", "sireCode": "39943",
                      "sireLifeNumber": "NL 728457683", "type": "ai"}],
   "pregnancyChecks": [{"date": "2026-11-23", "result": "pregnant"}],
   "heats": [{"date": "2026-08-27", "method": "visual"}],
   "at": null}
]}
```

`/api/cow/animals/<key>` gives one animal, or 404. When a read of the herd fails, the animals of
the last good read stay (see `/api/status`).

### `GET /api/milk/robots`

The milking robots, with the `driver` they were read with and when (`updated`):

```json
{"robots": [
  {"id": "101", "name": "Robot 1", "group": "Melkveestal", "state": "milking", "raw": "3",
   "since": "", "lastVisit": "2026-11-23T13:24:59", "alarms": [],
   "milkKg": 790.0, "milkings": 103, "failedMilkings": 1, "driver": "t4c", "updated": 1795437721591}
]}
```

### `GET /api/status`

Every source and, per contract it serves, when it was last read and what is wrong (`""`: nothing):

```json
{"service": "agrigate farm", "version": 2, "time": 1795437727482,
 "sources": [
   {"name": "Robot 1", "driver": "astronaut", "address": "10.4.1.101",
    "contracts": {"identity": {"updated": 1795437727301, "error": ""}}},
   {"name": "", "driver": "t4c", "address": "10.4.1.1:6969",
    "contracts": {"milk": {"updated": 1795437721591, "error": ""},
                  "cow": {"updated": 1795437721591, "error": ""}}}
 ],
 "lastEvent": 0}
```
