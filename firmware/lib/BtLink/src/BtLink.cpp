#ifdef ARDUINO
#include "BtLink.h"

#include <BluetoothSerial.h>
#include <esp_gap_ble_api.h>

#include <algorithm>
#include <cctype>

namespace {
const char* kService = driver::kBle.service;
const char* kRx = driver::kBle.rx;   // write to robot
const char* kTx = driver::kBle.tx;   // notifications from robot
const std::string kPrefix = driver::kBle.addressPrefix;
const uint32_t kClassicSearchMs = 8000;   // an inquiry takes about 10 s in full

BluetoothSerial spp;   // the classic link (one robot at a time)
bool sppStarted = false;
BLEClient* client = nullptr;   // the BLE link's, kept for every session (BLEDevice owns it)
BtLink* notifyTo = nullptr;   // the BLE link that gets notifications

bool prefixed(const std::string& a) { return !kPrefix.empty() && a.rfind(kPrefix, 0) == 0; }

std::string lower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

void startBle() {
  if (BLEDevice::getInitialized()) return;
  if (BtLink::makeRoom) BtLink::makeRoom();
  BLEDevice::init("agrigate-clean");
  BLEDevice::setMTU(247);
}

bool startClassic() {
  if (btMemReleased(BT_MODE_CLASSIC_BT)) return false;   // started BLE only (the M5's btClassicInUse)
  startBle();   // Bluedroid with BLE first; classic joins the same host
  if (sppStarted) return true;
  if (BtLink::makeRoom) BtLink::makeRoom();
  sppStarted = spp.begin("agrigate-clean", true);   // master: we connect out
  return sppStarted;
}

void sortByRssi(std::vector<FoundRobot>& v) {
  std::sort(v.begin(), v.end(), [](const FoundRobot& x, const FoundRobot& y) { return x.rssi > y.rssi; });
}
}  // namespace

std::function<void()> BtLink::makeRoom;
std::function<void()> BtLink::quiet;
std::function<void(const char*)> BtLink::log;

namespace {
bool failed(const char* why) {
  if (BtLink::log) BtLink::log(why);
  return false;
}
}  // namespace

void BtLink::start() { startBle(); }

BtLink::BtLink(std::string address, bool classic) : address_(lower(address)), classic_(classic) {}

void BtLink::release() {
  // BLE first, while the host still runs (its client unregisters cleanly); it stops the host and
  // the controller, false: so Bluetooth can start again. Then the classic side frees its tasks.
  if (BLEDevice::getInitialized()) BLEDevice::deinit(false);
  client = nullptr;   // deleted by deinit
  if (sppStarted) {
    spp.end();
    sppStarted = false;
  }
}

std::vector<FoundRobot> BtLink::scanAll(uint32_t ms, bool classic) {
  std::vector<FoundRobot> out;
  startBle();
  BLEScan* s = BLEDevice::getScan();
  s->setActiveScan(true);
  BLEScanResults* res = s->start((ms + 999) / 1000, false);
  for (int i = 0; res && i < res->getCount(); i++) {
    BLEAdvertisedDevice d = res->getDevice(i);
    std::string a = lower(d.getAddress().toString().c_str());
    if (!prefixed(a) && !d.isAdvertisingService(BLEUUID(kService))) continue;
    out.push_back({a, d.getName().c_str(), d.getRSSI(), false});
  }
  s->clearResults();
  if (out.empty() && classic && startClassic()) {
    BTScanResults* found = spp.discover(kClassicSearchMs);
    for (int i = 0; found && i < found->getCount(); i++) {
      BTAdvertisedDevice* d = found->getDevice(i);
      std::string a = lower(d->getAddress().toString().c_str());
      if (prefixed(a)) out.push_back({a, d->getName(), d->getRSSI(), true});
    }
    spp.discoverClear();
  }
  sortByRssi(out);
  return out;
}

bool BtLink::search(bool classic) {   // the strongest robot nearby
  std::vector<FoundRobot> found = scanAll(5000, classic);
  if (found.empty()) return false;
  address_ = found.front().address;
  classic_ = found.front().classic;
  return true;
}

bool BtLink::connect() {
  if (quiet) quiet();
  if (address_.empty() && !search()) return false;
  {
    std::lock_guard<std::mutex> g(mu_);
    inbox_.clear();
  }
  // Bluetooth sometimes fails once and works the next time: three tries, a second apart. After
  // each failed one the Bluetooth stack restarts, as a power cycle does, so a stack that got
  // stuck starts clean (Erik 2026-11-16: two presses failed, after a power cycle it worked).
  for (int i = 0; i < 3; i++) {
    if (i) delay(1000);
    if (cancelled && cancelled()) return false;   // the user cancelled: no more tries
    if (classic_ ? connectClassic() : connectBle()) return true;
    release();
  }
  if (cancelled && cancelled()) return false;
  // Robot moved: search once and retry. A BLE robot stays BLE: no classic search (8 s) then.
  std::string keepAddress = address_;
  bool keepClassic = classic_;
  address_.clear();
  if (search(keepClassic) && (classic_ ? connectClassic() : connectBle())) return true;
  address_ = keepAddress;
  classic_ = keepClassic;
  return false;
}

bool BtLink::connectBle() {
  startBle();
  if (!client) client = BLEDevice::createClient();
  // A short connection interval (7.5 to 15 ms; Bluedroid takes 30 to 50 ms by itself), so
  // every key and every answer of the robot crosses sooner. Supervision timeout 4 s.
  // A robot in reach answers within a second: 3 s per try.
  esp_bd_addr_t a;
  if (sscanf(address_.c_str(), "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 6)
    esp_ble_gap_set_prefer_conn_params(a, 6, 12, 0, 400);
  uint32_t t0 = millis();
  if (!client->connect(BLEAddress(address_.c_str()), BLE_ADDR_TYPE_PUBLIC, 3000))
    return failed(millis() - t0 >= 2900 ? "BLE: no connection within 3 s (robot busy with another device, or out of reach?)" : "BLE: connection refused");
  BLERemoteService* svc = client->getService(BLEUUID(kService));
  if (!svc) { client->disconnect(); return failed("BLE: connected, but no serial service"); }
  rx_ = svc->getCharacteristic(BLEUUID(kRx));
  BLERemoteCharacteristic* tx = svc->getCharacteristic(BLEUUID(kTx));
  if (!rx_ || !tx) { client->disconnect(); return failed("BLE: connected, but no serial characteristics"); }
  notifyTo = this;
  tx->registerForNotify([](BLERemoteCharacteristic*, uint8_t* d, size_t n, bool) { if (notifyTo) notifyTo->received(d, n); });
  return true;
}

bool BtLink::connectClassic() {
  if (!startClassic()) return false;
  return spp.connect(BTAddress(String(address_.c_str())), 0, ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER) || failed("classic: no connection");
}

bool BtLink::linkUp() {
  return classic_ ? (sppStarted && spp.connected(0)) : (client && client->isConnected());
}

void BtLink::received(const uint8_t* d, size_t n) {   // Bluetooth task
  std::lock_guard<std::mutex> g(mu_);
  inbox_.insert(inbox_.end(), d, d + n);
}

bool BtLink::write(const driver::Bytes& frame) {
  if (classic_) return linkUp() && spp.write(frame.data(), frame.size()) == frame.size();
  if (!rx_ || !linkUp()) return false;
  return rx_->writeValue((uint8_t*)frame.data(), frame.size(), false);
}

void BtLink::disconnect() {
  if (classic_) {
    if (sppStarted && spp.connected(0)) spp.disconnect();
  } else if (client && client->isConnected()) {
    client->disconnect();
  }
  notifyTo = nullptr;
  rx_ = nullptr;
}

void BtLink::pump(uint32_t ms) {   // main task: deliver what arrived
  uint32_t end = millis() + ms;
  do {
    driver::Bytes chunk;
    if (classic_) {
      while (sppStarted && spp.available()) chunk.push_back((uint8_t)spp.read());
    } else {
      std::lock_guard<std::mutex> g(mu_);
      chunk.swap(inbox_);
    }
    if (!chunk.empty() && onData) onData(chunk.data(), chunk.size());
    else delay(5);
  } while ((int32_t)(end - millis()) > 0);
}

#endif
