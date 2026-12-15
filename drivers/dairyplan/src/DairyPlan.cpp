// DairyPlan C21 (VC3 bus): which cow passes a selection gate, read along on the computer that runs
// DairyPlan. Serves "identity" (core/identity_c.h): each channel of the bus that reads a cow is a
// place, of kind gate.
//
// DairyPlan talks to its controllers through a USB serial adapter (FTDI, one channel per bus) and
// keeps those ports to itself. The host captures that adapter's USB traffic with USBPcap (link
// "usbpcap") and hands the capture in as it comes. This driver reads only what the controllers
// send (bulk IN) and never sends anything. See ../API.md for the bus and what was checked on a farm.
#include "Session.h"

namespace agrigate {
namespace {

constexpr uint32_t kPcapMagic = 0xA1B2C3D4, kPcapMagicNs = 0xA1B23C4D;   // little endian, µs / ns
constexpr uint32_t kLinkUsbPcap = 249;
constexpr size_t kGlobalHeader = 24, kRecordHeader = 16, kUsbHeader = 27;
constexpr uint8_t kBulk = 3;
constexpr size_t kFtdiStatus = 2;   // an FTDI adapter puts 2 status bytes before what it read
constexpr char kTelegram = 0x07, kEnd = 0x0D;   // a controller's telegram: BEL, digits, CR
constexpr char kIdle = 'Q';   // a controller's answer to DairyPlan's poll when it has nothing
constexpr size_t kResponderDigits = 4, kMaxTelegram = 64;
const std::string kCapture = "";   // Session::partial's key for the capture itself

uint32_t u32(const std::string& d, size_t at) {
  return (uint32_t)(uint8_t)d[at] | (uint32_t)(uint8_t)d[at + 1] << 8 | (uint32_t)(uint8_t)d[at + 2] << 16 | (uint32_t)(uint8_t)d[at + 3] << 24;
}
uint16_t u16(const std::string& d, size_t at) { return (uint16_t)((uint8_t)d[at] | (uint8_t)d[at + 1] << 8); }

/** What a controller sent on channel [id]. Its telegram being read is kept in Session::partial,
 *  from the BEL on: there is none while it says it is idle ('Q') or wants to send ('S'), or echoes
 *  what DairyPlan sends it. */
void read(Session& s, const std::string& id, const std::string& bytes) {
  std::string& t = s.partial[id];
  for (char b : bytes) {
    if (b == kIdle) s.identity.place(id, identity::kind::Gate);   // a controller: a place, also before its first cow
    if (b == kTelegram) { t = b; continue; }
    if (t.empty()) continue;
    if (b >= '0' && b <= '9' && t.size() <= kMaxTelegram) { t += b; continue; }
    const std::string digits = t.substr(1);
    t.clear();
    if (b != kEnd || digits.size() < kResponderDigits) continue;
    const unsigned long responder = std::stoul(digits.substr(0, kResponderDigits));
    if (!responder) continue;   // 0000: no cow
    identity::Place& p = s.identity.place(id, identity::kind::Gate);
    identity::Animal a;
    a.responder = std::to_string(responder);
    s.identity.identified(p, a, s.now);
    p.seen = digits;
  }
}

/** The capture: a pcap stream of USB packets (LINKTYPE_USBPCAP), in pieces as they come. */
void incoming(Session& s, const std::string& data) {
  std::string& c = s.partial[kCapture];
  const bool started = !c.empty() || s.lastHeard();
  c += data;
  if (!started) {
    if (c.size() < kGlobalHeader) return;
    const uint32_t magic = u32(c, 0);
    if ((magic != kPcapMagic && magic != kPcapMagicNs) || u32(c, 20) != kLinkUsbPcap) return c.clear();   // not USBPcap's: never heard
    c.erase(0, kGlobalHeader);
    s.heard();
  }
  size_t at = 0;
  while (c.size() - at >= kRecordHeader && c.size() - at - kRecordHeader >= u32(c, at + 8)) {
    const std::string r = c.substr(at + kRecordHeader, u32(c, at + 8));
    at += kRecordHeader + r.size();
    // USBPCAP_BUFFER_PACKET_HEADER: headerLen u16, irpId u64, status u32, function u16, info u8
    // (bit 0: from the device), bus u16, device u16, endpoint u8, transfer u8, dataLength u32
    if (r.size() < kUsbHeader) continue;
    const size_t header = u16(r, 0);
    const uint8_t endpoint = (uint8_t)r[21];
    if (!(r[16] & 1) || !(endpoint & 0x80) || (uint8_t)r[22] != kBulk || r.size() <= header + kFtdiStatus) continue;
    s.heard();
    s.identity.updated = s.now;
    const int channel = ((endpoint & 0x7F) + 1) / 2;   // FTDI: IN endpoint 0x81 is channel 1, 0x83 channel 2, ...
    read(s, std::to_string(u16(r, 19)) + "-" + std::to_string(channel), r.substr(header + kFtdiStatus));
  }
  c.erase(0, at);
}

}  // namespace

extern const Driver dairyplan = [] {
  Driver d{"dairyplan", "DairyPlan C21", {{"usbpcap"}}};
  d.identity = [](Session&) {};   // the capture tells by itself: nothing to ask
  d.incoming = incoming;
  return d;
}();

}  // namespace agrigate
