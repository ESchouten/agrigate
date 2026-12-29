#include "WifiLink.h"

#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_wps.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <optional>
#include <utility>

#include "ApiServer.h"
#include "BtLink.h"
#include "Config.h"
#include "Log.h"
#include "Robot.h"

namespace network {

// A network that is not there (a barn with only a phone's hotspot now and then) is looked for 20 s a minute,
// not all the time: wifi and Bluetooth share one radio.
static constexpr uint32_t kEveryMs = 60000, kSearchMs = 20000;
static uint32_t nextTry = 0;
static bool searching = false;
static std::recursive_mutex mutex;   // Bluetooth asks for quiet and for room from the robot's task

std::string name() {
  uint8_t m[6];
  esp_read_mac(m, ESP_MAC_WIFI_STA);
  char b[24];
  snprintf(b, sizeof b, "agrigate-%02x%02x", m[4], m[5]);
  return b;
}

bool up() { return WiFi.status() == WL_CONNECTED; }
int signal() { return WiFi.RSSI(); }

static void serve(bool on) {
  if (on == server::running()) return;
  if (!on) {
    server::stop();
    return MDNS.end();
  }
  // The API takes 18 KB and a connection with the robot 14 KB: next to classic Bluetooth there is no room for
  // both, and the robot goes first.
  static bool told = false;
  if (heapFree() < 36 * 1024) {
    if (!std::exchange(told, true)) sayMemory("no room for the API");
    return;
  }
  static std::optional<uint32_t> failed;
  if (failed && millis() - *failed < 10000) return;
  if (!server::start()) {
    failed = millis();
    return;
  }
  failed.reset();
  if (MDNS.begin(name().c_str())) MDNS.addService("http", "tcp", 80);
  else say("no room for its name on the network");
  say("API: http://%s/api", WiFi.localIP().toString().c_str());
  sayMemory("wifi");
}

void tick() {
  std::lock_guard<std::recursive_mutex> lock(mutex);
  const uint32_t now = millis();
  if (up()) {
    searching = false;
    serve(true);
    static bool clock = false;
    if (!clock && !robot::owes()) {   // what is owed is as old as it is by the clock of now
      clock = true;
      configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
    }
    return;
  }
  serve(false);
  if (int32_t(now - nextTry) >= 0) {
    if (robot::connected()) return;
    const Config c = config();
    if (c.wifi.empty()) return;
    nextTry = now + kEveryMs;
    searching = true;
    WiFi.mode(WIFI_STA);
    WiFi.begin(c.wifi.c_str(), c.wifiPassword.c_str());
  } else if (int32_t(nextTry - now) < int32_t(kEveryMs - kSearchMs)) {
    quiet();
  }
}

void quiet() {
  std::lock_guard<std::recursive_mutex> lock(mutex);
  // a network it is on stays, and so does the wifi itself: off and on every minute would wear the little memory
  if (searching && !up()) {
    WiFi.disconnect();
    if (int32_t(nextTry - millis()) > int32_t(kEveryMs - kSearchMs)) nextTry = millis();   // cut short: again when the robot is let go
  }
  searching = false;
}

void off() {
  std::lock_guard<std::recursive_mutex> lock(mutex);
  serve(false);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  searching = false;
  nextTry = millis() + 5000;   // Bluetooth starts first
}

std::vector<Found> search() {
  WiFi.mode(WIFI_STA);
  std::vector<Found> found;
  const int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    const std::string name = WiFi.SSID(i).c_str();
    const bool known = std::any_of(found.begin(), found.end(), [&name](const Found& f) { return f.name == name; });
    if (!name.empty() && !known) found.push_back({name, (int)WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();
  std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.rssi > b.rssi; });
  return found;
}

static bool connected() {
  for (const uint32_t t0 = millis(); !up() && millis() - t0 < kSearchMs;) delay(100);
  return up();
}

bool join(const std::string& name, const std::string& password) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(name.c_str(), password.c_str());
  return connected();
}

static volatile int said = 0;   // by WPS: 1 it has a network, -1 it failed

int wps(bool (*stop)(), std::string& name, std::string& password) {
  WiFi.mode(WIFI_STA);
  said = 0;
  const int handler = WiFi.onEvent([](arduino_event_id_t e) {
    if (e == ARDUINO_EVENT_WPS_ER_SUCCESS) said = 1;
    else if (e == ARDUINO_EVENT_WPS_ER_FAILED || e == ARDUINO_EVENT_WPS_ER_TIMEOUT || e == ARDUINO_EVENT_WPS_ER_PIN) said = -1;
  });
  esp_wps_config_t how;
  std::memset(&how, 0, sizeof how);
  how.wps_type = WPS_TYPE_PBC;
  std::strcpy(how.factory_info.manufacturer, "Agrigate");
  std::strcpy(how.factory_info.model_number, "1");
  std::strcpy(how.factory_info.model_name, "Agrigate");
  std::strcpy(how.factory_info.device_name, "agrigate");
  if (esp_wifi_wps_enable(&how) != ESP_OK || esp_wifi_wps_start(0) != ESP_OK) said = -1;
  bool stopped = false;
  for (const uint32_t t0 = millis(); !said && !stopped && millis() - t0 < 125000;) {
    stopped = stop();
    delay(20);
  }
  esp_wifi_wps_disable();
  WiFi.removeEvent(handler);
  if (said != 1) return stopped ? -1 : 0;
  WiFi.begin();   // with what the router gave
  if (!connected()) return 0;
  name = WiFi.SSID().c_str();
  password = WiFi.psk().c_str();
  return 1;
}

static int alone = 0;

Alone::Alone() {
  if (alone++) return;
  robot::off();
  std::lock_guard<std::recursive_mutex> lock(mutex);
  serve(false);
  bt::release();
}

Alone::~Alone() {
  if (--alone) return;
  off();   // Bluetooth starts before the wifi: next to it there is no room for that
  bt::start();
  robot::on();
}

}  // namespace network
