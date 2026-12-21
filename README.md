# Agrigate

The machines and animals of a farm behind one open API, whatever their make.

| | What | Use it with | More |
|---|---|---|---|
| **Manure robots** | Routes, schedule, manual driving | Agrigate Clean: apps (Android, iOS, desktop), physical buttons, web page | [Guide and install](docs/clean/README.md) |
| | The same from a program | HTTP, Python, C++ | [The API](docs/farm/API.md#tell-a-machine-what-to-do) |
| **Milking robots, gates** | State, alarms, figures, and which animal is in them right now (read only) | HTTP, Python, C++ | [The API](docs/farm/API.md) |
| **The herd** | Numbers, lactation, reproduction, where each animal was read last (read only) | HTTP, Python, C++ | [The API](docs/farm/API.md) |

<p>
  <img src="docs/screenshots/screenshots.png" width="620" alt="Agrigate Clean: the app with the routes, the home-screen widget and the M5Stack buttons">
</p>

## What it can read and control

| Make | What | Connection | Driver |
|---|---|---|---|
| Lely Discovery | Manure robot: control | Bluetooth LE, or classic Bluetooth on older robots (not on iOS) | [`discovery`](drivers/discovery) |
| Lely Astronaut | Milking robots, the last cow at each, the herd | The farm's T4C server on the local network | [`t4c`](drivers/t4c/API.md) |
| Lely Astronaut A4 | Which cow is in the box, as it happens (experimental) | The robot itself on the robot network | [`astronaut`](drivers/astronaut/API.md) |
| Fullwood M²erlin | Milking robots, which cow is in them as it happens, the herd | The farm's FULLSENSE server on the local network | [`fullsense`](drivers/fullsense/API.md) |
| GEA selection gate (Autoselect) | Which cow passes the gate, as it happens (experimental) | Read along on the computer that runs DairyPlan C21 | [`vc3`](drivers/vc3/API.md) |
| GEA DairyPlan C21 | The herd (experimental) | Its file, on the computer that runs it | [`dairyplan`](drivers/dairyplan/API.md) |
| Agrigate | Everything another one knows, and its commands | The local network | [`agrigate`](drivers/agrigate/src) |

The `discovery`, `t4c` and `astronaut` drivers were checked on real farms; the FULLSENSE driver on
answers saved from a real server, the VC3 driver on a capture from a real farm, the DairyPlan driver
only on a file made up from its layout (see each driver's page).

## Install

- **Agrigate Clean**, the apps and buttons for manure robots, is in the
  [latest release](https://github.com/ESchouten/agrigate/releases/latest); how to install each is in
  its [guide](docs/clean/README.md#install).
- **Agrigate Farm**, the farm service as a Windows program, has
  [releases of its own](https://github.com/ESchouten/agrigate/releases/tag/farm)
  ([how](docs/farm/API.md#on-windows)).
- Anywhere else the farm runs from this repository with Python: `pip install -e python`, then
  `agrigate --help` ([docs/farm](docs/farm/README.md)).

## How it fits together

Programs see one API ([`api/openapi.yaml`](api/openapi.yaml)): machines, animals and events. The
core answers it, over HTTP and inside a program alike. A **driver** is everything about one make; a
program around the core only carries the bytes. So the same C++ runs on a phone, a computer and a
microcontroller, and a new make is one file: [docs/DRIVERS.md](docs/DRIVERS.md).

| Folder | What |
|---|---|
| `api/` | The API's description, and the check that holds an answer against it |
| `core/` | The core: `agrigate.h` (a farm: its API and the host's side) on `src/`; `clean_c.h` on `session_c.h` (a manure robot, for the apps) |
| `drivers/` | One folder per robot type or server software: everything specific to it |
| `firmware/` | The M5Stack buttons (PlatformIO) |
| `native/` | The apps: shared Kotlin, Compose for Android and desktop, SwiftUI for iOS ([README](native/README.md)) |
| `python/` | The Python library and command line `agrigate`, and `farm_app.py`, the farm service as a Windows program |
| `docs/` | [Manure robots](docs/clean/README.md), [reading the farm](docs/farm/README.md), [a new driver](docs/DRIVERS.md) |
| `tools/` | Build secrets |

## Build

```bash
python3 tools/secrets.py                          # once: build secrets from ~/.scraper-control/secrets
cd firmware && pio run -e m5stack-core -t upload  # the buttons (USB the first time)
cd native && ./gradlew :composeApp:run            # the desktop app (see native/README.md)
cd python && pip install -e . && agrigate scan
```

Without build secrets everything builds and the tests pass, but a real robot may refuse to
connect.

## Tests

```bash
pip install -e python pyyaml jsonschema cryptography
python3 tests/test_firmware.py                    # the buttons' firmware on a computer
for t in drivers/*/tests/test_*.py; do python3 $t; done  # each driver against its simulated robot or server
python3 tests/test_farm.py                        # several sources as one farm
python3 tests/test_farm_server.py                 # the farm service with made-up sources
python3 tests/test_command_line.py                # the command line
python3 tests/test_farm_app.py                    # the farm service as a Windows program: its settings and updates
cd native && ./gradlew :shared:jvmTest :composeApp:jvmTest
```

GitHub Actions runs them on every push. A release (Actions > release) puts the signed firmware,
its first-install image, the Android APK and the desktop apps in one GitHub release, and the
buttons' browser installer (`docs/install`) on GitHub Pages; the buttons install it themselves.
Agrigate Farm has its own releases (Actions > farm), so that a change to the one is no new
version of the other.

## Licence and disclaimer

GNU AGPL v3 (`LICENSE`). Copyright (C) 2026 Erik Schouten.

Unofficial software: not made, endorsed or supported by the makers of the robots it controls.
Brand and product names belong to their owners. Use at your own risk and keep the robot in sight.
