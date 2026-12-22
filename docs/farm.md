# Agrigate Farm

A program for a computer that is always on. It keeps reading the farm and answers other programs on
the network with [the API](api.md): a camera system that wants to know which cow it sees, a dashboard,
the [app](app.md) on a phone.

## On Windows

Install `agrigate-farm-<version>-windows.exe` from its
[newest release](https://github.com/ESchouten/agrigate/releases/tag/farm) (not signed: More info >
Run anyway). It puts an icon next to the clock, starts when you sign in to Windows and installs each
new version by itself.

- Click the icon for its **settings**: a window with the farm's sources (what kind, its address, what
  to log in with) and the access code other computers have to send. Save and it starts again on them.
- The menu tells of every source whether it answers; the icon is grey while one does not.
- A source on the computer itself (`vc3`, `dairyplan`) takes an administrator: Windows asks for that
  once, when the settings first name such a source. The Windows user has to be one.
- Once there is an access code, Windows asks whether its firewall may let other computers in.
- The settings are kept in `farm_server.json` in `%APPDATA%\Agrigate Farm`, the file below, with
  `farm.log` next to it, which tells what happened.

## Anywhere else

With Python 3.9 or newer and a C++ compiler, from this repository:

```bash
pip install -e python
FARM_SERVER_TOKEN=<access code> FARM_SERVER_PASSWORD=<licence key> agrigate serve farm.json
```

## Its settings

```json
{
  "name": "De Hoeve",
  "token": "<access code>",
  "sources": [
    {"driver": "astronaut", "address": "10.4.1.101", "name": "Robot 1"},
    {"driver": "astronaut", "address": "10.4.1.102", "name": "Robot 2"},
    {"driver": "t4c", "address": "10.4.1.1", "password": "<licence key>", "read": ["machines", "animals"]}
  ]
}
```

`token` is a word of your own choosing that every request has to carry; without one only the computer it
runs on gets an answer. Whoever has it can also tell a manure robot in these settings to drive.
`FARM_SERVER_TOKEN` in the environment does the same. `listen` (`"0.0.0.0:8099"`) is where it answers.

There is one source per robot, gate or server:

| | |
|---|---|
| `driver` | Which kind, as in the table below; `agrigate drivers` lists them |
| `address` | Its own on the farm network, with `:port` when that is not the usual one |
| `name` | What the farm calls the machine there, where it does not say so itself. Give a robot the name its server has for it and the two are one machine |
| `user`, `password` | What its server lets Agrigate in with. The PIN of a manure robot and the access code of another Agrigate are a `password` too. `FARM_SERVER_PASSWORD` in the environment is that of every source without one |
| `read` | Only these of what it can tell: `machines`, `animals`, `presence` (which animal is where). In the example the robots tell the last themselves, so the server is not asked for it as well |
| `refreshSeconds` | How often a source that has to be asked is asked again (300). Which animal is where it is asked every 10 seconds, a file is read once an hour, a robot over Bluetooth at most every 15 minutes; 0 is only when it is told to |
| `routes` | Names for a manure robot's routes: `{"A": "Feed alley"}` |

## The kinds of source

| Driver | What | What it takes |
|---|---|---|
| [`discovery`](../drivers/discovery/PROTOCOL.md) | A Lely Discovery manure robot, over Bluetooth LE | Its PIN, and a computer near it. Without an `address` it is the nearest one |
| [`t4c`](../drivers/t4c/API.md) | A Lely T4C server | The farm's licence key as the `password` without a `user`, or a user of the server |
| [`astronaut`](../drivers/astronaut/API.md) | A Lely Astronaut A4 itself: which cow is in it, as it happens (experimental) | Its address on the robot network |
| [`fullsense`](../drivers/fullsense/API.md) | A Fullwood FULLSENSE server | A user of its own there, made once with `agrigate setup` |
| [`vc3`](../drivers/vc3/API.md) | A GEA selection gate: which cow passes, as it happens (experimental) | DairyPlan C21's own computer; no address |
| [`dairyplan`](../drivers/dairyplan/API.md) | The herd in GEA DairyPlan C21 (experimental) | DairyPlan's own computer; no address |
| `agrigate` | Everything another Agrigate knows, and its commands: [the app](app.md#from-everywhere-on-the-farm) on a computer, [the buttons](buttons.md), another farm service | Its address with the port, and its access code |

What each of them tells is in [the API](api.md#what-each-driver-gives). A new kind is
[one file](drivers.md).

## On the command line

To try a source, or to use the farm from a script:

```bash
agrigate show t4c://10.4.1.1                       # everything the server knows (asks the farm's licence key)
agrigate show t4c://reader@192.168.1.10              # or with a user of the server (asks the password)
agrigate follow astronaut://10.4.1.101             # which cow is at the robot, as it happens
agrigate follow vc3 dairyplan                      # which cow passes the gate, named from the herd
agrigate setup fullsense://beheer@192.168.1.20 Agrigate   # make the server's user for Agrigate (once)
agrigate scan                                      # the manure robots in Bluetooth reach
agrigate show discovery                            # the nearest one (asks its PIN)
agrigate start A discovery                         # its route A: it really drives
agrigate show t4c://10.4.1.1 --record answers.json # also save what the server said (logins left out)
```

`agrigate --help` has them all.
