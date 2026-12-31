// The T4C farm management server: its milking robots and its herd, read only.
// Checked against a real server (T4C 4.22, two Astronauts, 92 animals, 2026-11-23); see ../API.md.
#include "HttpSource.h"
#include "Icar.h"

#include <algorithm>

namespace agrigate {
namespace {

// T4C's ReproductionStatusId (GET /t4capi/reproductionstatustypes on a real server)
Reproduction reproduction(double id) {
  switch ((int)id) {
    case 1: case 2: case 7: return Reproduction::Open;   // open, never inseminated, open (cycling)
    case 3: return Reproduction::Inseminated;
    case 4: case 6: case 8: case 9: return Reproduction::Pregnant;   // pregnant, auto, "pregnant ?", probably
    case 5: return Reproduction::DoNotBreed;
    default: return Reproduction::Unknown;
  }
}

Production production(const std::string& p) {
  if (p == "In Lactation") return Production::Milking;
  if (p == "Dry Off") return Production::Dry;
  if (p == "Young Stock") return Production::Young;
  return Production::Unknown;
}

// What it reports of a robot comes in one list: from a note for the farmer to a robot that stands still. The words of
// the licence key; to a user the server says them in that user's language, and then it is not known.
Severity severity(const std::string& type) {
  if (type == "Report") return Severity::Info;
  if (type == "Attention") return Severity::Warning;
  if (type == "Alarm" || type == "Pulse Alarm") return Severity::Error;
  return Severity::Unknown;
}

// When it reported something, which it writes its own way: "31-12-26 02:39:59".
int64_t reportedAt(const std::string& s) {
  const bool own = s.size() == 17 && s[2] == '-' && s[5] == '-';
  return timeMs(own ? "20" + s.substr(6, 2) + "-" + s.substr(3, 2) + "-" + s.substr(0, 2) + s.substr(8) : s, true);
}

class T4c : public HttpSource {
 public:
  using HttpSource::HttpSource;

 private:
  // Two ways in. With a user name: the login of the server's own pages (a token as Bearer).
  // Without one, the password is the farm's licence key, which a T4C server takes on every request
  // in the header "licensekey" (exactly so: in lower case) without a login of its own.
  void login() override {
    if (settings.user.empty()) {
      if (settings.password.empty()) return fail(Fault::LoginRejected, "no user name and no licence key");
      headers["licensekey"] = settings.password;
      return;
    }
    post("/t4capi/login/secure", Json::object({{"userName", settings.user}, {"password", settings.password}}), [this](const Json& answer) {
      const Json& user = answer["data"];
      const std::string& token = user["accessToken"]["token"].str();
      if (token.empty()) return fail(Fault::LoginRejected, answer["serverEror"]["message"].str());
      headers["Authorization"] = "Bearer " + token;
      // who is asking, as the server's own pages send it along
      static const char* const kWho[][2] = {{"userid", "userId"}, {"herdid", "defaultHerdId"}, {"languageid", "languageId"},
                                            {"languagecode", "languageCode"}, {"countryid", "countryId"}, {"cultureid", "cultureId"}};
      for (const auto& w : kWho)
        if (!user[w[1]].str().empty()) headers[w[0]] = user[w[1]].str();
    });
  }

  // An answer whose envelope reports an error (HTTP 200 with "serverEror": a real server spells it
  // so) ends the read: the server refused, for example a licence key it does not know.
  bool refused(const Json& answer, const char* what) {
    const Json& e = answer["serverEror"];
    const double code = e["code"].num(200);
    if (e.isNull() || code == 200) return false;
    fail(code == 401 || code == 403 ? Fault::LoginRejected : Fault::Unexpected, std::string(what) + ": " + e["message"].str());
    return true;
  }

  // ---- the milking robots. The server's times are the farm's own, without a zone.
  void readMachines() override {
    get("/t4capi/astronaut/overviews", [this](const Json& answer) {
      if (refused(answer, "robots")) return;
      for (const Json& o : answer["data"].items()) {
        Machine m;
        m.id = o["id"].str();
        m.name = o["name"].str();
        m.kind = Kind::MilkingRobot;
        m.group = o["barnName"].str();
        m.stateRaw = o["robotStatus"].str();   // a number whose meaning is not known yet: the state stays "unknown"
        m.lastVisit = timeMs(o["lastProcessTime"].str(), true);
        found.machines.push_back(std::move(m));
      }
      for (size_t i = 0; i < found.machines.size(); i++) {
        const std::string id = found.machines[i].id;
        get("/t4capi/alarms/astronaut/" + id, [this, i](const Json& answer) {
          auto& alarms = found.machines[i].alarms;
          for (const Json& a : answer["data"].items())
            alarms.push_back({reportedAt(a["creationDate"].str()), severity(a["type"].str()), a["indicationId"].str(), a["description"].str()});
          // the server has them by code
          std::stable_sort(alarms.begin(), alarms.end(), [](const Alarm& a, const Alarm& b) { return a.time > b.time; });
        }, true);
        get("/t4capi/astronaut/" + id + "/detail", [this, i](const Json& answer) {
          const Json& detail = answer["data"];
          const Json& kpi = detail["astronautKpis"].at(0);
          found.machines[i].milking = Milking{kpi["totalMilkProduced"].number(), kpi["numberOfMilking"].number(),
                                              detail["failedMilkingKpi"]["totalFailedMilkingCount"].number()};
        }, true);
      }
    });
  }

  // ---- presence: the last cow each robot dealt with (astronaut/overviews: AniUserNumber at
  // LastProcessTime). A new one is told when it is seen, at the time of the read; what a robot had at
  // the first read is only noted (it may be hours old).
  void readPresence() override {
    get("/t4capi/astronaut/overviews", [this](const Json& answer) {
      if (refused(answer, "robots")) return;
      for (const Json& o : answer["data"].items()) {
        Place& p = places.at(o["id"].str(), Kind::MilkingRobot);
        p.name = o["name"].str();
        const std::string number = o["aniUserNumber"].str(), now_ = number + " " + o["lastProcessTime"].str();
        std::string& last = last_[p.id];
        const bool first = last.empty(), same = last == now_;
        last = now_;
        if (!first && !same && !number.empty() && number != "0") places.identified(p, {number, "", ""}, now);
      }
    });
  }

  // ---- the herd: Animals/active, their status (one request per 150 animals), the farm's number,
  // the sires and the lists of events in the ICAR format (Icar.h) the server also offers
  void readAnimals() override {
    herd_ = std::make_unique<icar::Herd>(found.animals);
    get("/t4capi/Animals/active", [this](const Json& answer) {
      if (refused(answer, "animals")) return;
      for (const Json& a : answer["data"].items()) {
        Animal x;
        x.id = a["id"].str();
        x.number = a["userNumber"].str();
        x.name = a["name"].str();
        x.lifeNumber = a["lifeNumber"].str();
        x.responder = a["responderNumber"].str();
        x.birthDate = day(a["birthDate"].str());
        x.group = a["location"].str();
        herd_->add(x.lifeNumber, x);   // the ICAR lists name an animal by its life number
      }
      for (size_t from = 0; from < found.animals.size(); from += 150) {   // as the server's own pages ask
        std::string q;
        for (size_t i = from; i < found.animals.size() && i < from + 150; i++) q += (q.empty() ? "?" : "&") + std::string("animalIds=") + found.animals[i].id;
        get("/t4capi/Animal/status" + q, [this](const Json& answer) { readStatus(answer["data"]); });
      }
      get("/t4capi/v2/herds", [this](const Json& answer) {
        std::string ucn;
        for (const Json& row : answer["data"].items())
          if (ucn.empty()) ucn = row["ucnNumber"].str();
        if (ucn.empty()) return fail(Fault::Unexpected, "herds: no UCN number for the events");
        readEvents("?ucnNumber=" + ucn);
      });
    });
  }

  void readStatus(const Json& statuses) {
    std::map<std::string, Animal*> byId;
    for (Animal& a : found.animals) byId[a.id] = &a;
    for (const Json& st : statuses.items()) {
      const auto it = byId.find(st["animalId"].str());
      if (it == byId.end()) continue;
      Animal& x = *it->second;
      x.reproduction = reproduction(st["reproductionStatusId"].num(0));
      x.reproductionRaw = st["reproductionStatus"].str();
      x.production = production(st["productionStatus"].str());
      x.lactation = st["lactationNumber"].number();
      if (x.production != Production::Young) x.daysInMilk = st["daysInLactation"].number();
      const double pregnant = st["pregnancyDays"].num(0);
      if (x.reproduction == Reproduction::Pregnant && pregnant > 0) x.pregnantDays = pregnant;
      x.daysSinceInsemination = st["daysSinceInsemination"].number();
      x.daysSinceHeat = st["daysSinceHeat"].number();
      x.inseminationsThisLactation = st["numberOfInseminations"].number();
    }
  }

  void readEvents(const std::string& farm) {
    get("/t4capi/v2/sires", [this](const Json& answer) {
      for (const Json& sire : answer["data"].items()) {
        if (!sire["sireCode"].str().empty()) herd_->sireByCode[sire["sireCode"].str()] = sire["sireName"].str();
        if (!sire["lifeNumber"].str().empty()) herd_->sireByLife[sire["lifeNumber"].str()] = sire["sireName"].str();
      }
    }, true);
    const std::string path = "/t4capi/integrationglobal/";
    for (const auto& list : icar::kEvents) {
      const icar::Read event = list.second;
      get(path + list.first + farm, [this, event](const Json& answer) { icar::readAll(*herd_, answer, event); }, true);
    }
    get(path + "gestations" + farm, [this](const Json& answer) { icar::readAll(*herd_, answer, icar::gestation); }, true);   // T4C's own list
  }

  std::map<std::string, std::string> last_;   // per robot: its last cow and when, as last read
  std::unique_ptr<icar::Herd> herd_;          // the herd being read
};

}  // namespace

extern const Driver t4c{"t4c", "Lely T4C", {Machines, Animals, Presence}, "http", 6969, "userOrKey", Kind::Unknown, false, make<T4c>};

}  // namespace agrigate
