#include "BtLink.h"

#include <Arduino.h>
#include <BLEDevice.h>
#include <BluetoothSerial.h>
#include <esp_gattc_api.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <mutex>
#include <optional>

#include "Log.h"

using agrigate::Json;

// The framework's BLEClient opens a link through this call, with Bluedroid's own way of looking
// for the robot: listening 30 ms of every 60. A robot shows itself only once every 1.5 s, so a try
// often saw nothing with the robot right there. The linker puts this in its place (platformio.ini,
// --wrap): listening all the time, and a short connection interval (7.5 to 15 ms; 30 to 50 ms by
// default), so every key and every answer of the robot crosses sooner. Supervision timeout 4 s.
extern "C" esp_err_t __wrap_esp_ble_gattc_open(esp_gatt_if_t gattc, esp_bd_addr_t address, esp_ble_addr_type_t type, bool direct) {
  static const esp_ble_conn_params_t how = {
    .scan_interval = 96, .scan_window = 96, .interval_min = 6, .interval_max = 12,
    .latency = 0, .supervision_timeout = 400, .min_ce_len = 0, .max_ce_len = 0};
  esp_ble_gatt_creat_conn_params_t to = {};
  memcpy(to.remote_bda, address, sizeof to.remote_bda);
  to.remote_addr_type = type;
  to.is_direct = direct;
  to.own_addr_type = (esp_ble_addr_type_t)0xff;   // ours, as the framework's call has it
  to.phy_mask = ESP_BLE_PHY_1M_PREF_MASK;
  to.phy_1m_conn_params = &how;
  return esp_ble_gattc_enh_open(gattc, &to);
}

namespace bt {

std::function<void()> makeRoom = [] {};
std::function<void()> quiet = [] {};

static const uint32_t kClassicSearchMs = 8000;   // an inquiry takes about 10 s in full
static const char kName[] = "agrigate";

static BluetoothSerial spp;
static bool sppStarted = false;
static BLEClient* client = nullptr;   // kept for every connection (BLEDevice owns it)
static BLERemoteCharacteristic* rx = nullptr;   // the robot's: what is written to it
static bool classicNow = false;       // the line that is open is a classic one
static bool stuck = false;            // the last try was refused at once, on our side
static const uint32_t kLetGoMs = 2000;
static std::optional<uint32_t> ended; // when the last connection was over, or the last try for one
static std::mutex mutex;
static std::string inbox;             // from the Bluetooth task

static std::string lower(std::string s) {
  for (char& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

void start() {
  if (BLEDevice::getInitialized()) return;
  makeRoom();
  BLEDevice::init(kName);
  BLEDevice::setMTU(247);
}

static bool startClassic() {
  if (btMemReleased(BT_MODE_CLASSIC_BT)) return false;   // started with LE only (btClassicInUse, main.cpp)
  start();   // with LE first; classic joins the same host
  if (sppStarted) return true;
  makeRoom();
  return sppStarted = spp.begin(kName, true);   // master: we connect out
}

void release() {
  // The stack goes on for a moment after it says that a connection is over, or a try that was given up. Stopping it
  // meanwhile crashes the device, in one of its own tasks.
  while (ended && millis() - *ended < kLetGoMs) delay(10);
  ended.reset();
  // LE first, while the host still runs (its client unregisters cleanly); it stops the host and the
  // controller, false: so Bluetooth can start again. Then the classic side frees its tasks.
  if (BLEDevice::getInitialized()) BLEDevice::deinit(false);
  client = nullptr;   // deleted by deinit
  if (std::exchange(sppStarted, false)) spp.end();
}

std::vector<BtRobot> search(const Json& how, bool classic) {
  const std::string prefix = how["prefix"].str();
  const auto ours = [&prefix](const std::string& address) { return !prefix.empty() && address.rfind(prefix, 0) == 0; };
  std::vector<BtRobot> found;
  start();
  BLEScan* scan = BLEDevice::getScan();
  scan->setActiveScan(true);
  BLEScanResults* seen = scan->start(5, false);
  for (int i = 0; seen && i < seen->getCount(); i++) {
    BLEAdvertisedDevice d = seen->getDevice(i);
    const std::string address = lower(d.getAddress().toString().c_str());
    if (ours(address) || d.isAdvertisingService(BLEUUID(how["ble"]["service"].str().c_str()))) found.push_back({address, d.getName().c_str(), d.getRSSI(), false});
  }
  scan->clearResults();
  if (found.empty() && classic && startClassic()) {
    BTScanResults* there = spp.discover(kClassicSearchMs);
    for (int i = 0; there && i < there->getCount(); i++) {
      BTAdvertisedDevice* d = there->getDevice(i);
      const std::string address = lower(d->getAddress().toString().c_str());
      if (ours(address)) found.push_back({address, d->getName(), d->getRSSI(), true});
    }
    spp.discoverClear();
  }
  std::sort(found.begin(), found.end(), [](const BtRobot& a, const BtRobot& b) { return a.rssi > b.rssi; });
  return found;
}

static bool openLe(const Json& how, const std::string& address, std::string& why) {
  start();
  if (!client) client = BLEDevice::createClient();
  // One long try, 8 s: five times the robot shows itself. Giving up early and starting again only loses
  // time, and hears nothing in between.
  const uint32_t t0 = millis();
  if (!client->connect(BLEAddress(address.c_str()), BLE_ADDR_TYPE_PUBLIC, 8000)) {
    stuck = millis() - t0 < 7900;
    why = stuck ? "Bluetooth refused the connection" : "no answer within 8 seconds: it is busy with another device, or out of reach";
    return false;
  }
  say("Bluetooth: connected after %u ms", unsigned(millis() - t0));
  BLERemoteService* service = client->getService(BLEUUID(how["ble"]["service"].str().c_str()));
  BLERemoteCharacteristic* tx = service ? service->getCharacteristic(BLEUUID(how["ble"]["tx"].str().c_str())) : nullptr;
  rx = service ? service->getCharacteristic(BLEUUID(how["ble"]["rx"].str().c_str())) : nullptr;
  if (!rx || !tx) {
    close();
    why = "it does not speak the robot's language";
    return false;
  }
  tx->registerForNotify([](BLERemoteCharacteristic*, uint8_t* data, size_t size, bool) {   // Bluetooth's task
    std::lock_guard<std::mutex> lock(mutex);
    inbox.append((const char*)data, size);
  });
  return true;
}

static bool openClassic(const std::string& address, std::string& why) {
  if (startClassic() && spp.connect(BTAddress(address.c_str()), 0, ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER)) return true;
  stuck = true;
  why = "no answer over classic Bluetooth";
  return false;
}

bool open(const Json& how, BtRobot& robot, std::string& why) {
  quiet();
  // a try that was refused at once: the stack is stuck on our side, and restarts as with a power cycle
  if (std::exchange(stuck, false)) release();
  if (robot.address.empty()) {
    const std::vector<BtRobot> found = search(how, true);
    if (found.empty()) {
      why = "no robot in reach";
      return false;
    }
    robot = found.front();
  }
  {
    std::lock_guard<std::mutex> lock(mutex);
    inbox.clear();
  }
  classicNow = robot.classic;
  if (robot.classic ? openClassic(robot.address, why) : openLe(how, robot.address, why)) return true;
  ended = millis();
  return false;
}

bool up() { return classicNow ? sppStarted && spp.connected(0) : client && client->isConnected(); }

bool write(const std::string& bytes) {
  if (!up()) return false;
  if (classicNow) return spp.write((const uint8_t*)bytes.data(), bytes.size()) == bytes.size();
  return rx && rx->writeValue((uint8_t*)bytes.data(), bytes.size(), false);
}

std::string read() {
  if (!classicNow) {
    std::lock_guard<std::mutex> lock(mutex);
    return std::exchange(inbox, "");
  }
  std::string data;
  while (sppStarted && spp.available()) data += (char)spp.read();
  return data;
}

void close() {
  if (classicNow) {
    if (up()) spp.disconnect();
  } else if (up()) {
    // Until it is really gone (the framework only asks for it): a connection right after it would be
    // refused, and stopping Bluetooth would crash on the one that still closes.
    client->disconnect();
    for (const uint32_t t0 = millis(); client->isConnected() && millis() - t0 < 1000;) delay(10);
  }
  rx = nullptr;
  ended = millis();
}

}  // namespace bt
