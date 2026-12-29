// The simulated buttons (device.h), as a program that a test talks to over stdin and stdout, a line each way
// (m5.py): it puts a finger on a button, and sees what is on the screen. The robot is a socket to the
// simulated one ($M5_ROBOT, "127.0.0.1:1234"). What survives without power is in the folder $M5_STATE.
#include "device.h"

#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <thread>

#include "BtLink.h"
#include "Json.h"
#include "Ui.h"

using agrigate::Json;

static std::string env(const char* name) { return getenv(name) ? getenv(name) : ""; }
static std::string inState(const char* file) { return env("M5_STATE") + "/" + file; }

// ---- Arduino
SerialPort Serial;
Chip ESP;
volatile size_t heap = 100000;
Device M5;
Files_ LittleFS;
Wifi WiFi;
Mdns MDNS;
Updater Update;

static std::atomic<uint32_t> passed{0};   // time that a test did not wait for
uint32_t millis() {
  static const auto start = std::chrono::steady_clock::now();
  return passed + (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
}
void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
void configTime(long, int, const char*, const char*) {}
size_t SerialPort::write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, stderr); }

int xTaskCreatePinnedToCore(void (*run)(void*), const char*, uint32_t, void* with, int, TaskHandle_t*, int) {
  std::thread(run, with).detach();
  delay(20);   // it goes first: its priority is higher than that of the loop
  return 1;
}

// ---- off and on again
#ifdef __APPLE__
extern char __start_rtc[] __asm("section$start$__DATA$rtc"), __stop_rtc[] __asm("section$end$__DATA$rtc");
#else
extern char __start_rtc[], __stop_rtc[];
#endif

[[noreturn]] static void end(int why) {   // 42: the firmware asked for it; 43: it crashed
  std::ofstream(inState("rtc")).write(__start_rtc, __stop_rtc - __start_rtc);
  std::ofstream(inState("why")) << why;
  if (why == 43) std::ofstream(inState("crash")) << "loopTask";   // the core dump, which stays
  fflush(stderr);
  _exit(why);
}
void Chip::restart() { end(42); }
esp_reset_reason_t esp_reset_reason() {
  int why = 0;
  std::ifstream(inState("why")) >> why;
  return why == 43 ? ESP_RST_PANIC : why ? ESP_RST_SW : ESP_RST_POWERON;
}
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t* crash) {
  std::ifstream dump(inState("crash"));
  if (!dump.getline(crash->exc_task, sizeof crash->exc_task)) return ESP_FAIL;
  crash->exc_pc = 0x400d1234;
  crash->exc_bt_info = {{0x400d1231, 0x400d5678}, 2, false};
  memcpy(crash->app_elf_sha256, "1a2b3c4d5", 10);
  crash->ex_info = {28, 0x10};
  return ESP_OK;
}

// ---- the screen and the buttons
void m5::Button_Class::update() {
  const bool now = finger;
  changed_ = now != down_;
  down_ = now;
}
void Device::update() {
  for (m5::Button_Class& b : buttons) b.update();
}
void Screen_::pushImage(int x, int y, int w, int h, const m5gfx::rgb565_t* px) {
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++)
      if (y + j >= 0 && y + j < 240 && x + i >= 0 && x + i < 320) pixels[y + j][x + i] = px[j * w + i].raw;
}

/** The texts on [o] and what is on it, in the order they were drawn. */
static void textsOn(lv_obj_t* o, Json& all) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (lv_obj_check_type(o, &lv_label_class)) all.add(lv_label_get_text(o));
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) textsOn(lv_obj_get_child(o, (int)i), all);
}

// ---- the flash
static std::mutex flashLock;

bool Preferences::begin(const char*, bool) { return true; }
static Json flash() {
  std::ifstream f(inState("flash.json"));
  return Json::parse(std::string(std::istreambuf_iterator<char>(f), {}));
}
std::string Preferences::getString(const char* key, const char* otherwise) {
  std::lock_guard<std::mutex> lock(flashLock);
  const Json all = flash();
  return all[key].isNull() ? otherwise : all[key].str();
}
void Preferences::putString(const char* key, const char* value) {
  std::lock_guard<std::mutex> lock(flashLock);
  const Json before = flash();
  Json all = Json::object({{key, value}});
  for (const auto& [k, v] : before.members())
    if (k != key) all.set(k.c_str(), v);
  std::ofstream(inState("flash.json")) << all.dump();
}

size_t File::readBytesUntil(char end, char* b, size_t size) {
  size_t n = 0;
  for (int c; n < size && (c = fgetc(f_.get())) != EOF && c != end;) b[n++] = (char)c;
  return n;
}
bool Files_::exists(const char* path) { return !access(inState(path).c_str(), F_OK); }
bool Files_::remove(const char* path) { return !::remove(inState(path).c_str()); }
File Files_::open(const char* path, const char* mode) { return File(fopen(inState(path).c_str(), mode)); }

// ---- the wifi
struct Net { std::string name, password; };
static std::vector<Net> reach() {
  std::ifstream f(inState("wifi"));   // a line each
  std::vector<Net> all;
  for (std::string l; std::getline(f, l);) all.push_back({l.substr(0, l.find(':')), l.substr(l.find(':') + 1)});
  return all;
}
static Net joined;
static std::atomic<int64_t> since{-1};   // -1: not on any
static void (*wps)(arduino_event_id_t) = nullptr;

int Wifi::status() {
  const int64_t from = since;
  for (const Net& n : reach())
    if (from >= 0 && millis() - from > 200 && n.name == joined.name && n.password == joined.password) return WL_CONNECTED;
  return 0;
}
void Wifi::mode(int m) {
  if (m == WIFI_OFF) since = -1;
}
void Wifi::begin(const char* name, const char* password) {
  joined = {name, password};
  since = millis();
}
void Wifi::begin() { since = millis(); }
void Wifi::disconnect(bool) { since = -1; }
int Wifi::scanNetworks() { return (int)reach().size(); }
std::string Wifi::SSID(int i) { return reach()[i].name; }
std::string Wifi::SSID() { return joined.name; }
std::string Wifi::psk() { return joined.password; }
int Wifi::encryptionType(int i) { return reach()[i].password.empty() ? WIFI_AUTH_OPEN : 3; }
int Wifi::onEvent(void (*heard)(arduino_event_id_t)) { return wps = heard, 1; }
bool Mdns::begin(const char* name) { return fprintf(stderr, "mdns: %s.local\n", name) > 0; }
void Mdns::end() {}
int esp_read_mac(uint8_t* mac, int) { return memcpy(mac, "\x24\x0a\xc4\x00\x1a\x2b", 6), 0; }
esp_err_t esp_wifi_wps_enable(const esp_wps_config_t*) { return ESP_OK; }
esp_err_t esp_wifi_wps_start(int) {   // the router's button is pressed a second later
  std::thread([] {
    delay(1000);
    if (!reach().empty()) joined = reach().front();
    wps(reach().empty() ? ARDUINO_EVENT_WPS_ER_TIMEOUT : ARDUINO_EVENT_WPS_ER_SUCCESS);
  }).detach();
  return ESP_OK;
}
esp_err_t esp_wifi_wps_disable() { return ESP_OK; }

/** A connection to "127.0.0.1:1234"; -1: none. */
static int dial(const std::string& to) {
  const size_t colon = to.find(':');
  if (colon == std::string::npos) return -1;
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons((uint16_t)atoi(to.c_str() + colon + 1));
  at.sin_addr.s_addr = inet_addr(to.substr(0, colon).c_str());
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (connect(fd, (sockaddr*)&at, sizeof at) == 0) return fd;
  ::close(fd);
  return -1;
}
bool WiFiClientSecure::connect(const char*, int, int) { return (fd_ = dial(env("M5_RELEASES"))) >= 0; }
bool WiFiClientSecure::connected() {
  char c;
  return fd_ >= 0 && recv(fd_, &c, 1, MSG_PEEK | MSG_DONTWAIT) != 0;
}
int WiFiClientSecure::available() {
  char b[4096];
  const ssize_t n = fd_ < 0 ? 0 : recv(fd_, b, sizeof b, MSG_PEEK | MSG_DONTWAIT);
  return n > 0 ? (int)n : 0;
}
int WiFiClientSecure::read(uint8_t* b, size_t n) { return (int)::read(fd_, b, n); }
void WiFiClientSecure::print(const char* s) { (void)!::write(fd_, s, strlen(s)); }
void WiFiClientSecure::stop() {
  if (fd_ >= 0) ::close(fd_);
  fd_ = -1;
}

// ---- mbed TLS
static std::string openssl(const std::string& how, const std::string& in) {
  std::ofstream(inState("in")) << in;
  FILE* p = popen(("openssl " + how + " < " + inState("in") + " 2>&1").c_str(), "r");
  std::string out;
  for (int c; (c = fgetc(p)) != EOF;) out += (char)c;
  pclose(p);
  return out;
}
void mbedtls_sha256(const uint8_t* b, size_t n, uint8_t* hash, int) { memcpy(hash, openssl("dgst -sha256 -binary", std::string((const char*)b, n)).data(), 32); }
void mbedtls_sha256_finish(mbedtls_sha256_context* c, uint8_t* hash) { mbedtls_sha256((const uint8_t*)c->data->data(), c->data->size(), hash, 0); }
int mbedtls_pk_verify(mbedtls_pk_context* c, int, const uint8_t* hash, size_t size, const uint8_t* signature, size_t n) {
  std::ofstream(inState("key")) << *c->key;
  std::ofstream(inState("sig")).write((const char*)signature, (long)n);
  return openssl("pkeyutl -verify -pubin -inkey " + inState("key") + " -sigfile " + inState("sig"), std::string((const char*)hash, size)).find("Verified Successfully") == std::string::npos;
}

// ---- Bluetooth: BtLink.h, with the simulated robot in the air
namespace bt {
std::function<void()> makeRoom = [] {};
std::function<void()> quiet = [] {};
static int line = -1;

void start() {}
void release() {}
std::vector<BtRobot> search(const Json& how, bool) {
  delay(300);
  const int there = dial(env("M5_ROBOT"));
  if (there < 0) return {};
  ::close(there);
  return {{how["prefix"].str() + ":a0:80:01", "Barn", -58, false}, {how["prefix"].str() + ":a0:80:02", "", -77, false}};
}
bool open(const Json& how, BtRobot& robot, std::string& why) {
  quiet();
  if (robot.address.empty()) {
    const auto found = search(how, true);
    if (found.empty()) return why = "no robot in reach", false;
    robot = found.front();
  }
  line = dial(env("M5_ROBOT"));
  if (line < 0) why = "no answer";
  return line >= 0;
}
bool up() {
  char c;
  return line >= 0 && recv(line, &c, 1, MSG_PEEK | MSG_DONTWAIT) != 0;
}
bool write(const std::string& bytes) { return ::send(line, bytes.data(), bytes.size(), MSG_NOSIGNAL) == (ssize_t)bytes.size(); }
std::string read() {
  char b[4096];
  const ssize_t n = recv(line, b, sizeof b, MSG_DONTWAIT);
  return n > 0 ? std::string(b, n) : "";
}
void close() {
  if (line >= 0) ::close(line);
  line = -1;
}
}  // namespace bt

// ---- the program
void setup();
void loop();

/** One line of the test, and the answer. */
static std::string tell(const std::string& said) {
  std::istringstream words(said);
  std::string what, which;
  words >> what >> which;
  if (what == "down" || what == "up") {
    M5.getButton(which[0] - '0').finger = what == "down";
  } else if (what == "later") {
    passed += (uint32_t)std::stoul(which) * 1000;
  } else if (what == "free") {
    heap = std::stoul(which);
  } else if (what == "look") {
    const ui::Lock lock;
    Json texts = Json::array();
    textsOn(lv_screen_active(), texts);
    return Json::object({{"texts", texts}, {"light", M5.Display.brightness}, {"tones", M5.Speaker.tones}}).dump();
  } else if (what == "picture") {
    const ui::Lock lock;
    ui::refresh();
    std::ofstream(which).write((const char*)M5.Display.pixels, sizeof M5.Display.pixels);
  } else if (what == "crash") {
    end(43);
  }
  return "{}";
}

int main() {
  std::ifstream rtc(inState("rtc"));
  rtc.read(__start_rtc, __stop_rtc - __start_rtc);
  if (!rtc) memset(__start_rtc, 0x5a, __stop_rtc - __start_rtc);   // the noise of a power cut
  ui::animate = false;
  std::thread([] {
    while (!lv_is_initialized() || !lv_screen_active()) delay(1);
    for (std::string l; std::getline(std::cin, l);) std::cout << tell(l) << std::endl;
    _exit(0);   // the test is over
  }).detach();
  setup();
  for (;;) loop();
}
