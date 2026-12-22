#include "ApiServer.h"

#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_flash.h>
#include <esp_http_server.h>

#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

#include "Config.h"
#include "Log.h"
#include "OldApi.h"
#include "PinGate.h"
#include "Robot.h"

namespace server {

// A request may wait for its answer for a minute, or for as long as a route start takes, and many may do so
// at once: each is a parked request, not a task. The answers go out on the server's own task, so that a slow
// phone never holds up the robot.
struct Parked {
  httpd_req_t* request;   // null once it is over
};
using Waiting = std::shared_ptr<Parked>;
struct Reply {
  Waiting to;
  int status;
  std::string body;
};

static std::mutex mutex;
static httpd_handle_t httpd = nullptr;
static std::vector<Waiting> parked;
constexpr size_t kWaiting = 5;   // of the seven connections there can be: one stays free for a command, a stop too
static std::vector<Reply> outbox;
static Waiting listener;      // of the log
static uint32_t heard = 0;    // up to here
static PinGate gate;

static void over(const Waiting& w) {   // with the lock
  if (!w->request) return;
  httpd_req_async_handler_complete(w->request);
  w->request = nullptr;
  parked.erase(std::remove(parked.begin(), parked.end(), w), parked.end());
}

static void head(httpd_req_t* r, const char* type) {
  httpd_resp_set_type(r, type);
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "X-Content-Type-Options", "nosniff");
}

static esp_err_t reply(httpd_req_t* r, int status, const std::string& body) {
  const std::string line = std::to_string(status) + (status < 300 ? " OK" : status == 401 ? " Unauthorized" : " Refused");
  httpd_resp_set_status(r, line.c_str());
  if (status == 401) httpd_resp_set_hdr(r, "WWW-Authenticate", "Bearer");
  head(r, "application/json");
  return httpd_resp_send(r, body.data(), body.size());
}

/** On the server's task: what there is to send. */
static void flush(void*) {
  for (;;) {
    std::unique_lock<std::mutex> lock(mutex);
    if (outbox.empty()) break;
    const Reply out = std::move(outbox.front());
    outbox.erase(outbox.begin());
    httpd_req_t* const r = out.to->request;
    lock.unlock();   // stop() waits for this task before it ends the request
    if (!r) continue;
    reply(r, out.status, out.body);
    lock.lock();
    over(out.to);
  }
  std::unique_lock<std::mutex> lock(mutex);
  const Waiting to = listener;
  lock.unlock();
  char b[256];
  while (to && to->request && logged::more(heard)) {
    const size_t n = logged::read(heard, b, sizeof b);
    if (httpd_resp_send_chunk(to->request, b, n) == ESP_OK) continue;
    lock.lock();
    over(to);
    if (listener == to) listener = nullptr;
    return;
  }
}

static void send(const Waiting& to, int status, const std::string& body) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!to->request || !httpd) return;
  outbox.push_back({to, status, body});
  httpd_queue_work(httpd, flush, nullptr);   // when that is full: live() tries again
}

void live() {
  std::lock_guard<std::mutex> lock(mutex);
  if (httpd && (!outbox.empty() || (listener && logged::more(heard)))) httpd_queue_work(httpd, flush, nullptr);
}

// ---- of the device itself

static esp_err_t sendLog(httpd_req_t* r) {
  head(r, "text/plain; charset=utf-8");
  char b[256];
  uint32_t at = logged::first();
  while (const size_t n = logged::read(at, b, sizeof b))
    if (httpd_resp_send_chunk(r, b, n) != ESP_OK) return ESP_FAIL;
  return httpd_resp_send_chunk(r, nullptr, 0);
}

static void listen(const Waiting& w) {   // one at a time: a new one takes over
  std::lock_guard<std::mutex> lock(mutex);
  if (listener) over(listener);
  listener = w;
  heard = logged::first();
  head(w->request, "text/plain; charset=utf-8");
}

/** The core dump as the crash left it in flash. */
static esp_err_t sendCrash(httpd_req_t* r) {
  size_t at = 0, size = 0;
  if (esp_core_dump_image_get(&at, &size) != ESP_OK) return reply(r, 404, R"({"error":"notFound","message":"there was no crash"})");
  head(r, "application/octet-stream");
  char b[512];
  for (size_t done = 0; done < size; done += sizeof b) {
    const size_t n = std::min(sizeof b, size - done);
    if (esp_flash_read(nullptr, b, at + done, n) != ESP_OK || httpd_resp_send_chunk(r, b, n) != ESP_OK) return ESP_FAIL;
  }
  return httpd_resp_send_chunk(r, nullptr, 0);
}

// ---- a request

static std::string authorization(httpd_req_t* r) {
  char b[80] = "";
  httpd_req_get_hdr_value_str(r, "Authorization", b, sizeof b);
  return b;
}

static std::string body(httpd_req_t* r) {
  std::string all(std::min<size_t>(r->content_len, 1024), '\0');
  size_t got = 0;
  while (got < all.size()) {
    const int n = httpd_req_recv(r, &all[got], all.size() - got);
    if (n <= 0) break;
    got += n;
  }
  all.resize(got);
  return all;
}

static esp_err_t handle(httpd_req_t* r) {
  const std::string method = r->method == HTTP_GET ? "GET" : r->method == HTTP_POST ? "POST" : "?", target = r->uri, path = target.substr(0, target.find('?'));
  if (const int code = gate.check(authorization(r), config().pin, millis()); code != 200)
    return reply(r, code, code == 429 ? R"({"error":"unauthorized","message":"Too many wrong PINs. Try again in a minute."})"
                                      : R"({"error":"unauthorized","message":"That is not the robot's PIN."})");
  if (method == "GET" && path == "/api/log") return sendLog(r);
  if (method == "GET" && path == "/api/crash") return sendCrash(r);
  const std::string given = body(r);
  const auto w = std::make_shared<Parked>();
  {
    std::lock_guard<std::mutex> lock(mutex);
    if ((method == "GET" && parked.size() >= kWaiting) || httpd_req_async_handler_begin(r, &w->request) != ESP_OK)
      return reply(r, 503, R"({"error":"closed","message":"Too many wait for an answer at once."})");
    parked.push_back(w);
  }
  if (method == "GET" && path == "/api/log/live") {
    listen(w);
    live();
  } else if (const std::string asked = old::call(method, path); asked == "GET ") {
    const robot::Seen s = robot::seen();
    send(w, 200, old::answer({}, s.machine, s.age()).dump());
  } else if (!asked.empty()) {
    robot::ask("POST", robot::path(asked.substr(5)), "", [w](const agrigate::Answer& a) {
      const robot::Seen s = robot::seen();
      send(w, a.status == 200 ? 200 : 502, old::answer(a, s.machine, s.age()).dump());
    });
  } else {
    robot::ask(method, target, given, [w](const agrigate::Answer& a) { send(w, a.status, a.body.dump()); });
  }
  return ESP_OK;
}

// ---- on and off

bool running() { return httpd; }

bool start() {
  httpd_config_t how = HTTPD_DEFAULT_CONFIG();
  how.stack_size = 8192;   // a route started by an app takes 5.7 KB (measured 2026-12-22)
  how.task_priority = 1;
  how.core_id = 0;
  how.lru_purge_enable = true;
  how.uri_match_fn = httpd_uri_match_wildcard;
  httpd_uri_t all = {};
  all.uri = "/*";
  all.method = (httpd_method_t)HTTP_ANY;
  all.handler = handle;
  std::lock_guard<std::mutex> lock(mutex);
  if (const esp_err_t wrong = httpd_start(&httpd, &how)) {
    say("API: %s", esp_err_to_name(wrong));
    httpd = nullptr;
    return false;
  }
  httpd_register_uri_handler(httpd, &all);
  return true;
}

void stop() {
  std::unique_lock<std::mutex> lock(mutex);
  const httpd_handle_t it = std::exchange(httpd, nullptr);
  if (!it) return;
  outbox.clear();
  listener = nullptr;
  while (!parked.empty()) over(Waiting(parked.back()));
  lock.unlock();   // its task may wait for it
  httpd_stop(it);
}

}  // namespace server
