// The session with one source and the C API on it (core/session_c.h).
#include "Session.h"

#include <cstdio>
#include <cstring>

namespace agrigate {

namespace {
constexpr int64_t kSilentMs = 10000;   // a source that tells by itself and said nothing for this long is not there
}

Session::Session(const Driver& d, const std::string& a, std::string u, std::string p)
    : driver(d), address(a), user(std::move(u)), password(std::move(p)) {
  if (driver.clean) robot.reset(driver.clean(*this));
  const Link& link = d.links.front();
  if (!link.scheme) return;   // not http: the host reaches the address as it is
  base_ = address.find("://") == std::string::npos ? std::string(link.scheme) + "://" + address : address;
  while (!base_.empty() && base_.back() == '/') base_.pop_back();
  std::string host = base_.substr(base_.find("://") + 3);
  if (host.find(':', host.find(']') == std::string::npos ? 0 : host.find(']')) == std::string::npos)
    base_ += ":" + std::to_string(link.port);
}

void Session::ask(const char* method, const std::string& path, const std::string& body, Answer then, bool optional) {
  queue_.push_back({method, path, body, std::move(then), optional});
}

void Session::fail(int result, const std::string& why) {
  queue_.clear();
  result_ = result;
  error_ = why;
}

int Session::read(void (*start)(Session&), int64_t* updated) {
  if (!queue_.empty()) return SESSION_IN_PROGRESS;
  start_ = start;
  updated_ = updated;
  retried_ = false;
  result_ = SESSION_OK;
  error_.clear();
  if (driver.links.front().file) {   // the host hands the file in now
    result_ = SESSION_IN_PROGRESS;
  } else if (driver.incoming && !driver.stream) {   // the source tells by itself: nothing to ask, only whether it is still there
    if (!heard_ || now - heard_ >= kSilentMs) fail(SESSION_UNREACHABLE, "no message from " + address);
  } else {
    next();
  }
  return SESSION_OK;
}

void Session::next() {   // nothing is open: log in first, then the read itself
  loggingIn_ = headers.empty();
  if (!loggingIn_) return start_(*this);
  driver.login(*this);
  // a login that needs no request (a key the user gave, set straight into the headers): read now
  if (queue_.empty() && result_ == SESSION_OK && !headers.empty()) {
    loggingIn_ = false;
    start_(*this);
  }
}

std::string Session::request() const {
  if (queue_.empty()) return "";
  const Request& r = queue_.front();
  std::string o = "{\"method\":" + quote(r.method) + ",\"url\":" + quote(base_ + r.path) + ",\"headers\":{\"Accept\":\"application/json\"";
  if (!r.body.empty()) o += ",\"Content-Type\":\"application/json\"";
  for (const auto& h : headers) o += "," + quote(h.first) + ":" + quote(h.second);
  return o + "},\"body\":" + quote(r.body) + "}";
}

void Session::response(int status, const std::string& body) {
  if (queue_.empty()) return;
  Request r = std::move(queue_.front());
  queue_.pop_front();
  const std::string what = r.method + " " + r.path;
  if (status == 0) return fail(SESSION_UNREACHABLE, "no answer from " + base_);
  if (loggingIn_ && (status == 400 || status == 401 || status == 403))
    return fail(SESSION_LOGIN_REJECTED, what + ": HTTP " + std::to_string(status));
  if (status == 401 && !retried_) {   // the login ran out: once more from a new one
    retried_ = true;
    headers.clear();
    queue_.clear();
    return next();
  }
  bool good = status >= 200 && status < 300, json = good && r.method != "GET" && body.empty();
  Json answer = good && !json ? Json::parse(body, &json) : Json();
  if (json) {
    r.then(answer);
  } else {
    const std::string why = what + (good ? ": not JSON" : ": HTTP " + std::to_string(status));
    // a 401 here is the second one: the server does not take the login it was just given
    if (!r.optional) return fail(status == 401 ? SESSION_LOGIN_REJECTED : SESSION_UNEXPECTED, why);
    error_ += (error_.empty() ? "" : "; ") + why;
  }
  if (loggingIn_ && queue_.empty() && result_ == SESSION_OK) {   // logged in: now the read
    if (headers.empty()) return fail(SESSION_LOGIN_REJECTED, what + ": no login in the answer");
    next();
  }
  if (queue_.empty() && result_ == SESSION_OK) *updated_ = now;
}

void Session::fileRead() {
  if (result_ != SESSION_IN_PROGRESS) return;   // no read runs, or the driver refused the file
  result_ = SESSION_OK;
  *updated_ = now;
}

std::string Session::stream() {
  if (!driver.stream || headers.empty()) return "";
  linkDown();   // a new connection: nothing said on it yet
  driver.connected(*this);
  std::string o = "{\"url\":" + quote("ws" + base_.substr(4) + driver.stream) + ",\"headers\":{";   // http -> ws, https -> wss
  bool first = true;
  for (const auto& h : headers) {
    o += (first ? "" : ",") + quote(h.first) + ":" + quote(h.second);
    first = false;
  }
  return o + "}}";
}

bool Session::outgoing(std::string& datagram) {
  for (std::string bytes; robot && robot->outgoing(bytes);) out_.push_back(std::move(bytes));
  if (out_.empty()) return false;
  datagram = out_.front();
  return true;
}

// Every contract a driver can serve by reading: a new one adds its line here, its read to Driver,
// its data to Session and its header to core/. ("clean" is commands on a robot: Clean.h.)
const struct { const char* name; void (*Driver::*read)(Session&); } kContracts[] = {
    {"milk", &Driver::milk}, {"cow", &Driver::cow}, {"identity", &Driver::identity}};

std::string linkJson(const Link& l, bool stream) {
  std::string o = "{\"kind\":" + quote(l.kind);
  if (l.scheme) o += ",\"scheme\":" + quote(l.scheme);
  if (l.port) o += ",\"port\":" + std::to_string(l.port);
  const std::pair<const char*, const char*> texts[] = {{"service", l.service}, {"rx", l.rx}, {"tx", l.tx}, {"file", l.file}, {"addressPrefix", l.addressPrefix}};
  for (const auto& t : texts)
    if (t.second) o += ",\"" + std::string(t.first) + "\":" + quote(t.second);
  if (stream) o += ",\"stream\":true";
  return o + "}";
}

int32_t copyOut(const std::string& s, char* buf, int32_t size) {
  if (buf && size > 0) {
    size_t n = s.size() < (size_t)size - 1 ? s.size() : (size_t)size - 1;
    memcpy(buf, s.data(), n);
    buf[n] = 0;
  }
  return (int32_t)s.size();
}

std::string timeJson(int64_t ms) { return ms ? std::to_string(ms) : "null"; }

// days since 1970-01-01 and back (Howard Hinnant's civil calendar)
namespace {
int64_t daysFrom(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  return era * 146097 + (int64_t)(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}
}  // namespace

int64_t timeMs(const std::string& when) {
  int y, n = 0;
  unsigned mo, d, h = 0, mi = 0, sec = 0;
  if (sscanf(when.c_str(), "%4d-%2u-%2u%n", &y, &mo, &d, &n) != 3 || n != 10 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
  const char* rest = when.c_str() + 10;
  if (*rest == 'T' || *rest == ' ') {
    if (sscanf(rest + 1, "%2u:%2u:%2u%n", &h, &mi, &sec, &n) != 3) return 0;
    rest += 1 + n;
    if (*rest == '.') do rest++; while (*rest >= '0' && *rest <= '9');
  }
  int64_t t = ((daysFrom(y, mo, d) * 24 + h) * 60 + mi) * 60 + sec;
  unsigned zh, zm;
  if ((*rest == '+' || *rest == '-') && sscanf(rest + 1, "%2u:%2u", &zh, &zm) == 2) t -= (*rest == '+' ? 1 : -1) * (int64_t)(zh * 60 + zm) * 60;
  return t * 1000;
}

std::string timeText(int64_t ms) {
  int64_t s = ms / 1000 - (ms % 1000 < 0), z = s / 86400 - (s % 86400 < 0);
  s -= z * 86400;
  z += 719468;   // back from days (the same calendar)
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
  const unsigned sec = (unsigned)s;   // of the day
  char b[64];
  snprintf(b, sizeof b, "%04d-%02u-%02uT%02u:%02u:%02uZ", (int)(yoe + era * 400 + (m <= 2)), m, d, sec / 3600, sec / 60 % 60, sec % 60);
  return b;
}

}  // namespace agrigate

extern "C" {

int32_t session_drivers_json(char* buf, int32_t size) {
  using namespace agrigate;
  std::string o = "[";
  for (int i = 0; i < kDriverCount; i++) {
    const Driver& d = *kDrivers[i];
    o += std::string(i ? "," : "") + "{\"id\":" + quote(d.id) + ",\"name\":" + quote(d.name) + ",\"contracts\":[";
    bool first = true;
    for (const auto& c : kContracts)
      if (d.*c.read) { o += std::string(first ? "" : ",") + quote(c.name); first = false; }
    if (d.clean) o += std::string(first ? "" : ",") + "\"clean\"";
    o += std::string("],\"setup\":") + (d.setup ? "true" : "false") + ",\"links\":[";
    for (size_t l = 0; l < d.links.size(); l++) o += (l ? "," : "") + linkJson(d.links[l], d.stream);
    o += "]}";
  }
  return copyOut(o + "]", buf, size);
}

session* session_open(const char* driver, const char* address, const char* user, const char* password) {
  for (int i = 0; i < agrigate::kDriverCount; i++)
    if (driver && !strcmp(agrigate::kDrivers[i]->id, driver))
      return new session(*agrigate::kDrivers[i], address ? address : "", user ? user : "", password ? password : "");
  return nullptr;
}

void session_close(session* s) { delete s; }

void session_tick(session* s, int64_t now_ms) {
  s->now = now_ms;
  if (s->driver.tick) s->driver.tick(*s);
}

int32_t session_setup(session* s, const char* user, const char* password) {
  if (!s->driver.setup || !user || !*user || !password || !*password) return SESSION_UNSUPPORTED;
  s->setupUser = user;
  s->setupPassword = password;
  return s->read(s->driver.setup, &s->setUp);
}

int32_t session_request_json(session* s, char* buf, int32_t size) { return agrigate::copyOut(s->request(), buf, size); }

void session_response(session* s, int32_t status, const char* body, int32_t len) {
  s->response(status, body && len > 0 ? std::string(body, (size_t)len) : std::string());
}

int32_t session_stream_json(session* s, char* buf, int32_t size) { return agrigate::copyOut(s->stream(), buf, size); }

int32_t session_outgoing(session* s, uint8_t* buf, int32_t size) {
  std::string d;
  if (!s->outgoing(d)) return 0;
  if (buf && size >= (int32_t)d.size()) {
    memcpy(buf, d.data(), d.size());
    s->sent();
  }
  return (int32_t)d.size();
}

void session_incoming(session* s, const uint8_t* data, int32_t len, int64_t now_ms) {
  s->now = now_ms;
  if (!data || len <= 0) return;
  if (s->robot) s->robot->incoming(data, (size_t)len);
  else if (s->driver.incoming) s->driver.incoming(*s, std::string((const char*)data, (size_t)len));
  if (s->driver.links.front().file) s->fileRead();
}

void session_link_down(session* s) {
  if (s->robot) s->robot->linkDown();
  else s->linkDown();
}

void session_wait(session* s, int32_t ms) {
  if (s->robot) s->robot->wait(ms);
}

void session_stop(session* s) {
  if (s->driver.stop) s->driver.stop(*s);
}

int32_t session_result(session* s) { return s->result(); }

int32_t session_last_error(session* s, char* buf, int32_t size) { return agrigate::copyOut(s->error(), buf, size); }

}  // extern "C"
