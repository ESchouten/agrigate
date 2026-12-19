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
python farm.py vc3 --follow
```

Nothing has to be set. Every USB root hub is read, and every channel of the adapter that reads a
cow shows up as a place, `<root hub>:<channel>` (`1:4`: hub 1, the adapter's fourth port). Which COM
port that is differs per farm and does not matter here.

The bus does not say what a controller is; the parlour's recognition is on the same adapter. A
channel is taken for a gate once DairyPlan answers a cow there with a command, which it did after
every cow at the gate; until then (its first cow) its kind is `unknown`. To say it instead, give
the channel in the address: `python farm.py vc3 :4` reads only channel 4, as a gate from the
start, and `\\.\USBPcap1:4` only that root hub as well.

The bus gives the cow's responder number, not her number in the herd. DairyPlan's own herd has
it: [`dairyplan`](../dairyplan/API.md). `python farm.py vc3 --follow --herd dairyplan` shows the
cows by number and name, and the farm service fills them in when both are among its sources.

## The bus

DairyPlan's setup calls it VC3: per channel a current loop, 1200 baud, to up to 16 controllers.
DairyPlan polls each controller with its address (`0x20` + station - 1), and each side echoes the
other's bytes, so what the controller sends (the adapter's bulk IN) carries all of it:

| From the controller | Meaning |
|---|---|
| `Q` | nothing to tell, to each poll |
| `S` (twice) | it wants to send; DairyPlan then sends `0x07` and `0x0D` to let it |
| `0x07`, digits, `0x0D` | a telegram: digits 1-4 are the responder (`0000`: none) |
| `0x06` and 6 digits | its echo of DairyPlan's command for that cow (`000000` when she is not selected), which DairyPlan announces with `C` |

An FTDI adapter has one IN endpoint per channel (`0x81`, `0x83`, ...) and puts 2 status bytes
before what it read in every USB packet.

## Checked on a real farm

15 December 2026, a rotary parlour with an Autoselect 5000, DairyPlan C21 on a 4-channel FTDI
adapter (`tests/autoselect.pcap` is the parts of it around the cows): three cows through the gate
on channel 4, responders 245, 43 and 55, which DairyPlan showed as cows 3017, 2119 and 2732; each
answered with the command `000000`. Channel 3 (the parlour's recognition) only said `Q`, channels
1 and 2 (the milking places) nothing: nobody was milking.

19 December 2026, the same farm: read live from USBPcapCMD on DairyPlan's computer. USBPcapCMD
hands on what it captured only when its buffer is full, so it is run with its smallest (`-b 4096`):
with the default a cow showed up long after she passed.

## Not checked

- That only a gate gets a command for its cow: nobody was milking, so what DairyPlan sends the
  parlour's recognition after a cow is not known, nor what its telegrams look like.
- Digits 5-18 of the longer telegrams (`00000000000027`, `00000000000185`): perhaps activity.
- A selected cow (a command other than `000000`), the scale, and which way the gate sent her.
- Adapters other than FTDI.
