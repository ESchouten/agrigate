#ifdef ARDUINO
#include "BtLink.h"

#include <BluetoothSerial.h>
#include <esp_gattc_api.h>

#include <algorithm>
#include <cctype>
#include <cstring>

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
bool stuck = false;   // the last try failed on our side (BtLink::connect)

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
  // One long try: giving up early and starting again only loses time, and hears nothing in
  // between (Erik 2026-12-04). Only a try refused at once, the Bluetooth stack stuck on our
  // side, gets a second one, after the stack restarted as a power cycle does. A second later,
  // not at once: the stack is still letting go of the try then, and stopping it crashes the M5
  // (coredump 2026-12-04).
  auto link = [this] { return classic_ ? connectClassic() : connectBle(); };
  if (link()) return true;
  if (stuck && !(cancelled && cancelled())) {
    delay(1000);
    release();
    if (link()) return true;
  }
  if (cancelled && cancelled()) return false;
  // Robot moved: search once and retry. A BLE robot stays BLE: no classic search (8 s) then.
  std::string keepAddress = address_;
  bool keepClassic = classic_;
  address_.clear();
  if (search(keepClassic) && link()) return true;
  address_ = keepAddress;
  classic_ = keepClassic;
  return false;
}

// The framework's BLEClient opens a link through this call, with Bluedroid's own way of looking
// for the robot: listening 30 ms of every 60. A robot shows itself only once every 1.5 s
// (measured 2026-12-04), so a try often saw nothing with the robot right there. The linker
// puts this in its place (platformio.ini, --wrap): listening all the time, and a short
// connection interval (7.5 to 15 ms; 30 to 50 ms by default), so every key and every answer of
// the robot crosses sooner. Supervision timeout 4 s.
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

bool BtLink::connectBle() {
  startBle();
  if (!client) client = BLEDevice::createClient();
  // 8 s: five times the robot shows itself. A robot that is there links at the first.
  uint32_t t0 = millis();
  if (!client->connect(BLEAddress(address_.c_str()), BLE_ADDR_TYPE_PUBLIC, 8000)) {
    stuck = millis() - t0 < 7900;
    return failed(stuck ? "BLE: connection refused" : "BLE: no connection within 8 s (robot busy with another device, or out of reach?)");
  }
  char took[40];
  snprintf(took, sizeof took, "BLE: link after %u ms", unsigned(millis() - t0));
  if (log) log(took);
  BLERemoteService* svc = client->getService(BLEUUID(kService));
  BLERemoteCharacteristic* tx = svc ? svc->getCharacteristic(BLEUUID(kTx)) : nullptr;
  rx_ = svc ? svc->getCharacteristic(BLEUUID(kRx)) : nullptr;
  if (!rx_ || !tx) {
    disconnect();
    return failed(svc ? "BLE: connected, but no serial characteristics" : "BLE: connected, but no serial service");
  }
  notifyTo = this;
  tx->registerForNotify([](BLERemoteCharacteristic*, uint8_t* d, size_t n, bool) { if (notifyTo) notifyTo->received(d, n); });
  return true;
}

bool BtLink::connectClassic() {
  if (!startClassic()) return false;
  stuck = !spp.connect(BTAddress(String(address_.c_str())), 0, ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER);
  return !stuck || failed("classic: no connection");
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
    // Until the link is really gone (the framework only asks for it): a connect right after
    // would be refused, and a Bluetooth stop would crash on the link still closing.
    client->disconnect();
    for (uint32_t t0 = millis(); client->isConnected() && millis() - t0 < 1000;) delay(10);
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
