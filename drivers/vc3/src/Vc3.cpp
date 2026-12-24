// GEA's VC3 bus (DairyPlan C21): which cow passes a selection gate, read along on the computer
// that runs DairyPlan.
//
// DairyPlan talks to its controllers through a USB serial adapter (FTDI, one channel per bus) and
// keeps those ports to itself. The host captures the computer's USB traffic with USBPcap and hands
// in each packet. This driver reads only what the controllers send and never sends anything.
//
// The bus does not say what a controller is, but its telegrams do: a gate's start with the cow's
// responder and are 4 or 18 digits long. Every channel that sends such a telegram is a gate,
// "<root hub>:<channel>". The other controllers on the adapter (the parlour's recognition, the
// milking places) send telegrams of another form, which are passed over.
// See ../API.md for the bus and what was checked on a farm.
#include <map>
#include <set>

#include "Bytes.h"
#include "Source.h"

namespace agrigate {
namespace {

constexpr size_t kUsbHeader = 27;   // USBPcap's, before a packet's data
constexpr uint8_t kBulk = 3;
constexpr size_t kFtdiStatus = 2;   // an FTDI adapter puts 2 status bytes before what it read
constexpr char kTelegram = 0x07, kEnd = 0x0D;   // a controller's telegram: BEL, digits, CR
constexpr size_t kResponderDigits = 4, kGateShort = 4, kGateLong = 18, kMaxDigits = 64;

class Vc3 : public LineSource {
 public:
  using LineSource::LineSource;

 private:
  Json line() override { return Json::object({{"kind", "usbpcap"}, {"hub", known(settings.address)}}); }

  /** A captured USB packet. USBPcap's header: headerLen u16, irpId u64, status u32, function u16,
   *  info u8 (bit 0: from the device), bus u16 (the root hub), device u16, endpoint u8, transfer u8,
   *  dataLength u32. */
  void incoming(const std::string& p) override {
    if (p.size() < kUsbHeader) return;
    const size_t header = u16(p, 0);
    const uint8_t endpoint = (uint8_t)p[21];
    if (header < kUsbHeader || !(p[16] & 1) || !(endpoint & 0x80) || (uint8_t)p[22] != kBulk || p.size() <= header + kFtdiStatus) return;
    if (!(endpoint & 1)) return;   // FTDI: IN endpoint 0x81 is channel 1, 0x83 channel 2, ...; an even one is another device's
    heard();
    read(std::to_string(u16(p, 17)) + ":" + std::to_string((endpoint & 0x7F) / 2 + 1), p.substr(header + kFtdiStatus));
  }

  /** What the controller on [channel] sent. Everything but a gate's telegram is passed over: 'Q'
   *  (nothing to tell), 'S' (it wants to send), its echo of DairyPlan's command, other telegrams. */
  void read(const std::string& channel, const std::string& bytes) {
    std::string& t = telegrams_[channel];
    for (char b : bytes) {
      if (!t.empty() && b >= '0' && b <= '9' && t.size() <= kMaxDigits) { t += b; continue; }
      const std::string told = t;   // what this byte ends, if anything
      t = b == kTelegram ? std::string(1, b) : "";
      const size_t digits = told.empty() ? 0 : told.size() - 1;
      if (b != kEnd || !digits) continue;   // cut off
      if (digits != kGateShort && digits != kGateLong) {   // not a gate's: said once, for a farm where that is not so
        if (passed_.insert(channel + " " + std::to_string(digits)).second) note(channel + ": telegrams of " + std::to_string(digits) + " digits, not a gate's (" + told.substr(1) + ")");
        continue;
      }
      const int responder = atoi(told.substr(1, kResponderDigits).c_str());
      if (responder) places.identified(places.at(channel, Kind::Gate), {"", "", std::to_string(responder)}, now);
      else note(channel + ": a telegram without a responder (" + told.substr(1) + ")");
    }
  }

  std::map<std::string, std::string> telegrams_;   // per channel: the one being read, from its first byte on
  std::set<std::string> passed_;   // the channels and lengths of those passed over
};

}  // namespace

extern const Driver vc3{"vc3", "GEA VC3", {Presence}, "usbpcap", 0, "none", Kind::Unknown, false, make<Vc3>};

}  // namespace agrigate
