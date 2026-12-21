// The C API of "clean" (core/clean_c.h): each call goes to the session's robot.
#include "clean_c.h"

#include "Session.h"

extern "C" {

int32_t clean_connect(session* s) { return s->robot->connect(); }
int32_t clean_start_route(session* s, char letter, int32_t dry_run) { return s->robot->startRoute(letter, dry_run != 0); }
int32_t clean_stop_route(session* s) { return s->robot->stopRoute(); }
int32_t clean_answer_stop(session* s, int32_t finish) { return s->robot->answerStop(finish != 0); }
int32_t clean_set_planning(session* s, int32_t on) { return s->robot->setPlanning(on != 0); }
int32_t clean_read_routes(session* s) { return s->robot->readRoutes(); }
int32_t clean_finish(session* s) { return s->robot->finish(); }
int32_t clean_input(session* s, const char* name, int32_t hold) { return s->robot->input(name ? name : "", hold != 0); }
void clean_release(session* s) { s->robot->release(); }
void clean_cancel(session* s) { s->robot->cancel(); }
void clean_set_language(session* s, const char* language) { s->robot->language(language ? language : ""); }
void clean_remember(session* s, const char* memory) { s->robot->remember(memory ? memory : ""); }

int32_t clean_status_json(session* s, char* buf, int32_t size) { return copyOut(s->robot->status(), buf, size); }
int32_t clean_routes_json(session* s, char* buf, int32_t size) { return copyOut(s->robot->routes(), buf, size); }

int32_t clean_next_step(session* s, char* buf, int32_t size) {
  if (s->step.empty()) s->step = s->robot->nextStep();
  const std::string step = s->step;
  if (buf && size > (int32_t)step.size()) s->step.clear();   // given: the next call gives the next step
  return copyOut(step, buf, size);
}

int32_t clean_memory(session* s, char* buf, int32_t size) { return copyOut(s->robot->memory(), buf, size); }

}  // extern "C"
