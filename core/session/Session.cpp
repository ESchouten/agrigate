// The C API of a manure robot's session (core/session_c.h).
#include "Session.h"

#include <cstring>

int32_t copyOut(const std::string& s, char* buf, int32_t size) {
  if (buf && size > 0) {
    size_t n = s.size() < (size_t)size - 1 ? s.size() : (size_t)size - 1;
    memcpy(buf, s.data(), n);
    buf[n] = 0;
  }
  return (int32_t)s.size();
}

extern "C" {

int32_t session_drivers_json(char* buf, int32_t size) { return copyOut("[" + discoveryJson() + "]", buf, size); }

session* session_open(const char* driver, const char* password) {
  if (!driver || strcmp(driver, "discovery")) return nullptr;
  auto* s = new session;
  s->robot.reset(discoveryRobot(password ? password : ""));
  return s;
}

void session_close(session* s) { delete s; }

int32_t session_outgoing(session* s, uint8_t* buf, int32_t size) {
  for (std::string bytes; s->robot->outgoing(bytes);) s->out.push_back(std::move(bytes));
  if (s->out.empty()) return 0;
  const std::string next = s->out.front();
  if (buf && size >= (int32_t)next.size()) {
    memcpy(buf, next.data(), next.size());
    s->out.pop_front();
  }
  return (int32_t)next.size();
}

void session_incoming(session* s, const uint8_t* data, int32_t len) {
  if (data && len > 0) s->robot->incoming(data, (size_t)len);
}

void session_link_down(session* s) { s->robot->linkDown(); }
void session_wait(session* s, int32_t ms) { s->robot->wait(ms); }
int32_t session_result(session* s) { return s->robot->result(); }
int32_t session_last_error(session* s, char* buf, int32_t size) { return copyOut(s->robot->error(), buf, size); }

}  // extern "C"
