// GEA's VC3 bus (DairyPlan C21): which cow passes a selection gate, read along on the computer
// that runs DairyPlan. Serves "identity" (core/identity_c.h).
//
// DairyPlan talks to its controllers through a USB serial adapter (FTDI, one channel per bus) and
// keeps those ports to itself. The host captures the USB traffic with USBPcap (link "usbpcap") and
// hands the capture in as it comes. This driver reads only what the controllers send and never
// sends anything.
//
// The address is the USB root hub the adapter is on, and after a ':' the adapter's channel with
// the gate: "\\.\USBPcap1:4". The bus does not say what a controller is, so without a channel
// every channel that reads a cow is a place of an unknown kind: that is how to find the gate's.
// See ../API.md for the bus and what was checked on a farm.
#include <cstdlib>

#include "Session.h"

namespace agrigate {
namespace {

constexpr uint32_t kPcapMagic = 0xA1B2C3D4, kPcapMagicNs = 0xA1B23C4D;   // little endian, µs / ns
constexpr uint32_t kLinkUsbPcap = 249;
constexpr size_t kGlobalHeader = 24, kRecordHeader = 16, kUsbHeader = 27;
constexpr uint8_t kBulk = 3;
constexpr size_t kFtdiStatus = 2;   // an FTDI adapter puts 2 status bytes before what it read
constexpr char kTelegram = 0x07, kEnd = 0x0D;   // a controller's telegram: BEL, digits, CR
constexpr size_t kResponderDigits = 4, kMaxTelegram = 64;
const std::string kCapture = "";   // Session::partial's key for the capture itself

uint32_t u32(const std::string& d, size_t at) {
  return (uint32_t)(uint8_t)d[at] | (uint32_t)(uint8_t)d[at + 1] << 8 | (uint32_t)(uint8_t)d[at + 2] << 16 | (uint32_t)(uint8_t)d[at + 3] << 24;
}
uint16_t u16(const std::string& d, size_t at) { return (uint16_t)((uint8_t)d[at] | (uint8_t)d[at + 1] << 8); }

/** The channel the address names; 0: none. */
int gateChannel(const std::string& address) {
  const size_t colon = address.rfind(':');
  return colon == std::string::npos ? 0 : atoi(address.c_str() + colon + 1);
}

/** What the controller at place [id] sent. A telegram being read is kept in Session::partial, from
 *  its BEL on. Everything else is passed over: 'Q' (nothing to tell), 'S' (it wants to send) and
 *  its echo of what DairyPlan sends it. */
void read(Session& s, const std::string& id, const char* kind, const std::string& bytes) {
  std::string& t = s.partial[id];
  for (char b : bytes) {
    if (b == kTelegram) { t = b; continue; }
    if (t.empty()) continue;
    if (b >= '0' && b <= '9' && t.size() <= kMaxTelegram) { t += b; continue; }
    const int responder = b == kEnd && t.size() > kResponderDigits ? atoi(t.substr(1, kResponderDigits).c_str()) : 0;
    t.clear();
    if (!responder) continue;   // cut off, or 0000: no cow
    identity::Animal a;
    a.responder = std::to_string(responder);
    s.identity.identified(s.identity.place(id, kind), a, s.now);
  }
}

/** The capture: a pcap stream of USB packets as USBPcap writes them, in pieces as they come. */
void incoming(Session& s, const std::string& data) {
  const int gate = gateChannel(s.address);
  std::string& c = s.partial[kCapture];
  c += data;
  if (!s.lastHeard()) {   // the stream's own header first
    if (c.size() < kGlobalHeader) return;
    const uint32_t magic = u32(c, 0);
    if ((magic != kPcapMagic && magic != kPcapMagicNs) || u32(c, 20) != kLinkUsbPcap) return c.clear();   // not USBPcap's
    c.erase(0, kGlobalHeader);
    s.heard();
    if (gate) s.identity.place(s.address, identity::kind::Gate);   // a place from the start, also before its first cow
  }
  size_t at = 0;
  while (c.size() - at >= kRecordHeader && c.size() - at - kRecordHeader >= u32(c, at + 8)) {
    const std::string r = c.substr(at + kRecordHeader, u32(c, at + 8));
    at += kRecordHeader + r.size();
    // USBPcap's packet header: headerLen u16, irpId u64, status u32, function u16, info u8 (bit 0:
    // from the device), bus u16, device u16, endpoint u8, transfer u8, dataLength u32
    if (r.size() < kUsbHeader) continue;
    const size_t header = u16(r, 0);
    const uint8_t endpoint = (uint8_t)r[21];
    if (!(r[16] & 1) || !(endpoint & 0x80) || (uint8_t)r[22] != kBulk || r.size() <= header + kFtdiStatus) continue;
    const int channel = ((endpoint & 0x7F) + 1) / 2;   // FTDI: IN endpoint 0x81 is channel 1, 0x83 channel 2, ...
    if (gate && channel != gate) continue;
    s.heard();
    s.identity.updated = s.now;
    const std::string bytes = r.substr(header + kFtdiStatus);
    if (gate) read(s, s.address, identity::kind::Gate, bytes);
    else read(s, s.address + ":" + std::to_string(channel), identity::kind::Unknown, bytes);
  }
  c.erase(0, at);
}

}  // namespace

extern const Driver vc3 = [] {
  Driver d{"vc3", "GEA VC3", {{"usbpcap"}}};
  d.identity = [](Session&) {};   // the capture tells by itself: nothing to ask
  d.incoming = incoming;
  return d;
}();

}  // namespace agrigate
