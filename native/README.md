# The Agrigate app

One app for every machine and animal of a farm, on phones and computers. All behaviour is in one
shared Kotlin module, on the C++ core; a native UI per platform only draws what it says.

| | UI | The core |
|---|---|---|
| Android | Jetpack Compose (`composeApp`, `androidApp`) | JNI (`../core`, built by the NDK) |
| Desktop (macOS, Windows, Linux) | Compose Desktop (`composeApp`) | JNI (built by CMake) |
| iOS | SwiftUI (`iosApp`) | cinterop (`libcore.a`) |
| Web page | Compose for Web, wasm (`composeApp`) | none: the API of the computer that serves it |

```
shared/      Kotlin Multiplatform (com.eschouten.agrigate):
               api/    the API's words (../api/openapi.yaml) and who answers them: the core in the
                       app, or another Agrigate over HTTP
               host/   what a device brings: the core with its carriers, a computer's own files,
                       the demo's farm
               link/   the carriers: Bluetooth (Kable, classic), TCP, UDP, USB traffic (Windows)
               app/    the farm as the app knows it, settings, logbook, widgets, updates
               ui/     every screen as a page of blocks, and what a tap does
               texts/  Dutch and English
composeApp/  draws the pages in Compose (Android, desktop, web page), with the scenario tests
androidApp/  the Android app: activity, widgets, the NDK build of the core
iosApp/      draws the pages in SwiftUI, with widgets, Siri/Shortcuts and XCUITests (XcodeGen)
scenarios/   what a person does with the app: both must pass it
```

## How a screen comes about

- **The farm is the core's.** `app/FarmApp.kt` opens the farm of the settings, follows its news and
  gives commands, all through the API of [`openapi.yaml`](../api/openapi.yaml). It does not matter
  whether a machine is on Bluetooth, behind a server or known by another Agrigate.
- **Screens decide nothing.** `ui/Shell.kt` holds where the app is and gives a `Display`: a `Page` is a
  header and a list of blocks (rows, notes, fields: `ui/Page.kt`), a tap is a function that comes along.
  Compose and SwiftUI each have one renderer for that. Only the welcome, a route's sheet and the robot's
  panel have a drawing of their own.
- **A new page** is therefore a function in `ui/`, with its texts in `texts/Texts.kt`: it is in every app
  at once.
- **The same scenarios.** `scenarios/scenarios.json` says what must work, with the same test ids in both:
  `composeApp/src/jvmTest/.../ScenarioTest.kt` and `iosApp/UITests/ScenarioTests.swift`.
  `ScenarioCoverageTest` fails when one of them misses one. Both also make screenshots, in both languages.

## Build and run

Needs JDK 17; Android needs the Android SDK (`ANDROID_HOME`), iOS needs Xcode and
`brew install xcodegen`. Without an Android SDK the Android parts are skipped.

```sh
./gradlew :shared:jvmTest                 # shared tests (needs python3 with cryptography for the simulated robot)
python3 ../tools/secrets.py               # optional: the build secrets (a real robot needs them)
./gradlew :composeApp:run                 # the desktop app
./gradlew :composeApp:run --args="--demo" # the same on the demo's farm
./gradlew :composeApp:jvmTest             # scenarios + screenshots (composeApp/build/screenshots/<language>)
./gradlew :androidApp:assembleDebug       # the Android app
cd iosApp && xcodegen && open Agrigate.xcodeproj   # the iOS app
iosApp/run-ui-tests.sh                    # iOS scenarios + screenshots (/tmp/shots/<language>); not part of CI
```

The apps keep the ids of Agrigate Clean, which they were until version 1.6
(`com.eschouten.agrigate.clean`, the app group, the names of the widgets, and of the updates on Windows and macOS):
they update the app people have, with its settings and widgets.

## The web page

With **Settings > Web page and API** on, the desktop app shares its farm on the local network
(`shared/.../api/ApiServer.kt`): the API, and at the same address in a browser the app itself, built for
wasm. The page asks for the access code once and keeps its settings in that browser; its farm is the
computer's.

```sh
./gradlew :composeApp:createDistributable         # the desktop app as it is packaged, with the page in it
AGRIGATE_DEMO="setup=done api=on" composeApp/build/compose/binaries/main/app/Agrigate/bin/Agrigate
cd scenarios && node web.mjs                      # the API and the page in a browser, against that app
```

## Always on

**Settings > This computer > Always on** keeps the farm open without the window
([what it does](../docs/farm.md)). `composeApp/src/jvmMain/.../Main.kt` has the window, the icon next to the
clock and the updates that install themselves; `shared/src/jvmMain/.../host/ThisComputer.kt` has what differs
per system: starting when the user signs in, and on Windows an administrator's rights and what those let it
read. `app/AgrigateFarm.kt` takes over from Agrigate Farm, which did this until 2.0.

A computer without a screen starts the same program with `serve farm.json` (`app/Serve.kt`): only the core and the
server, with the settings of that file.

## The demo

A farm that is made up (`shared/.../host/DemoFarm.kt`) answers the API as the core does, so the whole app
works without Bluetooth or a network. Words say how it is there, such as `setup=done farm=on mode=driving`:
`shared/.../app/AppStart.kt` lists them. The PIN and the access code are 4321.

Desktop: `--demo "<words>"` or `AGRIGATE_DEMO`. Android: `adb shell am start -n
com.eschouten.agrigate.clean/.MainActivity --es demo "setup=done"`. iOS: environment `AGRIGATE_DEMO` or
launch argument `-demo "<words>"`.

## Widgets

`shared/.../app/WidgetBridge.kt` holds what the widgets show and what a tap does: connect, start the route
with every safety rule, disconnect, without opening the app. Android and iOS (17 and later) have the same
two: the routes of a robot with its schedule, and one route as a tile. On iOS the same tap is there for Siri
and Shortcuts.

## Checks

`.github/workflows/ci.yml` runs the shared tests, the scenarios, the packaged desktop app with its web page and
the Android build on every pull request that changes the apps. On Windows it also installs Agrigate Farm 1.6 and
has it replaced by the app, which then updates itself (`../tests/test_windows_app.py`). iOS and Windows'
scenarios run once a day when something changed, and by hand.
