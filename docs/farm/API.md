# Agrigate Farm

<a name="on-windows"></a>

Has moved: [a computer that is always on](../farm.md), [the API](../api.md).

## The addresses of before

Agrigate Farm and its service answered these until 2.0. They are gone; what they gave is here, and stays
([why](../api.md)):

| Before | Now |
|---|---|
| `GET /api/identity/events?after=<seq>&wait=<seconds>` | `GET /api/events?after=<seq>&wait=<seconds>` |
| `GET /api/identity/places` | `GET /api/machines`: those with `identifies` |
| `GET /api/cow/animals` and `/api/cow/animals/<key>` | `GET /api/animals` and `/api/animals/<key>` |
| `GET /api/milk/robots` | `GET /api/machines`: those with `milking` |
| `GET /api/status` | `GET /api` and `GET /api/sources` |

The access code goes along as it did: `Authorization: Bearer <access code>`. In the answers:

- **Times** are text, `2026-12-21T18:28:51.042Z`; they were milliseconds since 1970.
- **What is not known** is `null`; text was `""`.
- **An event** has the machine in `machine`, which was `place`, with its `id`, `name` and `kind`. `name` and `kind` are
  as they were, the `id` is another (below). `kind` of the event itself is `identified`, `visitStarted`, `visitEnded` or `refused` as before, and two more that a program
  should skip when it does not want them: `state` and `alarm`. `animal` has the same fields; it is `null` for a
  visit of an animal nobody identified. `seq` and `last` work as they did.
- **A machine** has `online`, which was `connected`. Of a milking robot, `milkKg`, `milkings` and `failedMilkings`
  are in `milking`, as `kg`, `count` and `failed`, and its state `milking` is `working`.
- **The `id` of a machine** is one of its own now, that stays the same: it was an address or a number. It begins with
  that of its source, the driver unless the settings say otherwise: `t4c.101` was `101`, `vc3.1:4` was `1:4`, and a
  robot that is a source itself is just that, `astronaut-2`, which was `10.4.1.102`.
- **A robot that two sources know** was one machine when both had the same name for it. Now it is when the settings
  say so ([`same`](../farm.md#without-a-screen), or "Same machine as" in the app), whatever the names are.
- **An animal** has in `at` the `id`, `name` and `kind` of the machine, which was the name in `place`.

A program that has to work with both asks the address of now first, and that of before when the answer is 404.

So the program that sees which cow is where does this:

```
after = GET /api                                   ->  "lastEvent"
loop:  GET /api/events?after=<after>&wait=30       ->  handle "events", after = "last"
```
