// GEA DairyPlan C21's herd: which cow carries which responder, her number, name and group, read
// from DairyPlan's own data file on the computer that runs it.
//
// The file (DpDairy.dat) is only read, never written. Its layout is not documented; what is used of
// it, and what was checked, is in ../API.md. A file that does not look exactly like the one this was
// worked out on is refused, rather than read wrongly.
#include "Bytes.h"
#include "Source.h"

namespace agrigate {
namespace {

constexpr uint32_t kFormat = 7;
constexpr size_t kDirectory = 0x28, kEntry = 24;   // after the header: one entry per table
constexpr uint32_t kCowTable = 200, kCowTableVersion = 1, kCowRecord = 872;
// in a cow's record
constexpr size_t kNumber = 0x00, kGroup = 0x04, kResponder = 0x08, kStatus = 0x10, kLeft = 0x14, kInseminations = 0x1C, kName = 0x68, kNameSize = 32;

/** A text of the file (Latin-1, ended by a 0) as UTF-8. */
std::string textAt(const std::string& d, size_t at, size_t size) {
  std::string o;
  for (size_t i = at; i < at + size && d[i]; i++) utf8(o, (uint8_t)d[i]);
  while (!o.empty() && o.back() == ' ') o.pop_back();
  return o;
}

/** A number of the file, "" for 0. */
std::string numberAt(const std::string& d, size_t at) { return u32(d, at) ? std::to_string(u32(d, at)) : ""; }

Reproduction reproduction(uint32_t status) {
  switch (status) {
    case 0: return Reproduction::Open;
    case 4: case 7: return Reproduction::Inseminated;
    case 5: return Reproduction::Pregnant;
    default: return Reproduction::Unknown;
  }
}

class Dairyplan : public FileSource {
 public:
  Dairyplan(const Driver& driver, const Settings& settings) : FileSource(driver, settings, "DairyPln\\DpDairy.dat") {}

 private:
  void refuse(const std::string& why) { fail(Fault::Unexpected, "not a DpDairy.dat this driver knows: " + why); }

  /** Header: format u32 at 4, the number of tables u16 at 8 (the farm's) and at 10 (per cow), where
   *  the cows start u32 at 12 and the size of one cow's block u32 at 16. Per table: record size,
   *  records, offset (per cow: in her block), id, version, all u32. The first block is no cow. */
  void read(const std::string& d) override {
    if (d.size() < kDirectory) return refuse("too short");
    if (u32(d, 4) != kFormat) return refuse("format " + std::to_string(u32(d, 4)));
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
    for (size_t at = cows + block + record; at < d.size(); at += block) {
      if (!u32(d, at + kNumber) || u16(d, at + kLeft)) continue;   // an empty place; a cow that left the farm
      Animal a;
      a.id = a.number = numberAt(d, at + kNumber);
      a.name = textAt(d, at + kName, kNameSize);
      a.group = numberAt(d, at + kGroup);
      a.responder = numberAt(d, at + kResponder);
      a.reproduction = reproduction(u16(d, at + kStatus));
      a.reproductionRaw = std::to_string(u16(d, at + kStatus));
      if (u32(d, at + kInseminations)) a.inseminationsThisLactation = u32(d, at + kInseminations);
      found.animals.push_back(std::move(a));
    }
    done();
  }
};

}  // namespace

extern const Driver dairyplan{"dairyplan", "GEA DairyPlan C21", {Animals}, "file", 0, "none", Kind::Unknown, false, make<Dairyplan>};

}  // namespace agrigate
