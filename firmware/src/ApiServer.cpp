#include "ApiServer.h"

#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_flash.h>
#include <esp_http_server.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "Config.h"
#include "Json.h"
#include "Log.h"
#include "PinGate.h"
#include "Robot.h"
#include "RunLog.h"
#include "Runs.h"

namespace server {

// A request may wait for its answer for a minute, or for as long as a route start takes, and many may do so
// at once: each is a parked request, not a task. Immediate answers bypass parking completely to avoid the
// async request copy (~1.5 KB). Answers for parked requests go out on the server's own task, the only one
// that touches a request, so that a slow phone never holds up the robot.
struct Parked {
  httpd_req_t* request = nullptr;   // null once it is over, or before it is parked
  bool parked = false;
  bool ready = false;
  bool abandoned = false;
  int status = 200;
  std::string body;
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
  char line[24];
  snprintf(line, sizeof line, "%d %s", status, status < 300 ? "OK" : status == 401 ? "Unauthorized" : "Refused");
  httpd_resp_set_status(r, line);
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
    char b[192];
    const size_t n = logged::read(heard, b, sizeof b);
    if (n && httpd_resp_send_chunk(to->request, b, n) != ESP_OK) over(to);
  }
  if (!lock) lock.lock();
  if (listener && !listener->request) listener = nullptr;
  wake();
}

static void send(const Waiting& to, int status, std::string body) {
  std::lock_guard<std::mutex> lock(mutex);
  if (stopping || to->abandoned) return;
  if (!to->parked) {
    to->status = status;
    to->body = std::move(body);
    to->ready = true;
    return;
  }
  if (!to->request) return;
  outbox.push_back({to, status, std::move(body)});
  wake();
}

void live() {
  std::lock_guard<std::mutex> lock(mutex);
  wake();
}

// ---- of the device itself (noinline + heap buffers so handle() never pays their stack on GET /api)

__attribute__((noinline)) static esp_err_t sendLog(httpd_req_t* r) {
  head(r, "text/plain; charset=utf-8");
  std::string piece(192, '\0');
  uint32_t at = logged::first();
  while (const size_t n = logged::read(at, piece.data(), piece.size()))
    if (httpd_resp_send_chunk(r, piece.data(), n) != ESP_OK) return ESP_FAIL;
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

/** The lines after [at], as many as one small answer holds, and the last crash. Streamed directly in chunks
 *  without a 1 KB stack buffer or a Json tree, keeping httpd's stack usage small. */
__attribute__((noinline)) static esp_err_t sendDevice(httpd_req_t* r, uint32_t at) {
  std::string raw(1024, '\0');
  raw.resize(logged::readLines(at, raw.data(), raw.size()));
  head(r, "application/json");
  std::string part;
  part.reserve(160);
  part = R"({"version":)" + agrigate::quote(kVersion) + R"(,"uptimeMs":)" + std::to_string((unsigned long)millis()) + R"(,"log":")";
  if (httpd_resp_send_chunk(r, part.data(), part.size()) != ESP_OK) return ESP_FAIL;
  for (size_t off = 0; off < raw.size();) {
    size_t end = std::min(off + 192, raw.size());
    while (end < raw.size() && ((unsigned char)raw[end] & 0xC0) == 0x80) end++;   // do not split UTF-8
    const std::string escaped = agrigate::quote(raw.substr(off, end - off));
    if (escaped.size() > 2 && httpd_resp_send_chunk(r, escaped.data() + 1, escaped.size() - 2) != ESP_OK) return ESP_FAIL;
    off = end;
  }
  raw.clear();
  raw.shrink_to_fit();
  const std::string crash = logged::crash();
  part = R"(","last":)" + std::to_string((unsigned long)at) + R"(,"crash":)";
  if (crash.empty()) part += "null}";
  else part += R"({"text":)" + agrigate::quote(crash) + R"(,"restarted":)" + (logged::crashed() ? "true}}" : "false}}");
  if (httpd_resp_send_chunk(r, part.data(), part.size()) != ESP_OK) return ESP_FAIL;
  return httpd_resp_send_chunk(r, nullptr, 0);
}

/** The core dump as the crash left it in flash. */
__attribute__((noinline)) static esp_err_t sendCrash(httpd_req_t* r) {
  size_t at = 0, size = 0;
  if (esp_core_dump_image_get(&at, &size) != ESP_OK) return reply(r, 404, R"({"error":"notFound","message":"there was no crash"})");
  head(r, "application/octet-stream");
  std::string piece(256, '\0');
  for (size_t done = 0; done < size; done += piece.size()) {
    const size_t n = std::min(piece.size(), size - done);
    if (esp_flash_read(nullptr, piece.data(), at + done, n) != ESP_OK || httpd_resp_send_chunk(r, piece.data(), n) != ESP_OK) return ESP_FAIL;
  }
  return httpd_resp_send_chunk(r, nullptr, 0);
}

/** The runs of the robot, as many as there are in the period that is asked for. */
__attribute__((noinline)) static esp_err_t sendRuns(httpd_req_t* r, const std::string& target) {
  const auto period = agrigate::RunLog::period(agrigate::Farm::query(target));
  if (!period) return reply(r, 400, R"({"error":"badRequest","message":"'from' and 'to' have to be times: 2026-12-01T00:00:00Z"})");
  head(r, "application/json");
  std::string text;
  text.reserve(600);
  text = R"({"runs":[)";
  bool first = true, went = true;
  runs::read(*period, [&](const std::string& line) {
    if (!std::exchange(first, false)) text += ',';
    text += line;
    if (text.size() > 512) went = httpd_resp_send_chunk(r, text.data(), text.size()) == ESP_OK, text.clear();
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
  const bool isGet = r->method == HTTP_GET;
  const char* const method = isGet ? "GET" : r->method == HTTP_POST ? "POST" : "?";
  const std::string target = r->uri;
  const std::string path = target.substr(0, target.find('?'));
  if (const int code = gate.check(authorization(r), config().pin, millis()); code != 200)
    return reply(r, code, code == 429 ? R"({"error":"unauthorized","message":"Too many wrong PINs. Try again in a minute."})"
                                      : R"({"error":"unauthorized","message":"That is not the robot's PIN."})");
  if (isGet && path == "/api/device") {
    const size_t after = target.find("after=");
    return sendDevice(r, after == std::string::npos ? 0 : strtoul(target.c_str() + after + 6, nullptr, 10));
  }
  if (isGet && path == "/api/log") return sendLog(r);
  if (isGet && path == robot::path("runs")) return sendRuns(r, target);
  if (isGet && path == "/api/crash") return sendCrash(r);
  const bool waits = target.find("wait=") != std::string::npos;
  const bool steps = path.find("/routes/steps") != std::string::npos;
  if (isGet && path == "/api/log/live") {
    const auto w = std::make_shared<Parked>();
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (stopping || !room(true, false) || httpd_req_async_handler_begin(r, &w->request) != ESP_OK)
        return reply(r, 503, R"({"error":"closed","message":"Too many ask for something at once."})");
      w->parked = true;
      parked.push_back(w);
    }
    listen(w);
    return ESP_OK;
  }
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (stopping || (isGet && !room(waits, steps)))
      return reply(r, 503, R"({"error":"closed","message":"Too many ask for something at once."})");
  }
  const std::string given = body(r);
  const auto w = std::make_shared<Parked>();
  robot::ask(method, target, given, [w](const agrigate::Answer& a) { send(w, a.status, a.body.dump()); });
  std::unique_lock<std::mutex> lock(mutex);
  if (w->ready) {
    const int status = w->status;
    const std::string ans = std::move(w->body);
    lock.unlock();
    return reply(r, status, ans);
  }
  if (stopping || (isGet && !room(waits, steps)) || httpd_req_async_handler_begin(r, &w->request) != ESP_OK) {
    w->abandoned = true;
    lock.unlock();
    return reply(r, 503, R"({"error":"closed","message":"Too many ask for something at once."})");
  }
  w->parked = true;
  parked.push_back(w);
  return ESP_OK;
}

// ---- on and off

bool running() { return httpd; }

bool start() {
  httpd_config_t how = HTTPD_DEFAULT_CONFIG();
  how.stack_size = 7168;   // GET /api takes 6.1 KB, most of all. What goes over it crashes the device: keep buffers on the heap
  how.task_priority = 1;
  how.core_id = 0;
  how.max_uri_handlers = 1;
  how.max_resp_headers = 4;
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
