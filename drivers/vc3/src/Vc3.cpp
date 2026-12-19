// GEA's VC3 bus (DairyPlan C21): which cow passes a selection gate, read along on the computer
// that runs DairyPlan. Serves "identity" (core/identity_c.h).
//
// DairyPlan talks to its controllers through a USB serial adapter (FTDI, one channel per bus) and
// keeps those ports to itself. The host captures the computer's USB traffic with USBPcap (link
// "usbpcap") and hands in each packet. This driver reads only what the controllers send and never
// sends anything.
//
// Every channel that reads a cow is a place, "<root hub>:<channel>". The bus does not say what a
// controller is: a channel is taken for a gate once DairyPlan answers its cow with a command, and
// is of an unknown kind until then. An address that ends in ":<channel>" ("\\.\USBPcap1:4") says
// where the gate is: then only that channel is read, as a gate from the start.
// See ../API.md for the bus and what was checked on a farm.
#include <cstdlib>

#include "Session.h"

namespace agrigate {
namespace {

constexpr size_t kUsbHeader = 27;   // USBPcap's, before a packet's data
constexpr uint8_t kBulk = 3;
constexpr size_t kFtdiStatus = 2;   // an FTDI adapter puts 2 status bytes before what it read
constexpr char kTelegram = 0x07, kEnd = 0x0D;   // a controller's telegram: BEL, digits, CR
constexpr char kAnswer = 0x06;                  // DairyPlan's command for the cow, echoed: ACK, 6 digits
constexpr size_t kResponderDigits = 4, kAnswerDigits = 6, kMaxDigits = 64;

uint16_t u16(const std::string& d, size_t at) { return (uint16_t)((uint8_t)d[at] | (uint8_t)d[at + 1] << 8); }

/** The channel the address says the gate is on; 0: it does not say. */
int givenChannel(const std::string& address) {
  const size_t colon = address.rfind(':');
  return colon == std::string::npos ? 0 : atoi(address.c_str() + colon + 1);
}

/** What the controller on channel [id] sent. A telegram or an answer being read is kept in
 *  Session::partial, from its first byte on. Everything else is passed over: 'Q' (nothing to
 *  tell), 'S' (it wants to send). */
void read(Session& s, const std::string& id, const char* kind, const std::string& bytes) {
  std::string& t = s.partial[id];
  for (char b : bytes) {
    if (!t.empty() && b >= '0' && b <= '9' && t.size() <= kMaxDigits) { t += b; continue; }
    const std::string told = t;   // what this byte ends, if anything
    t = b == kTelegram || b == kAnswer ? std::string(1, b) : "";
    if (told.empty()) continue;
    if (told[0] == kAnswer) {   // DairyPlan answered the cow with a command: taken for a gate (../API.md)
      if (told.size() == 1 + kAnswerDigits)
        for (identity::Place& p : s.identity.places)
          if (p.id == id) p.kind = identity::kind::Gate;
      continue;
    }
    const int responder = b == kEnd && told.size() > kResponderDigits ? atoi(told.substr(1, kResponderDigits).c_str()) : 0;
    if (!responder) continue;   // cut off, or 0000: no cow
    identity::Animal a;
    a.responder = std::to_string(responder);
    s.identity.identified(s.identity.place(id, kind), a, s.now);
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
  const int channel = ((endpoint & 0x7F) + 1) / 2;   // FTDI: IN endpoint 0x81 is channel 1, 0x83 channel 2, ...
  const int given = givenChannel(s.address);
  if (given && channel != given) return;
  s.heard();
  s.identity.updated = s.now;
  const std::string id = std::to_string(u16(p, 17)) + ":" + std::to_string(channel);
  if (given) s.identity.place(id, identity::kind::Gate);   // a place from the start, also before its first cow
  read(s, id, given ? identity::kind::Gate : identity::kind::Unknown, p.substr(header + kFtdiStatus));
}

}  // namespace

extern const Driver vc3 = [] {
  Driver d{"vc3", "GEA VC3", {{"usbpcap"}}};
  d.identity = [](Session&) {};   // the capture tells by itself: nothing to ask
  d.incoming = incoming;
  return d;
}();

}  // namespace agrigate
