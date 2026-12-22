// ESP-IDF's web server on a computer (device.h), as the firmware uses it: everything on one task, a request
// may be put aside for later, and work for that task waits its turn, six at the most. On the port in $M5_PORT.
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <thread>
#include <utility>

#include "device.h"

struct Httpd {
  httpd_config_t how;
  httpd_uri_t uri = {};
  int port = -1, bell[2] = {-1, -1};   // rung for work, and to stop
  std::map<int, bool> open;            // each connection, and whether its request was put aside
  std::mutex lock;
  std::deque<std::pair<void (*)(void*), void*>> work;
  int room = 6;   // for work, that what is being done still takes too
  std::condition_variable freed;
  bool stopping = false;
  std::thread task;
};

struct Aux {
  int fd = -1;
  std::map<std::string, std::string> headers;
  std::string body, status = "200 OK", type = "text/html", more;
  bool begun = false;   // an answer in chunks
};

bool httpd_uri_match_wildcard(const char*, const char*, size_t) { return true; }

static bool sendAll(int fd, const std::string& s) { return send(fd, s.data(), s.size(), MSG_NOSIGNAL) == (ssize_t)s.size(); }

/** Reads one request of [fd] and has it handled; false when the connection is over. */
static bool serve(Httpd* s, int fd) {
  std::string all;
  char b[2048];
  size_t end;
  while ((end = all.find("\r\n\r\n")) == std::string::npos) {
    const ssize_t n = recv(fd, b, sizeof b, 0);
    if (n <= 0) return false;
    all.append(b, n);
  }
  httpd_req_t r = {};
  Aux aux;
  aux.fd = fd;
  r.handle = s;
  r.aux = &aux;
  size_t at = all.find("\r\n");
  const std::string first = all.substr(0, at), method = first.substr(0, first.find(' '));
  const size_t from = method.size() + 1;
  r.method = method == "GET" ? HTTP_GET : method == "POST" ? HTTP_POST : 0;
  snprintf(r.uri, sizeof r.uri, "%s", first.substr(from, first.find(' ', from) - from).c_str());
  while (at < end) {
    const size_t next = all.find("\r\n", at + 2), colon = all.find(':', at);
    std::string name = all.substr(at + 2, colon - at - 2);
    std::transform(name.begin(), name.end(), name.begin(), ::tolower);
    aux.headers[name] = all.substr(colon + 2, next - colon - 2);
    at = next;
  }
  r.content_len = strtoul(aux.headers["content-length"].c_str(), nullptr, 10);
  aux.body = all.substr(end + 4);
  while (aux.body.size() < r.content_len) {
    const ssize_t n = recv(fd, b, sizeof b, 0);
    if (n <= 0) return false;
    aux.body.append(b, n);
  }
  return s->uri.handler(&r) == ESP_OK;
}

static void run(Httpd* s) {
  for (;;) {
    std::vector<pollfd> all = {{s->bell[0], POLLIN, 0}, {s->port, POLLIN, 0}};
    {
      std::lock_guard<std::mutex> lock(s->lock);
      if (s->stopping) break;
      for (const auto& [fd, aside] : s->open)
        if (!aside) all.push_back({fd, POLLIN, 0});
    }
    poll(all.data(), all.size(), 1000);
    if (all[0].revents) {
      char c;
      (void)!read(s->bell[0], &c, 1);
      std::unique_lock<std::mutex> lock(s->lock);
      if (s->stopping) break;
      const auto [work, with] = s->work.front();
      s->work.pop_front();
      lock.unlock();
      if (work) work(with);
      lock.lock();
      s->room++;
      s->freed.notify_all();
    }
    if (all[1].revents) {
      const int fd = accept(s->port, nullptr, nullptr);
      std::lock_guard<std::mutex> lock(s->lock);
      if (fd >= 0) s->open[fd] = false;
    }
    for (size_t i = 2; i < all.size(); i++) {
      if (!all[i].revents || serve(s, all[i].fd)) continue;
      close(all[i].fd);
      std::lock_guard<std::mutex> lock(s->lock);
      s->open.erase(all[i].fd);
    }
  }
}

static void ring(Httpd* s) { (void)!write(s->bell[1], "!", 1); }

/** Puts work in the queue. When that is full it is refused, or [wait]ed for: on the server's own task that is for ever. */
static bool queue(Httpd* s, void (*work)(void*), void* with, bool wait) {
  std::unique_lock<std::mutex> lock(s->lock);
  if (wait) s->freed.wait(lock, [s] { return s->room > 0; });
  if (!s->room) return false;
  s->room--;
  s->work.emplace_back(work, with);
  ring(s);
  return true;
}

esp_err_t httpd_start(httpd_handle_t* server, const httpd_config_t* how) {
  Httpd* s = new Httpd;
  s->how = *how;
  s->port = socket(AF_INET, SOCK_STREAM, 0);
  const int yes = 1;
  setsockopt(s->port, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons((uint16_t)atoi(getenv("M5_PORT")));
  at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(s->port, (sockaddr*)&at, sizeof at) || listen(s->port, 5) || pipe(s->bell)) return ESP_FAIL;
  s->task = std::thread(run, s);
  *server = s;
  return ESP_OK;
}
esp_err_t httpd_stop(httpd_handle_t s) {
  {
    std::lock_guard<std::mutex> lock(s->lock);
    s->stopping = true;
  }
  ring(s);
  s->task.join();
  for (const auto& [fd, aside] : s->open) close(fd);
  close(s->port);
  delete s;
  return ESP_OK;
}
esp_err_t httpd_register_uri_handler(httpd_handle_t s, const httpd_uri_t* uri) { return s->uri = *uri, ESP_OK; }
esp_err_t httpd_queue_work(httpd_handle_t s, void (*work)(void*), void* with) { return queue(s, work, with, false) ? ESP_OK : ESP_FAIL; }

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t* r, const char* name, char* value, size_t size) {
  std::string key = name;
  std::transform(key.begin(), key.end(), key.begin(), ::tolower);
  return snprintf(value, size, "%s", r->aux->headers[key].c_str()) < (int)size ? ESP_OK : ESP_FAIL;
}
int httpd_req_recv(httpd_req_t* r, char* b, size_t n) {
  n = std::min(n, r->aux->body.size());
  memcpy(b, r->aux->body.data(), n);
  r->aux->body.erase(0, n);
  return (int)n;
}
esp_err_t httpd_resp_set_status(httpd_req_t* r, const char* line) { return r->aux->status = line, ESP_OK; }
esp_err_t httpd_resp_set_type(httpd_req_t* r, const char* type) { return r->aux->type = type, ESP_OK; }
esp_err_t httpd_resp_set_hdr(httpd_req_t* r, const char* name, const char* value) { return r->aux->more += std::string(name) + ": " + value + "\r\n", ESP_OK; }
static std::string head(const Aux& a, const std::string& size) { return "HTTP/1.1 " + a.status + "\r\nContent-Type: " + a.type + "\r\n" + a.more + size + "\r\n\r\n"; }
esp_err_t httpd_resp_send(httpd_req_t* r, const char* b, ssize_t n) {
  return sendAll(r->aux->fd, head(*r->aux, "Content-Length: " + std::to_string(n)) + std::string(b, n)) ? ESP_OK : ESP_FAIL;
}
esp_err_t httpd_resp_send_chunk(httpd_req_t* r, const char* b, ssize_t n) {
  if (!std::exchange(r->aux->begun, true) && !sendAll(r->aux->fd, head(*r->aux, "Transfer-Encoding: chunked"))) return ESP_FAIL;
  char size[16];
  snprintf(size, sizeof size, "%x\r\n", (unsigned)n);
  return sendAll(r->aux->fd, size + std::string(b ? b : "", n) + "\r\n") ? ESP_OK : ESP_FAIL;
}
esp_err_t httpd_req_async_handler_begin(httpd_req_t* r, httpd_req_t** copy) {
  *copy = new httpd_req_t(*r);
  (*copy)->aux = new Aux(*r->aux);
  std::lock_guard<std::mutex> lock(r->handle->lock);
  r->handle->open[r->aux->fd] = true;
  return ESP_OK;
}
esp_err_t httpd_req_async_handler_complete(httpd_req_t* r) {
  {
    std::lock_guard<std::mutex> lock(r->handle->lock);
    r->handle->open[r->aux->fd] = false;
  }
  queue(r->handle, nullptr, nullptr, true);   // it is listened to again
  delete r->aux;
  delete r;
  return ESP_OK;
}
