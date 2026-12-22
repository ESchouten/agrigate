// Astronaut milking robots: which cow is in the robot's box, from the robot's own messages (LFW).
//
// The robot's own computer runs a proxy on UDP port 6000 that hands every internal LFW message to the
// clients registered with it (the farm software T4C registers the same way). This driver registers,
// renews that every 2 s and reads four messages: "cow number and name" (the robot has read a cow's
// responder), "start milking", "visit end" (the robot lets the cow out) and the record of a visit
// without milking (a refusal). It never sends an LFW message itself.
// See ../API.md for the format and what was checked on real robots.
#include "Bytes.h"
#include "Source.h"

namespace agrigate {
namespace {

constexpr uint32_t kMagicMessage = 0xD156;    // a message the proxy hands on
constexpr uint32_t kMagicClient = 0xD157;     // a client (de)registering
constexpr uint32_t kCowNumberName = 0x116;    // MSG_REQUEST_COW_NR_NAME: responder, cow number, name
constexpr uint32_t kStartMilking = 0x002;     // the cups go on (data: the teat positions)
constexpr uint32_t kVisitEnd = 0x402;         // data[0] 1: milking done, the cow may leave (~8 s after the cups are off); 0 ~30 s later
constexpr uint32_t kDbRecord = 0x3F7;         // MSG_DB_COLINFO: a record for the farm software: u16 table at data[6], u32 responder at data[8]
constexpr uint32_t kRefusalTable = 18;        // a visit without milking
constexpr uint32_t kResponderMax = 100000000;
constexpr int64_t kSecondWordMs = 60000;      // a visit end's 0 comes within this time of its 1
constexpr int64_t kRenewMs = 2000;

std::string registration(bool on) {
  std::string p(4 + 2 + 22, '\0');
  p[0] = (char)(kMagicClient & 0xFF);
  p[1] = (char)(kMagicClient >> 8 & 0xFF);
  p[4] = on ? 1 : 0;
  p.replace(6, 8, "agrigate");   // how the proxy lists this client (22 bytes at most)
  return p;
}

/** UTF-16LE up to the first NUL, as UTF-8. */
std::string text(const std::string& d, size_t from) {
  std::string o;
  for (size_t i = from; i + 1 < d.size(); i += 2) {
    unsigned c = u16(d, i);
    if (!c) break;
    if (c >= 0xD800 && c < 0xDC00 && i + 3 < d.size()) {   // a pair
      const unsigned low = u16(d, i + 2);
      if (low >= 0xDC00 && low < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00); i += 2; }
    }
    utf8(o, c);
  }
  while (!o.empty() && o.back() == ' ') o.pop_back();
  return o;
}

class Astronaut : public LineSource {
 public:
  Astronaut(const Driver& driver, const Settings& settings) : LineSource(driver, settings) {
    box_ = &places.at(settings.address, Kind::MilkingRobot);   // the robot is there from the start, also while it says nothing
  }
  bool isMachine() const override { return true; }

 private:
  Json line() override {
    const size_t colon = settings.address.find(':');
    return Json::object({{"kind", "udp"}, {"host", settings.address.substr(0, colon)},
                         {"port", colon == std::string::npos ? driver.port : atoi(settings.address.c_str() + colon + 1)}});
  }
  void connected() override { registered_ = 0; }
  void goodbye() override { sendBytes(registration(false)); }

  void tick() override {
    places.settle(now);
    if (!open() || !due(registered_ + kRenewMs)) return;
    sendBytes(registration(true));
    registered_ = now;
  }

  void incoming(const std::string& d) override {
    // <u32 magic 0xD156> <u16 message> <u16 destination> <u16 sender> <u16 length> data
    if (d.size() < 12 || u32(d, 0) != kMagicMessage) return;
    heard();
    const uint32_t id = u16(d, 4), length = u16(d, 10);
    if (d.size() < 12u + length) return;
    const std::string data = d.substr(12, length);
    if (id == kStartMilking && length >= 38) return places.visitStarted(*box_, now);
    if (id == kVisitEnd && length >= 1) {
      // 1: done, the cow may leave. The 0 that follows only ends a milking whose 1 never arrived.
      if (data[0] == 1 || (box_->visitSince && now - box_->lastEnd > kSecondWordMs)) places.visitEnded(*box_, now);
      return;
    }
    if (id == kDbRecord && length >= 12 && u16(data, 6) == kRefusalTable) {
      const uint32_t responder = u32(data, 8);
      if (responder && responder < kResponderMax) places.refused(*box_, std::to_string(responder), now);
      return;
    }
    if (id != kCowNumberName || length < 12) return;
    const uint32_t responder = u32(data, 0), number = u32(data, 4);
    const std::string name = text(data, 8);
    if (name.empty() || !responder || responder >= kResponderMax) return;   // not a cow
    places.identified(*box_, {std::to_string(number), name, std::to_string(responder)}, now);
  }

  Place* box_;
  int64_t registered_ = 0;
};

}  // namespace

extern const Driver astronaut{"astronaut", "Lely Astronaut", {Presence}, "udp", 6000, "none", false, make<Astronaut>};

}  // namespace agrigate
