# Lely Discovery driver: protocol and behaviour

The driver is `src/` (C++17). `DiscoveryRobot` is the robot: a conversation in steps that waits for
what the display shows, on a thread of its own (`DiscoveryConnection`). Around it is the source of the
farm (`Discovery.cpp`), which connects when there is something to say, hands it the commands of the API
(`api/openapi.yaml`) one by one and lets the robot go. Tested against the simulated robot (`tests/fake_robot.py`) with `tests/test_core.py` (the
robot alone), `tests/test_discovery.py` (as a source of the farm) and `../../tests/test_buttons.py` (from the
M5Stack's buttons).
Everything below was checked on a real Discovery (November 2026), unless stated otherwise.

## 1. The robot (`DiscoveryRobot.h`)

| In the API | `DiscoveryRobot` | What |
|---|---|---|
| | `Robot(transport, encryptPin(pin), imageVersion)` | the robot |
| | `connect()` | PIN, image version, Esc on the splash image (skips its second), wait for the screen; a notice shown at login (an unknown screen that asks nothing and is not a route running) gets Esc, at most 3 times |
| the machine's `cleaning` | `status()` | schedule, clock, next run, route, action, run no., battery (mV), `busy`, `driving`, `stopQuestion` |
| `routes/A/start`, `routes/A/check` | `startRoute(route, check)` | start a combined route A–D |
| `stop` | `stopRoute()` | emergency stop of a running route (only on the driving screen) |
| `answer/yes`, `answer/no` | `answerStop(finish)` | the user's answer to "finish the route?" after a stop |
| `schedule/on`, `schedule/off` | `setSchedule(on)` | the schedule on or off |
| `panel/enter`, `panel/enter/down` … | `press(Key::Enter)`, `holdBegin` · `driveHold` · `holdEnd` | one panel key, tapped or held |
| `manual/on`, `manual/off` | `enterManual()`, `exitManual()` | manual driving, with the panel's keys: see below; `enterManual()` on "finish the route?" answers Nee first (the user chose to drive the robot back by hand) |
| `manual/charger` | `enterCharger()` | onto the charger, see below |
| `routes/read` | `readRoutes(out)` | what routes A–D consist of (only reads) |
| `routes/steps/read`, `routes/steps/change` | `readSteps(wanted, known)`, `changeStep(route, nr, from, to)` | the robot's own routes, step by step, and how far one step of them goes: see §4 |
| (when it is let go) | `finish()` | leave the robot as it was found: back to the home screen from a safe menu, schedule as at connect (unless `setSchedule` changed it on purpose) |
| (after every command) | `owed()` / `setOwed(schedule)` | if the link drops before `finish()` could run, the host keeps what the robot is still "owed" (schedule 1/0, -1 = nothing) and hands it to the next connection; `connect()` then first puts the robot back. While the robot drives or shows another screen the value stays owed. In the source's `memory`, kept before the key that makes it so is sent, and at most 6 hours old. After a lost link the driver connects again at once to pay it |

What a command takes, in the machine's `running.steps`: `connect`, `logIn`, `read` (the first connection
takes the robot's images meanwhile, about 75 s, with `progress`), `scheduleOff`, `menu`, `select`, `start`,
`answer`, `stop`, `manual`, `charger`, `change`, `steps`, `home`, `scheduleOn`. Which of them, goes by the robot as it was last
seen, until it is read.

Safety rules (the same in every implementation):

0. Screens are recognised by their **shape and positions**, not by words, so it works in every
   language of the robot (Dutch and English recorded, `tests/captures/`). See §4.
1. Keys are only pressed on the **home screen** or in the **route menu** (and, to get back, in the
   main menu: up to the top row, Enter). Any other screen (for example the driving screen) →
   `Busy`, nothing pressed. The same on the home screen with the schedule on and a number in its
   **Actienr** row (y 38): that is a run of the schedule, during which the robot keeps its home screen.
   What Start/Stop does to such a run is not known, so a stop is refused too, and has to be made at the
   robot. Nor is it known whether a run that was broken off leaves its number there: with the schedule
   off it does not count as driving.
   One exception, the **emergency stop** (`stopRoute`): on the driving screen one tap on
   **Start/Stop**, as on the panel. A route button during a run (M5, app, widget) does this
   instead of starting. The robot stops at once and asks **"Route stopped: finish the route?
   Yes / Pause / No"** (§4). That question is **never answered automatically**, because Yes
   means the robot drives on. The M5 and the apps show it and pass the user's answer on with
   `answerStop`: Yes (Soft1) = the route goes on, No (Soft3) = the route ends and the robot
   leaves the schedule off. The middle choice (a submenu with manual and a pause in minutes)
   is not offered.
2. After every key, wait for the **expected screen** (not for a fixed time).
   The robot sends a new screen in pieces and ignores keys until it is done. It draws each
   screen in a fixed order, so the next key goes out as soon as the last piece is there: the
   battery voltage on the home screen, the selection bar in the route menu and the main menu,
   the right-hand answer of a question. For other screens, and after a change in place (a
   moved selection bar), wait until the screen stops redrawing (400 ms without a change). The
   home screen rewrites its clock every second and its battery voltage about every 250 ms:
   such a rewrite (same place, same length) is not a redraw. If the robot ever ignores a key,
   send it once more and wait the 400 ms after every key for the rest of that connection.
3. If a step before Start does not show the expected screen: back to the home screen, schedule
   back as it was, report the error.
4. After Start: only the schedule question is answered; if it does not appear, nothing more is
   pressed and `StartedNoAnswer` is reported (the schedule is then OFF).

### `startRoute(letter)` step by step
1. Home screen? (otherwise `Busy`). Read the schedule from the top line (`20:21:19  ON`).
2. Schedule ON → **Start/Stop** → wait until the top line shows `OFF`.
3. **Enter** → wait for the route menu, rows `A ->  1  -  -` … `D -> …`.
4. Read the selected row (inverted); **Down/Up** until `letter ->` is selected.
5. **Start/Stop** → wait for the question "schedule on after this route?".
6. Schedule was ON → **Soft1** (left, "Yes"); it was OFF → **Soft3** (right, "No").
7. The screen becomes the driving screen. Done.

The robot only leaves the home screen with the schedule **OFF** (Enter and Esc do nothing
otherwise).

### Manual driving
1. Home screen, schedule OFF (remember whether it was ON) → **Enter** (route menu) → **Enter**.
2. Safety question ("manual operation is only allowed with sight of the vehicle. Confirm?") →
   **Soft1** = Yes (only at the request of someone who sees the robot), Soft3 = No.
3. Manual screen: **Soft1** left motor on/off, **Soft2** forward/backward, **Soft3** right motor
   on/off (settings, nothing moves). On entry: L off, R off, forward.
4. **Hold Start/Stop = drive**: key event 0 (down), then event 1 (repeat) every 100 ms while held,
   event 7 (up) = stop. **When the connection drops while driving, the robot stops at once and turns its motors off**; it stays on the manual
   screen.
5. Back: Esc → route menu → Esc → home screen, schedule back as it was.

### Onto the charger (charger approach)
From the robot maker's manual: the menu after manual driving, for a robot 1.5–3 m in front of
its charger, pointing at it. `manual/charger`: manual driving (above), then **Enter**.
1. The screen: title, battery voltage and current (`12.9 V`, `0.0 A`), **Soft1** = charger on
   the left, **Soft3** = on the right (inverted box = the chosen side; the robot keeps it).
2. **Start/Stop** starts the approach, held like the manual drive key. The
   manual says the robot then drives onto the charger and stops by itself.
3. Back: Esc until the home screen (`exitManual()`), schedule back as it was. `finish()` only
   leaves this screen when the session went there itself: a robot found there at connect may be
   on its way.

Used at a real robot (December 2026). Not written down there: what Esc does on this screen, whether a
tap of Start is enough, and what the screen shows while it drives.

### Its runs
With a clock (`FakeRobot(clock=)`) the simulated robot drives the runs of its time path, step by step, and keeps what it
drove. How the driver follows them: `test_a_run_is_followed`. To check at the robot: whether the run no. goes up by one with
every run, also one that was started at the robot itself, and what the route and the step show during the later parts of a
combined route.

The log of its runs (`core/src/RunLog.h`) leans on that: on the home screen the run no. (y 46) is that of the last run or the
one that is driven, and the route (y 22) that of the next one, or during a run the one that is driven. So it knows of a run
that was out of reach all the time by its number, and takes the route and the time from what the home screen said was next.

## 2. Transport

* BLE, Nordic UART Service `6e400001-b5a3-f393-e0a9-e50e24dcca9e`; write to RX `…0002…` (write
  without response), notifications from TX `…0003…`.
* The robot advertises with its name (set by the farmer), **without** the service UUID in the
  advertisement. The MAC address starts with `00:12:FF` (Lely's IEEE prefix). On macOS you only
  see a UUID; search by name there.
* One connection at a time: close other apps connected to the robot.
* Timing (Mac): BLE connection ~1–2.8 s, access +0.3 s, robot ready +0.5 s, first screen text
  ~1 s later.

## 3. Messages (LFW)

Little-endian header of 8 bytes: `msgID u16, address u16, sender u16, length u16`, then `length`
bytes. No checksum.

| Direction | msgID | addr | sender | payload | meaning |
|---|---|---|---|---|---|
| → | 2010 | 57 | 57 | `01 01` | computer type |
| → | 2000 | 57 | 244 | – | ask node settings |
| ← | 2001 | | | `u16 id, u16 sys, name\0, …` | name = the robot's name |
| ← | 2011 | | | `ec 00` | the robot's MTU (236) |
| → | 2018 | 57 | 244 | AES(PIN) | ask for access (empty = no PIN) |
| ← | 2020 | | | `01` / `00` | access yes / no |
| ↔ | 1536 | 245 | 244 | n × 16-byte CAN records | panel (keys, screen) |

PIN: AES-128-CBC, IV = 16 zero bytes, PKCS7, with a fixed key: the build secret `LELY_APP_KEY`
(`src/DiscoveryPin.cpp`).

### CAN record (16 bytes)
`id u32` (app: 1022 = 0x3FE; robot: 0x3E1), `data[8]`, `length u8`, 3 × 0. Robot records have
`id & 0xF00 == 0x300`. `data[0]` = kind, `data[1]` = sub.

| Direction | data | meaning |
|---|---|---|
| → | `02 06 lvl 00` len 3 + `02 05` len 2 | connect with level (lvl = 1) |
| → | `02 02` len 2 + `02 05` len 2 | connect panel |
| ← | `02 00` | robot asks to reconnect → answer `02 01 00 00` len 3 + `02 05` |
| → | `06 01` len 2 and `06 02 lvl 00` len 3 | keep-alive, every second |
| ← | `05 00` | robot asks for the **image version** |
| → | `05 01 00 v0..v4` len 8 + `05 01 01 v5..v8 00` len 7 | our image version (9 bytes) |
| ← | `05 02 01 N` | "I will send N images" (version unknown or different) → we send `05 03` len 2 too |
| ← | `05 06 idx id …` / `05 07 6×data` | image header / image data (~75 s for 52 images); idx / N = how far the sync is (`progress` of the step `read`) |
| ← | `05 04 00 v0..v4` / `05 04 01 v5..v8` | the robot tells its image version → keep it |
| ← | `05 02 00` | no (more) images → we send `05 03` len 2 ("ready"), the screen follows |
| ← | `03 14 00 00` | asks contrast → `03 14 01 ff` len 4 |
| → | `ev lo, ev hi, key lo, key hi` len 4 | key: ev 0 = down, 7 = up (80 ms apart) |
| ← | `03 op …` | drawing command, see §4 |

The image version is 9 ASCII bytes, for example `DIS0018T4`. Sending the version the robot has
makes it skip the images (connecting takes 3.5 s instead of 80 s). The clients remember it per
robot; after a firmware update of the robot the images come once more, with a new version.

Key codes: Back/Esc 1, Soft2 2, Soft1 4 (left), Up 8, Prog 16, Down 32, Soft3 64 (right),
Enter 128, Start/Stop 256.

## 4. Screen (128×64, monochrome)

| op | data | meaning |
|---|---|---|
| 1 | – | clear the screen |
| 30 | `y x inv` | start of text (`inv` below) |
| 31 | 6 characters | more text, until a 0 byte. `\r` = next line, 8 px lower |
| 32 | `y x inv c` | one character; 0x10 and 0x11 are arrows to the right and left, 0x1E and 0x1F up and down |
| 13 | `y x h w` | clear an area |
| 33 | `y x h w c` | rectangle (outline) |
| 37 | `y x h w c` | **invert (XOR)**: the **selected row** (skip the title bar `1 1 11 126`). The same area again = gone; the main menu sends the old and the new row on Up/Down. What is drawn over it is drawn as its own `inv` says, only as wide as it is |
| 36 | `y x nr` | picture from the image set (manual screen: robot nr 13 at 16,49; arrow at 53,58: 16 forward, 15 backward; the tab at 15,123: 70 home screen, 71 route menu, 72 manual; water in the time path at `y`,87: 82 with a cross, 83 empty) |
| 15, 34–35, 40–54 | | lines, input dialogs (not needed) |

Text is opaque: every letter fills its 6×8 cell, bright on dark, or dark on bright when `inv` is 1. In a list the
robot sends the field that is being changed again with the other `inv`, so the row stays selected around it (`B ->
[2] 3 -`): the selection of a row is therefore what is inverted in its pixels, not whether an op 37 was sent for it.
`Screen::display()` keeps the screen that way; the API gives it as `display` of the panel. Texts are Latin-1, the
API's UTF-8. A picture whose number the apps do not know is shown as a box with that number. Those of the corners
(page `1-4 Hoek -->`), of the robot and the battery at the charger (`HANDM. LADER`) and of the wheel that turns while it
calibrates its gyroscope are still to be read at a robot: until then the apps draw them by the page they are on.

A text lies in an area when `x ≤ tx < x+w` and `y−2 ≤ ty < y+h`.

Recognition by shape (`Screen::isHome()` etc., works in every language):

| Screen | Shape |
|---|---|
| home screen | top line `hh:mm:ss` + `ON`/`OFF` (y 3) and labels at x 4, y 14…54. Values per **row**: next run, route, action, action no., run no., battery (mV) |
| route menu | four rows `A ->` … `D ->` (x 19, y 16…40) |
| main menu | six rows from y 4 at x 0, no title, no clock; the top one is Werken / Work |
| question (yes/no) | bottom row (y 54) with exactly one word left and one right |
| stop question | bottom row (y 54) with three words: left (x 15, Soft1 = Yes), middle (x 49, Soft2 = Pause) and right (x 97, Soft3 = No); a box "HAND" above the middle one |
| manual | arrow picture 15/16 in the middle box at the bottom |
| driving | title with `->` at the top (y ≤ 5), no clock, labels at x 4 (y 14…46): only `stopRoute()` presses here. Values in this order: route, run no., action, action no. |
| charger approach | one word left and right on the bottom row (L / R) and a voltage `12.9 V`; the inverted box is the charger's side |
| other | none of the above: nothing is pressed |

The **robot's language** (`Screen::language()`, the API's `language`: `nl`, `en` or not known)
does come from words. It is only used for the language of a user interface (the M5 follows it); the
recognition above does not depend on it. What the driver itself says is in the farm's `language`.

Screens we know (Dutch robot):
```
Home screen                 Route menu                  Question after Start
20:21:19  ON                HANDM. ROUTE                HANDM. ROUTE
Vlg rit: 21:00:00           A ->  1  -  -   (selected)  Tijdpad na rijden
Route  : 01                 B ->  2  -  -               route aanzetten?
Actie  : ------------       C ->  3  -  -               Ja          Nee
Actienr:     -              D ->  4  -  -
Ritnr  :    10              Reset Save >
Accu   : 13500

While driving               After Start/Stop while driving
ROUTE->TIJDPAD              ROUTE GESTOPT
Route  :     1              Route stop gezet:
Ritnr  :    11              route afmaken?
Actie  : WANDVOLG_DST                [HAND]
Actienr:     1              Ja    Pauze    Nee
```

### Its own routes, step by step
`routes/steps/read` (`src/DiscoveryRoutes.cpp`) reads the routes in the robot's route editor, by the layout of its
pages, so in every language of the robot:

```
Routes            Route wijzigen     Route wijzigen    ROUTE:      1        WANDVOLG_DST    1     HOEK            3
 Nieuwe route      Route wijzigen       Route   1       1 WANDVOLG_DST      Zijde :  Links         Hoek  :    90.0 <
 ...               Reset wijzigen       Route   2       2 RECHTUIT_END      Rit   :  12.50 <       Back  :   0.25
 Route wijzigen                         Route   3       3 HOEK                                     Straal:     200
```

1. Home screen, no run within 6 minutes and not driving, otherwise `busy`. Schedule OFF, then Esc → main menu → its
   second row (Routes) → the tenth row (Route wijzigen) → the first row → the list of routes → **Enter** → a notice →
   **Enter** → its steps. The maker's manual has the same order in English.
2. For every step **Enter** (its page), read, **Esc**, Down. **Never Enter on the page of a step, and never a soft key**:
   those change the route ([how far a step goes](#how-far-a-step-goes) is the one exception). The last step is the charger, which has nothing to read: before a step with a name that was not
   seen yet is opened, Down tells whether there is another one below it (nothing is selected below the last), then Up.
   Then Esc to the list of routes, and the next one, as long as no run begins within 6 minutes.
3. Esc until the home screen, and the schedule back as it was; also after a cancel or an error.

Before each key the page has to be the one that is expected, otherwise it stops there:

| Page | Shape |
|---|---|
| Route wijzigen | two rows, of which the first, selected, reads the same as the row that led there |
| the list of routes | rows that are all the same word with a number behind it |
| the notice | a title and words, with nothing selected and no answers |
| the steps | a title that ends in the number of the route, rows that begin with that of the step |
| a step | another title, that ends in the number of the step |

The list of routes goes round: Up on the first is the last. After Esc a step is the first row of the list of steps. On the
page of a step the value beside `<` blinks, every 400 ms.

What a step is, follows from the codes in its name and from whether its first value is a word. The place of the others tells
what they are, as the names of the rows differ by language:

| Step | Values, from the top |
|---|---|
| `_DST`, `_END`, `_EIND`, a word first | along a wall: its side (`Links`, `Rechts`), how far it drives (m) |
| those with `_L_` in the name | along a wall at a distance: how far from it (`Ultra`, mm, by the routes of a real robot from its middle), how far it drives |
| those, otherwise | straight on: how far (`e`: not known), and sometimes the correction (`Gyro.S`, degrees) |
| no such code, a word first | takes in water: the side, how far it drives, how far back (`Back`, m) |
| no such code, three numbers | a corner: its angle (degrees), how far back, its radius (`Straal`, mm) |

`_DST` drives so far, `_END` or `_EIND` until it bumps into something. The side is known by the first letter of its word, that
differs between left and right in every language that the robot was seen to have.

**Taken to be so, not seen:** the editor was only seen in Dutch, so the codes are taken to be the same in every language: where
they are not, a step is `other` or a corner. The page of a step that takes in water was not seen on a real robot.

`Actienr` is the number of the step in this list, on the driving screen and on the home screen.

The robot does not tell where it is within a step. `core/src/OwnRoutes` remembers how long each one took, of those that it
was seen to begin and to end while somebody was connected (`stepTakes`): the mean, in which a time counts for a third at
least, and one for twice the usual at most, as a cow may have been in its way. Before a step was seen it goes by how far
the step goes, at the speed that the robot had on this route. A route that is read again and has other steps begins anew.

To check at the robot: the editor in another language, a step that takes in water, the numbers of the pictures of
the corners, the charger and the wheel, and that the number of its runs begins at 1 when it is switched on (the note "began anew").

#### How far a step goes
`routes/steps/change` changes the distance of one step, so that the route does not have to be taught again. **Not tried on a
real robot yet**: it goes by the maker's manual ("Modify route", and the drawing of the page of a step above).

1. As above to the page of that step. The distance there has to be the one that the user saw (`from`), otherwise it stops:
   the route is another one by now. A change is at most 1 meter at once, a limit of ours against a slip of the finger.
2. **Soft3** (its label is `<`, otherwise it stops) until the `<` stands in the row of the distance. **Up** or **Down**, one tap at
   a time, until it shows the new one, or the nearest that it has. How much one tap is, the manual does not tell: it is
   measured at the first. A tap to the wrong side, or three that do nothing, and it stops.
3. **Esc**, and **Soft1** (Yes) to the question whether to keep it, wherever that comes on the way back to the list of routes.
   Never where a row is selected: that is a list, and in the list of steps Soft1 deletes.
4. The route is read again, all of it: the step has to have the new distance then, otherwise the command failed.

Whatever stops it before 3 is answered with **Soft3** (No), also at the next connection when the link dropped there, and
the robot keeps what it had. By the manual the robot itself can go back too: "Reset wijzigen", below "Route
wijzigen", puts the route back as it was before it was changed.

To see at the robot, the first time: how much one tap is (and whether a tap that comes soon after another one is
missed), whether `<` goes round the rows, on which page the question comes, and what its answers are.
