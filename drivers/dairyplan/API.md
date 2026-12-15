# DairyPlan C21 (VC3 bus)

Which cow passes a selection gate (an Autoselect 5000), read along on the computer that runs
DairyPlan C21. DairyPlan keeps its serial ports to itself, so nothing else can open them; this
driver does not try. It reads the USB traffic of DairyPlan's USB serial adapter instead, with
[USBPcap](https://desowin.org/usbpcap/), and never sends anything.

## On the farm

On DairyPlan's computer (Windows), once: install USBPcap (reboot after) and Python, then
`pip install -e python`. As an administrator:

```bash
python farm.py dairyplan \\.\USBPcap1 --follow
```

`\\.\USBPcap1` is a USB root hub; try `USBPcap2`, `USBPcap3` when nothing shows. Every channel of
the adapter whose controller answers is a place, `<USB device>-<channel>`: channel 1 is the
adapter's first port, and so on. On the farm it was checked on, DairyPlan's setup listed COM8 to
COM11 and the gate (COM11, "Selectie/Weegschaal") was channel 4.

The bus gives the cow's responder number, not her number in the herd. A source that knows the
herd (in the farm service) adds the number; otherwise the responder is all there is.

## The bus

DairyPlan's setup calls it VC3: per channel a current loop, 1200 baud, to up to 16 controllers.
DairyPlan polls each controller with its address (`0x20` + station - 1) and every byte it sends
or is sent is echoed back, so the controller's side (bulk IN) carries all of it:

| From the controller | Meaning |
|---|---|
| `Q` | idle, to each poll |
| `S` (twice) | it wants to send |
| `0x07`, digits (each echoed by DairyPlan), `0x0D` | a telegram: digits 1-4 are the responder (`0000`: none) |
| `0x06` and 6 digits | DairyPlan's answer, echoed (`000000` for a cow that is not selected) |

An FTDI adapter puts 2 status bytes before what it read in every USB packet; the driver drops them.

## Checked on a real farm

15 December 2026, a rotary parlour with an Autoselect 5000, DairyPlan C21 on a 4-channel FTDI
adapter, 4 minutes (`tests/autoselect.pcap` is the part around the cows): three cows through
the gate, responders 245, 43 and 55, which DairyPlan showed as cows 3017, 2119 and 2732; each
answered with `000000`. The recognition channel (3) only said `Q`, the milking places' channels
(1, 2) nothing: the parlour was not milking.

## Not checked

- Live from USBPcapCMD (the capture above was taken with Wireshark and played back).
- Digits 5-18 of the longer telegrams (`00000000000027`, `00000000000185`): perhaps activity.
- A selected cow (DairyPlan's answer not `000000`), the scale, and which way the gate sent her.
- The parlour's recognition and milking places while milking; they would show up as places too.
- Adapters other than FTDI.
