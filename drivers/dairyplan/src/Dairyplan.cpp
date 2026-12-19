// GEA DairyPlan C21's herd: which cow carries which responder, her number, name and group, read
// from DairyPlan's own data file on the computer that runs it. Serves "cow" (core/cow_c.h).
//
// DairyPlan keeps its herd in DpDairy.dat (link "file"): the host hands in a copy of it at every
// read. The file is only read, never written. Its layout is not documented; what is used of it,
// and what was checked, is in ../API.md. A file that does not look exactly like the one this was
// worked out on is refused, rather than read wrongly.
#include "Session.h"

namespace agrigate {
namespace {

constexpr uint32_t kFormat = 7;
constexpr size_t kDirectory = 0x28, kEntry = 24;   // after the header: one entry per table
constexpr uint32_t kCowTable = 200, kCowTableVersion = 1, kCowRecord = 872;
// in a cow's record
constexpr size_t kNumber = 0x00, kGroup = 0x04, kResponder = 0x08, kStatus = 0x10, kLeft = 0x14, kInseminations = 0x1C, kName = 0x68, kNameSize = 32;

uint32_t u16(const std::string& d, size_t at) { return (uint8_t)d[at] | (uint8_t)d[at + 1] << 8; }
uint32_t u32(const std::string& d, size_t at) { return u16(d, at) | u16(d, at + 2) << 16; }

/** A text of the file (Latin-1, ended by a 0) as UTF-8. */
std::string textAt(const std::string& d, size_t at, size_t size) {
  std::string o;
  for (size_t i = at; i < at + size && d[i]; i++) {
    const uint8_t c = (uint8_t)d[i];
    if (c < 0x80) { o += (char)c; continue; }
    o += (char)(0xC0 | c >> 6);
    o += (char)(0x80 | (c & 0x3F));
  }
  while (!o.empty() && o.back() == ' ') o.pop_back();
  return o;
}

const char* reproduction(uint32_t status) {
  switch (status) {
    case 0: return cow::reproduction::Open;
    case 4: case 7: return cow::reproduction::Inseminated;
    case 5: return cow::reproduction::Pregnant;
    default: return cow::reproduction::Unknown;
  }
}

/** The file's content. Header: format u32 at 4, the number of tables u16 at 8 (the farm's) and at
 *  10 (per cow), where the cows start u32 at 12 and the size of one cow's block u32 at 16. Per
 *  table: record size, records, offset (per cow: in her block), id, version, all u32. The first
 *  block is no cow. */
void incoming(Session& s, const std::string& d) {
  const auto refuse = [&s](const std::string& why) { s.fail(SESSION_UNEXPECTED, "not a DpDairy.dat this driver knows: " + why); };
  if (d.size() < kDirectory || u32(d, 4) != kFormat) return refuse("format " + (d.size() < kDirectory ? "?" : std::to_string(u32(d, 4))));
  const size_t farmTables = u16(d, 8), tables = farmTables + u16(d, 10), cows = u32(d, 12), block = u32(d, 16);
  if (kDirectory + tables * kEntry > cows || cows > d.size() || !block || (d.size() - cows) % block) return refuse("its size does not fit its header");
  size_t record = block;   // where a cow's record starts in her block
  for (size_t t = farmTables; t < tables; t++) {
    const size_t e = kDirectory + t * kEntry;
    if (u32(d, e + 12) != kCowTable) continue;
    if (u32(d, e) != kCowRecord || u32(d, e + 4) != 1 || u32(d, e + 16) != kCowTableVersion) return refuse("another version of the cow table");
    record = u32(d, e + 8);
  }
  if (block < kCowRecord || record > block - kCowRecord) return refuse("no cow table");
  std::vector<cow::Animal> herd;
  for (size_t at = cows + block + record; at < d.size(); at += block) {
    if (!u32(d, at + kNumber) || u16(d, at + kLeft)) continue;   // an empty place; a cow that left the farm
    cow::Animal a;
    a.id = a.number = std::to_string(u32(d, at + kNumber));
    a.name = textAt(d, at + kName, kNameSize);
    if (u32(d, at + kGroup)) a.group = std::to_string(u32(d, at + kGroup));
    if (u32(d, at + kResponder)) a.responder = std::to_string(u32(d, at + kResponder));
    a.reproduction = reproduction(u16(d, at + kStatus));
    a.reproductionRaw = std::to_string(u16(d, at + kStatus));
    if (u32(d, at + kInseminations)) a.inseminationsThisLactation = u32(d, at + kInseminations);
    herd.push_back(std::move(a));
  }
  s.cow.animals = std::move(herd);
}

}  // namespace

extern const Driver dairyplan = [] {
  Driver d{"dairyplan", "GEA DairyPlan C21", {{"file"}}};
  d.links[0].file = "DairyPln\\DpDairy.dat";
  d.cow = [](Session&) {};   // the file is the answer: nothing to ask
  d.incoming = incoming;
  return d;
}();

}  // namespace agrigate
