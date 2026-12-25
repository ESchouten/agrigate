# GEA's VC3 bus (DairyPlan C21)

Which cow passes a selection gate (an Autoselect 5000), read along on the computer that runs
DairyPlan C21. DairyPlan keeps its serial ports to itself, so nothing else can open them; this
driver does not try. It reads the USB traffic of DairyPlan's USB serial adapter instead, with
[USBPcap](https://desowin.org/usbpcap/), and never sends anything. A computer that reaches its
controllers another way (a serial card inside it, a DMS 21 GateWay on the network) cannot be read
like this.

## On the farm

On DairyPlan's computer (Windows), once: install USBPcap (restart after) and Python, then
`pip install -e python`. As an administrator:

```bash
agrigate follow vc3
```

Nothing has to be set. Every USB root hub is read, and every channel of the adapter that a gate
is on shows up as a place, `<root hub>:<channel>` (`1:4`: hub 1, the adapter's fourth port), from
its first cow on. Which COM port that is differs per farm and does not matter here. A cow that is
identified there is told as gone out too (`visitEnded`), at the same moment: she walks through.

The bus does not say what a controller is, and the parlour's recognition and the milking places
are on the same adapter. A gate is known by its telegrams: they start with the cow's responder
and are 4 or 18 digits long. The other controllers' telegrams have another form and are passed
over, so only cows at a gate are told. The source's log has the first of each other form on a channel, and every
telegram without a responder (`0000`): probably a cow the gate did not recognise.

The bus gives the cow's responder number, not her number in the herd. DairyPlan's own herd has
it: [`dairyplan`](../dairyplan/API.md). `agrigate follow vc3 dairyplan` shows the
cows by number and name, and Agrigate fills them in when both are among its sources.

## The bus

DairyPlan's setup calls it VC3: per channel a current loop, 1200 baud, to up to 16 controllers.
DairyPlan polls each controller with its address (`0x20` + station - 1), and each side echoes the
other's bytes, so what the controller sends (the adapter's bulk IN) carries all of it:

| From the controller | Meaning |
|---|---|
| `Q` | nothing to tell, to each poll |
| `S` (twice) | it wants to send; DairyPlan then sends `0x07` and `0x0D` to let it |
| `0x07`, digits, `0x0D` | a telegram, see below |
| `0x06` and 6 digits | its echo of a command from DairyPlan, which DairyPlan announces with `C` |

| Telegram of | Digits | |
|---|---|---|
| a gate | 4 or 18 | responder (4, `0000`: none); in the long one 14 more, the last three a number of the cow's own |
| the parlour's recognition | 8 or 20 | milking place (2), responder (4), 2 digits that repeat the start of DairyPlan's last command; in the long one 12 more, ending in that same number of the cow's |
| a milking place | 40 characters, digits and letters | not read |

The short telegrams are of cows whose responder has no such number (perhaps: no activity meter).
The number was the same or a few higher when a cow passed the gate a quarter of an hour after
she was read in the parlour.

An FTDI adapter has one IN endpoint per channel (`0x81`, `0x83`, ...) and puts 2 status bytes
before what it read in every USB packet. Other devices on the hub (a USB disk) answer on even
endpoints and are passed over.

## Checked on a real farm

15 December 2026, a rotary parlour with an Autoselect 5000, DairyPlan C21 on a 4-channel FTDI
adapter (`tests/autoselect.pcap` is the parts of it around the cows): three cows through the gate
on channel 4, responders 245, 43 and 55, which DairyPlan showed as cows 3017, 2119 and 2732; each
answered with the command `000000`. Channel 3 (the parlour's recognition) only said `Q`, channels
1 and 2 (the milking places) nothing: nobody was milking.

19 December 2026, the same farm: read live from USBPcapCMD on DairyPlan's computer. USBPcapCMD
hands on what it captured only when its buffer is full, so it is run with its smallest (`-b 4096`):
with the default a cow showed up long after she passed.

20 December 2026, the same farm, half an hour while milking (`tests/milking.pcap` is a minute of
it, around three cows at the gate and three in the parlour): 47 cows through the gate, 46 into the
parlour. DairyPlan answered every telegram of the parlour's recognition with a command (`590000`,
`470000`, ...) but only 9 of the gate's 47 (`000000`), so a command does not tell a gate from
another controller; the telegram's form does. Cows read in the parlour came through the gate with
the same responder some 17 minutes later.

## Not checked

- Another farm: that a gate's telegrams are 4 or 18 digits and no other controller's are rests
  on this one farm's adapter.
- What the cow's own number at the end of the long telegrams is (perhaps activity), and what
  DairyPlan's commands mean.
- A selected cow (a gate command other than `000000`), the scale, and which way the gate sent her.
- Adapters other than FTDI.
- The parlour's recognition is understood but not told: which cow is at which milking place would
  be a place per milking place.
