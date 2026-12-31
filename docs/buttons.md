# The buttons for a manure robot

An M5Stack Basic with a manure robot's routes on its three buttons. It stands on its own: no phone,
no app, no account. One robot per M5Stack; [which robots](../README.md#what-it-can-read-and-control).

| | Tap | Hold |
|---|---|---|
| Left | Route A | Schedule on / off |
| Middle | Route B | Drive by hand |
| Right | Route C | Settings |

- The top of the screen says how the robot is: red when all is well, soft green while it drives, soft orange when
  somebody has to do something (the schedule is off, the robot asks something), soft red when something went
  wrong. It also says when the next run is, and how long that takes, by the robot's own clock. It is as the robot
  was last seen: it is read every 15 minutes, after every command, a minute after a run should have begun, and
  every 2 minutes while it drives. In between other apps can reach it.
- **While it drives, any button is a safety stop**, at once. The robot then asks whether to finish the route:
  Yes, Later or No. That is never answered by itself.
- Back from another screen the keys of the routes are grey for two seconds: a tap starts no route yet, as it may have
  been meant for that screen. Holding a button works at once.
- Any button cancels what is under way, until the robot starts the route. It is then put back as it was.
- **By hand**: tap left / middle / right for the left motor, the direction and the right motor; hold
  the middle one to drive. Hold right for the way onto the charger (choose its side with left / right,
  hold the middle one to start) and left when you are done.
- A route that was given a name in an app that is [linked to the buttons](#with-wifi) has that name on its key,
  under the letter.
- The screen dims, but every press acts at once.
- It speaks Dutch or English: the language of the robot, or the one chosen in Settings > Language.

## Install

An M5Stack Basic v2.7 (16 MB), with the [browser installer](https://eschouten.github.io/agrigate/)
(Chrome or Edge on a computer, a USB-C data cable), or with the file from the
[latest release](https://github.com/ESchouten/agrigate/releases/latest):
`esptool write-flash 0x0 agrigate-m5stack-core-<version>-full.bin`. That erases the M5Stack.

The first time it asks the robot's PIN, if that kind of robot has one, and takes the robot that is nearest.
Hold the right button for the settings: another robot, another PIN, the wifi (choose a network and type its
password with the buttons, or take WPS at the end of the list), linking the app, the language, and the version
with its update.

## The runs it drove

The buttons write down every run of the robot, also one of its schedule: when it began, how long it took and which
route it was. They keep two years of them, also without power. [The app](app.md) shows them by day and by month once
it is [linked to the buttons](#with-wifi), under **Log of runs**, and makes a file of a month.

- A run that is over before they look again, such as a short one that was started at the robot itself, is not in it.
  How many are missing shows, as the robot numbers its runs.
- They take the date from the wifi. After a power cut they write on once they have it again; without any wifi there is
  no log.

## With wifi

It works without. With it the buttons

- update themselves: once a day they look for a new release, and take only one that is signed with the
  release key. Without an answer they ask again, and a download that breaks off goes on where it was. The API
  is away for half a minute then, so they do not look while the robot drives;
- answer [the API](api.md) at `http://agrigate-1a2b.local`, so that the app and other programs
  reach the robot from the whole network. The access code is the robot's PIN. **Settings > Link the app**
  shows the name, and a QR code that adds the buttons to the app.

What an app has the robot do is on the buttons' screen too. The app can read and change the robot's own routes through them, for its
map; it keeps them itself, as the buttons have no room for that, so it has to stay open meanwhile. Next to an older robot with classic Bluetooth
there may be no room in memory for the API; Settings > Link the app says so then, and everything else works.

## What happened

In the app that is [linked to the buttons](#with-wifi): Settings, the connection, **Log of the buttons**. It shows what
they did and do, line by line with the time, and where they crashed the last time, and it shares all that as text. The
phone and the buttons have to be on one network; in a barn without wifi that can be the phone's own hotspot, if that is
the wifi set on the buttons.

Without the app, and without a USB cable:

| | |
|---|---|
| `GET /api/device` | What the app shows, as JSON ([the API](api.md)): the log a piece at a time, and the last crash. |
| `GET /api/log` | The last 4 KB of the log, as text: what was done with the robot, the wifi and updates, the free memory. A restart or crash keeps it, a power cut does not. |
| `GET /api/log/live` | The log so far, and then each new line as it comes. One listener at a time: a new one takes over. |
| `GET /api/crash` | The last crash (a core dump), as a file. Each release carries the firmware's `.elf`, which turns its addresses into code. |

```bash
curl -N -H "Authorization: Bearer 1234" http://agrigate-1a2b.local/api/log/live
curl -o crash.bin -H "Authorization: Bearer 1234" http://agrigate-1a2b.local/api/crash
pip install esp-coredump && esp-coredump info_corefile -t raw -c crash.bin agrigate-m5stack-core-<version>.elf
```
