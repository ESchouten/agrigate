// The C API (core/agrigate.h).
#include "agrigate.h"

#include <cstdlib>
#include <cstring>

#include "Farm.h"

struct agrigate_farm {
  std::unique_ptr<agrigate::Farm> farm;
};

namespace {

char* copy(const std::string& s) {
  char* c = (char*)malloc(s.size() + 1);
  if (c) memcpy(c, s.c_str(), s.size() + 1);
  return c;
}

std::string text(const char* s) { return s ? s : ""; }

std::string bytes(const uint8_t* data, int32_t size) { return data && size > 0 ? std::string((const char*)data, (size_t)size) : ""; }

}  // namespace

extern "C" {

agrigate_farm* agrigate_open(const char* settings, char** error) {
  std::string why;
  auto farm = agrigate::Farm::open(text(settings), why);
  if (error) *error = farm ? nullptr : copy(why);
  return farm ? new agrigate_farm{std::move(farm)} : nullptr;
}

void agrigate_stop(agrigate_farm* f) { f->farm->stop(); }
void agrigate_close(agrigate_farm* f) { delete f; }
void agrigate_free(char* text) { free(text); }

char* agrigate_call(agrigate_farm* f, const char* method, const char* path, const char* body, int32_t* status) {
  const agrigate::Answer a = f->farm->call(text(method), text(path), text(body));
  if (status) *status = a.status;
  return copy(a.body.dump());
}

char* agrigate_next(agrigate_farm* f, int32_t source, int64_t now_ms, int32_t wait_ms) {
  const std::string task = f->farm->next(source, now_ms, wait_ms);
  return task.empty() ? nullptr : copy(task);
}

void agrigate_answer(agrigate_farm* f, int32_t source, int64_t now_ms, int32_t id, int32_t status, const uint8_t* body, int32_t size) {
  f->farm->with(source, [&](agrigate::Source& s) { s.answer(now_ms, id, status, bytes(body, size)); });
}

void agrigate_opened(agrigate_farm* f, int32_t source, int64_t now_ms) {
  f->farm->with(source, [&](agrigate::Source& s) { s.opened(now_ms); });
}

void agrigate_received(agrigate_farm* f, int32_t source, int64_t now_ms, const uint8_t* data, int32_t size) {
  f->farm->with(source, [&](agrigate::Source& s) { s.received(now_ms, bytes(data, size)); });
}

void agrigate_closed(agrigate_farm* f, int32_t source, int64_t now_ms, const char* why) {
  f->farm->with(source, [&](agrigate::Source& s) { s.closed(now_ms, text(why)); });
}

}  // extern "C"
