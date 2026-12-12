// The FULLSENSE farm management server: its milking robots, which cow is in them, and its herd,
// read only. The robots and the cows in them from the server's own API (/api), the herd and the
// milkings from its ICAR lists (/ICAR, Icar.h). Which cow is in a robot it tells by itself
// (/StatusHub), so that is asked once and then listened to. Its answers were checked against those of a real
// server (API 1.5, one M²erlin, November 2026); see ../API.md.
#include <cctype>
#include <random>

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
  if (value.type != Json::Number) return value.str();
  int i = (int)value.num();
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

const char* state(const std::string& display) {
  using namespace milk::state;
  static const char* const kStates[][2] = {
      {"Emergency", Emergency}, {"Alarm", Alarm}, {"WaitingForCow", Idle}, {"Idle", Idle}, {"Milking", Milking},
      {"Releasing", Milking},   // the cow is still in the box
      {"WaitingForAssistance", Assistance}, {"Cleaning", Cleaning}, {"Paused", Paused}, {"Offline", Offline}};
  for (const auto& s : kStates)
    if (display == s[0]) return s[1];
  return Unknown;
}

const char* severity(const std::string& alarmClass) {
  if (alarmClass == "Info") return "info";
  if (alarmClass == "Warning" || alarmClass == "WaitForAssistance") return "warning";
  if (alarmClass == "Error" || alarmClass == "Fatal") return "error";
  return "unknown";
}

// MerlinDecisionCode: what the robot does with the cow in it
const char* const kDecision[] = {"Milking", "Visit", "NotAllowed", "Timeout"};

/** The server's own times (/api) are UTC without a word about it: say so, or they read as the farm's time. */
std::string utc(const std::string& when) {
  const size_t t = when.find('T');
  return t == std::string::npos || when.back() == 'Z' || when.find_first_of("+-", t) != std::string::npos ? when : when + "Z";
}

bool given(const std::string& id) { return !id.empty() && id != "00000000-0000-0000-0000-000000000000"; }

constexpr int64_t kDayMs = 24 * 3600 * 1000LL;

std::string credentials(const std::string& user, const std::string& password) {   // the "}" still to come
  return "{\"userName\":" + quote(user) + ",\"password\":" + quote(password);
}

void login(Session& s) {
  s.post("/api/Authentication/Authenticate", credentials(s.user, s.password) + "}", [&s](const Json& answer) {
    if (!answer["token"].str().empty()) s.headers["Authorization"] = "Bearer " + answer["token"].str();
  });
}

// ---- ICAR: the server's lists are per farm ("location"): the first one it lists
void withFarm(Session& s, std::function<void(const std::string& path)> then, bool optional) {
  s.get("/ICAR/locations", [&s, then, optional](const Json& answer) {
    const Json& id = icar::items(answer).at(0)["identifier"];
    if (!id["id"].str().empty()) return then("/ICAR/locations/" + id["scheme"].str() + "/" + id["id"].str() + "/");
    if (!optional) s.fail(SESSION_UNEXPECTED, "ICAR: the server lists no farm");
  }, optional);
}

// The robots by their name, which is what a milking gives as its box "number" (a renamed robot's
// older milkings have the new name too). Two robots with one name cannot be told apart: kShared.
using Boxes = std::map<std::string, size_t>;
constexpr size_t kShared = (size_t)-1;

// The milkings of the last 24 hours, page by page: the figures per robot.
void readMilkings(Session& s, const std::string& farm, std::shared_ptr<Boxes> boxes, int page) {
  const int64_t from = s.now - kDayMs;
  s.get(farm + "milking-visits?pageSize=100&currentPage=" + std::to_string(page) + "&meta-modified-from=" + timeText(from),
        [&s, farm, boxes, page, from](const Json& answer) {
    if (page == 1)
      for (const auto& b : *boxes)
        if (b.second != kShared) {
          milk::Robot& r = s.milk.robots[b.second];
          r.milkKg = r.milkings = r.failedMilkings = 0;
        }
    for (const Json& v : icar::items(answer).items) {
      auto it = boxes->find(v["milkingBoxNumber"].str());
      const std::string& start = v["milkingStartingDateTime"].str();
      if (it == boxes->end() || it->second == kShared || timeMs(start) < from) continue;   // changed lately, milked before
      milk::Robot& r = s.milk.robots[it->second];
      (v["milkingComplete"].str() == "true" ? r.milkings : r.failedMilkings) += 1;
      const Json& kg = v["milkingMilkWeight"];
      r.milkKg += kg["value"].num(0) / (kg["unitCode"].str() == "GRM" ? 1000 : 1);
      if (timeMs(start) > timeMs(r.lastVisit)) r.lastVisit = start;
    }
    if (answer["view"]["currentPage"].num(0) < answer["view"]["totalPages"].num(0) && page < 100) readMilkings(s, farm, boxes, page + 1);
  }, true);
}

void readMilk(Session& s) {
  s.get("/api/Location/GetLocations?locationType=1", [&s](const Json& locations) {   // 1: the milking robots
    auto boxes = std::make_shared<Boxes>();
    for (const Json& l : locations.items) {
      milk::Robot r;
      r.id = l["id"].str();
      r.name = l["description"].str();
      r.group = l["locationGroup"]["name"].str();
      size_t i = s.milk.robots.size();
      if (!boxes->emplace(r.name, i).second) (*boxes)[r.name] = kShared;
      s.milk.robots.push_back(r);
      if (given(l["currentStatusRecordingId"].str()))
        s.get("/api/MerlinStatus/GetMerlinStatus?merlinStatusId=" + l["currentStatusRecordingId"].str(), [&s, i](const Json& status) {
          milk::Robot& robot = s.milk.robots[i];
          robot.raw = name(status["displayStatus"], kDisplay);
          robot.state = state(robot.raw);
          robot.since = utc(status["start"].str());
        }, true);
      if (given(l["currentMerlinAlarmId"].str()))
        s.get("/api/MerlinAlarm/GetMerlinAlarm?merlinAlarmId=" + l["currentMerlinAlarmId"].str(), [&s, i](const Json& a) {
          milk::Alarm alarm;
          alarm.time = utc(a["timestamp"].str());
          alarm.severity = severity(name(a["alarmClass"], kAlarmClass));
          alarm.code = name(a["alarmCode"], kAlarm);
          alarm.text = words(alarm.code);
          if (alarm.code.empty()) alarm.code = a["alarmCode"].str();   // a code newer than this list
          if (alarm.code != "NoAlarm") s.milk.robots[i].alarms.push_back(alarm);
        }, true);
    }
    if (s.now) withFarm(s, [&s, boxes](const std::string& farm) { readMilkings(s, farm, boxes, 1); }, true);
  });
}

// ---- identity, told: the server's live messages (SignalR, its JSON protocol: texts ending in 0x1E).
// Only these two are ever sent: the start of the conversation and "still here". The hub's methods,
// which may change something, are never called.
constexpr char kEnd = '\x1e';
const char* const kHello = "{\"protocol\":\"json\",\"version\":1}\x1e";
const char* const kStillHere = "{\"type\":6}\x1e";
constexpr int64_t kStillHereMs = 15000;   // the server hangs up 30 s after the last one

// MerlinStatus, the ones that matter here; Place::seen keeps the last of them
const char* const kWaitForCow = "5";
const char* const kIdentify = "6";
const char* const kMilking = "7";
const char* const kReleasing = "10";

void forget(Session& s) {   // what the stream told last: a new connection, or none
  for (identity::Place& p : s.identity.places) p.seen.clear();
}

void connected(Session& s) {
  s.caughtUp = false;
  s.sentAt = s.now;
  s.send(kHello);
}

void tick(Session& s) {
  s.identity.settle(s.now);
  if (!s.listening() || s.now - s.sentAt < kStillHereMs) return;
  s.sentAt = s.now;
  s.send(kStillHere);
}

void statusTold(Session& s, identity::Place& p, const std::string& status) {
  if (status == p.seen) return;   // told twice
  if (status == kReleasing) {
    s.identity.visitEnded(p, s.now);   // without a visit: a cow that was not milked, the server does not say which
  } else if (status == kWaitForCow || status == kIdentify) {
    if (p.visitSince) s.identity.visitEnded(p, s.now);   // its release was missed
  } else if (status != kMilking) {
    return;   // an alarm or a pause during a milking, idle or catching after it: the cow stays who she was
  }
  p.seen = status;
}

void milkingTold(Session& s, identity::Place& p, const Json& cow) {
  const identity::Animal a{cow["animalNumber"].str(), cow["name"].str(), cow["tags"].at(0)["tagNumber"].str()};
  if (a.number.empty()) return;
  // The milk of a cow let go is still told until the robot waits for the next one: that is no new milking.
  if (!p.seen.empty() && p.seen != kMilking) return;
  const bool same = p.occupied && p.animal.number == a.number;
  if (same && (p.visitSince || p.seen.empty())) return;
  s.identity.identified(p, a, s.now);
  s.identity.visitStarted(p, s.now);
}

void incoming(Session& s, const std::string& text) {
  s.heard();
  if (!s.live) {
    s.live = true;
    forget(s);
  }
  for (size_t from = 0, to; from < text.size(); from = to + 1) {
    to = text.find(kEnd, from);
    if (to == std::string::npos) to = text.size();
    const Json m = Json::parse(text.substr(from, to - from));
    const std::string& target = m["target"].str();   // the message's name with the robot's id behind it
    const bool status = target.compare(0, 12, "StatusUpdate") == 0;
    if (!status && target.compare(0, 13, "MilkingUpdate") != 0) continue;
    const Json told = Json::parse(m["arguments"].at(0).str());   // JSON in a text
    if (!given(told["locationId"].str())) continue;
    identity::Place& p = s.identity.place(told["locationId"].str(), identity::kind::MilkingRobot);
    if (status) statusTold(s, p, told["status"].str());
    else milkingTold(s, p, told["animal"]);
  }
  s.identity.updated = s.now;
}

// ---- identity, asked: the cow a robot has now, from its current milking (milk recording). Every
// read when the server does not tell; once on a new connection, for what happened before it.
constexpr int64_t kSameStartMs = 60000;   // a start as told (our clock) and as asked (the server's)

void readIdentity(Session& s) {
  const bool listening = s.listening();
  if (listening && s.caughtUp) {
    s.identity.updated = s.now;
    return;
  }
  if (!listening) forget(s);
  s.get("/api/Location/GetLocations?locationType=1", [&s, listening](const Json& locations) {
    if (listening) s.caughtUp = true;
    for (const Json& l : locations.items) {
      const std::string id = l["id"].str(), milking = l["currentMilkRecordingId"].str();
      identity::Place& p = s.identity.place(id, identity::kind::MilkingRobot);
      p.name = l["description"].str();
      if (!p.seen.empty()) continue;   // the stream told something newer
      if (!given(milking)) {
        if (p.visitSince) s.identity.visitEnded(p, s.now);
        continue;
      }
      s.get("/api/Milking/GetMilkRecording?id=" + milking, [&s, id](const Json& m) {
        identity::Place& p = s.identity.place(id, identity::kind::MilkingRobot);
        if (!p.seen.empty()) return;
        const Json& cow = m["animal"];
        const identity::Animal a{cow["animalNumber"].str(), cow["name"].str(), cow["tags"].at(0)["tagNumber"].str()};
        int64_t start = timeMs(m["milkingStartTime"].str());
        if (!start) start = s.now;
        const std::string decision = name(m["merlinDecision"], kDecision);
        const bool finished = m["isFinished"].str() == "true";
        auto same = [start](int64_t t) { return t && (t > start ? t - start : start - t) < kSameStartMs; };
        const bool fresh = !p.occupied || !same(p.since) || p.animal.number != a.number;   // not known yet
        if (fresh) s.identity.identified(p, a, start);
        if (fresh && decision == "NotAllowed") s.identity.refused(p, a.responder, start);
        if (decision == "Milking" && (fresh || (!finished && !same(p.visitSince) && p.lastEnd < p.since))) s.identity.visitStarted(p, start);
        if (finished && same(p.visitSince)) s.identity.visitEnded(p, s.now);
        s.identity.settle(s.now);
      }, true);
    }
    s.identity.settle(s.now);
  });
}

// ---- the herd, from ICAR: the animals, their events and their lactations
const char* production(const std::string& lactation) {
  if (lactation == "Lactating" || lactation == "Fresh") return cow::production::Milking;
  if (lactation == "Dry") return cow::production::Dry;
  return cow::production::Unknown;
}

const char* reproduction(const std::string& r) {
  if (r == "Open" || r == "NotPregnant" || r == "Birthed") return cow::reproduction::Open;
  if (r == "Inseminated") return cow::reproduction::Inseminated;
  if (r == "Pregnant" || r == "PregnantMultipleFoetus") return cow::reproduction::Pregnant;
  if (r == "DoNotBreed") return cow::reproduction::DoNotBreed;
  return cow::reproduction::Unknown;
}

/** The animal's tag: "fw.tagType1" (pedometer) on a real server, another number for another kind of tag. */
std::string responder(const Json& identifiers) {
  for (const Json& i : identifiers.items)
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

// What the server does not count itself, counted from the events on the day of the read (UTC).
void count(cow::Animal& x, int64_t now) {
  const int64_t today = timeMs(timeText(now).substr(0, 10));
  auto days = [today](const std::string& date) { return date.empty() ? -1.0 : (double)((today - timeMs(date)) / kDayMs); };
  std::string insemination, heat;
  double sinceCalving = 0;
  for (const auto& n : x.inseminations) {
    if (n.date > insemination) insemination = n.date;
    sinceCalving += n.date > x.calvingDate;
  }
  for (const auto& h : x.heats)
    if (h.date > heat) heat = h.date;
  x.daysSinceInsemination = days(insemination);
  x.daysSinceHeat = days(heat);
  if (x.reproduction == std::string(cow::reproduction::Pregnant)) x.pregnantDays = days(insemination);
  if (x.production == std::string(cow::production::Milking)) {
    x.daysInMilk = days(x.calvingDate);
    x.inseminationsThisLactation = sinceCalving;
  }
}

void readCow(Session& s) {
  withFarm(s, [&s](const std::string& farm) {
    auto h = std::make_shared<icar::Herd>();
    s.get(farm + "animals", [&s, h, farm](const Json& answer) {
      for (const Json& a : icar::items(answer).items) {
        if (a["status"].str() == "Dead" || a["status"].str() == "OffFarm") continue;
        cow::Animal x;
        x.id = a["identifier"]["id"].str();
        x.number = a["managementTag"].str();
        x.name = a["name"].str();
        x.lifeNumber = lifeNumber(icar::idOf(a["alternativeIdentifiers"], "fw.registrationNumber"));
        x.responder = responder(a["alternativeIdentifiers"]);
        x.birthDate = cow::day(a["birthDate"].str());
        x.production = production(a["lactationStatus"].str());
        x.reproductionRaw = a["reproductionStatus"].str();
        x.reproduction = reproduction(x.reproductionRaw);
        h->byId[x.id] = s.cow.animals.size();
        s.cow.animals.push_back(x);
      }
      icar::readEvents(s, h, farm, "");
      s.get(farm + "lactations", [&s, h](const Json& answer) {   // asked last: the herd is complete then
        for (const Json& l : icar::items(answer).items)
          if (cow::Animal* x = h->animal(s, l["animal"])) {
            const std::string begin = cow::day(l["beginDate"].str());
            if (l["parity"].num() > x->lactation) x->lactation = l["parity"].num();
            if (begin > x->calvingDate) x->calvingDate = begin;
          }
        for (cow::Animal& x : s.cow.animals) {
          if (x.lactation < 0) x.lactation = 0;
          if (!x.lactation && x.production != std::string(cow::production::Milking)) x.production = cow::production::Young;
          if (s.now) count(x, s.now);
        }
      }, true);
    });
  }, false);
}

// ---- setup: the program user (FULLSENSE's user management, type "Programma") Agrigate reads with.
// Made with a password used once, then set to the user's own: as a new user would on first login.

void setup(Session& s) {
  s.get("/api/Settings/GetRoles", [&s](const Json& roles) {
    std::string role, all;
    for (const Json& r : roles.items) {
      std::string lower = r.str();
      for (char& c : lower) c = (char)tolower((unsigned char)c);
      if (role.empty() && (lower.find("program") != std::string::npos || lower.find("applicat") != std::string::npos)) role = r.str();
      all += (all.empty() ? "" : ", ") + r.str();
    }
    if (role.empty()) return s.fail(SESSION_UNEXPECTED, "roles: none for a program (" + all + ")");
    s.get("/api/Settings/GetUsers", [&s, role](const Json& users) {
      std::string id;   // a user of that name already: it gets the new password
      for (const Json& u : users.items)
        if (u["userName"].str() == s.setupUser) id = u["id"].str();
      std::random_device random;
      std::string once = "Ag-";
      for (int i = 0; i < 16; i++) once += "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789"[random() % 56];
      once += "-7a";
      s.post("/api/Settings/SaveUser", "{" + (id.empty() ? "" : "\"id\":" + quote(id) + ",") + "\"isActive\":true,\"firstName\":" +
                 quote(s.setupUser) + ",\"lastName\":\"\",\"userName\":" + quote(s.setupUser) + ",\"role\":" + quote(role) +
                 ",\"oneTimePassword\":" + quote(once) + "}", [&s, once](const Json&) {
        s.post("/api/Authentication/ChangeUserPassword", credentials(s.setupUser, once) + ",\"newPassword\":" + quote(s.setupPassword) + "}",
               [&s](const Json&) {
          s.post("/api/Authentication/Authenticate", credentials(s.setupUser, s.setupPassword) + "}", [&s](const Json& answer) {
            if (answer["token"].str().empty()) s.fail(SESSION_UNEXPECTED, "the new user does not log in");
          });
        });
      });
    });
  });
}

}  // namespace

extern const Driver fullsense = [] {
  Driver d{"fullsense", "FULLSENSE", {{"http", "http", 12080}}};
  d.login = login;
  d.milk = readMilk;
  d.cow = readCow;
  d.identity = readIdentity;
  d.setup = setup;
  d.stream = "/StatusHub";
  d.connected = connected;
  d.tick = tick;
  d.incoming = incoming;
  return d;
}();

}  // namespace agrigate
