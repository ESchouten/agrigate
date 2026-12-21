#include "HttpSource.h"

namespace agrigate {
namespace {

constexpr int kTimeoutMs = 15000;

}  // namespace

HttpSource::HttpSource(const Driver& d, const Settings& s) : Source(d, s) {
  base_ = s.address.find("://") == std::string::npos ? "http://" + s.address : s.address;
  while (!base_.empty() && base_.back() == '/') base_.pop_back();
  const std::string host = base_.substr(base_.find("://") + 3);
  const size_t v6 = host.find(']');
  if (host.find(':', v6 == std::string::npos ? 0 : v6) == std::string::npos) base_ += ":" + std::to_string(d.port);
}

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
  loggingIn_ = headers.empty();
  if (loggingIn_) {
    login();
    if (!reading() || !queue_.empty() || headers.empty()) return;
    loggingIn_ = false;   // a login that takes no request (a key the user gave)
  }
  read_();
  if (reading() && queue_.empty()) done(leftOut_);   // nothing had to be asked
}

Json HttpSource::headersJson() const {
  Json j = Json::object({});
  for (const auto& h : headers) j.set(h.first.c_str(), h.second);
  return j;
}

Json HttpSource::question() {
  if (queue_.empty()) return Json();
  const Request& r = queue_.front();
  Json h = headersJson();
  h.set("Accept", "application/json");
  if (!r.body.empty()) h.set("Content-Type", "application/json");
  return Json::object({{"do", "request"}, {"method", r.method}, {"url", base_ + r.path}, {"headers", h}, {"body", r.body}, {"timeoutMs", kTimeoutMs}});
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
    const std::string why = good ? what + ": not JSON" : http;
    // a 401 here is the second one: the server does not take the login it was just given
    if (!r.optional) return fail(status == 401 ? Fault::LoginRejected : Fault::Unexpected, why);
    leftOut_ += (leftOut_.empty() ? "" : "; ") + why;
  }
  if (!reading() || !queue_.empty()) return;
  if (!loggingIn_) return done(leftOut_);
  if (headers.empty()) return fail(Fault::LoginRejected, what + ": no login in the answer");
  proceed();
}

Json HttpSource::webSocket(const char* path) const {
  return Json::object({{"kind", "websocket"}, {"url", "ws" + base_.substr(4) + path}, {"headers", headersJson()}});   // http -> ws, https -> wss
}

}  // namespace agrigate
