# FULLSENSE driver

Reads what a FULLSENSE farm management server knows: its milking robots and their figures, which
cow is in which robot, and the herd. Link: `http`, port 12080. The driver is `src/Fullsense.cpp`;
it only asks, with `GET`, after one login (and once writes, to make its own user). It never uses the server's `/device/` calls (how the
robots themselves report to the server) and never writes to the ICAR lists.

The server has two APIs, both behind the same login: its own (`/api`, the robots as they are now)
and the ICAR Animal Data Exchange lists (`/ICAR`, the herd and the milkings, with filters). The
ICAR lists are read with the same code as T4C's (`core/session/Icar.h`). The times of `/api` are UTC
without saying so ("2026-11-22T14:30:00.067605"); the driver adds the "Z". ICAR's have it.

## The login and the setup

| Call | For |
|---|---|
| `POST /api/Authentication/Authenticate` | `{"userName", "password"}`; the answer's `token` is sent on as `Authorization: Bearer` |

Agrigate reads with a user of its own: of the type "Programma" in the FULLSENSE program's user
management (Gebruikersbeheer), named `Agrigate`, with a password of its own. Never a farmer's login
or another program's user. The driver makes it (`session_setup`), logged in once as the farm's
administrator, whose password is not kept:

```bash
cd python && python farm.py fullsense <address> --user <administrator> --setup Agrigate
```

| Call | For |
|---|---|
| `GET /api/Settings/GetRoles` | The program role: the first whose name has "program" or "applicat" in it (a real server: `User`, `Application`); none, and the setup stops |
| `GET /api/Settings/GetUsers` | A user `Agrigate` already there: the setup gives it the new password |
| `POST /api/Settings/SaveUser` | The user: `userName`, `role`, `isActive`, a password used once (`oneTimePassword`) |
| `POST /api/Authentication/ChangeUserPassword` | From that one to the user's own, as a new user does on first login |
| `POST /api/Authentication/Authenticate` | The new user logs in |

That is the only time the driver writes to the server. Making the user by hand in the program
works the same.

## Milk

| Call | For |
|---|---|
| `GET /api/Location/GetLocations?locationType=1` | The robots: `id`, `description` (name), `locationGroup.name` (group, often `null`) and the ids of their current status, alarm and milking |
| `GET /api/MerlinStatus/GetMerlinStatus` | A robot's state (`displayStatus`) and since when (`start`) |
| `GET /api/MerlinAlarm/GetMerlinAlarm` | Its last alarm: `timestamp`, `alarmClass` (severity), `alarmCode`. It stays after the milking it came from, so it may be over: look at its time |
| `GET /ICAR/locations` | The farm the ICAR lists are for: the first one's `identifier` (`scheme`, `id`) |
| `GET /ICAR/locations/{scheme}/{id}/milking-visits?pageSize=100&currentPage=N&meta-modified-from=` | The milkings of the last 24 hours, page by page: per robot (`milkingBoxNumber` = its `description`, see below) `milkings` (`milkingComplete`), `failedMilkings` (not complete), `milkKg` (`milkingMilkWeight`, `KGM` or `GRM`) and `lastVisit` (the last `milkingStartingDateTime`) |

`milkingBoxNumber` is not a number but the robot's name as it is now: after a robot was renamed, its
older milkings came with the new name too. Two robots with the same name cannot be told apart:
their figures stay `null`.

`meta-modified-from` is when a milking was last changed (on a real server: when it ended), so the
driver also leaves out a milking that started before those 24 hours. Without the host's clock, or
when the user may not read ICAR (HTTP 403 for a user of the type "Gebruiker"), the figures stay
`null` and the states are still read.

| `displayStatus` | State |
|---|---|
| Idle, WaitingForCow | `idle` |
| Milking, Releasing | `milking` |
| Cleaning | `cleaning` |
| Alarm | `alarm` |
| Emergency | `emergency` |
| WaitingForAssistance | `assistance` |
| Paused | `paused` |
| Offline | `offline` |

## Identity

| Call | For |
|---|---|
| `GET /api/Location/GetLocations?locationType=1` | The robots (one place each) and their current milking (`currentMilkRecordingId`) |
| `GET /api/Milking/GetMilkRecording?id=` | That milking: the cow (`animal.animalNumber`, `name`), `milkingStartTime`, `merlinDecision`, `isFinished`. Its `tags` are empty on a real server, so there is no responder here: the farm service finds the cow by her number |

The server has to be asked, so a read gives what happened since the last one: a new milking is
`identified` at its start; `merlinDecision` `Milking` starts the visit, `NotAllowed` is `refused`;
`isFinished`, or a robot without a current milking, ends it. A milking that came and went between
two reads still gives all three events. The server keeps a robot's last milking as its current one
until the next, with `isFinished`: one finished at the first read is only noted (its cow may have
left hours ago). Read it every few seconds (`farm.py --follow` asks every 10 s). Feeding stations
and separation gates are not places yet: the ICAR feed intakes name no station, and no farm with
gates has been seen.

## Cow

All from the ICAR lists of the farm (`/ICAR/locations/{scheme}/{id}/...`):

| List | For |
|---|---|
| `animals` | The animals (not `Dead` or `OffFarm`): `identifier.id` (the id), `managementTag` (number), `name`, `alternativeIdentifiers` (`fw.registrationNumber`: life number, as it was typed in, so the driver writes it as "NL 123456789"; `fw.tagType1`: the responder), `birthDate`, `lactationStatus` (`Lactating`, `Fresh`: milking; `Dry`), `reproductionStatus` |
| `parturitions`, `inseminations`, `pregnancy-checks`, `heats`, `drying-offs`, `do-not-breeds` | The events, by `animal.id` |
| `lactations` | `parity` (the lactation number; none: young stock) and `beginDate` (calving) |

| `reproductionStatus` | Reproduction |
|---|---|
| Open, NotPregnant, Birthed | `open` |
| Inseminated | `inseminated` |
| Pregnant, PregnantMultipleFoetus | `pregnant` |
| DoNotBreed | `doNotBreed` |

The server gives no day counts, so the driver counts them from the events on the day of the read
(UTC): `daysInMilk` and `inseminationsThisLactation` from the last calving, `daysSinceInsemination`,
`pregnantDays` (from the last insemination), `daysSinceHeat`. No group, sire, kind of insemination or
expected calving: the ICAR lists of this server do not have them. `heatDetectionMethod` is `Other`:
the method stays `unknown`.

## Checked on a real server

The driver was run on answers saved from a real server (API 1.5, build 14542, one M²erlin, November
2026), and the server in `tests/test_fullsense.py` answers in the same form. Seen there: the `Bearer` login
for `/api` and `/ICAR` alike; one farm in ICAR (`fw.farmIdentifier`, an id of only zeros); every list
whole in one answer when no page is asked; `milking-visits` page by page, the newest first, with
`meta-modified-from` (123 milkings in a day).

A real server still has to show:

- the driver itself at work: it has not asked a server itself yet;
- the setup: whether `SaveUser` takes `oneTimePassword` so, and which passwords the server accepts;
- `animals`, `lactations` and `heats` without a date in the request (seen with one only);
- a milking while it goes on, and a cow sent away: only finished milkings with `merlinDecision` 0
  (`Milking`) were seen, so whether a refused cow becomes the robot's current milking is not known;
- more than one robot on a server.

To record what a server says, best while a robot milks (logins and passwords are left out of the
file; it holds the farm's own animals, so share it only with whom the farmer agrees to):

```bash
cd python && python farm.py fullsense <address> --user Agrigate --record answers.json
cd python && python farm.py fullsense <address> --user Agrigate --follow --record answers.json   # and keep following the robots (Ctrl+C stops)
```
