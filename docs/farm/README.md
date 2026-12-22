# The farm: robots, gates and the herd

What the farm's machines and programs know, in one way whatever it comes from; and what a machine
can be told to do, told in one way too.

A **source** is anything on the farm network, or on a computer of the farm, that knows some of
it. Together they are one farm with **machines**, **animals** and **events**: [the API](API.md).

| Source | Driver | Machines | Which animal is where | Animals |
|---|---|---|---|---|
| Lely Discovery manure robot, over Bluetooth LE | [`discovery`](../../drivers/discovery/PROTOCOL.md) | yes, and commands: routes, schedule, its panel | | |
| Lely T4C server | [`t4c`](../../drivers/t4c/API.md) | yes | the last cow per robot, asked | yes |
| Lely Astronaut A4 (the robot itself, experimental) | [`astronaut`](../../drivers/astronaut/API.md) | | as it happens | |
| Fullwood FULLSENSE server | [`fullsense`](../../drivers/fullsense/API.md) | yes | as it happens | yes |
| GEA selection gate, on DairyPlan C21's computer (experimental) | [`vc3`](../../drivers/vc3/API.md) | | as it happens | |
| GEA DairyPlan C21's herd, on its computer (experimental) | [`dairyplan`](../../drivers/dairyplan/API.md) | | | number, name, group, responder, reproduction |
| Another Agrigate: the farm service on another computer | [`agrigate`](../../drivers/agrigate/src) | all it knows, and its commands | all it knows, as it happens | all it knows |

Only the manure robot is in the apps and on the buttons yet ([Agrigate Clean](../clean/README.md)).

## Try it

```bash
cd python && pip install -e .
agrigate drivers                                   # the drivers there are
agrigate show t4c://10.4.1.1                       # everything the server knows (asks the farm's licence key)
agrigate show t4c://erik@192.168.1.10              # or with a user of the server (asks the password)
agrigate follow astronaut://10.4.1.101             # which cow is at the robot, as it happens
agrigate follow vc3 dairyplan                      # which cow passes the gate, on DairyPlan's computer, named from its herd
agrigate follow fullsense://Agrigate@192.168.1.20  # the same, from a FULLSENSE server
agrigate scan                                      # the manure robots in Bluetooth reach
agrigate show discovery                            # the nearest one (asks its PIN)
agrigate start A discovery                         # its route A: it really drives
agrigate setup fullsense://beheer@192.168.1.20 Agrigate   # make the server's user for Agrigate (once)
agrigate show t4c://10.4.1.1 --record answers.json # also save what the server said (logins left out)
```

The [farm service](API.md#the-farm-service) puts all of it behind HTTP for other programs on the
farm network; on Windows it is a program to install, [Agrigate Farm](API.md#on-windows).

## A new source

A new make of robot, feeding station or server software is one driver file; the API and every
program that reads it stay the same: [../DRIVERS.md](../DRIVERS.md).
