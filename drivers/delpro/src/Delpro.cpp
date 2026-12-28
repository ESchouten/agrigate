// DeLaval DelPro FarmManager: its VMS milking robots, which cow is in them, and its herd, read only.
//
// Asked of the gateway that the robots themselves get the herd from (SOAP over HTTP). Only its
// GetData is ever called, which changes nothing. It is not documented: what is used of it, and what
// was checked on a real server, is in ../API.md.
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <utility>

#include "HttpSource.h"
#include "Icar.h"

namespace agrigate {
namespace {

constexpr int kTimeoutMs = 30000;
constexpr size_t kAtOnce = 50;       // so many of its objects are asked for by their ids in one question
constexpr size_t kRemembered = 1000; // events, to tell each of them once

// DeviceEventId, of a robot
const char* const kEntered = "10001";
const char* const kMilking = "1010001";
const char* const kLeft = "10002";

using Names = std::vector<const char*>;

const Names kRobot = {"ObjectGuid", "ObjectId", "Name", "Active", "ObjectType", "DeviceType"};
const Names kDeviceEvent = {"ObjectGuid", "Animal", "Category", "Device", "DeviceEventId", "EventDateTime"};
const Names kSighting = {"ObjectGuid", "Number", "Name", "TransponderID"};
// What the robots ask of an animal themselves, so every server has it (it may have more: more_).
const Names kAnimal = {"ObjectGuid", "Number", "Name", "TransponderID", "Group", "LactationNumber", "ReproductionStatus", "LastLactationChangeDate",
                       "LastInseminationDate", "LastHeatDate", "ExpectedCalvingDate", "IsExited"};

// ---- the little XML it takes: the server writes it by machine, always in the same way

std::string escaped(const std::string& text) {
  std::string o;
  for (const char c : text) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else o += c;
  }
  return o;
}

/** "Tom &amp; Zo&#235;" -> "Tom & Zoë" */
std::string plain(const std::string& xml) {
  static const std::map<std::string, char> kNamed = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}};
  std::string o;
  for (size_t i = 0; i < xml.size(); i++) {
    const size_t end = xml[i] == '&' ? xml.find(';', i) : std::string::npos;
    if (end == std::string::npos) {
      o += xml[i];
      continue;
    }
    const std::string word = xml.substr(i + 1, end - i - 1);
    const auto named = kNamed.find(word);
    const bool hex = word.compare(0, 2, "#x") == 0;
    if (named != kNamed.end()) o += named->second;
    else if (word.compare(0, 1, "#") == 0) utf8(o, (unsigned)strtoul(word.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10));
    else o += "&" + word + ";";
    i = end;
  }
  return o;
}

/** The text in the first element [name], "" when there is none. */
std::string textIn(const std::string& xml, const std::string& name) {
  const size_t at = xml.find(name), from = xml.find('>', at);
  return at == std::string::npos || from == std::string::npos ? "" : plain(xml.substr(from + 1, xml.find('<', from) - from - 1));
}

/** The [name] of a tag. */
std::string nameIn(const std::string& tag) {
  static const std::string kName = " name=\"";
  const size_t at = tag.find(kName), from = at + kName.size();
  return at == std::string::npos ? "" : plain(tag.substr(from, tag.find('"', from) - from));
}

std::string lower(std::string text) {
  for (char& c : text) c = (char)tolower((unsigned char)c);
  return text;
}

/** One of the server's objects: a robot, an animal, something that happened. */
struct Object {
  std::string type;
  std::map<std::string, std::string> properties;
  const std::string& operator[](const char* name) const {
    static const std::string kNone;
    const auto it = properties.find(name);
    return it == properties.end() ? kNone : it->second;
  }
  /** The id of an object, this one's own or another's. */
  std::string id(const char* name) const { return lower((*this)[name]); }
};
using Objects = std::vector<Object>;

/** <object name="Animal"><property name="Number">12</property><property name="Name" /></object>... */
Objects objects(const std::string& xml) {
  Objects all;
  for (size_t at = 0, end; (at = xml.find('<', at)) != std::string::npos && (end = xml.find('>', at)) != std::string::npos; at = end) {
    const std::string tag = xml.substr(at + 1, end - at - 1);
    if (tag.compare(0, 7, "object ") == 0) all.push_back({nameIn(tag), {}});
    else if (tag.compare(0, 9, "property ") == 0 && !all.empty())
      all.back().properties[nameIn(tag)] = tag.back() == '/' ? "" : plain(xml.substr(end + 1, xml.find('<', end) - end - 1));
  }
  return all;
}

// ---- its words

/** A day. One that is not known is in the year 1 or 1754; what happened on one day is some milliseconds
 *  apart, from the day's start on. */
std::string dayOf(const std::string& when) {
  const int64_t t = timeMs(when);
  return t <= 0 ? "" : day(when.back() == 'Z' ? timeText(t - t % 1000) : when);
}

Reproduction reproduction(const std::string& status) {
  if (status == "Open" || status == "Fresh" || status == "Heifer" || status == "Calf") return Reproduction::Open;
  if (status == "Bred" || status == "Inseminated") return Reproduction::Inseminated;
  if (status == "Pregnant") return Reproduction::Pregnant;
  if (status == "DoNotBreed") return Reproduction::DoNotBreed;
  return Reproduction::Unknown;
}

/** An id of our own: the server takes any, and tells its clients apart by it. */
std::string newId() {
  std::random_device random;
  std::string id = "xxxxxxxx-xxxx-4xxx-8xxx-xxxxxxxxxxxx";
  for (char& c : id)
    if (c == 'x') c = "0123456789abcdef"[random() % 16];
  return id;
}

class Delpro : public Source {
 public:
  Delpro(const Driver& driver, const Settings& settings) : Source(driver, settings), url_(serverAt(settings.address, driver.port) + "/GatewaySoapService") {}

 private:
  using Then = std::function<void(const Objects&)>;
  using Refused = std::function<void(const std::string& why)>;

  void start(What w) override {
    question_ = {};
    if (w == Machines) readMachines();
    else if (w == Animals) readAnimals();
    else if (robots_.empty()) askRobots([this] { readPresence(); });
    else readPresence();
  }

  // ---- asking: one question at a time, and an answer may ask the next

  /** Asks for the [properties] of every [object], or of those [where]. [refused]: when the server does not
   *  want to answer that; else the read fails. */
  void ask(const char* object, const Names& properties, const std::string& where, Then then, Refused refused = nullptr) {
    std::string xml = "<?xml version=\"1.0\"?><requestData><object name=\"" + std::string(object) + "\">";
    for (const char* p : properties) xml += "<property name=\"" + std::string(p) + "\"/>";
    if (!where.empty()) xml += "<where>" + where + "</where>";
    question_ = {object, xml + "</object></requestData>", std::move(then), std::move(refused)};
  }

  /** The same of the objects with these [ids], some at a time; [ready] once all were asked for. */
  void askEach(const char* object, const Names& properties, std::vector<std::string> ids, Then then, std::function<void()> ready, Refused refused) {
    if (ids.empty()) return ready();
    const auto rest = ids.begin() + (std::ptrdiff_t)std::min(ids.size(), kAtOnce);
    std::string where = "<in name=\"ObjectGuid\">";
    for (auto id = ids.begin(); id != rest; ++id) where += "<value>" + escaped(*id) + "</value>";
    ids.erase(ids.begin(), rest);
    ask(object, properties, where + "</in>", [this, object, properties, ids, then, ready, refused](const Objects& some) {
      then(some);
      askEach(object, properties, ids, then, ready, refused);
    }, refused);
  }

  Json question() override {
    if (question_.xml.empty()) return Json();
    // as a robot asks: its user has no password
    const std::string body = "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body><GetData xmlns=\"http://tempuri.org/\"><clientId>" + client_ +
                             "</clientId><user>Vms</user><password></password><xmlData>" + escaped(question_.xml) + "</xmlData></GetData></s:Body></s:Envelope>";
    const Json headers = Json::object({{"Content-Type", "text/xml; charset=utf-8"}, {"SOAPAction", "\"http://tempuri.org/IGatewayService/GetData\""}});
    return Json::object({{"do", "request"}, {"method", "POST"}, {"url", url_}, {"headers", headers}, {"body", body}, {"timeoutMs", kTimeoutMs}});
  }

  void answered(int status, const std::string& body) override {
    const Question asked = std::exchange(question_, {});
    if (!status) return fail(Fault::Unreachable, "no answer from " + url_ + (body.empty() ? "" : ": " + body));
    const std::string answer = textIn(body, "GetDataResult");   // XML in a text
    if (status == 200 && answer.find("<ddmData") != std::string::npos && answer.find("<Error") == std::string::npos) {
      asked.then(objects(answer));
    } else {
      std::string why = textIn(answer, "message");
      if (why.empty()) why = textIn(body, "faultstring");
      why = std::string(asked.object) + ": HTTP " + std::to_string(status) + (why.empty() ? ", not an answer of DelPro" : ", " + why);
      if (status == 401 || status == 403) return fail(Fault::LoginRejected, why);
      if (!asked.refused) return fail(Fault::Unexpected, why);
      asked.refused(why);
    }
    if (reading() && question_.xml.empty()) done();
  }

  // ---- the milking robots, among all that milks

  void askRobots(std::function<void()> then) {
    ask("MilkingDevice", kRobot, "", [this, then](const Objects& devices) {
      robots_.clear();
      for (const Object& d : devices) {
        if (d["Active"] == "false") continue;
        if (d["DeviceType"] == "MS" || d["ObjectType"].compare(0, 3, "Vms") == 0) robots_.push_back(d);
        else noteOnce("left out, not a milking robot: " + d["Name"] + " (" + d["ObjectType"] + ")");
      }
      then();
    });
  }

  const Object* robot(const std::string& id) const {
    const auto it = std::find_if(robots_.begin(), robots_.end(), [&id](const Object& r) { return r.id("ObjectGuid") == id; });
    return it == robots_.end() ? nullptr : &*it;
  }

  void readMachines() {
    askRobots([this] {
      for (const Object& r : robots_) {
        Machine m;
        m.id = r["ObjectId"];
        m.name = r["Name"];
        m.kind = Kind::MilkingRobot;
        found.machines.push_back(std::move(m));
      }
    });
  }

  // ---- the herd

  void readAnimals() {
    Names all = kAnimal;
    all.insert(all.end(), more_.begin(), more_.end());
    ask("Animal", all, "", [this](const Objects& herd) {
      cows_.clear();
      for (const Object& o : herd) {
        remember(o);
        if (o["IsExited"] != "true" && !nobody(o)) found.animals.push_back(animal(o));
      }
    }, [this](const std::string& why) {
      const auto named = std::find_if(more_.begin(), more_.end(), [&why](const char* property) { return why.find(property) != std::string::npos; });
      if (named == more_.end()) return fail(Fault::Unexpected, why);
      note("left out: " + why);   // an older server, that does not have it
      more_.erase(named);
      readAnimals();
    });
  }

  Animal animal(const Object& o) const {
    Animal a;
    a.id = o.id("ObjectGuid");
    a.number = o["Number"];
    a.name = o["Name"];
    a.responder = o["TransponderID"];
    a.group = o["Group"];
    a.birthDate = dayOf(o["BirthDate"]);
    a.reproductionRaw = o["ReproductionStatus"];
    a.reproduction = reproduction(a.reproductionRaw);
    const std::string calving = dayOf(o["ExpectedCalvingDate"]);
    const bool dry = a.reproductionRaw == "Dry";
    if (dry && !calving.empty()) a.reproduction = Reproduction::Pregnant;   // "Dry" does not say so itself
    if (a.reproduction == Reproduction::Pregnant) a.expectedCalving = calving;
    if (const double n = toNumber(o["LactationNumber"]); !o["LactationNumber"].empty() && n >= 0) a.lactation = n;
    if (dry || o["IsDryingOff"] == "true") a.production = Production::Dry;
    else if (a.lactation) a.production = *a.lactation > 0 ? Production::Milking : Production::Young;
    if (a.production != Production::Young) {
      a.calvingDate = dayOf(o["LastLactationChangeDate"]);
      a.dryOffDate = dayOf(o["LastDryOffDate"]);
    }
    if (const std::string last = dayOf(o["LastInseminationDate"]); !last.empty()) a.inseminations.push_back({last, "", "", "", InseminationType::Unknown});
    if (const std::string last = dayOf(o["LastHeatDate"]); !last.empty()) a.heats.push_back({last, HeatMethod::Unknown});
    icar::count(a, now);
    a.inseminationsThisLactation.reset();   // only the last one is known
    return a;
  }

  /** The animal 0, "Unknown", that stands for one the server does not know. */
  static bool nobody(const Object& animal) { return animal["Number"] == "0"; }

  void remember(const Object& animal) {
    if (!nobody(animal)) cows_[animal.id("ObjectGuid")] = {animal["Number"], animal["Name"], animal["TransponderID"]};
  }

  // ---- presence: what is new since the last read. The server says only of which objects there is
  // news, so what happened at a robot, and to which cow, is asked after it.

  void readPresence() {
    for (const Object& r : robots_) places.at(r["ObjectId"], Kind::MilkingRobot).name = r["Name"];
    if (robots_.empty()) return;
    const Refused lost = [this](const std::string& why) {   // it does not know any more what we knew last: from now on
      known_.clear();
      fail(Fault::Unexpected, why);
    };
    ask("DataNotification", {"*"}, known_.empty() ? "" : "<lastKnownNotification>" + escaped(known_) + "</lastKnownNotification>", [this, lost](const Objects& heard) {
      std::string last = known_;
      std::vector<std::string> events;
      for (const Object& n : heard) {
        if (n.type == "LastNotification") last = n["Number"];
        else if (known_.empty()) continue;   // the first read only learns where the news is
        else if (n["ObjectType"] == "Animal") cows_.erase(n.id("ObjectId"));   // changed: asked for when she comes
        else if (n["ObjectType"] == "DeviceEvent" && robot(n.id("ParentId"))) events.push_back(n.id("ObjectId"));
      }
      events_.clear();
      askEach("DeviceEvent", kDeviceEvent, events, [this](const Objects& some) { events_.insert(events_.end(), some.begin(), some.end()); }, [this, last, lost] {
        std::set<std::string> cows;
        for (const Object& e : events_)
          if (!e["Animal"].empty() && !cows_.count(e.id("Animal"))) cows.insert(e.id("Animal"));
        askEach("Animal", kSighting, {cows.begin(), cows.end()}, [this](const Objects& some) { for (const Object& o : some) remember(o); }, [this, last] {
          tell();
          known_ = last;   // not before: when the server is gone halfway, the same is asked again
        }, lost);
      }, lost);
    }, lost);
  }

  void tell() {
    const auto at = [](const Object& e) { return timeMs(e["EventDateTime"]); };
    std::stable_sort(events_.begin(), events_.end(), [&at](const Object& a, const Object& b) { return at(a) < at(b); });
    if (told_.size() > kRemembered) told_.clear();
    for (const Object& e : events_) {
      const Object* const r = robot(e.id("Device"));
      if (!r || !at(e) || !told_.insert(e.id("ObjectGuid")).second) continue;   // there may be news of one more than once
      Place& p = places.at((*r)["ObjectId"], Kind::MilkingRobot);
      const auto cow = cows_.find(e.id("Animal"));
      const std::string& what = e["DeviceEventId"];
      if (what == kLeft) {
        places.visitEnded(p, at(e));
      } else if (what == kEntered) {
        if (cow == cows_.end()) note(p.name + ": a cow that DelPro does not know");
        else places.identified(p, cow->second, at(e));
      } else if (what == kMilking) {
        if (cow != cows_.end() && (!p.occupied() || p.animal.number != cow->second.number)) places.identified(p, cow->second, at(e));   // her entry was missed
        places.visitStarted(p, at(e));
      } else {
        noteOnce(p.name + ": passed over, an event " + what + " (" + e["Category"] + ")");
      }
    }
  }

  void tick() override { places.settle(now); }

  void noteOnce(const std::string& text) {
    if (noted_.insert(text).second) note(text);
  }

  struct Question { const char* object = ""; std::string xml; Then then; Refused refused; };
  Question question_;
  const std::string url_, client_ = newId();
  Objects robots_;
  std::map<std::string, Sighting> cows_;    // as far as they are known, by their id
  Names more_ = {"BirthDate", "LastDryOffDate", "IsDryingOff"};   // of an animal, next to kAnimal: as far as the server has it
  std::string known_;                       // the last news there was, by the server's count
  Objects events_;                          // what happened since, of the read that runs
  std::set<std::string> told_, noted_;
};

}  // namespace

extern const Driver delpro{"delpro", "DeLaval DelPro", {Machines, Animals, Presence}, "http", 28080, "none", Kind::Unknown, false, make<Delpro>};

}  // namespace agrigate
