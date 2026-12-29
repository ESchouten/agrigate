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
#include "PinGate.h"
#include "Robot.h"
#include "RunLog.h"
#include "Runs.h"

namespace server {

// A request may wait for its answer for a minute, or for as long as a route start takes, and many may do so
// at once: each is a parked request, not a task. The answers go out on the server's own task, the only one that
// touches a request, so that a slow phone never holds up the robot.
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
static bool stopping = false;
static bool woken = false;    // the server's task will come and look
static PinGate gate;

static void over(const Waiting& w) {
  std::unique_lock<std::mutex> lock(mutex);
  httpd_req_t* const r = std::exchange(w->request, nullptr);
  parked.erase(std::remove(parked.begin(), parked.end(), w), parked.end());
  lock.unlock();
  if (r) httpd_req_async_handler_complete(r);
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

static void work(void*);

static bool more() { return stopping ? !parked.empty() : !outbox.empty() || (listener && logged::more(heard)); }

/** With the lock: has the server's task do what there is, if anything. Never twice at once: what that task is told
 *  waits in a queue of six, and ending a request takes a place there too. Full, it would wait for itself for ever. */
static void wake() {
  if (httpd && !woken && more()) woken = httpd_queue_work(httpd, work, nullptr) == ESP_OK;
}

/** On the server's task: one answer, or a piece of the log. For the next one it is woken again. */
static void work(void*) {
  std::unique_lock<std::mutex> lock(mutex);
  woken = false;
  if (stopping) {
    const Waiting w = parked.empty() ? nullptr : parked.back();
    lock.unlock();
    if (w) over(w);
  } else if (!outbox.empty()) {
    const Reply out = std::move(outbox.front());
    outbox.erase(outbox.begin());
    lock.unlock();
    reply(out.to->request, out.status, out.body);
    over(out.to);
  } else if (const Waiting to = listener) {
    lock.unlock();
    char b[256];
    const size_t n = logged::read(heard, b, sizeof b);
    if (n && httpd_resp_send_chunk(to->request, b, n) != ESP_OK) over(to);
  }
  if (!lock) lock.lock();
  if (listener && !listener->request) listener = nullptr;
  wake();
}

static void send(const Waiting& to, int status, std::string body) {
  std::lock_guard<std::mutex> lock(mutex);
  if (stopping || !to->request) return;
  outbox.push_back({to, status, std::move(body)});
  wake();
}

void live() {
  std::lock_guard<std::mutex> lock(mutex);
  wake();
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
  if (listener) over(listener);
  head(w->request, "text/plain; charset=utf-8");
  std::lock_guard<std::mutex> lock(mutex);
  listener = w;
  heard = logged::first();
  wake();
}

/** The lines after [at], as many as one small answer holds, and the last crash. */
static esp_err_t sendDevice(httpd_req_t* r, uint32_t at) {
  using agrigate::Json;
  std::string lines(1024, '\0');
  lines.resize(logged::readLines(at, lines.data(), lines.size()));
  const std::string crash = logged::crash();
  return reply(r, 200, Json::object({{"version", kVersion}, {"uptimeMs", (int64_t)millis()}, {"log", std::move(lines)}, {"last", (int64_t)at},
                                     {"crash", crash.empty() ? Json() : Json::object({{"text", crash}, {"restarted", logged::crashed()}})}}).dump());
}

/** The core dump as the crash left it in flash. */
static esp_err_t sendCrash(httpd_req_t* r) {
  size_t at = 0, size = 0;
  if (esp_core_dump_image_get(&at, &size) != ESP_OK) return reply(r, 404, R"({"error":"notFound","message":"there was no crash"})");
  head(r, "application/octet-stream");
  std::string piece(512, '\0');
  for (size_t done = 0; done < size; done += piece.size()) {
    const size_t n = std::min(piece.size(), size - done);
    if (esp_flash_read(nullptr, piece.data(), at + done, n) != ESP_OK || httpd_resp_send_chunk(r, piece.data(), n) != ESP_OK) return ESP_FAIL;
  }
  return httpd_resp_send_chunk(r, nullptr, 0);
}

/** The runs of the robot, as many as there are in the period that is asked for. */
static esp_err_t sendRuns(httpd_req_t* r, const std::string& target) {
  const auto period = agrigate::RunLog::period(agrigate::Farm::query(target));
  if (!period) return reply(r, 400, R"({"error":"badRequest","message":"'from' and 'to' have to be times: 2026-12-01T00:00:00Z"})");
  head(r, "application/json");
  std::string text = R"({"runs":[)";
  bool first = true, went = true;
  runs::read(*period, [&](const std::string& line) {
    text += (std::exchange(first, false) ? "" : ",") + line;
    if (text.size() > 1024) went = httpd_resp_send_chunk(r, text.data(), text.size()) == ESP_OK, text.clear();
    return went;
  });
  text += "]}";
  return went && httpd_resp_send_chunk(r, text.data(), text.size()) == ESP_OK ? httpd_resp_send_chunk(r, nullptr, 0) : ESP_FAIL;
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

/** With the lock: for one more who only looks, or who [waits] too. What the robot needs goes before that: 16 KB for a
 *  connection with it, 5 KB more for what it does then. All who wait may get the same news at once, 1.5 KB each.
 *  An app that may not wait looks now and then instead, so that is answered for longer. And [steps] of a route that is
 *  read now are lost when nobody takes them: the robot has all it needs by then. */
static bool room(bool waits, bool steps) {
  return (!waits || parked.size() < kWaiting) && heapFree() >= (steps ? 0 : robot::connected() ? 5 : 21) * 1024 + (parked.size() + waits) * 1536 + 8 * 1024;
}

static esp_err_t handle(httpd_req_t* r) {
  const std::string method = r->method == HTTP_GET ? "GET" : r->method == HTTP_POST ? "POST" : "?", target = r->uri, path = target.substr(0, target.find('?'));
  if (const int code = gate.check(authorization(r), config().pin, millis()); code != 200)
    return reply(r, code, code == 429 ? R"({"error":"unauthorized","message":"Too many wrong PINs. Try again in a minute."})"
                                      : R"({"error":"unauthorized","message":"That is not the robot's PIN."})");
  if (method == "GET" && path == "/api/device") {
    const size_t after = target.find("after=");
    return sendDevice(r, after == std::string::npos ? 0 : strtoul(target.c_str() + after + 6, nullptr, 10));
  }
  if (method == "GET" && path == "/api/log") return sendLog(r);
  if (method == "GET" && path == robot::path("runs")) return sendRuns(r, target);
  if (method == "GET" && path == "/api/crash") return sendCrash(r);
  const std::string given = body(r);
  const auto w = std::make_shared<Parked>();
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (stopping || (method == "GET" && !room(target.find("wait=") != std::string::npos, path.find("/routes/steps") != std::string::npos)) || httpd_req_async_handler_begin(r, &w->request) != ESP_OK)
      return reply(r, 503, R"({"error":"closed","message":"Too many ask for something at once."})");
    parked.push_back(w);
  }
  if (method == "GET" && path == "/api/log/live") {
    listen(w);
  } else {
    robot::ask(method, target, given, [w](const agrigate::Answer& a) { send(w, a.status, a.body.dump()); });
  }
  return ESP_OK;
}

// ---- on and off

bool running() { return httpd; }

bool start() {
  httpd_config_t how = HTTPD_DEFAULT_CONFIG();
  how.stack_size = 7168;   // GET /api takes 6.1 KB, most of all. What goes over it crashes the device: keep buffers on the heap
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
  stopping = woken = false;
  httpd_register_uri_handler(httpd, &all);
  return true;
}

void stop() {
  std::unique_lock<std::mutex> lock(mutex);
  if (!httpd) return;
  stopping = true;
  outbox.clear();
  while (!parked.empty()) {
    wake();
    lock.unlock();
    delay(5);
    lock.lock();
  }
  const httpd_handle_t it = std::exchange(httpd, nullptr);
  lock.unlock();   // its task may wait for it
  httpd_stop(it);
}

}  // namespace server
