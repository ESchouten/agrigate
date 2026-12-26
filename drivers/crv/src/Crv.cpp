// CRV (crvbedrijf.nl), where a Dutch or Flemish farm keeps its herd book: the herd, its inseminations, pregnancy
// checks, heats, calvings and dry periods, read only. There is no public API: these are the calls that
// CRV's own web page makes, see ../API.md.
//
// It is somebody else's server on the internet, so it is asked little and slowly: once a day, one
// question at a time with a pause after each, and never again after a login that was refused. What was read
// is stored, so the herd is there at once when the program starts.
#include <algorithm>
#include <cstring>
#include <map>
#include <optional>
#include <random>
#include <set>

#include "Icar.h"
#include "Moment.h"
#include "Sha256.h"
#include "Source.h"

namespace agrigate {
namespace {

constexpr int64_t kHourMs = 3600000;
constexpr int64_t kPauseMs = 5000, kLongestPauseMs = 120000;   // after an answer; longer after one that took long
constexpr int kLoginTimeoutMs = 15000, kTimeoutMs = 120000;
constexpr size_t kCowsAtOnce = 10;     // then what they gave is stored
constexpr size_t kRoundsPerCow = 14;   // so many days at most until a cow is asked for again of whom nothing seemed to change

constexpr char kLoginServer[] = "https://auth.crv4all.com", kServer[] = "https://crvbedrijf.nl";
constexpr char kRealm[] = "/auth/realms/CRV/";
constexpr char kClient[] = "public-analysis-app";                     // CRV's own web page: it has no other for us
constexpr char kLanding[] = "https://crvbedrijf.nl/analysis/";        // where a login ends; it is never opened

std::string escape(const std::string& text) {
  static const char* const hex = "0123456789ABCDEF";
  std::string o;
  for (const unsigned char c : text) {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c && strchr("-._~", c))) o += (char)c;
    else (o += '%') += {hex[c >> 4], hex[c & 15]};
  }
  return o;
}

using Fields = std::vector<std::pair<const char*, std::string>>;

std::string form(const Fields& fields) {
  std::string o;
  for (const auto& f : fields) o += (o.empty() ? "" : "&") + std::string(f.first) + "=" + escape(f.second);
  return o;
}

std::string random() {
  std::random_device device;
  std::string bytes;
  for (int i = 0; i < 32; i++) bytes += (char)(device() & 255);
  return crv::base64url(bytes);
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
bool starts(const std::string& text, const std::string& with) { return text.compare(0, with.size(), with) == 0; }

/** What a host says of a request that failed, without the queries of addresses: the farm's numbers are in those. */
std::string bare(const std::string& why) {
  std::string o;
  bool query = false;
  for (const char c : why) {
    if (c == '?') query = true;
    else if (strchr(" ,]\n", c)) query = false;
    if (!query) o += c;
  }
  return o;
}

/** The value of [name] in what follows the "#" or "?" of an address, as it is written there. */
std::string parameter(const std::string& address, const std::string& name) {
  const size_t from = address.find_first_of("#?");
  if (from == std::string::npos) return "";
  const std::string all = "&" + address.substr(from + 1);
  const size_t at = all.find("&" + name + "=");
  if (at == std::string::npos) return "";
  const size_t begin = at + name.size() + 2;
  return all.substr(begin, all.find('&', begin) - begin);
}

std::string digits(const std::string& text) {
  std::string o;
  for (const char c : text) if (c >= '0' && c <= '9') o += c;
  return o;
}

/** As CRV writes a customer number: "NL_000000". */
std::string customerNumber(std::string text) {
  for (char& c : text) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
  return !text.empty() && digits(text) == text ? "NL_" + text : text;
}

/** What a token (a JWT) says of who logged in; "" when it does not. It came from CRV itself, over HTTPS: nobody else's word is in it. */
std::string claim(const std::string& token, const char* name) {
  const size_t from = token.find('.'), to = from == std::string::npos ? from : token.find('.', from + 1);
  return to == std::string::npos ? "" : Json::parse(crv::fromBase64url(token.substr(from + 1, to - from - 1)))[name].str();
}

/** Where the login page sends its form; "" when it has none. */
std::string formAddress(const std::string& page) {
  const size_t id = page.find("kc-form-login"), tag = id == std::string::npos ? id : page.rfind("<form", id);
  if (tag == std::string::npos) return "";
  const std::string all = page.substr(tag, page.find('>', id) - tag);
  const size_t at = all.find("action=");
  if (at == std::string::npos || at + 8 > all.size()) return "";
  std::string to = all.substr(at + 8, all.find(all[at + 7], at + 8) - at - 8);
  for (size_t amp; (amp = to.find("&amp;")) != std::string::npos;) to.erase(amp + 1, 4);
  return to;
}

Reproduction reproduction(const std::string& state) {
  if (state == "OPEN" || state == "NOT_PREGNANT") return Reproduction::Open;
  if (state == "INSEMINATION") return Reproduction::Inseminated;
  if (state == "PREGNANT") return Reproduction::Pregnant;
  return Reproduction::Unknown;   // "DRY" says nothing of it
}

InseminationType inseminationType(const std::string& source) {
  if (source == "KI") return InseminationType::Ai;    // an inseminator
  if (source == "DHZ") return InseminationType::Diy;  // "doe-het-zelf"
  return InseminationType::Unknown;
}

/** Hers of that day; a new one when there is none. */
Insemination& on(Animal& a, const std::string& date) {
  const auto it = std::find_if(a.inseminations.begin(), a.inseminations.end(), [&date](const Insemination& n) { return n.date == date; });
  if (it != a.inseminations.end()) return *it;
  a.inseminations.push_back({date});
  return a.inseminations.back();
}

template <class Event>
void add(std::vector<Event>& events, const Event& e) {
  if (std::none_of(events.begin(), events.end(), [&e](const Event& known) { return known.date == e.date; })) events.push_back(e);
}

Settings atMostHourly(Settings s) {
  if (s.refreshMs) s.refreshMs = std::max(s.refreshMs, kHourMs);   // the days that are counted; CRV itself is asked once a day
  return s;
}

class Crv : public Source {
 public:
  Crv(const Driver& driver, const Settings& s) : Source(driver, atMostHourly(s)), token_(settings.login), password_(settings.password) {
    rest_ = {60000, kHourMs, 60000};
    customer_ = customerNumber(farm("customerNumber"));
    recall();
  }

  /** When CRV was asked, not when what it said was looked at. */
  Report report(What w) const override {
    Report r = Source::report(w);
    r.updated = read_;
    return r;
  }

  /** Asked for by a person: also when the day is not over, but not every minute. */
  void refresh() override {
    if (reading()) return;   // under way
    wanted_ = true;
    Source::refresh();
  }

 private:
  /** What is known of a cow besides her record. */
  struct Cow {
    std::string now;    // what the herd's list says of her state, as JSON; "": it has nothing of her
    std::string then;   // and what it said when her events were read
    int64_t read = 0;   // that was then
  };

  std::string says(const char* english, const char* dutch) const { return settings.language == "nl" ? dutch : english; }
  std::string farm(const char* name) const {
    const auto it = settings.farm.find(name);
    return it == settings.farm.end() ? "" : it->second;
  }
  std::string server(const char* own) const {   // settings with an address: another in the place of both, as a test has
    std::string s = settings.address.empty() ? own : settings.address;
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
  }

  // ---- a read: what of the day's round is still to do. Its first part is the herd as it is; the lists and the
  // cows' events follow in reads of their own, so that what there is shows, and is stored, meanwhile.
  void start(What) override {
    for (Animal& a : animals) count(a);   // another day than when it was read
    const bool wanted = std::exchange(wanted_, false);
    if (refused_) return fail(Fault::LoginRejected, why_);   // until there is another password: never the same again
    if (wanted) resumeAt_ = 0;
    if (now < resumeAt_) return fail(Fault::Unexpected, why_);
    leftOut_.clear();
    missed_ = 0;
    room_ = settings.refreshMs ? kCowsAtOnce : animals.max_size();
    if (now - round_ >= (wanted ? kHourMs : kDayMs) || round_ > now) return readHerd();
    proceed();
  }

  void proceed() {
    if (lists_ < round_) return readLists();
    const Animal* a = next();
    if (!a || !room_) return ready();
    room_--;
    readEvents(*a);
  }

  /** What is known now is good to show. */
  void ready() {
    if (std::exchange(changed_, false)) save();
    const bool more = lists_ < round_ || next();
    found.animals = animals;
    done(leftOut_);
    if (more) sooner(Animals, now);
  }

  /** The next cow whose events are to be read; null when there is none. */
  const Animal* next() const {
    for (const Animal& a : animals) {
      const auto it = cows_.find(a.id);
      if (it != cows_.end() && !it->second.now.empty() && it->second.now != it->second.then && !skipped_.count(a.id)) return &a;
    }
    return nullptr;
  }

  // ---- the herd and its state
  void readHerd() {
    const int64_t began = now;
    withLogin([this, began] { readHerd(began); });   // that says which farm it is
  }

  void readHerd(int64_t began) {
    data("herd/animals", {{"locationId", place_.id}, {"locationNumberType", place_.type}, {"locationNumber", place_.number}, {"referenceDate", timeText(now).substr(0, 10)}}, [this, began](const Json& herd) {
      if (herd.items().empty()) return halt(says("CRV gives no animals for UBN ", "CRV geeft geen dieren bij UBN ") + place_.number);
      data("fertility/fertility-animals", {{"locationId", place_.id}, {"farmType", "all"}}, [this, began, herd](const Json& states) {
        put(herd, states);
        round_ = began;
        skipped_.clear();
        askAgain();
        if (settings.refreshMs) ready();
        else proceed();
      });
    });
  }

  void put(const Json& herd, const Json& states) {
    std::map<std::string, const Json*> stateOf;
    for (const Json& s : states.items()) stateOf[s["animalId"].str()] = &s;
    std::map<std::string, Animal> before;
    for (Animal& a : animals) before[a.id] = std::move(a);
    std::map<std::string, Cow> cows;
    animals.clear();
    // not every animal was given a number: then it is the one large on its ear tag, unless that would be two animals' number
    const auto number = [](const Json& h) { return h["number"].str().empty() ? h["shortIdentificationNumber"].str() : h["number"].str(); };
    std::map<std::string, int> used;
    for (const Json& h : herd.items())
      if (!h["isDeparted"].isTrue()) used[number(h)]++;
    for (const Json& h : herd.items()) {
      const std::string& id = h["id"].str();
      if (id.empty() || h["isDeparted"].isTrue()) continue;
      Animal a = std::move(before[id]);   // with the events that are known of her
      a.id = id;
      a.number = h["number"].str().empty() && used[number(h)] > 1 ? "" : number(h);
      a.name = h["name"].str();
      a.lifeNumber = icar::lifeNumber(h["identificationNumber"].str());
      a.birthDate = day(h["birthDate"].str());
      a.lactation = h["currentParity"].number();
      a.production = h["isMilking"].isTrue() ? Production::Milking : h["isDryCow"].isTrue() ? Production::Dry : h["isYoungStock"].isTrue() ? Production::Young : Production::Unknown;
      a.reproductionRaw = h["status"].str();
      a.daysInMilk.reset();
      a.pregnantDays.reset();
      a.inseminationsThisLactation.reset();
      a.expectedCalving.clear();
      Cow cow = cows_[id];
      cow.now.clear();
      const auto found = stateOf.find(id);
      const Json& s = found == stateOf.end() ? kNothing : *found->second;
      if (!s.isNull()) {
        Json listed = Json::object({});
        for (const char* what : {"state", "parity", "lastCalvingDate", "lastHeatDate", "lastInseminationDate", "expectedCalvingDate"}) listed.set(what, s[what]);
        cow.now = listed.dump();
        a.reproductionRaw = s["state"].str();
        a.calvingDate = std::max(a.calvingDate, day(s["lastCalvingDate"].str()));
        a.inseminationsThisLactation = s["inseminationCount"].number();
        const std::string date = day(s["lastInseminationDate"].str()), heat = day(s["lastHeatDate"].str());
        if (!heat.empty()) add(a.heats, {heat});
        if (!date.empty()) {
          Insemination& last = on(a, date);
          last.type = inseminationType(s["inseminationSource"].str());
          if (last.sireName.empty()) last.sireName = s["sireName"].str();
        }
      }
      a.reproduction = reproduction(a.reproductionRaw);
      const std::string expected = day(s["expectedCalvingDate"].str());
      if (a.reproductionRaw == "DRY" && !expected.empty()) a.reproduction = Reproduction::Pregnant;   // dry, for that calving
      if (a.reproduction == Reproduction::Pregnant) a.expectedCalving = expected;
      else if (h["isDoNotBreed"].isTrue()) a.reproduction = Reproduction::DoNotBreed;
      count(a);
      a.settle();
      cows[id] = std::move(cow);
      animals.push_back(std::move(a));
    }
    cows_ = std::move(cows);
  }

  /** A second pregnancy check, or a heat that was taken back, does not show in a cow's state: a few cows are
   *  asked for again each day, who were not for the longest time. */
  void askAgain() {
    std::vector<Cow*> all;
    for (auto& c : cows_)
      if (!c.second.now.empty()) all.push_back(&c.second);
    std::sort(all.begin(), all.end(), [](const Cow* a, const Cow* b) { return a->read < b->read; });
    all.resize((all.size() + kRoundsPerCow - 1) / kRoundsPerCow);
    for (Cow* c : all) c->then.clear();
  }

  // ---- the lists of the whole herd: the inseminations of the last year with their bulls, and the dry periods
  void readLists() {
    const auto left = [this](const char* path) {
      return [this, path](int status, std::function<void()> on) {   // the day's round goes on without it
        leftOut_ += (leftOut_.empty() ? "" : "; ") + std::string(path) + ": HTTP " + std::to_string(status);
        on();
      };
    };
    const auto dry = [this, left] {
      const auto on = [this] {
        lists_ = round_;
        proceed();
      };
      data("fertility/dry-periods", {{"locationId", place_.id}}, [this, on](const Json& periods) {
        for (const Json& p : periods.items())
          if (Animal* a = animal(p["animalId"].str())) a->dryOffDate = std::max(a->dryOffDate, day(p["dryOffDate"].str()));
        on();
      }, [left, on](int status) { left("fertility/dry-periods")(status, on); });
    };
    data("fertility/gestational-events", {{"locationId", place_.id}}, [this, dry](const Json& all) {
      for (const Json& one : all.items()) {
        Animal* a = animal(one["animalId"].str());
        if (!a) continue;
        for (const Json& e : one["fertilityCatalogEvents"].items()) {
          const std::string date = day(e["eventDate"].str());
          if (e["eventType"].str() != "INSEMINATION" || date.empty()) continue;
          Insemination& n = on(*a, date);
          n.sireName = e["detailText"].str();
          n.sireCode = e["detailTextExtra"].str();
        }
        count(*a);
        a->settle();
      }
      dry();
    }, [left, dry](int status) { left("fertility/gestational-events")(status, dry); });
  }

  // ---- all that happened to one cow, which is not in a list of the whole herd
  void readEvents(const Animal& cow) {
    const std::string id = cow.id;
    data("fertility/fertility-events", {{"animalId", id}, {"animalIdentificationNumber", cow.lifeNumber}}, [this, id](const Json& events) {
      missed_ = 0;
      Animal& a = *animal(id);
      Cow& c = cows_[id];
      if (!events.items().empty()) {
        const Json listed = Json::parse(c.now);   // the last ones, whatever this says
        const std::string heat = day(listed["lastHeatDate"].str()), insemination = day(listed["lastInseminationDate"].str());
        // the whole of it takes the place of what was known, but for the bulls: those are only in the lists
        const std::vector<Insemination> known = std::exchange(a.inseminations, {});
        a.pregnancyChecks.clear();
        a.heats.clear();
        for (const Json& e : events.items()) {
          const std::string date = day(e["eventDate"].str()), &type = e["eventType"].str();
          if (date.empty()) continue;
          if (type == "INSEMINATION") on(a, date);
          else if (type == "HEAT") add(a.heats, {date});
          else if (type == "PREGNANT") add(a.pregnancyChecks, {date, CheckResult::Pregnant});
          else if (type == "NOT_PREGNANT") add(a.pregnancyChecks, {date, CheckResult::NotPregnant});
          else if (type == "DOUBT") add(a.pregnancyChecks, {date, CheckResult::Unknown});
          else if (type == "DRY_OFF") a.dryOffDate = std::max(a.dryOffDate, date);
          else if (type == "CALVING") a.calvingDate = std::max(a.calvingDate, date);
        }
        if (!heat.empty()) add(a.heats, {heat});
        if (!insemination.empty()) on(a, insemination);
        for (Insemination& n : a.inseminations)
          for (const Insemination& k : known)
            if (k.date == n.date) n = k;
      }
      count(a);
      a.settle();
      c.then = c.now;
      c.read = now;
      proceed();
    }, [this, id](int status) {   // hers are not there: tomorrow again; but more in a row is CRV that is not there
      if (++missed_ > 1) return away("HTTP " + std::to_string(status));
      skipped_.insert(id);
      note("fertility/fertility-events: HTTP " + std::to_string(status) + says(" for one animal", " bij een dier"));
      proceed();
    });
  }

  /** The days, of today. CRV itself says how many inseminations it counts. */
  void count(Animal& a) const {
    const auto inseminations = a.inseminationsThisLactation;
    icar::count(a, now);
    if (inseminations) a.inseminationsThisLactation = inseminations;
  }

  Animal* animal(const std::string& id) {
    const auto it = std::find_if(animals.begin(), animals.end(), [&id](const Animal& a) { return a.id == id; });
    return it == animals.end() ? nullptr : &*it;
  }

  // ---- what is stored
  void save() {
    Json all = Json::array();
    for (const Animal& a : animals) {
      const Cow& c = cows_[a.id];
      Json j = json(a, true);
      j.set("listed", c.now);
      j.set("eventsOf", c.then);
      j.set("eventsRead", timeJson(c.read));
      all.add(std::move(j));
    }
    store(Json::object({{"user", settings.user}, {"customerNumber", customer_}, {"ubn", place_.number}, {"ubnType", place_.type}, {"locationId", place_.id},
                        {"read", timeJson(read_)}, {"round", timeJson(round_)}, {"lists", timeJson(lists_)}, {"animals", std::move(all)}}));
  }

  void recall() {
    const Json& s = settings.stored;
    const std::string ubn = digits(farm("ubn"));
    if (s.isNull() || s["user"].str() != settings.user || (!customer_.empty() && customer_ != s["customerNumber"].str()) || (!ubn.empty() && ubn != digits(s["ubn"].str()))) return;   // another farm's
    customer_ = s["customerNumber"].str();
    place_ = {s["locationId"].str(), s["ubn"].str(), s["ubnType"].str()};
    read_ = timeMs(s["read"].str());
    round_ = timeMs(s["round"].str());
    lists_ = timeMs(s["lists"].str());
    for (const Json& j : s["animals"].items()) {
      animals.push_back(agrigate::animal(j));
      cows_[animals.back().id] = {j["listed"].str(), j["eventsOf"].str(), timeMs(j["eventsRead"].str())};
    }
  }

  // ---- asking: one question at a time, and a pause after each
  struct Step {
    Json request;
    bool token;   // it changes the token: the answer has to be waited for
    std::function<void(int status, const std::string& body)> then;
  };

  Json request(const std::string& method, const std::string& url, const std::string& body, Json headers, int timeoutMs) const {
    headers.set("User-Agent", "Agrigate");
    return Json::object({{"do", "request"}, {"method", method}, {"url", url}, {"headers", std::move(headers)}, {"body", body}, {"timeoutMs", timeoutMs}});
  }

  Json question() override {
    if (!step_) return Json();
    if (!next_) next_ = now + kPauseMs;   // another program, or this one before it was started again, may have asked just now
    if (now < next_ && next_ - now <= kLongestPauseMs) return Json();
    askedAt_ = now;
    exchanging_ = step_->token;
    return step_->request;
  }

  void answered(int status, const std::string& body) override {
    exchanging_ = false;
    next_ = now + std::clamp((now - askedAt_) * 2, kPauseMs, kLongestPauseMs);
    if (!step_) return;
    const Step step = std::move(*step_);
    step_.reset();
    step.then(status, body);
  }

  /** The program ends: a new token that is under way takes the place of the one that is kept. */
  bool left() const override { return !exchanging_; }

  /** One of the calls that only read, for this farm. [missed]: it is not there (an error status), and that is no reason to stop.
   *  [herd]: it is a list, of the animals; else it is about the farm. */
  void data(const char* path, const Fields& query, std::function<void(const Json&)> then, std::function<void(int)> missed = nullptr, bool herd = true) {
    withLogin([=] {
      Json headers = Json::object({{"Accept", "application/json"}, {"Authorization", "Bearer " + access_}, {"helixs-token", helixs_}, {"X-CustomerNumber", customer_}});
      const std::string url = server(kServer) + "/analysis/api/" + path + "?" + form({{"customerNumber", customer_}}) + (query.empty() ? "" : "&") + form(query);
      step_ = Step{request("GET", url, "", std::move(headers), kTimeoutMs), false, [=](int status, const std::string& body) {
        const std::string what = std::string(path) + ": HTTP " + std::to_string(status);
        if (!status) return away(bare(body));
        if (status == 401 || status == 403) {   // it does not take what it gave itself: asking on would not help
          access_.clear();
          return halt(what + says(": CRV does not give this login the farm's data", ": CRV geeft deze login de gegevens van het bedrijf niet"));
        }
        if (status == 200) {
          bool ok;
          const Json answer = Json::parse(body.empty() ? "[]" : body, &ok);
          const bool known = herd ? answer.isArray() || answer.isNull() || (answer.isObject() && answer.members().empty()) : answer.isObject();
          if (!ok || !known) return halt(what + says(", not what is known of CRV", ", niet wat van CRV bekend is"));
          if (herd) read_ = now;
          if (herd) changed_ = true;
          return then(answer);
        }
        if (missed) return missed(status);
        if (status >= 500 || status == 429) return away(what);
        halt(what);
      }};
    });
  }

  /** CRV cannot be reached, or cannot answer: again in a while. */
  void away(const std::string& why) {
    if (std::exchange(changed_, false)) save();
    fail(Fault::Unreachable, says("no answer from CRV: ", "geen antwoord van CRV: ") + why);
  }

  /** It answers what cannot be right: not again today, unless somebody asks for it. */
  void halt(const std::string& why) {
    if (std::exchange(changed_, false)) save();
    resumeAt_ = now + kDayMs;
    why_ = why;
    fail(Fault::Unexpected, why);
  }

  // ---- the login: that of CRV's own web page (Keycloak, OpenID Connect with PKCE). The password is needed once: it
  // gives a token that is good for two weeks, and each day's round gets a new one for it.
  void withLogin(std::function<void()> then) {
    if (!access_.empty() && now < accessUntil_) return then();
    access_.clear();
    then_ = std::move(then);
    const Json kept = Json::parse(token_);
    const int64_t until = timeMs(kept["until"].str());
    if (!kept["token"].str().empty() && kept["user"].str() == settings.user && (!until || now < until)) return exchange(kept["token"].str());
    if (!kept["refused"].str().empty() && kept["refused"].str() == trace() && now < until) return refuse(unknown());   // a farm without a screen, started again
    if (!kept["token"].str().empty() && password_.empty()) return refuse(loginAgain());
    if (settings.user.empty() || password_.empty()) return refuse(says("log in with the e-mail address and password of CRV", "log in met het e-mailadres en wachtwoord van CRV"));
    openLogin();
  }

  std::string loginAgain() const { return says("the login with CRV has expired: give the password again", "de login bij CRV is verlopen: vul het wachtwoord opnieuw in"); }

  std::string strange() const { return says("the login page of CRV is not the one that is known", "de inlogpagina van CRV is niet de bekende"); }
  std::string unknown() const { return says("CRV does not know this e-mail address with this password", "CRV kent dit e-mailadres met dit wachtwoord niet"); }

  /** To know this password again, and too little to find it by. */
  std::string trace() const { return password_.empty() ? "" : crv::base64url(crv::sha256(settings.user + "\n" + password_)).substr(0, 3); }

  /** The login is over, until somebody does something about it. [kept]: instead of what was kept of it. */
  void refuse(const std::string& why, const std::string& kept = "") {
    refused_ = true;
    why_ = why;
    if (!kept.empty() || !Json::parse(token_)["token"].str().empty() || !password_.empty()) keepLogin(kept);
    fail(Fault::LoginRejected, why);
  }

  void ask(const std::string& method, const std::string& url, const std::string& body, Json headers, bool whole, bool token, std::function<void(int, const std::string&)> then) {
    if (!body.empty()) headers.set("Content-Type", "application/x-www-form-urlencoded");
    std::string cookies;
    for (const auto& c : cookies_) cookies += (cookies.empty() ? "" : "; ") + c.first + "=" + c.second;
    if (whole && !cookies.empty()) headers.set("Cookie", cookies);
    Json r = request(method, url, body, std::move(headers), kLoginTimeoutMs);
    r.set("secret", true);
    if (whole) r.set("whole", true);
    step_ = Step{std::move(r), token, [this, then](int status, const std::string& answer) {
      if (!status || status >= 500 || status == 429) return away(status ? "login: HTTP " + std::to_string(status) : bare(answer));
      then(status, answer);
    }};
  }

  void openLogin() {
    token_.clear();
    cookies_.clear();
    verifier_ = random();
    state_ = random();
    const std::string url = server(kLoginServer) + kRealm + "protocol/openid-connect/auth?" + form({
        {"client_id", kClient}, {"redirect_uri", kLanding}, {"state", state_}, {"nonce", random()}, {"response_mode", "fragment"}, {"response_type", "code"},
        {"scope", "openid"}, {"code_challenge", crv::base64url(crv::sha256(verifier_))}, {"code_challenge_method", "S256"}, {"ui_locales", "en"}});
    ask("GET", url, "", Json::object({{"Accept", "text/html"}}), true, false, [this](int status, const std::string& answer) {
      const Json page = Json::parse(answer);
      remember(page["cookies"]);
      std::string to = formAddress(page["body"].str());
      if (starts(to, "/")) to = server(kLoginServer) + to;
      // the password goes to CRV's login and nowhere else, whatever the page says
      if (status != 200 || !starts(to, server(kLoginServer) + kRealm + "login-actions/authenticate")) return halt(strange());
      ask("POST", to, form({{"username", settings.user}, {"password", password_}, {"rememberMe", "on"}, {"credentialId", ""}}), Json::object({{"Accept", "text/html"}}), true, false,
          [this](int, const std::string& answer) { landed(Json::parse(answer)); });
    });
  }

  void remember(const Json& cookies) {
    for (const Json& c : cookies.items()) {
      const std::string& text = c.str();
      const size_t is = text.find('='), end = std::min(text.find(';'), text.size());
      if (is != std::string::npos && is < end) cookies_[text.substr(0, is)] = text.substr(is + 1, end - is - 1);
    }
  }

  /** Where the login form led to. */
  void landed(const Json& answer) {
    const std::string &to = answer["location"].str(), &page = answer["body"].str(), code = parameter(to, "code");
    if (starts(to, kLanding) && !code.empty() && parameter(to, "state") == state_)
      return tokens({{"grant_type", "authorization_code"}, {"client_id", kClient}, {"redirect_uri", kLanding}, {"code_verifier", verifier_}}, "&code=" + code, says("CRV did not finish the login", "CRV maakte de login niet af"));
    if (has(page, "kc-otp-login-form") || has(page, "name=\"otp\"")) return refuse(says("CRV asks for a code as well, which Agrigate cannot give yet", "CRV vraagt ook om een code, en dat kan Agrigate nog niet"));
    if (!to.empty() || has(page, "kc-terms") || has(page, "password-new")) return refuse(says("CRV wants to ask you something first: log in once at crvbedrijf.nl, then try again", "CRV wil je eerst iets vragen: log een keer in op crvbedrijf.nl en probeer het dan opnieuw"));
    if (!has(page, "kc-form-login")) return halt(strange());
    // the same once more could lock the account: not today, whoever starts the program again
    refuse(unknown(), Json::object({{"refused", trace()}, {"until", timeJson(now + kDayMs)}}).dump());
  }

  void exchange(const std::string& token) { tokens({{"grant_type", "refresh_token"}, {"client_id", kClient}, {"refresh_token", token}}, "", loginAgain()); }

  /** [code]: as it was in the address. [refused]: what it means when it gives none. */
  void tokens(const Fields& fields, const std::string& code, const std::string& refused) {
    ask("POST", server(kLoginServer) + kRealm + "protocol/openid-connect/token", form(fields) + code, Json::object({{"Accept", "application/json"}}), false, true, [this, refused](int status, const std::string& body) {
      const Json answer = Json::parse(body);
      const std::string &access = answer["access_token"].str(), &refresh = answer["refresh_token"].str();
      if (status != 200 && status != 400 && status != 401) return halt("login: HTTP " + std::to_string(status));   // it says nothing of the token
      if (status == 200 && access.empty()) return halt(strange());
      if (status != 200) {
        if (password_.empty() || token_.empty()) return refuse(refused);
        return openLogin();   // there is a password still (a farm without a screen): once more, from the start
      }
      access_ = access;
      accessUntil_ = now + (int64_t)(answer["expires_in"].num(300) * 800);   // a new one well before it ends
      if (!refresh.empty()) {
        const double seconds = answer["refresh_expires_in"].num(0);
        token_ = Json::object({{"user", settings.user}, {"token", refresh}, {"until", seconds > 0 ? timeJson(now + (int64_t)(seconds * 1000)) : Json()}}).dump();
        keepLogin(token_);   // before anything else: the one before may be of no use any more
      }
      const std::string own = claim(answer["id_token"].str(), "customer_number");
      if (farm("customerNumber").empty() && !own.empty()) customer_ = customerNumber(own);
      if (customer_.empty()) {
        access_.clear();
        return halt(says("CRV does not say which customer number this login has: fill it in", "CRV zegt niet welk klantnummer bij deze login hoort: vul het in"));
      }
      helixs();
    });
  }

  /** The second token, that CRV wants next to the first with every question. */
  void helixs() {
    ask("GET", server(kServer) + "/analysis/api/registration/helixs-token?" + form({{"customerNumber", customer_}}), "",
        Json::object({{"Accept", "application/json, text/plain"}, {"Authorization", "Bearer " + access_}, {"X-CustomerNumber", customer_}}), false, false, [this](int status, const std::string& body) {
      const Json answer = Json::parse(body);
      helixs_ = answer.isObject() ? "" : answer.isText() ? answer.str() : body;
      for (const char* key : {"helixsToken", "helixs-token", "token", "access_token", "accessToken", "value"})
        if (helixs_.empty() && answer.isObject()) helixs_ = answer[key].str();
      if (status != 200 || helixs_.empty() || helixs_[0] == '<') {
        access_.clear();
        return halt(says("CRV does not let this login into the farm", "CRV geeft deze login geen toegang tot het bedrijf"));
      }
      findPlace();
    });
  }

  /** Where the farm's cattle is, which CRV wants to hear with every question: its web page asks this after a login too. */
  void findPlace() {
    const auto then = std::exchange(then_, nullptr);
    data("me", {}, [this, then](const Json& me) {
      if (choose(me["locations"])) then();
    }, [this, then](int status) {
      if (place_.id.empty()) return halt("me: HTTP " + std::to_string(status));
      then();   // the one of before
    }, false);
  }

  /** The one place there is with cattle, or that of the UBN in the settings. */
  bool choose(const Json& places) {
    const std::string wanted = digits(farm("ubn"));
    std::vector<Place> good;
    std::string all;
    for (const Json& p : places.items()) {
      const std::string& kind = p["type"].str();
      if (kind == "REARING" || kind == "TEMPORARY_STAY") continue;   // as CRV's page does
      const bool belgian = p["countryCode"].str() == "BE";
      const Place place{p["id"].str(), p[belgian ? "exploitatie" : "ubn"]["locationNumber"].str(), belgian ? "UVN" : "UBN"};
      if (place.id.empty() || place.number.empty()) continue;
      all += (all.empty() ? "" : ", ") + place.number + (p["name"].str().empty() ? "" : " (" + p["name"].str() + ")");
      if (wanted.empty() || digits(place.number) == wanted) good.push_back(place);
    }
    if (good.size() == 1) {
      place_ = good[0];
      return true;
    }
    if (all.empty()) halt(says("CRV knows no place with cattle for this login", "CRV kent bij deze login geen locatie met vee"));
    else if (good.empty()) halt(says("CRV does not have this UBN with this login, but: ", "CRV heeft deze UBN niet bij deze login, maar wel: ") + all);
    else halt(says("CRV has several places with this login, fill in the UBN of the one with the cows: ", "CRV heeft bij deze login meer locaties, vul de UBN in van die met de koeien: ") + all);
    return false;
  }

  static const Json kNothing;

  struct Place {
    std::string id, number, type;   // CRV's own code; the official number, and which kind that is ("UBN")
  };
  std::string customer_;
  Place place_;
  int64_t read_ = 0, round_ = 0, lists_ = 0;   // the last answer; when the last round began; and that whose lists were read
  std::map<std::string, Cow> cows_;            // by the animal's id
  std::set<std::string> skipped_;              // whose events were not there this round
  size_t room_ = 0;                            // for cows in this read
  int missed_ = 0;                             // in a row
  std::string leftOut_;
  bool changed_ = false, wanted_ = false;

  bool refused_ = false;
  int64_t resumeAt_ = 0;
  std::string why_;

  std::optional<Step> step_;
  int64_t next_ = 0, askedAt_ = 0;
  bool exchanging_ = false;

  std::string token_, password_;   // the one that is kept, as JSON; and what the user gave
  std::string access_, helixs_;
  int64_t accessUntil_ = 0;
  std::function<void()> then_;
  std::map<std::string, std::string> cookies_;
  std::string verifier_, state_;
};

const Json Crv::kNothing;

}  // namespace

extern const Driver crv_{"crv", "CRV", {Animals}, "http", 0, "user", Kind::Unknown, false, make<Crv>, nullptr, kServer, {"customerNumber", "ubn"}, true};

}  // namespace agrigate
