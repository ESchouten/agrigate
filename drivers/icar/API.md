# ICAR ADE driver

Reads the herd and the milking robots' figures of any server that offers them in the
[ICAR Animal Data Exchange standard](https://github.com/adewg/ICAR) (ADE), as its "location based API". Link:
`http` or `https`. The driver only asks, with `GET`; it never writes. How the standard is read is in the core
([`IcarSource`](../../core/src/IcarSource.h)), which the [`fullsense`](../fullsense/API.md) driver uses too;
`src/IcarServer.cpp` has what the standard leaves open.

Experimental: checked against a public test server (below), not yet at a farm.

## The address and the farm

| Address | Then |
|---|---|
| `https://icar.example.com` or `192.168.1.10:9000` | The farm is the only one that `GET /locations` gives. With several of them the error names them all |
| `https://icar.example.com/locations/nl.ubn/1234567` | That farm: for a server with several, or without a list of them |

What a server has before `/locations` belongs to the address (`https://example.com/icar`). Without a port it is
the usual one, 80 or 443.

## The login

The standard leaves it open and recommends a token (JWT).

| `user` | `password` | Sent |
|---|---|---|
| | | nothing |
| | a token or key | `Authorization: Bearer <password>` |
| a user | its password | `Authorization: Basic ...` |

A server that hands out a token only after a login of its own needs a few lines more: its own driver on
`IcarSource`, with that `login()`, as `fullsense` has.

## What is read

All below `/locations/<scheme>/<id>/`. Only `animals` has to be there for the herd. Any other list that is not there
is left out, which the source's `message` tells, and what it would have told stays unknown.

| List | For |
|---|---|
| `animals` | Number (`managementTag`), name, birth date, `lactationStatus`, `reproductionStatus`. Not the ones whose `status` is `Dead` or `OffFarm` |
| `lactations` | `lactation` (the highest `parity`), the last calving. When there are any, an animal without one is `young` |
| `parturitions`, `drying-offs` | The last calving and dry-off |
| `inseminations`, `pregnancy-checks`, `heats` | Those lists; the sire's name is `sireOfficialName` |
| `do-not-breeds` | Since when, unless a later one takes it back |
| `gestations` | `expectedCalving`, of an animal that is pregnant |
| `milking-visits` | Asked with `meta-modified-from` for the last 24 hours: the milking robots and their figures |
| `devices` | The robots' names |

- **Life number.** The identifier in an official scheme (`eu.bovine`, `uk.cts.eartag`, ...), or else the one that
  has the European form: a country and at least 8 digits. `responder` is the one in `std.iso.11785`.
- **Which animal** an event is of may be said with any of her identifiers.
- **A milking robot** is what `Automated` milkings were on: their `milkingDeviceId`, or else their
  `milkingBoxNumber`. The standard has no list of robots, nor their state (`unknown`) or alarms. A robot is known
  from its first milking on; milkings in a parlour (`Manual`) are not shown.
- **A failed milking** has `milkingComplete` false. Some servers leave out what is false: once a server says of one
  milking whether it was complete, one of which it does not say so has failed. When it never says, `failed` is `null`.
- **Pages.** The server's link to the `next` page is followed, or else its page numbers, from 0 or from 1. Of a link only the
  query is used, so the login never goes to another server.
- **Days.** A time that may be midnight in some time zone is a day's start there; any other is a moment (UTC).

Which cow is in a robot now is not read: the standard has milkings only once they are done.

## Checked against a test server

[Mock-ADE-Server](https://github.com/EU-Digi4Live/Mock-ADE-Server) of the Digi4Live project, with the milkings of
a real farm (ADE 1.5.1; 2026-12-22). It has `animals` and `milking-visits`, and no list of farms. Its 4,887
milkings, moved to one day, came in 49 pages and 2.6 s; the kilograms and the complete and failed milkings were those
of its database.

```bash
agrigate show "icar://localhost:9000/locations/fi.farmid/example farm"   # no login: just Enter
```

Still open: a real farm's server; the lists that server does not have (only made-up answers were read); groups
(`animal-sets`).
