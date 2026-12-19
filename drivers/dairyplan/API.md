# GEA DairyPlan C21's herd

Which cow carries which responder, with her number, name and group, read from DairyPlan C21's own
data file on the computer that runs it. It is what gives the cows at a GEA selection gate
([`vc3`](../vc3/API.md), which only reads responders) their number. DairyPlan C21 has no API of
its own for this. The file is only read, never written.

Experimental: the file's layout is not documented by GEA. Maurice worked it out on one farm's
file; the driver refuses any file that does not look exactly like that one.

## On the farm

On DairyPlan's computer (Windows), as an administrator:

```bash
python farm.py dairyplan                        # the herd
python farm.py vc3 --follow --herd dairyplan    # the gate's cows by number and name
```

The file is `DpDairy.dat`, looked for in `\DairyPln` on every drive. If it is somewhere else, give
the file or its folder as the address: `python farm.py dairyplan D:\Stal`.

DairyPlan has the file open all the time, so it is never opened here. Windows copies it from a
snapshot of the drive (`esentutl /y /vss`, part of Windows), the copy is read and thrown away.
That takes an administrator and a drive of the computer itself, not a network share. The farm
service reads it again once an hour: a new cow, or a responder moved to another cow, is known by
then.

## The file

All numbers little-endian.

| Where | What |
|---|---|
| header, 4 | format, u32: `7` |
| header, 8 and 10 | number of tables, u16 each: the farm's, then those every cow has |
| header, 12 and 16 | where the cows start, and the size of one cow's block, u32 each |
| from 40, 24 bytes per table | record size, records, offset, id, version (u32 each) and 4 bytes more; for a cow's table the offset is into her block |

After the farm's tables come the cows, one block each; the first block is no cow, and the file
ends with the last block. A cow's own record is table `200` (version `1`, 872 bytes):

| In the record | What |
|---|---|
| 0 | cow number, u32; `0`: an empty place |
| 4 | group, u32 |
| 8 | responder, u32; `0`: none |
| 16 | reproduction status, u16: `0` open, `4` and `7` inseminated, `5` pregnant; given as it is in `reproductionRaw` |
| 20 | the day she left the farm, u16; `0`: she is there. Cows that left are not given |
| 28 | inseminations, u32 |
| 104 | name, 32 bytes, Latin-1, ended by a 0 |

Not given, as the file's place for it is not known: life number, birth date, lactation, days in
milk, calving and insemination dates (`production` is `unknown`).

## Checked on a real farm

December 2026, the farm of the [gate's capture](../vc3/API.md): Maurice's reader, whose layout
this driver follows, was run on that farm's file. The responders 245, 43 and 55 read at the gate
are cows 3017, 2119 and 2732 in DairyPlan.

## Not checked

- This driver on a real file: no farm's file is in the repository, so the tests make one up from
  the layout above. The snapshot copy was run by Maurice's own reader on the farm, not by this one.
- What the reproduction statuses mean, beyond what was seen on that farm, and whether the
  inseminations count is of this lactation.
- Other versions of DairyPlan (another format, another version or size of table 200): refused.
- `DpNet.dat`, next to it, names what is on each of DairyPlan's ports (`Gate 1`, `ExId 1`,
  `Meter 1`): it could say which channel the gate is on. Not used: the gate is found as cows pass.
