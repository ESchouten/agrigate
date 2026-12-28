# A computer that is always on

Leave [the app](app.md) on at one computer on the farm, and it stays connected to every machine and animal: for
the app on a phone, a browser, and other programs, such as a camera system that wants to know which cow it sees.
They connect to it with [the API](api.md). It is also the way to the farm programs on a computer itself, such as
GEA's.

## With the app

<a name="on-windows"></a>

1. [Install the app](app.md#install) on that computer and connect the farm's machines and servers.
2. The last step of that asks whether to keep the app on. **Always on**: it stays connected when you close the
   window, starts when you sign in, and installs each new version by itself, without asking (on Linux with apt).
3. **Web page and API**, in the same step, lets the others connect. Their address and access code are in
   **Settings**, where both can be changed later. Windows asks once whether its firewall may let other computers
   in. With the access code left empty only programs on this computer itself can connect.

- There is an icon next to the clock, where a desktop has a place for one. It is grey while something is not
  connected. Click it, or start the app again, for the window.
- GEA's selection gate and DairyPlan are on the computer itself, so they are only there to connect on Windows, in
  one step: the gate recognises a responder number, and DairyPlan knows which cow that is. Windows only allows it
  for an administrator: the app then restarts and Windows asks for your permission, once.
- With a manure robot in reach of its Bluetooth it keeps [the log of the robot's runs](app.md), for more than a year.
- What a connection told and what went wrong with it is in its **Log**: **Settings**, then the connection. What the app
  itself did is in `agrigate.log` in the folder `.config\agrigate` of your own (`C:\Users\<you>`).

## In Home Assistant

The farm's machines can show up in [Home Assistant](https://www.home-assistant.io) by themselves, next to the solar
panels, fans and lights that are there already: to look at, to keep a history of, and to make alerts with.

1. Home Assistant needs its [MQTT integration](https://www.home-assistant.io/integrations/mqtt/) with a broker, usually
   the Mosquitto app (add-on) of Home Assistant itself. Make a user for Agrigate there.
2. On the computer that is always on: **Settings > Home Assistant**, with the broker's address (`:port` when that is not
   1883) and that user. Without a screen: `homeAssistant` in [the settings](#without-a-screen).
3. Every machine is now a device under **Settings > Devices & services > MQTT**.

| | What there is of it |
|---|---|
| A milking robot | State, attention (with its alarms), the last animal, since when the visit lasts, milk, milkings, failed milkings, and what happens with an animal |
| A gate, a feeding station | The last animal, and what happens with an animal |
| A manure robot | State, attention, schedule, next run, route, battery |
| Agrigate itself | Whether every connection answers |

What a make does not tell stays *unknown* ([what each gives](api.md#what-each-driver-gives)). It can only be read there:
nothing in Home Assistant makes a machine drive.

It is all called as in the app, in its language. The attributes have the words of [the API](api.md), which are the same in
every language: `word` of the state, and of what happens with an animal the `kind` (`identified`, `visitStarted`,
`visitEnded`, `refused`), the `time` and her herd record as `animal`. An alert when a robot refuses a cow that is in milk
for less than 100 days:

```yaml
triggers:
  - trigger: state
    entity_id: event.robot_1_animal
    not_from: unavailable
conditions:
  - "{{ trigger.to_state.attributes.kind == 'refused' }}"
  - "{{ (trigger.to_state.attributes.animal.daysInMilk or 999) < 100 }}"
actions:
  - action: notify.notify
    data:
      message: "Robot 1 refused cow {{ trigger.to_state.attributes.animal.number }}"
```

Another program can read the same from the broker: `agrigate/<farm>/machines/<id>` is a machine as the API gives it. Switched off in the app, the machines leave Home Assistant again.

## Without a screen

On Linux the app also does this without its screens, for a server or a Raspberry Pi. [Install it](app.md#install)
from the apt repository, and start it with a file of settings:

```bash
/opt/agrigate/bin/Agrigate serve farm.json
```

It then answers at port 8099, with the web page as well. `farm.json` holds what the app's own settings do elsewhere:

```json
{
  "name": "De Hoeve",
  "token": "<access code>",
  "port": 8099,
  "sources": [
    {"driver": "astronaut", "address": "10.4.1.101", "name": "Robot 1"},
    {"driver": "astronaut", "address": "10.4.1.102", "name": "Robot 2"},
    {"driver": "t4c", "address": "10.4.1.1", "password": "<licence key>", "read": ["machines", "animals"]}
  ],
  "same": {"astronaut": "t4c.101", "astronaut-2": "t4c.102"}
}
```

For [Home Assistant](#in-home-assistant) add `"homeAssistant": {"address": "homeassistant.local", "user": "<user>", "password": "<password>"}`.

`token` is a word of your own choosing that every request has to carry; without one only the computer it
runs on can connect. Whoever has it can also tell a manure robot in these settings to drive.

`same` says which machines are known twice: here the robots themselves are the server's robots 101 and 102. They
are then one machine each, with the second `id`. `agrigate show` and `GET /api/machines` tell the ids.

There is one source per robot, gate or server:

| | |
|---|---|
| `driver` | Which kind, as in the table below; `agrigate drivers` lists them |
| `address` | Its own on the farm network, with `:port` when that is not the usual one |
| `id` | What its machines' ids begin with, or are. Without one it is the driver, with a number when there are more (`astronaut-2` is the second): give one when you may add a source before it |
| `name` | What the farm calls the machine there, where it does not say so itself |
| `user`, `password` | What its server lets Agrigate in with. The PIN of a manure robot and the access code of another Agrigate are a `password` too |
| `read` | Only these of what it can tell: `machines`, `animals`, `presence` (which animal is where). In the example the robots tell the last themselves, so the server is not asked for it as well |
| `refreshSeconds` | How often a source that has to be asked is asked again (300). Which animal is where it is asked every 5 seconds, a file is read once an hour, a robot over Bluetooth at most every 15 minutes, and every 2 minutes while it drives; 0 is only when it is told to |
| `farm` | Only when `crv` asks for it, as with more places at CRV: `{"ubn": "0000000"}` ([what it takes](../drivers/crv/API.md#what-it-takes)) |
| `routes` | Names for a manure robot's routes: `{"A": "Feed alley"}`. One that is given in an app goes before them |

What a source wants to know the next time is in `farm.kept.json` next to it, and the herd of `crv` in `crv/herd.json`. The
password of `crv` is only needed until it has logged in once: then take it out of `farm.json`.

To have it start with the computer, put `farm.json` in `/var/lib/agrigate/` and this in
`/etc/systemd/system/agrigate.service`, then `sudo systemctl enable --now agrigate`:

```ini
[Unit]
Description=Agrigate
Wants=network-online.target
After=network-online.target bluetooth.service

[Service]
ExecStart=/opt/agrigate/bin/Agrigate serve /var/lib/agrigate/farm.json
DynamicUser=yes
StateDirectory=agrigate
SupplementaryGroups=bluetooth
SuccessExitStatus=143
Restart=on-failure

[Install]
WantedBy=multi-user.target
```

`journalctl -u agrigate` tells how the sources are, and the [log of each](api.md) what became of it. A new version comes with `sudo apt upgrade`, and starts with
`sudo systemctl restart agrigate`.

## The kinds of source

| Driver | What | What it takes |
|---|---|---|
| [`discovery`](../drivers/discovery/PROTOCOL.md) | A Lely Discovery manure robot, over Bluetooth LE | Its PIN, and a computer near it. Without an `address` it is the nearest one |
| [`t4c`](../drivers/t4c/API.md) | A Lely T4C server | The farm's licence key as the `password` without a `user`, or a user of the server |
| [`astronaut`](../drivers/astronaut/API.md) | A Lely Astronaut A4 itself: which cow is in it, as it happens (experimental) | Its address on the robot network |
| [`fullsense`](../drivers/fullsense/API.md) | A Fullwood FULLSENSE server | A user of its own there, made once with `agrigate setup`; an ordinary user of the program has the robots, not the herd |
| [`delpro`](../drivers/delpro/API.md) | A DeLaval DelPro FarmManager server: its VMS robots, which cow is in them, the herd (experimental) | Its address on the farm network; no login |
| [`vc3`](../drivers/vc3/API.md) | A GEA selection gate: which cow passes, as it happens (experimental) | DairyPlan C21's own computer, as an administrator; no address |
| [`dairyplan`](../drivers/dairyplan/API.md) | The herd in GEA DairyPlan C21 (experimental) | DairyPlan's own computer, as an administrator; no address |
| [`crv`](../drivers/crv/API.md) | The herd at CRV: inseminations, pregnancy, heats, calvings (experimental) | The `user` and `password` of CRV; no address |
| [`icar`](../drivers/icar/API.md) | Any server with the ICAR ADE standard: the herd, the milking robots' figures (experimental) | Its address, with `/locations/<scheme>/<id>` when it has several farms; a token as the `password`, a `user` with a password, or nothing |
| `agrigate` | Everything another Agrigate knows, and its commands: [the app](app.md#from-everywhere-on-the-farm) on a computer, [the buttons](buttons.md) | Its address with the port, and its access code |

What each of them tells is in [the API](api.md#what-each-driver-gives). A new kind is
[one file](drivers.md).

## On the command line

To try a source, or to use the farm from a script. With Python 3.9 or newer and a C++ compiler, from this
repository:

```bash
pip install -e python
agrigate show t4c://10.4.1.1                       # everything the server knows (asks the farm's licence key)
agrigate show t4c://reader@192.168.1.10              # or with a user of the server (asks the password)
agrigate follow astronaut://10.4.1.101             # which cow is at the robot, as it happens
agrigate follow vc3 dairyplan                      # which cow passes the gate, named from the herd
agrigate setup fullsense://beheer@192.168.1.20 Agrigate   # make the server's user for Agrigate (once)
agrigate show crv://farmer@example.com             # the herd at CRV (asks the password once)
agrigate scan                                      # the manure robots in Bluetooth reach
agrigate show discovery                            # the nearest one (asks its PIN)
agrigate start A discovery                         # its route A: it really drives
agrigate show t4c://10.4.1.1 --record answers.json # also save what the server said (logins left out)
```

`agrigate --help` has them all.
