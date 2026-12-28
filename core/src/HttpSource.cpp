#include "HttpSource.h"

#include <cctype>
#include <cstring>

namespace agrigate {
namespace {

constexpr int kTimeoutMs = 15000;

}  // namespace

std::string serverAt(const std::string& address, int port) {
  std::string base = address.find("://") == std::string::npos ? "http://" + address : address;
  while (!base.empty() && base.back() == '/') base.pop_back();
  for (size_t space; (space = base.find(' ')) != std::string::npos;) base.replace(space, 1, "%20");
  const size_t host = base.find("://") + 3, end = std::min(base.find('/', host), base.size());
  const size_t v6 = base.find(']', host), given = base.find(':', v6 < end ? v6 : host);
  if (port && given >= end) base.insert(end, ":" + std::to_string(port));   // 0: the scheme's own
  return base;
}

HttpSource::HttpSource(const Driver& d, const Settings& s) : Source(d, s), base_(serverAt(s.address, d.port)) {}

void HttpSource::start(What w) {
  read_ = [this, w] {
    if (w == Machines) readMachines();
    else if (w == Animals) readAnimals();
    else readPresence();
  };
  begin();
}

void HttpSource::startSetup(const std::string& user, const std::string& password) {
  read_ = [this, user, password] { setup(user, password); };
  begin();
}

void HttpSource::begin() {
  queue_.clear();
  leftOut_.clear();
  retried_ = false;
  proceed();
}

/** Nothing is asked: log in first, then the read itself. */
void HttpSource::proceed() {
  loggingIn_ = !in_;
  if (loggingIn_) {
    login();
    if (!reading() || !queue_.empty()) return;
    loggingIn_ = !(in_ = true);   // it took no request
  }
  read_();
  if (reading() && queue_.empty()) done(leftOut_);   // nothing had to be asked
}

std::string HttpSource::escape(const std::string& text, const char* keep) {
  static const char* const hex = "0123456789ABCDEF";
  std::string o;
  for (unsigned char c : text) {
    if (isalnum(c) || strchr("-._~", c) || strchr(keep, c)) o += (char)c;
    else (o += '%') += {hex[c >> 4], hex[c & 15]};
  }
  return o;
}

Json HttpSource::headersJson() const {
  Json j = Json::object({});
  for (const auto& h : headers) j.set(h.first.c_str(), h.second);
  return j;
}

Json HttpSource::request(const std::string& method, const std::string& path, const std::string& body, int timeoutMs) const {
  Json h = headersJson();
  h.set("Accept", "application/json");
  if (!body.empty()) h.set("Content-Type", "application/json");
  return Json::object({{"do", "request"}, {"method", method}, {"url", base_ + path}, {"headers", h}, {"body", body}, {"timeoutMs", timeoutMs}});
}

Json HttpSource::question() {
  if (queue_.empty()) return Json();
  const Request& r = queue_.front();
  return request(r.method, r.path, r.body, kTimeoutMs);
}

void HttpSource::answered(int status, const std::string& body) {
  if (queue_.empty()) return;
  const Request r = std::move(queue_.front());
  queue_.pop_front();
  const std::string what = r.method + " " + r.path, http = what + ": HTTP " + std::to_string(status);
  if (!status) return fail(Fault::Unreachable, "no answer from " + base_ + (body.empty() ? "" : ": " + body));
  if (loggingIn_ && (status == 400 || status == 401 || status == 403)) return fail(Fault::LoginRejected, http);
  if (status == 401 && !retried_) {   // the login ran out: once more from a new one
    retried_ = true;
    in_ = false;
    headers.clear();
    queue_.clear();
    found = {};
    return proceed();
  }
  bool good = status >= 200 && status < 300, json = good && r.method != "GET" && body.empty();
  const Json answer = good && !json ? Json::parse(body, &json) : Json();
  if (json) {
    r.then(answer);
  } else {
    const char* const forbids = status == 403 ? forbidden(r.path) : nullptr;
    const std::string why = (good ? what + ": not JSON" : http) + (forbids ? forbids : r.hint);
    // a 401 here is the second one: the server does not take the login it was just given
    if (!r.optional && !forbids) return fail(status == 401 ? Fault::LoginRejected : Fault::Unexpected, why);
    leftOut_ += (leftOut_.empty() ? "" : "; ") + why;
  }
  if (!reading() || !queue_.empty()) return;
  if (!loggingIn_) return done(leftOut_);
  if (headers.empty()) return fail(Fault::LoginRejected, what + ": no login in the answer");
  in_ = true;
  proceed();
}

Json HttpSource::webSocket(const char* path) const {
  return Json::object({{"kind", "websocket"}, {"url", "ws" + base_.substr(4) + path}, {"headers", headersJson()}});   // http -> ws, https -> wss
}

}  // namespace agrigate
