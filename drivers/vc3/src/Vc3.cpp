// GEA's VC3 bus (DairyPlan C21): which cow passes a selection gate, read along on the computer
// that runs DairyPlan. Serves "identity" (core/identity_c.h).
//
// DairyPlan talks to its controllers through a USB serial adapter (FTDI, one channel per bus) and
// keeps those ports to itself. The host captures the computer's USB traffic with USBPcap (link
// "usbpcap") and hands in each packet. This driver reads only what the controllers send and never
// sends anything.
//
// The bus does not say what a controller is, but its telegrams do: a gate's start with the cow's
// responder and are 4 or 18 digits long. Every channel that sends such a telegram is a gate,
// "<root hub>:<channel>". The other controllers on the adapter (the parlour's recognition, the
// milking places) send telegrams of another form, which are passed over.
// See ../API.md for the bus and what was checked on a farm.
#include <cstdlib>

#include "Session.h"

namespace agrigate {
namespace {

constexpr size_t kUsbHeader = 27;   // USBPcap's, before a packet's data
constexpr uint8_t kBulk = 3;
constexpr size_t kFtdiStatus = 2;   // an FTDI adapter puts 2 status bytes before what it read
constexpr char kTelegram = 0x07, kEnd = 0x0D;   // a controller's telegram: BEL, digits, CR
constexpr size_t kResponderDigits = 4, kGateShort = 4, kGateLong = 18, kMaxDigits = 64;

uint16_t u16(const std::string& d, size_t at) { return (uint16_t)((uint8_t)d[at] | (uint8_t)d[at + 1] << 8); }

/** What the controller on channel [id] sent. A telegram being read is kept in Session::partial,
 *  from its first byte on. Everything else is passed over: 'Q' (nothing to tell), 'S' (it wants
 *  to send), its echo of DairyPlan's command, and telegrams that are not a gate's. */
void read(Session& s, const std::string& id, const std::string& bytes) {
  std::string& t = s.partial[id];
  for (char b : bytes) {
    if (!t.empty() && b >= '0' && b <= '9' && t.size() <= kMaxDigits) { t += b; continue; }
    const std::string told = t;   // what this byte ends, if anything
    t = b == kTelegram ? std::string(1, b) : "";
    const size_t digits = told.empty() ? 0 : told.size() - 1;
    if (b != kEnd || (digits != kGateShort && digits != kGateLong)) continue;   // cut off, or not a gate's
    const int responder = atoi(told.substr(1, kResponderDigits).c_str());
    if (!responder) continue;   // 0000: no cow
    identity::Animal a;
    a.responder = std::to_string(responder);
    s.identity.identified(s.identity.place(id, identity::kind::Gate), a, s.now);
  }
}

/** A captured USB packet. USBPcap's header: headerLen u16, irpId u64, status u32, function u16,
 *  info u8 (bit 0: from the device), bus u16 (the root hub), device u16, endpoint u8, transfer u8,
 *  dataLength u32. */
void incoming(Session& s, const std::string& p) {
  if (p.size() < kUsbHeader) return;
  const size_t header = u16(p, 0);
  const uint8_t endpoint = (uint8_t)p[21];
  if (header < kUsbHeader || !(p[16] & 1) || !(endpoint & 0x80) || (uint8_t)p[22] != kBulk || p.size() <= header + kFtdiStatus) return;
  if (!(endpoint & 1)) return;   // FTDI: IN endpoint 0x81 is channel 1, 0x83 channel 2, ...; an even one is another device's
  s.heard();
  s.identity.updated = s.now;
  read(s, std::to_string(u16(p, 17)) + ":" + std::to_string((endpoint & 0x7F) / 2 + 1), p.substr(header + kFtdiStatus));
}

}  // namespace

extern const Driver vc3 = [] {
  Driver d{"vc3", "GEA VC3", {{"usbpcap"}}};
  d.identity = [](Session&) {};   // the capture tells by itself: nothing to ask
  d.incoming = incoming;
  return d;
}();

}  // namespace agrigate
