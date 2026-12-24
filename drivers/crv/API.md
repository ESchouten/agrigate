# CRV driver

Reads a farm's herd from [CRV](https://crvbedrijf.nl), the herd book of most Dutch and Flemish dairy farms: the
animals, their calvings, inseminations with the bulls, pregnancy checks, heats and dry periods. The driver is
`src/Crv.cpp`. It reads only: every question about the farm is a `GET`; the only `POST`s are those of the login.

CRV has no public API. These are the calls its own web page (CRV Bedrijf) makes, so CRV can change them at any
time. The driver read one farm at the real CRV (2026-12-24): the login, which farm it is, and a whole first round (84 animals,
64 with their events), the same as answers of CRV saved before. Not seen there yet: a next day's round, a farm with more places, and
one in Belgium. Those were tried on a made-up CRV only (`tests/test_crv.py`).

## What it takes

| In the settings | |
|---|---|
| `user`, `password` | What the farmer logs in to CRV with. The password is needed once (below) |
| `farm.ubn` | Only for who has more places with cattle at CRV: the official number of the one with the cows. The message then says which there are |
| `farm.customerNumber` | Only when CRV does not say it with the login: `NL_000000` (without `NL_` it is added) |

CRV wants the customer number, the UBN and its own code of the place (`locationId`) with its questions about the herd. The driver
finds them after the login ([below](#which-farm)). `address` stays empty: it is only there to put a test's server in the place of CRV's.

## It is somebody else's server

- One question at a time, and at least 5 seconds between an answer and the next question; twice as long as the answer took
  when that is more, up to 2 minutes.
- Once a day: a round. In between the days that are counted (in milk, pregnant) go on without asking anything.
  *Refresh* asks again, but not within an hour of the last round.
- What was read is stored (below), so a program that starts again asks nothing until the day is over.
- No answer, or a server error: again after a minute, then ever longer, at most an hour. A login that is refused is
  never tried again by itself, also not when the program starts again that day: that could lock the account. `401` or
  `403` on the farm's data, or an answer that is not what is known of CRV: not again that day, unless somebody asks.
- An answer without any animals never takes the place of a herd that is known.

## Login

That of the web page: OpenID Connect at `https://auth.crv4all.com/auth/realms/CRV/`, authorization code with PKCE
(`S256`), client `public-analysis-app`, redirect to `https://crvbedrijf.nl/analysis/`.

1. `GET protocol/openid-connect/auth?...`: the login page. Its cookies, and the address its form goes to. The password
   goes to `login-actions/authenticate` of that same server, and nowhere else, whatever the page says.
2. `POST` that form (`username`, `password`, `rememberMe=on`, `credentialId=`): a redirect with `state` and `code` after the
   `#`. It is not followed. The same page again: the password is wrong. A page for a code (two steps) or with a question
   first: the driver says so, and the farmer answers that at crvbedrijf.nl.
3. `POST protocol/openid-connect/token`: an access token (2 hours) and a refresh token (14 days).
4. `GET https://crvbedrijf.nl/analysis/api/registration/helixs-token?customerNumber=`: a second token.

5. `GET https://crvbedrijf.nl/analysis/api/me?customerNumber=`: who the farm is, as CRV's page asks it too.

<a name="which-farm"></a>
Which farm it is comes with that. The customer number is `customer_number` in the `id_token` of step 3. The places are `locations`
of step 5: `id`, `type`, `name`, `countryCode`, and the number, `ubn.locationNumber` (in Belgium `exploitatie.locationNumber`, sent as type `UVN`).
Those of the type `REARING` or `TEMPORARY_STAY` are passed over, as CRV's page does. When step 5 is not there one day, the place of the day before is used.

The refresh token takes the place of the password: the driver gives it to the host to keep (`"do": "login"`), and the
password is forgotten. Each day's round trades it for a new one, which is kept before anything else is asked. So
the farmer logs in once, for as long as the program runs at least once in 14 days. Whether CRV ends a login after a
longer time anyway is not known; the source then says `loginRejected`, and wants the password again.

## The herd

All below `https://crvbedrijf.nl/analysis/api/`, with `Authorization: Bearer`, `helixs-token` and `X-CustomerNumber`, and
`customerNumber` in the query. Each round, in this order:

| Call | For |
|---|---|
| `herd/animals?locationId&locationNumberType=UBN&locationNumber&referenceDate` | The animals: `id`, `number`, `name`, `identificationNumber` (life number), `shortIdentificationNumber` (the number large on the ear tag: taken when `number` is empty, unless two animals would then have the same), `birthDate`, `currentParity` (lactation), `isMilking`, `isDryCow`, `isYoungStock`, `isDoNotBreed`; without who `isDeparted` |
| `fertility/fertility-animals?locationId&farmType=all` | Of the cows and heifers: `state`, `lastCalvingDate`, `lastHeatDate`, `lastInseminationDate`, `inseminationCount`, `inseminationSource`, `expectedCalvingDate`, `sireName` |
| `fertility/gestational-events?locationId` | The inseminations of the last 12 months: `eventDate`, the bull's name (`detailText`) and code (`detailTextExtra`) |
| `fertility/dry-periods?locationId` | `dryOffDate` |
| `fertility/fertility-events?animalId&animalIdentificationNumber` | All that happened to one cow: `CALVING`, `INSEMINATION`, `HEAT`, `PREGNANT`, `NOT_PREGNANT`, `DOUBT`, `DRY_OFF` |

The herd shows after the first two. The last is a question per cow: the first round asks it for each (66 cows: about
6 minutes), later ones only for whom the second list says something else than before, and for a few whose events are
the oldest, so that each cow is read again within 14 days. Without the third or fourth, or one cow's events, the
round goes on; two cows in a row is CRV that is away.

| | |
|---|---|
| `reproduction` | `OPEN`, `NOT_PREGNANT`: open; `INSEMINATION`: inseminated; `PREGNANT`: pregnant. `DRY` says only that: pregnant when a calving is expected. `isDoNotBreed`: do not breed, unless she is pregnant. The word itself is in `reproductionRaw` |
| `expectedCalving`, `pregnantDays` | Only of who is pregnant: CRV also gives a date for who was just inseminated |
| `inseminations` | `type`: of the last one only, from `inseminationSource` (`KI`: `ai`, `DHZ`: `diy`). The bulls: of the last 12 months, and what was stored before |
| `heats` | How it was seen is not said |
| Not there | `responder`, `group`, `workNumber`, `sireLifeNumber`, `doNotBreedDate` |

## Next to another source

CRV knows the inseminations, a robot's server who is in the barn. An animal that both have is one animal in the API, that
of the other source: its word goes first, and CRV has what it does not say. They are matched by the life number, or
by the animal's number for a source that has no life numbers at all (DairyPlan). Who is only at CRV, young stock mostly,
comes after them.

## What is stored

The herd as it was read, with when and of whom (the e-mail address, customer number, UBN and location): `crv/herd.json` in the folder where the program keeps its settings
(the app on a computer: `C:\Users\<you>\.config\agrigate`; Python: `%APPDATA%\agrigate`, or `~/.config/agrigate`; without a
screen: next to `farm.json`; a phone: with the app's settings). It is written after the first two lists, after every
ten cows and at the end of a round. No password or token is in it. It goes when the connection is removed.
