# Agrigate

Every machine and animal of a farm in one place, whatever their make: in one app, and behind one open API.

<p>
  <img src="docs/screenshots/screenshots.png" width="820" alt="The app with the farm and a manure robot, the widget with its routes, and the M5Stack buttons">
</p>

| | What | |
|---|---|---|
| **The app** | The farm at a glance on Android, Windows, macOS, Linux, iPhone and in a browser; start, stop and drive a manure robot | [Install and use](docs/app.md) |
| **The buttons for a manure robot** | Its routes on the three buttons of an M5Stack at the barn door; needs no phone or wifi | [Install and use](docs/buttons.md) |
| **The API** | Machines, animals and what happens, for other programs: from [a computer that is always on](docs/farm.md) or the buttons, over HTTP; or in Python and C++ | [The API](docs/api.md) |
| **Home Assistant** | The machines and what happens with the animals, there by themselves, for alerts and dashboards | [Switch it on](docs/farm.md#in-home-assistant) |

## What it can read and control

| Make | What | Connection | Driver |
|---|---|---|---|
| Lely Discovery | Manure robot: control | Bluetooth LE, or classic Bluetooth on older robots (not on iOS) | [`discovery`](drivers/discovery/PROTOCOL.md) |
| Lely Astronaut | Milking robots, the last cow at each, the herd | The farm's T4C server on the local network | [`t4c`](drivers/t4c/API.md) |
| Lely Astronaut A4 | Which cow is in the box, as it happens (experimental) | The robot itself on the robot network | [`astronaut`](drivers/astronaut/API.md) |
| Fullwood M²erlin | Milking robots, which cow is in them as it happens, the herd | The farm's FULLSENSE server on the local network | [`fullsense`](drivers/fullsense/API.md) |
| DeLaval VMS | Milking robots, which cow is in them as it happens, the herd (experimental) | The farm's DelPro FarmManager server on the local network | [`delpro`](drivers/delpro/API.md) |
| GEA selection gate (Autoselect) | Which cow passes the gate, as it happens (experimental) | Read along on the computer that runs DairyPlan C21 | [`vc3`](drivers/vc3/API.md) |
| GEA DairyPlan C21 | The herd (experimental) | Its file, on the computer that runs it | [`dairyplan`](drivers/dairyplan/API.md) |
| CRV (herd book) | The herd: inseminations, pregnancy, heats, calvings (experimental) | CRV's own server, over the internet, with the farm's login | [`crv`](drivers/crv/API.md) |
| Any with the ICAR ADE standard | The herd, the milking robots' figures (experimental) | Its server, on the local network or the internet | [`icar`](drivers/icar/API.md) |

Only the manure robot can be told what to do; everything else is read, never changed. The `discovery`,
`t4c` and `astronaut` drivers were checked on real farms; the FULLSENSE driver on answers saved from a
real server, the VC3 driver on a capture from a real farm, the DairyPlan driver on a file made up from
its layout and seen to work on one farm, the ICAR driver on a public test server, the CRV driver
for one round at a real farm, the DelPro driver in an earlier form at a real farm (see each driver's page).

Another make is one file: [a new driver](docs/drivers.md).

## How it fits together

Programs see one API ([`api/openapi.yaml`](api/openapi.yaml)): machines, animals and events. One C++
core answers it, on a phone, a computer and an M5Stack, over HTTP and inside a program alike. A **driver** is
everything about one make; the program around the core only carries the bytes.

| Folder | What |
|---|---|
| `api/` | The API's description, and what holds it to that: an answer (`check.py`), and the next version (`stable.txt`) |
| `core/` | The core: `agrigate.h` (a farm: its API and the host's side) on `src/`, and `jni/`, its way into Kotlin |
| `drivers/` | One folder per robot type or server software: everything specific to it |
| `native/` | The app: shared Kotlin, Compose for Android, desktop and web, SwiftUI for iOS ([README](native/README.md)) |
| `firmware/` | The manure robot's buttons (PlatformIO) |
| `python/` | The Python library and the command line `agrigate`, for scripts |
| `docs/` | The guides, and `install/`, the buttons' browser installer |
| `tools/` | Build secrets |

## Build

```bash
python3 tools/secrets.py                          # once: build secrets from ~/.scraper-control/secrets
cd native && ./gradlew :composeApp:run            # the app on a computer (see native/README.md)
cd firmware && pio run -e m5stack-core -t upload  # the buttons (USB the first time)
pip install -e python && agrigate --help          # the command line
```

Without build secrets everything builds and the tests pass, but a real robot may refuse to connect.

## Tests

```bash
pip install -e python pyyaml jsonschema cryptography
for t in drivers/*/tests/test_*.py; do python3 $t; done   # each driver against its simulated robot or server
for t in tests/test_*.py; do python3 $t; done             # farms, the command line, the buttons
cd native && ./gradlew :shared:jvmTest :composeApp:jvmTest   # the app: what it does, and its screens
```

`tests/test_buttons.py` runs the whole firmware on the computer: it presses the buttons, looks at the
screens and asks the API, next to a simulated robot. GitHub Actions runs everything on every pull request.

A release (Actions > release) puts the signed firmware, its first-install image and the apps in one
GitHub release, and the browser installer and apt repository on GitHub Pages; what is installed updates
itself.

## Licence and disclaimer

GNU AGPL v3 (`LICENSE`). Copyright (C) 2026 Erik Schouten.

Unofficial software: not made, endorsed or supported by the makers of the robots it controls.
Brand and product names belong to their owners. Use at your own risk and keep the robot in sight.
