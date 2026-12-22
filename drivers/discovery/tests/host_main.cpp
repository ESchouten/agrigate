// The Robot (../src/DiscoveryRobot.h) for the tests on a computer: test_core.py runs this against the
// simulated robot (fake_robot.py), over stdin and stdout.
//   both ways: u16 length + bytes, as the Bluetooth line would carry them
//   stderr: what came out of it, a line for each thing
#include <poll.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "DiscoveryRobot.h"

using namespace discovery;

namespace {

class PipeTransport : public Transport {
 public:
  bool cancel = false;

  void write(const Bytes& f) override {
    const uint8_t size[2] = {(uint8_t)(f.size() & 0xFF), (uint8_t)(f.size() >> 8)};
    fwrite(size, 1, 2, stdout);
    fwrite(f.data(), 1, f.size(), stdout);
    fflush(stdout);
  }
  void pump(uint32_t ms) override {
    const uint32_t end = now() + ms;
    do {
      const int left = (int)(end - now());
      pollfd in{0, POLLIN, 0};
      if (poll(&in, 1, left > 0 ? left : 0) <= 0) continue;
      uint8_t size[2];
      if (!read(size, 2)) return;
      Bytes b(size[0] | size[1] << 8);
      if (!read(b.data(), b.size())) return;
      onData(b.data(), b.size());
    } while ((int32_t)(end - now()) > 0);
  }
  uint32_t now() override {
    using namespace std::chrono;
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  }
  bool cancelled() override { return cancel; }

 private:
  static bool read(uint8_t* p, size_t n) {
    while (n) {
      const ssize_t r = ::read(0, p, n);
      if (r <= 0) return false;
      p += r;
      n -= (size_t)r;
    }
    return true;
  }
};

Bytes unhex(const std::string& h) {
  Bytes b;
  for (size_t i = 0; i + 1 < h.size(); i += 2) b.push_back((uint8_t)std::stoi(h.substr(i, 2), nullptr, 16));
  return b;
}

const char* const kResults[] = {"ok", "unreachable", "loginRejected", "busy", "unexpected", "noConfirmation", "cancelled"};

void showManual(const Robot& r, const char* when) {
  const ManualState m = r.screen.manual();
  fprintf(stderr, "MANUAL %s left=%d right=%d forward=%d\n", when, m.left, m.right, m.forward);
}

void showCharger(const Robot& r, const char* when) {
  const ChargerState c = r.screen.charger();
  fprintf(stderr, "CHARGER %s left=%d right=%d volt=%s amp=%s\n", when, c.left, c.right, c.volt.c_str(), c.amp.c_str());
}

/** [arg]: a route (A to D), the answer to "finish the route?" (y, n), or the keys to press. [leave] becomes
 *  false when the line is to be cut there. */
Result run(Robot& r, const std::string& cmd, const std::string& arg, bool& leave) {
  const int route = arg.empty() ? 0 : arg[0] - 'A';
  if (cmd == "status") {
    const Status s = r.status();
    fprintf(stderr, "STATUS schedule=%d next=%s route=%s batt=%d busy=%d asks=%d\n", s.schedule, s.nextRun.c_str(), s.route.c_str(), s.batteryMv, s.busy, s.stopQuestion);
  } else if (cmd == "routes") {
    std::vector<std::string> runs;
    const Result res = r.readRoutes(runs);
    if (res == Result::Ok) fprintf(stderr, "ROUTES A=%s|B=%s|C=%s|D=%s\n", runs[0].c_str(), runs[1].c_str(), runs[2].c_str(), runs[3].c_str());
    return res;
  } else if (cmd == "stop") {
    return r.stopRoute();
  } else if (cmd == "answer") {
    return r.answerStop(arg == "y");
  } else if (cmd == "stop-answer") {
    const Result res = r.stopRoute();
    return res == Result::Ok ? r.answerStop(arg == "y") : res;
  } else if (cmd == "route") {
    return r.startRoute(route);
  } else if (cmd == "check") {
    return r.startRoute(route, true);
  } else if (cmd == "schedule") {
    return r.setSchedule(arg == "on");
  } else if (cmd == "manual" || cmd == "manual-cut") {
    const Result res = r.enterManual();
    if (res != Result::Ok) return res;
    showManual(r, "start");
    r.press(Key::Soft1);
    r.press(Key::Soft2);
    showManual(r, "L and direction");
    r.press(Key::Soft3);
    r.press(Key::Soft1);
    showManual(r, "R, L again");
    r.holdBegin(Key::StartStop);
    r.driveHold(450);
    r.holdEnd();
    leave = cmd == "manual";
    return leave ? r.exitManual() : Result::Ok;
  } else if (cmd == "charger" || cmd == "charger-leave") {
    const Result res = r.enterCharger();
    if (res != Result::Ok) return res;
    showCharger(r, "start");
    r.press(Key::Soft3);
    showCharger(r, "R");
    r.holdBegin(Key::StartStop);
    r.driveHold(250);
    r.holdEnd();
    return cmd == "charger" ? r.exitManual() : Result::Ok;   // else finish() does that
  } else if (cmd == "keys" || cmd == "keys-cut") {   // s: Start/Stop, e: Enter, b: Back
    for (const char k : arg) r.press(k == 's' ? Key::StartStop : k == 'e' ? Key::Enter : Key::Back);
    leave = cmd == "keys";
  } else if (cmd == "connect") {
    leave = false;
  }
  return Result::Ok;
}

}  // namespace

/** <encrypted PIN, hex> <version of its pictures, hex, or -> <command> [argument]
 *  OWED: the schedule that is owed since the last time. CANCEL_AT: the step (its number, -1: before anything)
 *  after which the user calls it off. */
int main(int argc, char** argv) {
  if (argc < 4) return 2;
  PipeTransport t;
  uint8_t images[9] = {0};
  if (const Bytes v = unhex(argv[2]); v.size() == 9) memcpy(images, v.data(), 9);
  Robot r(t, unhex(argv[1]), images);
  if (const char* owed = getenv("OWED")) r.setOwed(atoi(owed));
  if (const char* at = getenv("CANCEL_AT")) {
    const int step = atoi(at);
    t.cancel = step < 0;
    r.onStep = [&t, step](Step s) { t.cancel = t.cancel || (int)s == step; };
  }
  Result res = r.connect();
  if (res == Result::Ok) {
    bool leave = true;
    res = run(r, argv[3], argc > 4 ? argv[4] : "", leave);
    if (res != Result::Ok) fprintf(stderr, "WHY %s\n", r.why().c_str());
    if (leave) r.finish();
  } else {
    fprintf(stderr, "WHY %s\n", r.why().c_str());
  }
  fprintf(stderr, "RESULT %s\nOWED %d\nIMAGES %.9s\n", kResults[(int)res], r.owed(), (const char*)images);
  return 0;
}
