# The farm service

<a name="on-windows"></a>

Has moved: [a computer that is always on](../farm.md), [the API](../api.md).

## The addresses of before

The farm service answered these until 2.0. They are gone; what they gave is here:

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
- **An event** has the machine in `machine`, which was `place`, with the same `id`, `name` and `kind`. `kind` of the
  event itself is `identified`, `visitStarted`, `visitEnded` or `refused` as before, and two more that a program
  should skip when it does not want them: `state` and `alarm`. `animal` has the same fields; it is `null` for a
  visit of an animal nobody identified. `seq` and `last` work as they did.
- **A machine** has `online`, which was `connected`. Of a milking robot, `milkKg`, `milkings` and `failedMilkings`
  are in `milking`, as `kg`, `count` and `failed`, and its state `milking` is `working`.
- **An animal** has in `at` the `id`, `name` and `kind` of the machine, which was the name in `place`.

So the program that sees which cow is where does this:

```
after = GET /api                                   ->  "lastEvent"
loop:  GET /api/events?after=<after>&wait=30       ->  handle "events", after = "last"
```
