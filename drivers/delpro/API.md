# DeLaval DelPro driver

Reads what a DeLaval DelPro FarmManager server knows: its VMS milking robots, which cow is in each
of them, and the herd. Link: `http`, port 28080 of the computer that runs DelPro (`192.168.168.168`,
say, on the farm network). The driver is `src/Delpro.cpp`.

Experimental: this is the gateway that the robots themselves get the herd from. DeLaval does not
document it and can change it with any version. The driver was worked out and tried on one farm.

It only reads: of the gateway's calls it uses `GetData`, and no other.

## On the farm

```bash
agrigate show delpro://192.168.168.168          # the robots and the herd
agrigate follow delpro://192.168.168.168        # which cow is in which robot, as it happens
```

There is no login to give: the gateway lets a program in as it does a robot, as the user `Vms` without a
password.

## A question

SOAP over plain HTTP, `POST /GatewaySoapService` with the header
`SOAPAction: "http://tempuri.org/IGatewayService/GetData"`. What is asked is XML, as a text in `xmlData`:

```xml
<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/"><s:Body>
  <GetData xmlns="http://tempuri.org/">
    <clientId>(a UUID)</clientId><user>Vms</user><password></password>
    <xmlData>&lt;?xml version="1.0"?&gt;&lt;requestData&gt;...&lt;/requestData&gt;</xmlData>
  </GetData>
</s:Body></s:Envelope>
```

```xml
<requestData><object name="Animal">
  <property name="Number"/><property name="Name"/>
  <where><in name="ObjectGuid"><value>(a UUID)</value></in></where>
</object></requestData>
```

The answer has the objects in the same way, as a text in `GetDataResult`: `<ddmData>`, or `<Error>` with
a `<message>`. The gateway tells its clients apart by `clientId`. Agrigate makes one of its own each time
it starts, so it never takes the place of a robot.

## Milking robots

`MilkingDevice`: `ObjectId` (the id), `Name`. Those that are `Active` and of the `DeviceType` `MS`, or of an
`ObjectType` that begins with `Vms`; others are left out, and named once in the source's log. No state,
alarms or figures yet: a robot is `working` while it milks a cow, and `unknown` otherwise.

## Which cow is in a robot

Every 5 seconds the driver asks for the `DataNotification`s after the last one it knows
(`<lastKnownNotification>`; the answer's `LastNotification` has the next). The first time it only learns
where they are, so nothing old is told. They say only which objects are new or changed. Those of the type
`DeviceEvent` whose `ParentId` is a robot are then asked for, and the cows in them that are not
known yet, at most 50 at a time:

| `DeviceEventId` | What | Told as |
|---|---|---|
| `10001` | A cow came in | `identified` |
| `1010001` | The milking started | `visitStarted` |
| `10002` | She left | `visitEnded`; without an animal when she was not milked |

Any other is named once in the source's log. The times are the server's own (`EventDateTime`, UTC). When
the server was away, what happened meanwhile is told afterwards; when it no longer knows the last
notification, it goes on from now.

## The herd

`Animal`, all of them in one question; not those with `IsExited`, nor number `0` ("Unknown", for a cow that
DelPro does not know).

| Agrigate | DelPro |
|---|---|
| `id`, `number`, `name`, `responder`, `group` | `ObjectGuid`, `Number`, `Name`, `TransponderID`, `Group` |
| `birthDate`, `dryOffDate`, `expectedCalving` | `BirthDate`, `LastDryOffDate`, `ExpectedCalvingDate` (of a pregnant cow) |
| `lactation`, `calvingDate` | `LactationNumber`, `LastLactationChangeDate` |
| `inseminations`, `heats` | the last one: `LastInseminationDate`, `LastHeatDate` |
| `production` | `dry` with the `ReproductionStatus` `Dry` or with `IsDryingOff`; else by the lactation: `young` with 0, `milking` with more |
| `reproduction` | `ReproductionStatus`: `Open`, `Fresh`, `Heifer` and `Calf` are `open`, `Bred` and `Inseminated` `inseminated`, `Pregnant`, `DoNotBreed`; `Dry` is `pregnant` when a calving is expected |

The day counts are counted by the driver. A date that is not known is in the year 1 or 1754, and a day is
given as the moment it starts on the farm, in UTC and with a few milliseconds more.

`BirthDate`, `LastDryOffDate` and `IsDryingOff` are the ones that a robot does not ask for itself. A server
that does not know one of them says so by its name; it is then left out.

Not read: the life number (its name in DelPro is not known), earlier inseminations and calvings.

## Checked on a real farm

December 2026, one farm with one VMS V300: the robot, the herd, and cows that came in, were milked and left.
The driver was tidied up after that. It asks in the same form, but as it is now it was only tried against a
simulated gateway.

Not checked yet:

- a cow that is refused: which `DeviceEventId` that is (it will be in the source's log);
- whether `IsDryingOff` is also true for a cow that is still milked, in the days before she is dry;
- more than one robot, an older VMS, a milking parlour, another version of DelPro;
- a server that was away for long.
