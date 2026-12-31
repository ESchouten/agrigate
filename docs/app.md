# The app

One app for every machine and animal of the farm, on phones, computers and in a browser, in Dutch and
English.

- **The farm at a glance**: every machine with what it is doing, what needs attention, the herd. An
  animal has a page of its own, with where she was read last.
- **Manure robots**: start a route with one tap, switch the schedule, stop, drive by hand, the robot's
  own panel, a logbook, widgets on the home screen, Siri and Shortcuts.
- **A map of the barn**: drawn from the robot's own routes, that the app reads once from its display, also through
  [the buttons](buttons.md). It shows where the robot is while you follow it. A tap on a step of a route changes how
  far the robot drives there, by a few centimetres for instance, without teaching it the route again.
- **A log of its runs**: how often a manure robot drove and how long, by day and by month, with a file of the month to
  share. For that something near the robot has to stay on: [the buttons](buttons.md), or
  [a computer](farm.md). A phone only sees the runs while the app is open.
- **Your own names**: Edit, beside a robot's routes, calls route A "Waiting area", in the app and the widgets.
  Through [the buttons](buttons.md) or [a computer](farm.md) the name is kept there: on their screen, and for
  everyone who connects through them.
- **Safe**: a route's button during a route stops it; whether to finish that route is only ever
  answered by a person; the schedule is left the way it was found; a robot that is driven by hand
  stops when the finger or the connection is gone.

What it can read and control is in the table on the [front page](../README.md#what-it-can-read-and-control).

## Install

Everything is in the [latest release](https://github.com/ESchouten/agrigate/releases/latest).

| Device | File | How |
|---|---|---|
| Android | `.apk` | Open it on the phone and allow installing from your browser or files app. A newer version installs over the old one; [Obtainium](https://github.com/ImranR98/Obtainium) with this repository keeps it up to date. |
| Windows | `.exe` | Not signed: at the blue warning choose More info > Run anyway. Installs for your user, no administrator needed. |
| macOS | `.pkg` | For a Mac with Apple silicon (M1 or newer). Not signed, so macOS refuses it at first: open it, then choose System Settings > Privacy & Security > Open Anyway. Allow Bluetooth when the app asks for it. |
| Linux | `.deb` | Add the apt repository once (below): `sudo apt upgrade` then keeps it up to date. Or just the file: `sudo apt install ./agrigate_*.deb`. |
| iPhone, iPad | none yet | Build it with Xcode ([native/README.md](../native/README.md)). |

The apt repository (Debian 13, Ubuntu 24.04 and newer; also for a Raspberry Pi with a 64-bit system):

```bash
curl -fsSL https://eschouten.github.io/agrigate/apt/agrigate.gpg | sudo tee /usr/share/keyrings/agrigate.gpg > /dev/null
echo "deb [signed-by=/usr/share/keyrings/agrigate.gpg] https://eschouten.github.io/agrigate/apt stable main" | sudo tee /etc/apt/sources.list.d/agrigate.list
sudo apt update && sudo apt install agrigate
```

On Windows and macOS the app checks for a new version at start and once a day. It asks before it installs one,
unless it is [always on](farm.md); it only takes a release signed with the release key.

## The first machine

The app asks what you want to connect, finds it or asks where it is, and tests the connection.

| | What it takes |
|---|---|
| A manure robot | The phone or computer near it, and the robot's PIN. The robot takes one Bluetooth connection at a time: close any other app that is connected to it. |
| The farm's server (milking robots and animals) | Its address on the farm network and a login: see the page of its driver, on the [front page](../README.md#what-it-can-read-and-control). |
| GEA DairyPlan C21 and the GEA VC3 selection gate | The app on [their own Windows computer](farm.md#on-windows). It finds them by itself, both in one step. |
| CRV: inseminations, pregnancy, heats and calvings | Your e-mail address and password of CRV, once. If you have more places with cattle there, it asks the UBN of the one with the cows. It is read once a day and kept on this device, so the cows are there at once when the app starts. |
| Another Agrigate: [a computer with the app](farm.md) or [the buttons](buttons.md) | Its address and access code. A phone's camera takes both from the QR code it shows. |

On a computer the last step asks whether to keep the app on, and whether others may connect to it.

More of them, or another name, PIN or address: **Settings**.

Each connection there has a **Log**: which cow a gate or a robot recognised and when, what was read, and when it
was not connected and why. That of another Agrigate leads to the logs of its own connections, so a phone can see
what the gate at the parlour's computer does. It holds the last 500 entries, until the app starts again. The button
at the top right shares it as text, for whoever helps you; a computer and an iPhone copy it.

## From everywhere on the farm

Bluetooth reaches a few metres. A computer or the buttons near the robot can do the talking: anything
that adds them as *another Agrigate* sees their machines and can control them, over wifi.

On a computer: **Settings > Web page and API**. It then shares its farm on the network, at a name of its
own (`http://agrigate-1a2b.local:8099`), for:

- **the app** on a phone or another computer: scan the QR code;
- **a browser**: the same address is the app itself, for a device without it;
- **programs**: [the API](api.md).

With **Always on** it stays connected without its window: [a computer that is always on](farm.md).

All of them need the access code. It is plain HTTP: use it on your own network only, never forward the
port to the internet (use a VPN to reach the farm from outside).
