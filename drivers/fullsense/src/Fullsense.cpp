// The FULLSENSE farm management server: its milking robots, which cow is in them, and its herd,
// read only. The robots and the cows in them from the server's own API (/api), the herd and the
// milkings from its ICAR lists (/ICAR, Icar.h). Which cow is in a robot it tells by itself
// (/StatusHub), so that is asked once and then listened to. Its answers were checked against those
// of a real server (API 1.5, one M²erlin, November 2026); see ../API.md.
#include <cctype>
#include <random>

#include "HttpSource.h"
#include "Icar.h"

namespace agrigate {
namespace {

// The server's lists, in its own order: an answer gives the number (or, as some servers are
// set up, the name itself).
const char* const kDisplay[] = {"", "Emergency", "Alarm", "WaitingForCow", "Milking", "WaitingForAssistance",
                                "Cleaning", "Paused", "Offline", "Idle", "Releasing"};
const char* const kAlarmClass[] = {"Info", "Warning", "Error", "Fatal", "WaitForAssistance", "Communicator"};
const char* const kAlarm[] = {
    "NoAlarm", "CowInBox", "FeedMotor", "FeedSupply", "VacuumGenerator", "VacuumOil", "VacuumPump", "VacuumSensor",
    "ArmGeneral", "ArmNoCommunication", "ArmWrongCommand", "ArmCleaning", "ArmCleanCups", "ArmFreeVacuum",
    "ArmDrainHoses", "ArmStandBy", "ArmAssistRequest", "ArmTurnIn", "ArmTurnOut", "ArmVacuum", "ArmWagonPosition",
    "ArmTeatcupPosition", "ArmNoTeats", "MilkmeterGeneral", "MilkmeterCommunication", "MilkmeterSensor",
    "CleanLowTemperature", "CleanChemicals", "MilkPump", "MilkingAborted", "ConnectionFailure", "PowerFailure",
    "MilkingPause", "SamplerFrameFull", "RetractableTeat", "CalfFeeder", "DLineTimeout", "MilkingTimeout",
    "CleaningTimeout", "Spare_2", "MangerSensor", "LiquidFilling", "ArmMilkingTimeout", "ArmAssistTimeout",
    "ArmFindUdderError", "ArmFindTeatsError", "ArmNoFlowLR", "ArmNoFlowRR", "ArmNoFlowRF", "ArmNoFlowLF", "UserAbort",
    "CommunicationAbort", "SearchTimeout", "Catching", "Releasing", "EatingSensor", "NoColdwater",
    "EndOfMilkingAlarm", "BloodSensor", "AbnormalMilk", "BucketsFull", "BucketsError", "Identification",
    "DatabaseError", "AirPressure", "LightningProtection", "NoCowTimeout", "Crystalab", "MilkpumpInverter",
    "RejectionValve", "TankValve", "DLineValve", "FlowVacuumSensors", "Pulsator", "CowFollowerCommunication",
    "CowFollowerError", "CowFollowerNoCow", "ArmPlcCommunication", "SystemCommunication", "ArmConfiguration",
    "UnderOverVoltage", "HmiStartup", "FlashError", "ArmFlowSensorLR", "ArmFlowSensorRR", "ArmFlowSensorRF",
    "ArmFlowSensorLF", "ArmPlcVersion", "TdcCommunication", "TdcError", "HmiUwfDisabled", "CleanAlarmNoWater",
    "CleanAlarmLowTemperature", "CleanAlarmLowChemical", "CleanAlarmHighRinseConductivity", "MilkingSlugsize",
    "Fullquest", "DriveDirty", "", "MilkpumpSpeedLow", "MerlinCommunication", "FullCountFarmCanCommunication",
    "FullCountNoReagent", "FullCountNoMilkInChamber", "FullCountShuttleStuck", "FullCountBlockage",
    "FullCountMilkCanCommunication", "ArmPlcNotHomedOrCalibrated", "ArmPlcDrivesUpdating", "CIPValveError",
    "MoistureTrapAlarm", "RejectionValve2", "CleaningRequired", "MerlinNotCleaning",
};

template <size_t N>
std::string name(const Json& value, const char* const (&names)[N]) {
  if (!value.isNumber()) return value.str();
  const int i = (int)value.num(-1);
  return i >= 0 && i < (int)N ? names[i] : "";
}

/** "VacuumPump" -> "Vacuum pump": the server has no text for an alarm, only this name. */
std::string words(const std::string& name) {
  std::string o;
  for (size_t i = 0; i < name.size(); i++) {
    bool upper = name[i] >= 'A' && name[i] <= 'Z';
    if (upper && i && !(name[i - 1] >= 'A' && name[i - 1] <= 'Z')) o += ' ';
    o += upper && i ? (char)(name[i] + 32) : name[i];
  }
  return o;
}

State state(const std::string& display) {
  static const std::map<std::string, State> kStates = {
      {"Emergency", State::Emergency}, {"Alarm", State::Alarm}, {"WaitingForCow", State::Idle}, {"Idle", State::Idle},
      {"Milking", State::Working}, {"Releasing", State::Working},   // the cow is still in the box
      {"WaitingForAssistance", State::Assistance}, {"Cleaning", State::Cleaning}, {"Paused", State::Paused}, {"Offline", State::Offline}};
  const auto it = kStates.find(display);
  return it == kStates.end() ? State::Unknown : it->second;
}

Severity severity(const std::string& alarmClass) {
  if (alarmClass == "Info") return Severity::Info;
  if (alarmClass == "Warning" || alarmClass == "WaitForAssistance") return Severity::Warning;
  if (alarmClass == "Error" || alarmClass == "Fatal") return Severity::Error;
  return Severity::Unknown;
}

// MerlinDecisionCode: what the robot does with the cow in it
const char* const kDecision[] = {"Milking", "Visit", "NotAllowed", "Timeout"};

bool given(const std::string& id) { return !id.empty() && id != "00000000-0000-0000-0000-000000000000"; }

Production production(const std::string& lactation) {
  if (lactation == "Lactating" || lactation == "Fresh") return Production::Milking;
  if (lactation == "Dry") return Production::Dry;
  return Production::Unknown;
}

Reproduction reproduction(const std::string& r) {
  if (r == "Open" || r == "NotPregnant" || r == "Birthed") return Reproduction::Open;
  if (r == "Inseminated") return Reproduction::Inseminated;
  if (r == "Pregnant" || r == "PregnantMultipleFoetus") return Reproduction::Pregnant;
  if (r == "DoNotBreed") return Reproduction::DoNotBreed;
  return Reproduction::Unknown;
}

/** The animal's tag: "fw.tagType1" (pedometer) on a real server, another number for another kind of tag. */
std::string responder(const Json& identifiers) {
  for (const Json& i : identifiers.items())
    if (i["scheme"].str().compare(0, 10, "fw.tagType") == 0) return i["id"].str();
  return "";
}

/** A life number as it was once typed in ("NL 1234 5678 9", "NL123456789", spaces around it): "NL 123456789". */
std::string lifeNumber(const std::string& typed) {
  std::string o;
  for (char c : typed)
    if (!isspace((unsigned char)c)) o += c;
  if (o.size() > 2 && isalpha((unsigned char)o[0]) && isalpha((unsigned char)o[1]) && isdigit((unsigned char)o[2])) o.insert(2, " ");
  return o;
}

/** What the server does not count itself, counted from the events on the day of the read (UTC). */
void count(Animal& x, int64_t now) {
  const int64_t today = timeMs(timeText(now).substr(0, 10));
  const auto days = [today](const std::string& date) -> std::optional<double> {
    if (date.empty()) return std::nullopt;
    return (double)((today - timeMs(date)) / kDayMs);
  };
  std::string insemination, heat;
  double sinceCalving = 0;
  for (const auto& n : x.inseminations) {
    insemination = std::max(insemination, n.date);
    sinceCalving += n.date > x.calvingDate;
  }
  for (const auto& h : x.heats) heat = std::max(heat, h.date);
  x.daysSinceInsemination = days(insemination);
  x.daysSinceHeat = days(heat);
  if (x.reproduction == Reproduction::Pregnant) x.pregnantDays = days(insemination);
  if (x.production == Production::Milking) {
    x.daysInMilk = days(x.calvingDate);
    x.inseminationsThisLactation = sinceCalving;
  }
}

// The server's live messages (SignalR, its JSON protocol: texts ending in 0x1E). Only these two are
// ever sent: the start of the conversation and "still here". The hub's methods, which may change
// something, are never called.
constexpr char kEnd = '\x1e';
const char* const kHello = "{\"protocol\":\"json\",\"version\":1}\x1e";
const char* const kStillHere = "{\"type\":6}\x1e";
constexpr int64_t kStillHereMs = 15000;   // the server hangs up 30 s after the last one
constexpr int64_t kSilentMs = 40000;      // and says "still here" itself every 15 s

// MerlinStatus, the ones that matter here
const char* const kWaitForCow = "5";
const char* const kIdentify = "6";
const char* const kMilking = "7";
const char* const kReleasing = "10";

const char* const kRobots = "/api/Location/GetLocations?locationType=1";   // 1: the milking robots
constexpr int64_t kSameStartMs = 60000;   // a start as told (our clock) and as asked (the server's)

class Fullsense : public HttpSource {
 public:
  using HttpSource::HttpSource;
  bool tells() const override { return telling_; }
  bool online() const override { return telling_ || HttpSource::online(); }
  Report report(What w) const override {
    Report r = HttpSource::report(w);
    if (w != Presence || !telling_) return r;
    r = Report();
    r.tried = true;
    r.updated = heardAt();
    return r;
  }

 private:
  void login() override {
    post("/api/Authentication/Authenticate", credentials(settings.user, settings.password), [this](const Json& answer) {
      if (!answer["token"].str().empty()) headers["Authorization"] = "Bearer " + answer["token"].str();
    });
  }
  static Json credentials(const std::string& user, const std::string& password) {
    return Json::object({{"userName", user}, {"password", password}});
  }

  /** The ICAR lists are per farm ("location"): the first one the server lists. */
  void withFarm(std::function<void(const std::string& path)> then, bool optional) {
    get("/ICAR/locations", [this, then, optional](const Json& answer) {
      const Json& id = icar::items(answer).at(0)["identifier"];
      if (!id["id"].str().empty()) return then("/ICAR/locations/" + id["scheme"].str() + "/" + id["id"].str() + "/");
      if (!optional) fail(Fault::Unexpected, "ICAR: the server lists no farm");
    }, optional);
  }

  // ---- the milking robots
  void readMachines() override {
    get(kRobots, [this](const Json& locations) {
      boxes_.clear();
      for (const Json& l : locations.items()) {
        Machine m;
        m.id = l["id"].str();
        m.name = l["description"].str();
        m.kind = Kind::MilkingRobot;
        m.group = l["locationGroup"]["name"].str();
        const size_t i = found.machines.size();
        if (!boxes_.emplace(m.name, i).second) boxes_[m.name] = kShared;
        found.machines.push_back(std::move(m));
        const std::string &status = l["currentStatusRecordingId"].str(), &alarm = l["currentMerlinAlarmId"].str();
        if (given(status)) get("/api/MerlinStatus/GetMerlinStatus?merlinStatusId=" + status, [this, i](const Json& s) {
          Machine& m = found.machines[i];
          m.stateRaw = name(s["displayStatus"], kDisplay);
          m.state = state(m.stateRaw);
          m.stateSince = timeMs(s["start"].str());
        }, true);
        if (given(alarm)) get("/api/MerlinAlarm/GetMerlinAlarm?merlinAlarmId=" + alarm, [this, i](const Json& a) {
          std::string code = name(a["alarmCode"], kAlarm), text = words(code);
          if (code.empty()) code = a["alarmCode"].str();   // a code newer than this list
          if (code != "NoAlarm") found.machines[i].alarms.push_back({timeMs(a["timestamp"].str()), severity(name(a["alarmClass"], kAlarmClass)), code, text});
        }, true);
      }
      withFarm([this](const std::string& farm) { readMilkings(farm, 1); }, true);
    });
  }

  // The milkings of the last 24 hours, page by page: the figures per robot.
  void readMilkings(const std::string& farm, int page) {
    const int64_t from = now - kDayMs;
    get(farm + "milking-visits?pageSize=100&currentPage=" + std::to_string(page) + "&meta-modified-from=" + timeText(from).substr(0, 19) + "Z",
        [this, farm, page, from](const Json& answer) {
      if (page == 1)
        for (const auto& b : boxes_)
          if (b.second != kShared) found.machines[b.second].milking = Milking{0, 0, 0};
      for (const Json& v : icar::items(answer).items()) {
        const auto it = boxes_.find(v["milkingBoxNumber"].str());
        const int64_t start = timeMs(v["milkingStartingDateTime"].str());
        if (it == boxes_.end() || it->second == kShared || start < from) continue;   // changed lately, milked before
        Machine& m = found.machines[it->second];
        const Json& kg = v["milkingMilkWeight"];
        *m.milking->kg += kg["value"].num(0) / (kg["unitCode"].str() == "GRM" ? 1000 : 1);
        *(v["milkingComplete"].isTrue() ? m.milking->count : m.milking->failed) += 1;
        m.lastVisit = std::max(m.lastVisit, start);
      }
      if (answer["view"]["currentPage"].num(0) < answer["view"]["totalPages"].num(0) && page < 100) readMilkings(farm, page + 1);
    }, true);
  }

  // The robots by their name, which is what a milking gives as its box "number" (a renamed robot's
  // older milkings have the new name too). Two robots with one name cannot be told apart: kShared.
  static constexpr size_t kShared = (size_t)-1;
  std::map<std::string, size_t> boxes_;

  // ---- presence, told
  Json line() override { return reads(Presence) && !headers.empty() ? webSocket("/StatusHub") : Json(); }
  int64_t silentMs() const override { return kSilentMs; }

  void connected() override {
    sendText(kHello);
    stillHereAt_ = now;
  }

  void disconnected() override {
    if (!telling_) return;
    telling_ = false;
    status_.clear();
    again(Presence);
  }

  void tick() override {
    places.settle(now);
    if (!telling_ || !due(stillHereAt_ + kStillHereMs)) return;
    stillHereAt_ = now;
    sendText(kStillHere);
  }

  void incoming(const std::string& text) override {
    heard();
    if (!telling_) {   // what was so before it told is asked once
      telling_ = true;
      asked_ = false;
      status_.clear();
      again(Presence);
    }
    for (size_t from = 0, to; from < text.size(); from = to + 1) {
      to = std::min(text.find(kEnd, from), text.size());
      const Json m = Json::parse(text.substr(from, to - from));
      const std::string& target = m["target"].str();   // the message's name with the robot's id behind it
      const bool status = target.compare(0, 12, "StatusUpdate") == 0;
      if (!status && target.compare(0, 13, "MilkingUpdate") != 0) continue;
      const Json told = Json::parse(m["arguments"].at(0).str());   // JSON in a text
      if (!given(told["locationId"].str())) continue;
      Place& p = places.at(told["locationId"].str(), Kind::MilkingRobot);
      if (status) statusTold(p, told["status"].str());
      else milkingTold(p, told["animal"]);
    }
  }

  void statusTold(Place& p, const std::string& status) {
    std::string& last = status_[p.id];
    if (status == last) return;   // told twice
    if (status == kReleasing) {
      places.visitEnded(p, now);   // without a visit: a cow that was not milked, the server does not say which
    } else if (status == kWaitForCow || status == kIdentify) {
      if (p.visitSince) places.visitEnded(p, now);   // its release was missed
    } else if (status != kMilking) {
      return;   // an alarm or a pause during a milking, idle or catching after it: the cow stays who she was
    }
    last = status;
  }

  static Sighting sighting(const Json& cow) { return {cow["animalNumber"].str(), cow["name"].str(), cow["tags"].at(0)["tagNumber"].str()}; }

  void milkingTold(Place& p, const Json& cow) {
    const Sighting a = sighting(cow);
    if (a.number.empty()) return;
    // The milk of a cow let go is still told until the robot waits for the next one: that is no new milking.
    const std::string& status = status_[p.id];
    if (!status.empty() && status != kMilking) return;
    if (p.occupied() && p.animal.number == a.number && (p.visitSince || status.empty())) return;
    places.identified(p, a, now);
    places.visitStarted(p, now);
  }

  std::map<std::string, std::string> status_;   // per robot: the last status told on this connection
  bool telling_ = false;                        // the server tells, on the connection there is now
  bool asked_ = false;                          // and what was so before it opened has been asked
  int64_t stillHereAt_ = 0;

  // ---- presence, asked: the cow a robot has now, from its current milking (milk recording). Every
  // read when the server does not tell; once on a new connection, for what happened before it.
  void readPresence() override {
    if (telling_ && asked_) return;
    const bool toldMeanwhile = telling_;   // else something may happen between this answer and the first message
    get(kRobots, [this, toldMeanwhile](const Json& locations) {
      asked_ = telling_ && toldMeanwhile;
      for (const Json& l : locations.items()) {
        const std::string id = l["id"].str(), milking = l["currentMilkRecordingId"].str();
        Place& p = places.at(id, Kind::MilkingRobot);
        p.name = l["description"].str();
        if (told(id)) continue;
        if (given(milking)) get("/api/Milking/GetMilkRecording?id=" + milking, [this, id](const Json& m) { milkingAsked(id, m); }, true);
        else if (p.visitSince) places.visitEnded(p, now);
      }
    });
  }

  /** The server told something of this robot by itself: newer than what is asked. */
  bool told(const std::string& robot) const { return status_.count(robot) && !status_.at(robot).empty(); }

  void milkingAsked(const std::string& robot, const Json& m) {
    if (told(robot)) return;
    Place& p = places.at(robot, Kind::MilkingRobot);
    const Sighting a = sighting(m["animal"]);
    const int64_t began = timeMs(m["milkingStartTime"].str()), start = began ? began : now;
    const std::string decision = name(m["merlinDecision"], kDecision);
    const bool finished = m["isFinished"].isTrue();
    const auto same = [start](int64_t t) { return t && std::abs(t - start) < kSameStartMs; };
    const bool fresh = !same(p.since) || p.animal.number != a.number;   // not known yet
    if (fresh) places.identified(p, a, start);
    if (fresh && decision == "NotAllowed") places.refused(p, a.responder, start);
    if (decision == "Milking" && (fresh || (!finished && !same(p.visitSince) && p.lastEnd < p.since))) places.visitStarted(p, start);
    if (finished && same(p.visitSince)) places.visitEnded(p, now);
    places.settle(now);
  }

  // ---- the herd, from ICAR: the animals, their events and their lactations
  void readAnimals() override {
    withFarm([this](const std::string& farm) {
      get(farm + "animals", [this, farm](const Json& answer) {
        herd_ = std::make_unique<icar::Herd>(found.animals);
        for (const Json& a : icar::items(answer).items()) {
          if (a["status"].str() == "Dead" || a["status"].str() == "OffFarm") continue;
          Animal x;
          x.id = a["identifier"]["id"].str();
          x.number = a["managementTag"].str();
          x.name = a["name"].str();
          x.lifeNumber = lifeNumber(icar::idOf(a["alternativeIdentifiers"], "fw.registrationNumber"));
          x.responder = responder(a["alternativeIdentifiers"]);
          x.birthDate = day(a["birthDate"].str());
          x.production = production(a["lactationStatus"].str());
          x.reproductionRaw = a["reproductionStatus"].str();
          x.reproduction = reproduction(x.reproductionRaw);
          herd_->add(x.id, x);
        }
        for (const auto& list : icar::kEvents) {
          const icar::Read event = list.second;
          get(farm + list.first, [this, event](const Json& answer) { icar::read(*herd_, answer, event); }, true);
        }
        get(farm + "lactations", [this](const Json& answer) { readLactations(answer); }, true);   // asked last: the herd is complete then
      });
    }, false);
  }

  void readLactations(const Json& answer) {
    for (const Json& l : icar::items(answer).items())
      if (Animal* x = herd_->animal(l["animal"])) {
        if (l["parity"].num(0) > x->lactation.value_or(-1)) x->lactation = l["parity"].number();
        x->calvingDate = std::max(x->calvingDate, day(l["beginDate"].str()));
      }
    for (Animal& x : found.animals) {
      if (!x.lactation) x.lactation = 0;
      if (!*x.lactation && x.production != Production::Milking) x.production = Production::Young;
      count(x, now);
    }
  }

  std::unique_ptr<icar::Herd> herd_;   // the herd being read

  // ---- setup: the program user (FULLSENSE's user management, type "Programma") Agrigate reads with.
  // Made with a password used once, then set to the user's own: as a new user would on first login.
  void setup(const std::string& user, const std::string& password) override {
    get("/api/Settings/GetRoles", [this, user, password](const Json& roles) {
      std::string role, all;
      for (const Json& r : roles.items()) {
        std::string lower = r.str();
        for (char& c : lower) c = (char)tolower((unsigned char)c);
        if (role.empty() && (lower.find("program") != std::string::npos || lower.find("applicat") != std::string::npos)) role = r.str();
        all += (all.empty() ? "" : ", ") + r.str();
      }
      if (role.empty()) return fail(Fault::Unexpected, "roles: none for a program (" + all + ")");
      get("/api/Settings/GetUsers", [this, user, password, role](const Json& users) {
        const std::string once = oneTimePassword();
        Json account = Json::object({{"isActive", true}, {"firstName", user}, {"lastName", ""}, {"userName", user}, {"role", role}, {"oneTimePassword", once}});
        for (const Json& u : users.items())   // a user of that name already: it gets the new password
          if (u["userName"].str() == user) account.set("id", u["id"]);
        post("/api/Settings/SaveUser", account, [this, user, password, once](const Json&) {
          Json change = credentials(user, once);
          change.set("newPassword", password);
          post("/api/Authentication/ChangeUserPassword", change, [this, user, password](const Json&) {
            post("/api/Authentication/Authenticate", credentials(user, password), [this](const Json& answer) {
              if (answer["token"].str().empty()) fail(Fault::Unexpected, "the new user does not log in");
            });
          });
        });
      });
    });
  }

  static std::string oneTimePassword() {
    std::random_device random;
    std::string once = "Ag-";
    for (int i = 0; i < 16; i++) once += "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789"[random() % 56];
    return once + "-7a";
  }
};

}  // namespace

extern const Driver fullsense{"fullsense", "Fullwood FULLSENSE", {Machines, Animals, Presence}, "http", 12080, "user", Kind::Unknown, true, make<Fullsense>};

}  // namespace agrigate
