#include "DiscoveryConnection.h"

#include <chrono>
#include <cstring>
#include <utility>

namespace discovery {
namespace {

/** The pictures that robots have since years: one with others sends its own, once. */
constexpr char kImages[] = "DIS0018T4";

}  // namespace

std::string Seen::text() const {
  std::string t = screen + '\n' + highlighted + '\n' + images;
  for (const int n : {syncPercent, readPercent, status.step, owed, (int)cancellable, (int)status.stopQuestion, (int)status.driving}) t += ' ' + std::to_string(n);
  if (manual) t += "\nmanual " + std::to_string(manual->left) + std::to_string(manual->right) + std::to_string(manual->forward);
  if (charger) t += "\ncharger " + std::to_string(charger->left) + std::to_string(charger->right);
  if (display) {
    const auto add = [&t](std::initializer_list<int> all) { for (const int n : all) t += ' ' + std::to_string(n); };
    t += "\ndisplay";
    for (const auto& i : display->texts) { add({i.y, i.x}); t += ' ' + i.text; }
    for (const auto* areas : {&display->inverted, &display->frames}) { t += '\n'; for (const auto& i : *areas) add({i.y, i.x, i.h, i.w}); }
    t += '\n';
    for (const auto& i : display->pictures) add({i.y, i.x, i.number});
  }
  return t;
}

Connection::Connection(const std::string& pin, Lang lang, const std::string& images, int owed, std::function<void()> wake)
    : robot_(*this, encryptPin(pin.c_str()), images_), wake_(std::move(wake)) {
  memcpy(images_, images.size() == sizeof images_ ? images.data() : kImages, sizeof images_);
  robot_.lang = lang;
  robot_.setOwed(owed);
  onData = [this, received = onData](const uint8_t* data, size_t size) {   // the robot's own; then what that changed
    received(data, size);
    look();
  };
  robot_.onStep = [this](Step s) {
    look();
    tell([&] { news_.steps.push_back(s); }, true);
  };
  robot_.onRoute = [this](int route, const std::vector<RouteStep>& steps) {
    tell([&] { news_.routes.emplace_back(route, steps); }, true);
  };
  robot_.onOwed = [this] { look(); };
  thread_ = std::thread([this] { run(); });
}

Connection::~Connection() {
  down();
  quit();
  thread_.join();
}

void Connection::tell(const std::function<void()>& change, bool out) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    change();
  }
  if (out) wake_();
  else changed_.notify_all();
}

// ---- the farm's side

Connection::News Connection::news() {
  std::lock_guard<std::mutex> lock(mu_);
  return std::exchange(news_, News());
}

void Connection::act(Act act, bool cancellable) {
  tell([&] {
    act_ = std::move(act);
    cancellable_ = cancellable;
    cancel_ = false;
  }, false);
}

void Connection::received(const std::string& data) {
  tell([&] { inbox_.insert(inbox_.end(), data.begin(), data.end()); }, false);
}

void Connection::down() {
  tell([&] { up_ = false; }, false);
}

void Connection::quit() {
  tell([&] { quit_ = true; }, false);
}

// ---- the robot's line

bool Connection::linkUp() {
  std::lock_guard<std::mutex> lock(mu_);
  return up_;
}

void Connection::write(const Bytes& frame) {
  tell([&] { if (up_) news_.frames.push_back(frame); }, true);
}

void Connection::pump(uint32_t ms) {
  Bytes data;
  {
    std::unique_lock<std::mutex> lock(mu_);
    changed_.wait_for(lock, std::chrono::milliseconds(ms), [this] { return !inbox_.empty() || !up_ || quit_ || act_; });
    data.swap(inbox_);
  }
  if (!data.empty()) onData(data.data(), data.size());
  else if (watched_ != drawn_) look();   // it may show the same for as long as it likes
}

uint32_t Connection::now() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// ---- its thread

void Connection::run() {
  for (;;) {
    Act act;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (quit_) break;
      act = std::exchange(act_, nullptr);
    }
    if (!act) {
      robot_.idle(50);
      continue;
    }
    robot_.clearCancel();
    acting_ = true;
    look();   // it can be called off from now on
    News::Ended ended;
    ended.result = act(robot_, ended.done);
    if (ended.result != Result::Ok) ended.why = robot_.why();
    acting_ = false;
    look();
    tell([&] { news_.ended = std::move(ended); }, true);
  }
  robot_.holdEnd();
  wake_();
  over_ = true;   // the very last: whoever sees it waits for this thread, maybe with a lock that wake_ needs
}

/** Looks at the robot: what changed is news. */
void Connection::look() {
  const Screen& screen = robot_.screen;
  Seen s;
  s.status = robot_.status();
  s.screen = screen.text();
  if ((drawn_ = watched_)) s.display = screen.display();
  if (screen.isManual()) s.manual = screen.manual();
  if (screen.isCharger()) s.charger = screen.charger();
  if (!s.manual && !s.charger) s.highlighted = screen.highlighted();   // there the boxes are settings
  s.syncPercent = robot_.syncPercent();
  s.readPercent = robot_.readPercent();
  s.cancellable = acting_ && cancellable_ && robot_.cancellable();
  s.images.assign((const char*)images_, sizeof images_);
  s.owed = robot_.owed();
  if (std::string shows = s.text(); shows != shown_) {
    shown_ = std::move(shows);
    tell([&] { news_.seen = std::move(s); }, true);
  }
}

}  // namespace discovery
