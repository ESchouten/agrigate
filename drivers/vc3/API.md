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
python farm.py vc3 \\.\USBPcap1 --follow      # which channel reads a cow? (walk one through the gate)
python farm.py vc3 \\.\USBPcap1:4 --follow    # the gate is on channel 4
```

The address is the USB root hub the adapter is on (`\\.\USBPcap1`; `USBPcap2`, `USBPcap3` when
nothing shows) and, after a `:`, the adapter's channel with the gate: channel 1 is its first
port. Which COM port that is differs per farm and does not matter here. The bus does not say what
a controller is (the parlour's recognition is on the same adapter), so without a channel every
channel that reads a cow shows as a place of an unknown kind, named `<hub>:<channel>`: that name is
the address to use from then on.

The bus gives the cow's responder number, not her number in the herd: `number` stays empty until
something that knows DairyPlan's herd is read as well (there is no driver for that yet).

## The bus

DairyPlan's setup calls it VC3: per channel a current loop, 1200 baud, to up to 16 controllers.
DairyPlan polls each controller with its address (`0x20` + station - 1), and each side echoes the
other's bytes, so what the controller sends (the adapter's bulk IN) carries all of it:

| From the controller | Meaning |
|---|---|
| `Q` | nothing to tell, to each poll |
| `S` (twice) | it wants to send |
| `0x07`, digits, `0x0D` | a telegram: digits 1-4 are the responder (`0000`: none) |
| `0x06` and 6 digits | its echo of DairyPlan's answer (`000000` for a cow that is not selected) |

An FTDI adapter has one IN endpoint per channel (`0x81`, `0x83`, ...) and puts 2 status bytes
before what it read in every USB packet.

## Checked on a real farm

15 December 2026, a rotary parlour with an Autoselect 5000, DairyPlan C21 on a 4-channel FTDI
adapter (`tests/autoselect.pcap` is two minutes of it): three cows through the gate on channel 4,
responders 245, 43 and 55, which DairyPlan showed as cows 3017, 2119 and 2732; each answered with
`000000`. Channel 3 (the parlour's recognition) only said `Q`, channels 1 and 2 (the milking
places) nothing: nobody was milking.

## Not checked

- Live on a farm's computer: the capture was played back from a file.
- Digits 5-18 of the longer telegrams (`00000000000027`, `00000000000185`): perhaps activity.
- A selected cow (an answer other than `000000`), the scale, and which way the gate sent her.
- The parlour's channels while milking: what their telegrams look like is not known.
- Adapters other than FTDI, and two adapters on one root hub (their channels would be mixed up).
