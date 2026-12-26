# FULLSENSE driver

Reads what a FULLSENSE farm management server knows: its milking robots and their figures, which cow
is in which robot, and the herd. Link: `http`, port 12080. The driver is `src/Fullsense.cpp`; it
only asks, with `GET`, after one login, and listens (and once writes, to make its own user). It
never uses the server's `/device/` calls (how the robots themselves report to the server) and never
writes to the ICAR lists.

The server has two APIs and live messages (see [Which cow is in a robot](#which-cow-is-in-a-robot)), all behind the same login. The APIs: its
own (`/api`, the robots as they are now) and the ICAR Animal Data Exchange lists (`/ICAR`, the herd
and the milkings, with filters). The ICAR lists are read with the same code as T4C's
(`core/src/Icar.h`), and page by page as any server of the standard (`core/src/IcarSource.h`, the
[`icar`](../icar/API.md) driver). The times of `/api` are UTC without saying so
("2026-11-22T14:30:00.067605"); the driver adds the "Z". ICAR's have it.

## The login and the setup

| Call | For |
|---|---|
| `POST /api/Authentication/Authenticate` | `{"userName", "password"}`; the answer's `token` is sent on as `Authorization: Bearer` |

Agrigate reads with a user of its own: of the type "Programma" in the FULLSENSE program's user
management (Gebruikersbeheer), named `Agrigate`, with a password of its own. Never a farmer's login
or another program's user. The driver makes it (`agrigate setup`), logged in once as the farm's
administrator, whose password is not kept:

```bash
agrigate setup fullsense://<administrator>@<address> Agrigate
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
| `GET /ICAR/locations/{scheme}/{id}/milking-visits?pageSize=100&currentPage=N&meta-modified-from=` | The milkings of the last 24 hours, page by page: per robot (`milkingBoxNumber` = its `description`, see below) `milkings` (`milkingComplete`), `failedMilkings` (not complete, or not said to be), `milkKg` (`milkingMilkWeight`, `KGM` or `GRM`) and `lastVisit` (the last `milkingStartingDateTime`) |

`milkingBoxNumber` is not a number but the robot's name as it is now: after a robot was renamed, its
older milkings came with the new name too. Two robots with the same name cannot be told apart:
their figures stay `null`.

`meta-modified-from` is when a milking was last changed (on a real server: when it ended), so the
driver also leaves out a milking that started before those 24 hours. Without the host's clock the
figures stay `null` and the states are still read.

A user of the type "Gebruiker" may not read ICAR (HTTP 403 on `/ICAR/locations`). That is no error:
the robots, their states and alarms and the cow in each are still read, there is no herd, and the
figures stay `null`. The `message` of what was read (`reads` of the source, and its log) says so. For
the herd too, use a user of the type "Programma". Any other error there still fails the read, and the
herd read before stays.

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

## Which cow is in a robot

The server tells by itself which cow is in a robot and when she is let go, so the driver listens:
no questions every few seconds, and a program that follows (a camera) knows at the moment itself.

### Told: `/StatusHub`

A SignalR hub on the same port, not in the server's Swagger: `ws://<server>:12080/StatusHub`, with
the login's `Authorization: Bearer`, straight as a WebSocket (no `negotiate`), SignalR's JSON
protocol (texts that end in `0x1E`). The driver sends two things and nothing else:
`{"protocol":"json","version":1}` once, and `{"type":6}` ("still here") every 15 s. The server hangs
up 30 s after the last of those. It never calls one of the hub's methods; the messages come without
asking for them.

A message's `target` is its name with the robot's `locationId` behind it, its one argument a text
with JSON in it, names with a capital:

| Message | Says | The driver |
|---|---|---|
| `StatusUpdateMessageEntity<id>` | `Status`, `DisplayStatus`, `Start`; not which cow | 10 (Releasing) ends the visit; 5 (WaitForCow) and 6 (Identify) end one whose release was missed |
| `MilkingUpdateMessageEntity<id>` | the cow (`Animal.AnimalNumber`, `Name`) and the milk so far, from 0.4 s after status 7 (Milking), each time the milk changes | the first one of a milking: `identified` and `visitStarted` |
| `KpiEntity...`, `DataDecisionMessageEntity` | figures and messages of the program | not used |

- The milk of a cow that was let go is still told, up to half a minute after it, until the robot
  waits for the next one (status 5): that is no new milking.
- **A cow that is let go without being milked** (6, then 10) has no number in any message: she gives
  a `visitEnded` without an animal. `places` keeps the last cow that was identified, as always:
  follow the events. Such visits are common.
- Times are the clock of the computer that listens (the server's was 2.6 s ahead).

### Asked

| Call | For |
|---|---|
| `GET /api/Location/GetLocations?locationType=1` | The robots (one place each) and their current milking (`currentMilkRecordingId`) |
| `GET /api/Milking/GetMilkRecording?id=` | That milking: the cow (`animal.animalNumber`, `name`), `milkingStartTime`, `merlinDecision`, `isFinished`. Its `tags` are empty on a real server, so there is no responder here: Agrigate finds the cow by her number |

Once at the start and once on a new connection, for what was so before it. And every read when the
server does not tell (no connection, a host that does not listen): then a read gives what happened
since the last one: a new milking is `identified` at its start; `merlinDecision` `Milking` starts
the visit, `NotAllowed` is `refused`; `isFinished`, or a robot without a current milking, ends it.
The current milking is there from the moment the milking starts until the robot waits for the next
cow (`null` then), so read it every few seconds; one that came and went between two reads is missed.

Feeding stations and separation gates are not places yet: the ICAR feed intakes name no
station, and no farm with gates has been seen.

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
2026), and the server in `tests/test_fullsense.py` answers in the same form. Seen there: the
`Bearer` login for `/api` and `/ICAR` alike; one farm in ICAR (`fw.farmIdentifier`, an id of only
zeros); every list whole in one answer when no page is asked; `milking-visits` page by page, the
newest first, with `meta-modified-from` (123 milkings in a day).

The live messages were listened to on that same server (December 2026), for 15 minutes with two
milkings and two cows let go without one; played back, the driver gives those two milkings with
their cows and two `visitEnded` without an animal. How long the server waits for "still here" was
measured there too.

A real server still has to show:

- the driver itself at work: it has not asked or listened to a server itself yet;
- the live messages for a user of the type "Programma" (they were heard by one of the type
  "Gebruiker"), and a connection of more than 15 minutes or one whose login runs out (a lost one is
  opened again, and meanwhile the server is asked);
- the setup: whether `SaveUser` takes `oneTimePassword` so, and which passwords the server accepts;
- `animals`, `lactations` and `heats` without a date in the request (seen with one only);
- a cow sent away as a recording (`merlinDecision` `NotAllowed`): only 0 (`Milking`) was seen;
- more than one robot on a server.

To record what a server says, best while a robot milks (logins and passwords are left out of the
file; it holds the farm's own animals, so share it only with whom the farmer agrees to):

```bash
agrigate show fullsense://Agrigate@<address> --record answers.json
agrigate follow fullsense://Agrigate@<address> --record answers.json   # and keep listening to the robots (Ctrl+C stops)
```
