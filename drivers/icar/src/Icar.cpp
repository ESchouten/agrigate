// Any server that offers its farm in the ICAR Animal Data Exchange standard ("ADE", icar.org): the herd
// and the milking robots' figures, read only. What it reads and how is the standard's (IcarSource.h);
// here is only what the standard leaves open: the login, which farm, and what is a robot. See ../API.md.
#include "IcarSource.h"

namespace agrigate {
namespace {

std::string base64(const std::string& text) {
  static const char* const k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string o;
  for (size_t i = 0; i < text.size(); i += 3) {
    const auto at = [&text](size_t n) { return n < text.size() ? (unsigned char)text[n] : 0u; };
    const unsigned three = at(i) << 16 | at(i + 1) << 8 | at(i + 2);
    for (size_t n = 0; n < 4; n++) o += i + n > text.size() ? '=' : k[three >> (18 - 6 * n) & 63];
  }
  return o;
}

class IcarServer : public IcarSource {
 public:
  IcarServer(const Driver& driver, const Settings& settings) : IcarSource(driver, settings, "") {}

 private:
  // The standard asks for no login of its own: a user and a password go along as HTTP has it, a
  // password alone is a token, and without either nothing does.
  void login() override {
    if (!settings.user.empty()) headers["Authorization"] = "Basic " + base64(settings.user + ":" + settings.password);
    else if (!settings.password.empty()) headers["Authorization"] = "Bearer " + settings.password;
  }

  // The farm: the one in the address, or else the only one that the server lists.
  void withFarm(std::function<void(const std::string&)> then, bool optional) override {
    if (settings.address.find("/locations/") != std::string::npos) return then("/");
    get("/locations", [this, then](const Json& answer) {
      const Json& farms = icar::items(answer);
      if (farms.items().size() == 1 && !path(farms.at(0)).empty()) return then(path(farms.at(0)) + "/");
      std::string which = farms.items().empty() ? "the server lists no farm" : "the server has several farms, put one behind the address:";
      for (const Json& f : farms.items()) which += " " + path(f) + (f["name"].str().empty() ? "" : " (" + f["name"].str() + ")");
      fail(Fault::Unexpected, which);
    }, optional, ": give the farm in the address, <server>/locations/<scheme>/<id>");
  }

  // ---- the milking robots: what the automatic milkings of the last 24 hours were on. A robot that was
  // seen stays, also when it milks nothing for a day.
  void readMachines() override {
    withFarm([this](const std::string& farm) {
      each(farm + "devices", page(), [this](const Json& d) {
        if (!d["name"].str().empty()) names_[d["id"].str()] = d["name"].str();
      }, [] {}, true);
      readMilkings(farm, page(), [](const Json& visit) -> std::string {
        if (visit["milkingType"].str() != "Automated") return "";
        const std::string& device = visit["milkingDeviceId"].str();
        return device.empty() ? visit["milkingBoxNumber"].str() : device;
      }, [this](const icar::Milkings& milkings) {
        for (const std::string& id : milkings.machines()) robots_.emplace(id, 0);
        for (auto& robot : robots_) {
          Machine m;
          m.id = robot.first;
          m.name = names_.count(m.id) ? names_[m.id] : m.id;
          m.kind = Kind::MilkingRobot;
          milkings.put(m.id, m);
          m.lastVisit = robot.second = std::max(robot.second, m.lastVisit);
          found.machines.push_back(std::move(m));
        }
      }, robots_.empty());   // of robots that are known a read without them is no news
    }, false);
  }

  const char* page() const override { return "pageSize=100"; }
  std::vector<std::pair<const char*, icar::Read>> lists() const override {
    auto all = icar::kEvents;
    all.push_back({"gestations", icar::gestation});
    return all;
  }

  std::map<std::string, std::string> names_;   // of the devices, by their id
  std::map<std::string, int64_t> robots_;      // every robot there was, and its last milking
};

}  // namespace

extern const Driver icar_{"icar", "ICAR ADE", {Machines, Animals}, "http", 0, "userOrKey", Kind::Unknown, false, make<IcarServer>};

}  // namespace agrigate
