# How it fits together, and a new driver

```
 a robot, a gate, a server, a file          (sources)
        |  bytes
 host   carries them: HTTP, Bluetooth, WebSocket, UDP, a file, ...    Python, the app, the buttons
        |  core/agrigate.h: what is there to do?  what came in
 core   a driver per source ->  one farm: machines, animals, events   drivers/*/src, core/src
        |  agrigate_call("GET", "/api/machines")
 API    in a program, or over HTTP, the same                          api/openapi.yaml
```

- **The API** ([`api/openapi.yaml`](../api/openapi.yaml)) is what a program sees: machines, animals
  and events, in the farm's own words and the same for every make. The core itself answers it, so
  the hosts only pass requests on and Python, C++ and HTTP cannot differ.
- **The core** (`core/src`) keeps the farm: it decides when a source is read, tried again after a
  failure or logged in to again, puts together what several sources know of one machine, and turns
  what they tell into events.
- **A driver** (`drivers/<name>/`) is everything about one make: what to ask or send, and what the
  answers mean. Nothing outside its folder knows the make.
- **A host** is the program around it. It carries the bytes and nothing else: one loop per source
  that asks the core what there is to do and does it ([`core/agrigate.h`](../core/agrigate.h)). A
  driver never opens a connection itself, so the same C++ runs on a phone, a computer and a
  microcontroller.

## A new driver

One file, `drivers/<name>/src/<Name>.cpp`, with one class. What it is reached over decides which it
extends:

| Reached over | Extends | It writes |
|---|---|---|
| HTTP, asked | `HttpSource` ([core/src/HttpSource.h](../core/src/HttpSource.h)) | `login()`, and `readMachines()`, `readAnimals()`, `readPresence()` for what the server knows |
| HTTP, with the herd in the ICAR ADE standard | `IcarSource` ([core/src/IcarSource.h](../core/src/IcarSource.h)) | `login()`, and what the server has of its own. When that is nothing, the [`icar`](../drivers/icar/API.md) driver reads it already |
| a line on which it tells by itself (UDP, USB traffic) | `LineSource` ([core/src/Source.h](../core/src/Source.h)) | `line()`: what to open; `incoming()`: what a message means; `tick()`: what to send now, if anything |
| a file a program on the computer keeps | `FileSource` | `read()`: the whole file |
| HTTP, but not in JSON | `Source` itself | `start()`, `question()` and `answered()`: [delpro](../drivers/delpro) (SOAP) |
| a service on the internet, that is asked little and lets in only after a login of several steps | `Source` itself | `start()`, `question()` and `answered()`, with a pace of its own: [crv](../drivers/crv) |
| a machine that is only spoken to when there is something to say (a robot over Bluetooth) | `Source` itself | `line()` while there is something to say, `command()`: see [Machines that take commands](#machines-that-take-commands) |

The smallest useful one, a server with a list of milking robots:

```cpp
#include "HttpSource.h"

namespace agrigate {
namespace {

class Example : public HttpSource {
 public:
  using HttpSource::HttpSource;

 private:
  void login() override {
    post("/login", Json::object({{"user", settings.user}, {"password", settings.password}}), [this](const Json& answer) {
      headers["Authorization"] = "Bearer " + answer["token"].str();   // from now on with every request
    });
  }

  void readMachines() override {
    get("/robots", [this](const Json& answer) {
      for (const Json& r : answer.items()) {
        Machine m;
        m.id = r["id"].str();
        m.name = r["name"].str();
        m.kind = Kind::MilkingRobot;
        found.machines.push_back(std::move(m));   // takes the place of what was known once all was read
      }
    });
  }
};

}  // namespace

extern const Driver example{"example", "Example Farm", {Machines}, "http", 8080, "user", false, make<Example>};

}  // namespace agrigate
```

Then a line in [core/src/Drivers.cpp](../core/src/Drivers.cpp), and its make in the tables of the
[README](../README.md), [farm.md](farm.md) and [api.md](api.md). It is in every program from then on.

What is left to the driver, and what is not:

- What is not known stays empty (`Model.h`); the API says `null` or `unknown`. Never fill in a guess.
- Which animal is where goes through `places` ([core/src/Places.h](../core/src/Places.h)):
  `places.identified(place, animal, now)`, and `visitStarted`, `visitEnded`, `refused` where the
  source says so. The rules that make clear events out of it (the same animal twice, a cow walking
  past, an end that was missed) are in there, once.
- A question may ask further: `get()` inside an answer's function. With `optional` an answer that is
  not there is left out and noted; without it the read fails and what was known stays.
- A read that fails says why with `fail(Fault, "...")`. When to try again is not the driver's.
- Each source has a log ([core/src/SourceLog.h](../core/src/SourceLog.h)), which people look at when something does not
  show. What a source answers and every event is put in it by itself; a driver adds with `note("...")` what it passed
  over, and why.
- A server may also tell by itself, on a WebSocket next to its requests: `line()`, `connected()`,
  `incoming()` as for a device that tells, on the `HttpSource` ([fullsense](../drivers/fullsense)).
- What a login gave in the place of the password goes to `keepLogin()`, and a herd that has to be there at once the next time
  to `store()`; they come back as `settings.login` and `settings.stored`. A driver whose herd is known from elsewhere
  (`completes`) fills in what the farm's other sources do not know of the same animals ([crv](../drivers/crv)).
- What a driver only reads it never changes: what it sends on a line is no more than the source needs
  to keep telling. The one exception is `setup()`: a server that wants a user of Agrigate's own gets
  that user, once, when it is asked for (`agrigate setup`).

Its tests go in `drivers/<name>/tests/test_*.py`, on [drivers/farm_test.py](../drivers/farm_test.py): a
server on the test computer that answers as the real one does (`FakeFarm`), or a source whose clock
and bytes are the test's own (`Bench`). Every answer they get is held against the API's
description. What could not be checked against a real source goes in `drivers/<name>/API.md`.

## A new kind of machine, or a new way to reach one

- Another kind of machine is a word in `Kind` (`core/src/Model.h`) and, when it has figures of its
  own, a struct next to `Milking`; both in the description too.
- Another way to reach a source is a word in `core/agrigate.h` ("the kinds") and a class in each
  host that can (`python/agrigate/links.py`). Nothing else changes.

## Machines that take commands

What a machine can be told is in its `can`, and reaches its source as a `Command`: what follows the
machine in the API's path (`routes/A/start`). The source answers it when it is done, now or later
(`done()`, `refuse()`), and shows in the machine what it is doing (`running`, with all its steps) and what
became of it (`lastCommand`). An API that waits, one that does not, and one that is asked how it goes are
all the core's.

[`drivers/discovery`](../drivers/discovery) is the one such driver so far, a manure robot that is
worked key by key on its own panel. Its conversation is code that waits for the robot
(`DiscoveryRobot`), so it runs on a thread of its own (`DiscoveryConnection`); the source around it
(`Discovery.cpp`) hands it the commands one by one, connects when there is one and lets the robot go when
there is none left.
What a robot of another make should do as well:

- The schedule is noted at the connection and put back when it is let go, unless the user changed it.
- A route's button while a route runs is a safety stop. What the robot asks a person ("finish the
  route?") is shown (`asks`), and only ever answered with what a person chose.
- Nothing is pressed that the display does not confirm; a command that is refused did nothing.
- A key that is held comes up by itself when whoever holds it is gone.
