#include "BtLink.h"

#include <Arduino.h>
#include <esp32-hal-bt.h>
#include <esp_bt.h>
#include <esp_bt_defs.h>
#include <esp_bt_main.h>
#include <esp_gap_ble_api.h>
#include <esp_gap_bt_api.h>
#include <esp_gatt_common_api.h>
#include <esp_gattc_api.h>
#include <esp_spp_api.h>
#include <freertos/event_groups.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <utility>

#include "Log.h"

using agrigate::Json;

// Arduino's initArduino() releases Bluetooth controller RAM unless these return true. Without Arduino's
// BLE / BluetoothSerial libraries we supply them here; btClassicInUse() is in main.cpp.
extern "C" bool btInUse() { return true; }
extern "C" bool bleInUse() { return true; }

namespace bt {

std::function<void()> makeRoom = [] {};
std::function<void()> quiet = [] {};

static constexpr uint32_t kLetGoMs = 2000;
static constexpr char kName[] = "agrigate";

// Event bits signalled by Bluedroid callbacks (BTC_TASK) to the caller (robot / loop task).
static constexpr EventBits_t kEvReg = 1 << 0;
static constexpr EventBits_t kEvScanParam = 1 << 1;
static constexpr EventBits_t kEvScanDone = 1 << 2;
static constexpr EventBits_t kEvOpen = 1 << 3;
static constexpr EventBits_t kEvMtu = 1 << 4;
static constexpr EventBits_t kEvSearch = 1 << 5;
static constexpr EventBits_t kEvNotify = 1 << 6;
static constexpr EventBits_t kEvDescr = 1 << 7;
static constexpr EventBits_t kEvClosed = 1 << 8;
static constexpr EventBits_t kEvSppInit = 1 << 9;
static constexpr EventBits_t kEvSppDisc = 1 << 10;
static constexpr EventBits_t kEvSppOpen = 1 << 11;
static constexpr EventBits_t kEvSppClose = 1 << 12;
static constexpr EventBits_t kEvBtDiscDone = 1 << 13;

static EventGroupHandle_t events = nullptr;
static std::mutex mutex;
static std::string inbox;   // bytes received on the Bluetooth task

static bool btReady = false;
static bool sppReady = false;
static bool classicNow = false;   // the line that is open is a classic one
static bool stuck = false;        // the last try was refused at once, on our side
static std::optional<uint32_t> ended;

// BLE GATTC state (one link, one service, two characteristics: no Arduino BLEClient std::maps)
static esp_gatt_if_t gattcIf = ESP_GATT_IF_NONE;
static uint16_t connId = 0, peerMtu = 23;
static uint16_t svcStart = 0, svcEnd = 0, txHandle = 0, rxHandle = 0;
static esp_bd_addr_t remoteBda = {};
static std::atomic<bool> leConnected{false};
static bool svcFound = false;
static esp_gatt_status_t openStatus = ESP_GATT_ERROR, notifyStatus = ESP_GATT_ERROR, descrStatus = ESP_GATT_ERROR;

// Classic SPP state
static uint32_t sppHandle = 0;
static uint8_t sppScn = 0;
static std::atomic<bool> sppConnected{false};
static esp_spp_status_t sppDiscStatus = ESP_SPP_FAILURE, sppOpenStatus = ESP_SPP_FAILURE;

// Scan state (active only during search())
static bool scanning = false;
static std::string scanPrefix;
static esp_bt_uuid_t scanServiceUuid = {};
static bool scanHasUuid = false;
static std::vector<BtRobot> scanFound;

// ---- address & UUID helpers

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static bool parseAddr(const std::string& s, esp_bd_addr_t out) {
  unsigned b[6];
  if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) return false;
  for (int i = 0; i < 6; i++) out[i] = (uint8_t)b[i];
  return true;
}

static std::string formatAddr(const esp_bd_addr_t b) {
  char s[18];
  snprintf(s, sizeof s, "%02x:%02x:%02x:%02x:%02x:%02x", b[0], b[1], b[2], b[3], b[4], b[5]);
  return s;
}

/** Parses a 128-bit UUID string into little-endian esp_bt_uuid_t (as BLE AD and Bluedroid use it). */
static bool parseUuid128(const std::string& s, esp_bt_uuid_t& out) {
  uint8_t bytes[16];
  int n = 0;
  for (size_t i = 0; i < s.size() && n < 16;) {
    if (s[i] == '-') {
      i++;
      continue;
    }
    if (i + 1 >= s.size()) return false;
    const int hi = hexVal(s[i]), lo = hexVal(s[i + 1]);
    if (hi < 0 || lo < 0) return false;
    bytes[n++] = (uint8_t)(hi << 4 | lo);
    i += 2;
  }
  if (n != 16) return false;
  out = {};
  out.len = ESP_UUID_LEN_128;
  for (int i = 0; i < 16; i++) out.uuid.uuid128[i] = bytes[15 - i];
  return true;
}

static const uint8_t* resolveAdv(uint8_t* adv, uint8_t advLen, uint8_t rspLen, esp_ble_adv_data_type type, uint8_t& len) {
  len = 0;
  if (advLen) {
    if (const uint8_t* p = esp_ble_resolve_adv_data_by_type(adv, advLen, type, &len)) return p;
  }
  if (rspLen) {
    if (const uint8_t* p = esp_ble_resolve_adv_data_by_type(adv + advLen, rspLen, type, &len)) return p;
  }
  return nullptr;
}

static bool advHasUuid128(uint8_t* adv, uint8_t advLen, uint8_t rspLen, const uint8_t uuid128[16]) {
  for (const esp_ble_adv_data_type type : {ESP_BLE_AD_TYPE_128SRV_CMPL, ESP_BLE_AD_TYPE_128SRV_PART}) {
    uint8_t len = 0;
    const uint8_t* p = resolveAdv(adv, advLen, rspLen, type, len);
    for (uint8_t off = 0; p && off + 16 <= len; off += 16)
      if (memcmp(p + off, uuid128, 16) == 0) return true;
  }
  return false;
}

static void recordFound(const std::string& address, const std::string& name, int rssi, bool classic) {
  std::lock_guard<std::mutex> lock(mutex);
  for (BtRobot& r : scanFound) {
    if (r.address != address || r.classic != classic) continue;
    if (rssi > r.rssi) r.rssi = rssi;
    if (r.name.empty() && !name.empty()) r.name = name;
    return;
  }
  scanFound.push_back({address, name, rssi, classic});
}

// ---- Bluedroid callbacks (run on BTC_TASK: keep stack tiny)

static void gapBleCb(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* p) {
  if (event == ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT) {
    xEventGroupSetBits(events, kEvScanParam);
  } else if (event == ESP_GAP_BLE_SCAN_RESULT_EVT) {
    auto& r = p->scan_rst;
    if (r.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT) {
      xEventGroupSetBits(events, kEvScanDone);
    } else if (r.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT && scanning) {
      const std::string address = formatAddr(r.bda);
      const bool byPrefix = !scanPrefix.empty() && address.rfind(scanPrefix, 0) == 0;
      const bool byService = scanHasUuid && advHasUuid128(r.ble_adv, r.adv_data_len, r.scan_rsp_len, scanServiceUuid.uuid.uuid128);
      if (!byPrefix && !byService) return;
      uint8_t nlen = 0;
      const uint8_t* n = resolveAdv(r.ble_adv, r.adv_data_len, r.scan_rsp_len, ESP_BLE_AD_TYPE_NAME_CMPL, nlen);
      if (!n) n = resolveAdv(r.ble_adv, r.adv_data_len, r.scan_rsp_len, ESP_BLE_AD_TYPE_NAME_SHORT, nlen);
      recordFound(address, n ? std::string((const char*)n, nlen) : "", r.rssi, false);
    }
  } else if (event == ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT) {
    xEventGroupSetBits(events, kEvScanDone);
  }
}

static void gattcCb(esp_gattc_cb_event_t event, esp_gatt_if_t ifc, esp_ble_gattc_cb_param_t* p) {
  switch (event) {
    case ESP_GATTC_REG_EVT:
      if (p->reg.status == ESP_GATT_OK) gattcIf = ifc;
      xEventGroupSetBits(events, kEvReg);
      break;
    case ESP_GATTC_OPEN_EVT:
      openStatus = p->open.status;
      if (openStatus == ESP_GATT_OK) {
        connId = p->open.conn_id;
        peerMtu = p->open.mtu;
        leConnected = true;
      }
      xEventGroupSetBits(events, kEvOpen);
      break;
    case ESP_GATTC_CFG_MTU_EVT:
      if (p->cfg_mtu.status == ESP_GATT_OK) peerMtu = p->cfg_mtu.mtu;
      xEventGroupSetBits(events, kEvMtu);
      break;
    case ESP_GATTC_SEARCH_RES_EVT:
      svcStart = p->search_res.start_handle;
      svcEnd = p->search_res.end_handle;
      svcFound = true;
      break;
    case ESP_GATTC_SEARCH_CMPL_EVT:
      xEventGroupSetBits(events, kEvSearch);
      break;
    case ESP_GATTC_REG_FOR_NOTIFY_EVT:
      notifyStatus = p->reg_for_notify.status;
      xEventGroupSetBits(events, kEvNotify);
      break;
    case ESP_GATTC_WRITE_DESCR_EVT:
      descrStatus = p->write.status;
      xEventGroupSetBits(events, kEvDescr);
      break;
    case ESP_GATTC_NOTIFY_EVT:
      if (leConnected && p->notify.conn_id == connId && p->notify.value && p->notify.value_len) {
        std::lock_guard<std::mutex> lock(mutex);
        inbox.append((const char*)p->notify.value, p->notify.value_len);
      }
      break;
    case ESP_GATTC_DISCONNECT_EVT:
    case ESP_GATTC_CLOSE_EVT:
      leConnected = false;
      txHandle = rxHandle = 0;
      xEventGroupSetBits(events, kEvClosed);
      break;
    default:
      break;
  }
}

static void gapBtCb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t* p) {
  if (event == ESP_BT_GAP_DISC_STATE_CHANGED_EVT) {
    if (p->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) xEventGroupSetBits(events, kEvBtDiscDone);
  } else if (event == ESP_BT_GAP_DISC_RES_EVT && scanning) {
    const std::string address = formatAddr(p->disc_res.bda);
    if (scanPrefix.empty() || address.rfind(scanPrefix, 0) != 0) return;
    int rssi = -127;
    std::string name;
    for (int i = 0; i < p->disc_res.num_prop; i++) {
      const esp_bt_gap_dev_prop_t& prop = p->disc_res.prop[i];
      if (prop.type == ESP_BT_GAP_DEV_PROP_RSSI) {
        rssi = *(int8_t*)prop.val;
      } else if (prop.type == ESP_BT_GAP_DEV_PROP_BDNAME && prop.val && prop.len) {
        name.assign((const char*)prop.val, prop.len);
      } else if (prop.type == ESP_BT_GAP_DEV_PROP_EIR && prop.val && name.empty()) {
        uint8_t nlen = 0;
        uint8_t* n = esp_bt_gap_resolve_eir_data((uint8_t*)prop.val, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &nlen);
        if (!n) n = esp_bt_gap_resolve_eir_data((uint8_t*)prop.val, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &nlen);
        if (n && nlen) name.assign((const char*)n, nlen);
      }
    }
    while (!name.empty() && name.back() == '\0') name.pop_back();
    recordFound(address, name, rssi, true);
  }
}

static void sppCb(esp_spp_cb_event_t event, esp_spp_cb_param_t* p) {
  switch (event) {
    case ESP_SPP_INIT_EVT:
      xEventGroupSetBits(events, kEvSppInit);
      break;
    case ESP_SPP_DISCOVERY_COMP_EVT:
      sppDiscStatus = p->disc_comp.status;
      sppScn = p->disc_comp.scn_num > 0 ? p->disc_comp.scn[0] : 0;
      xEventGroupSetBits(events, kEvSppDisc);
      break;
    case ESP_SPP_OPEN_EVT:
      sppOpenStatus = p->open.status;
      if (sppOpenStatus == ESP_SPP_SUCCESS) {
        sppHandle = p->open.handle;
        sppConnected = true;
      }
      xEventGroupSetBits(events, kEvSppOpen);
      break;
    case ESP_SPP_DATA_IND_EVT:
      if (sppConnected && p->data_ind.data && p->data_ind.len) {
        std::lock_guard<std::mutex> lock(mutex);
        inbox.append((const char*)p->data_ind.data, p->data_ind.len);
      }
      break;
    case ESP_SPP_CLOSE_EVT:
      sppConnected = false;
      sppHandle = 0;
      xEventGroupSetBits(events, kEvSppClose);
      break;
    default:
      break;
  }
}

// ---- lifecycle

void start() {
  if (btReady) return;
  makeRoom();
  if (!events) events = xEventGroupCreate();
  if (!btStarted() && !btStart()) return;
  if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_UNINITIALIZED && esp_bluedroid_init() != ESP_OK) return;
  if (esp_bluedroid_get_status() != ESP_BLUEDROID_STATUS_ENABLED && esp_bluedroid_enable() != ESP_OK) return;
  esp_ble_gatt_set_local_mtu(247);
  esp_ble_gap_register_callback(gapBleCb);
  esp_ble_gattc_register_callback(gattcCb);
  xEventGroupClearBits(events, kEvReg);
  gattcIf = ESP_GATT_IF_NONE;
  if (esp_ble_gattc_app_register(0) == ESP_OK) xEventGroupWaitBits(events, kEvReg, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000));
  btReady = gattcIf != ESP_GATT_IF_NONE;
}

static bool startClassic() {
  if (btMemReleased(BT_MODE_CLASSIC_BT)) return false;   // started with LE only (btClassicInUse, main.cpp)
  start();   // with LE first; classic joins the same host
  if (!btReady) return false;
  if (sppReady) return true;
  makeRoom();
  esp_bt_gap_set_device_name(kName);
  esp_bt_gap_register_callback(gapBtCb);
  esp_spp_register_callback(sppCb);
  xEventGroupClearBits(events, kEvSppInit);
  esp_spp_cfg_t cfg = {};
  cfg.mode = ESP_SPP_MODE_CB;
  cfg.enable_l2cap_ertm = true;
  cfg.tx_buffer_size = 0;
  if (esp_spp_enhanced_init(&cfg) != ESP_OK) return false;
  sppReady = (xEventGroupWaitBits(events, kEvSppInit, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000)) & kEvSppInit) != 0;
  return sppReady;
}

void release() {
  // The stack goes on for a moment after it says that a connection is over, or a try that was given up. Stopping it
  // meanwhile crashes the device, in one of its own tasks.
  while (ended && millis() - *ended < kLetGoMs) delay(10);
  ended.reset();
  if (gattcIf != ESP_GATT_IF_NONE) {
    esp_ble_gattc_app_unregister(gattcIf);
    gattcIf = ESP_GATT_IF_NONE;
  }
  if (std::exchange(sppReady, false)) esp_spp_deinit();
  if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) esp_bluedroid_disable();
  if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_INITIALIZED) esp_bluedroid_deinit();
  if (btStarted()) btStop();
  btReady = false;
  leConnected = sppConnected = false;
  txHandle = rxHandle = 0;
  sppHandle = 0;
}

// ---- scanning

std::vector<BtRobot> search(const Json& how, bool classic) {
  start();
  if (!btReady) return {};
  {
    std::lock_guard<std::mutex> lock(mutex);
    scanFound.clear();
  }
  scanPrefix = how["prefix"].str();
  for (char& c : scanPrefix) c = (char)tolower((unsigned char)c);
  scanHasUuid = parseUuid128(how["ble"]["service"].str(), scanServiceUuid);
  scanning = true;

  esp_ble_scan_params_t params = {};
  params.scan_type = BLE_SCAN_TYPE_ACTIVE;
  params.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
  params.scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL;
  params.scan_interval = 0x50;
  params.scan_window = 0x30;
  params.scan_duplicate = BLE_SCAN_DUPLICATE_ENABLE;
  xEventGroupClearBits(events, kEvScanParam | kEvScanDone);
  if (esp_ble_gap_set_scan_params(&params) == ESP_OK &&
      (xEventGroupWaitBits(events, kEvScanParam, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000)) & kEvScanParam)) {
    if (esp_ble_gap_start_scanning(5) == ESP_OK &&
        !(xEventGroupWaitBits(events, kEvScanDone, pdTRUE, pdFALSE, pdMS_TO_TICKS(6500)) & kEvScanDone)) {
      esp_ble_gap_stop_scanning();
      xEventGroupWaitBits(events, kEvScanDone, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));
    }
  }

  bool empty;
  {
    std::lock_guard<std::mutex> lock(mutex);
    empty = scanFound.empty();
  }
  if (empty && classic && startClassic()) {
    xEventGroupClearBits(events, kEvBtDiscDone);
    if (esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 6, 0) == ESP_OK) {   // ~7.68 s
      if (!(xEventGroupWaitBits(events, kEvBtDiscDone, pdTRUE, pdFALSE, pdMS_TO_TICKS(10000)) & kEvBtDiscDone)) {
        esp_bt_gap_cancel_discovery();
        xEventGroupWaitBits(events, kEvBtDiscDone, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));
      }
    }
  }
  scanning = false;

  std::vector<BtRobot> found;
  {
    std::lock_guard<std::mutex> lock(mutex);
    found = std::move(scanFound);
    scanFound.clear();
  }
  std::sort(found.begin(), found.end(), [](const BtRobot& a, const BtRobot& b) { return a.rssi > b.rssi; });
  return found;
}

// ---- connecting

static bool openLe(const Json& how, const std::string& address, std::string& why) {
  start();
  esp_bt_uuid_t svcUuid, txUuid, rxUuid;
  if (!btReady || !parseAddr(address, remoteBda) || !parseUuid128(how["ble"]["service"].str(), svcUuid) ||
      !parseUuid128(how["ble"]["tx"].str(), txUuid) || !parseUuid128(how["ble"]["rx"].str(), rxUuid)) {
    why = "Bluetooth could not start";
    return false;
  }
  leConnected = false;
  svcFound = false;
  txHandle = rxHandle = 0;
  peerMtu = 23;
  openStatus = ESP_GATT_ERROR;
  xEventGroupClearBits(events, kEvOpen | kEvMtu | kEvSearch | kEvNotify | kEvDescr | kEvClosed);

  // Listening all the time (window == interval: a robot advertises only once every 1.5 s) and a short
  // connection interval (7.5 to 15 ms), so every key and answer crosses quickly. Supervision timeout 4 s.
  static const esp_ble_conn_params_t params = {
      .scan_interval = 96, .scan_window = 96, .interval_min = 6, .interval_max = 12,
      .latency = 0, .supervision_timeout = 400, .min_ce_len = 0, .max_ce_len = 0};
  esp_ble_gatt_creat_conn_params_t to = {};
  memcpy(to.remote_bda, remoteBda, sizeof to.remote_bda);
  to.remote_addr_type = BLE_ADDR_TYPE_PUBLIC;
  to.own_addr_type = (esp_ble_addr_type_t)0xff;
  to.is_direct = true;
  to.phy_mask = ESP_BLE_PHY_1M_PREF_MASK;
  to.phy_1m_conn_params = &params;

  const uint32_t t0 = millis();
  if (esp_ble_gattc_enh_open(gattcIf, &to) != ESP_OK) {
    stuck = true;
    why = "Bluetooth refused the connection";
    return false;
  }
  // One long try, 8 s (CONFIG_BT_BLE_ESTAB_LINK_CONN_TOUT=8): five times the robot shows itself.
  const EventBits_t got = xEventGroupWaitBits(events, kEvOpen, pdTRUE, pdFALSE, pdMS_TO_TICKS(8500));
  if (!(got & kEvOpen)) {
    if (leConnected) close();
    else esp_ble_gap_disconnect(remoteBda);
    why = "no answer within 8 seconds: it is busy with another device, or out of reach";
    return false;
  }
  if (openStatus != ESP_GATT_OK || !leConnected) {
    stuck = millis() - t0 < 7500;
    why = stuck ? "Bluetooth refused the connection" : "no answer within 8 seconds: it is busy with another device, or out of reach";
    return false;
  }
  say("Bluetooth: connected after %u ms", unsigned(millis() - t0));

  // Negotiate MTU, then discover only the robot's UART service and its TX/RX characteristics.
  if (esp_ble_gattc_send_mtu_req(gattcIf, connId) == ESP_OK)
    xEventGroupWaitBits(events, kEvMtu | kEvClosed, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000));
  if (!leConnected) {
    why = "Bluetooth connection lost";
    return false;
  }
  if (esp_ble_gattc_search_service(gattcIf, connId, &svcUuid) == ESP_OK)
    xEventGroupWaitBits(events, kEvSearch | kEvClosed, pdTRUE, pdFALSE, pdMS_TO_TICKS(5000));
  if (leConnected && svcFound) {
    esp_gattc_char_elem_t ch = {};
    uint16_t n = 1;
    if (esp_ble_gattc_get_char_by_uuid(gattcIf, connId, svcStart, svcEnd, txUuid, &ch, &n) == ESP_GATT_OK && n) txHandle = ch.char_handle;
    n = 1;
    if (esp_ble_gattc_get_char_by_uuid(gattcIf, connId, svcStart, svcEnd, rxUuid, &ch, &n) == ESP_GATT_OK && n) rxHandle = ch.char_handle;
  }
  if (!leConnected || !txHandle || !rxHandle) {
    close();
    why = "it does not speak the robot's language";
    return false;
  }

  notifyStatus = ESP_GATT_ERROR;
  if (esp_ble_gattc_register_for_notify(gattcIf, remoteBda, txHandle) != ESP_OK ||
      !(xEventGroupWaitBits(events, kEvNotify | kEvClosed, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000)) & kEvNotify) ||
      notifyStatus != ESP_GATT_OK) {
    close();
    why = "Bluetooth notifications failed";
    return false;
  }
  esp_bt_uuid_t cccd = {};
  cccd.len = ESP_UUID_LEN_16;
  cccd.uuid.uuid16 = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
  esp_gattc_descr_elem_t descr = {};
  uint16_t dn = 1;
  if (esp_ble_gattc_get_descr_by_char_handle(gattcIf, connId, txHandle, cccd, &descr, &dn) == ESP_GATT_OK && dn) {
    uint8_t enable[2] = {0x01, 0x00};
    descrStatus = ESP_GATT_ERROR;
    if (esp_ble_gattc_write_char_descr(gattcIf, connId, descr.handle, sizeof enable, enable, ESP_GATT_WRITE_TYPE_RSP, ESP_GATT_AUTH_REQ_NONE) == ESP_OK)
      xEventGroupWaitBits(events, kEvDescr | kEvClosed, pdTRUE, pdFALSE, pdMS_TO_TICKS(2000));
  }
  if (!leConnected) {
    why = "Bluetooth connection lost";
    return false;
  }
  return true;
}

static bool openClassic(const std::string& address, std::string& why) {
  if (!startClassic() || !parseAddr(address, remoteBda)) {
    stuck = true;
    why = "no answer over classic Bluetooth";
    return false;
  }
  sppConnected = false;
  sppHandle = 0;
  sppScn = 0;
  sppDiscStatus = sppOpenStatus = ESP_SPP_FAILURE;
  xEventGroupClearBits(events, kEvSppDisc | kEvSppOpen | kEvSppClose);
  if (esp_spp_start_discovery(remoteBda) == ESP_OK &&
      (xEventGroupWaitBits(events, kEvSppDisc, pdTRUE, pdFALSE, pdMS_TO_TICKS(8000)) & kEvSppDisc) &&
      sppDiscStatus == ESP_SPP_SUCCESS && sppScn > 0 &&
      esp_spp_connect(ESP_SPP_SEC_NONE, ESP_SPP_ROLE_MASTER, sppScn, remoteBda) == ESP_OK &&
      (xEventGroupWaitBits(events, kEvSppOpen, pdTRUE, pdFALSE, pdMS_TO_TICKS(10000)) & kEvSppOpen) &&
      sppOpenStatus == ESP_SPP_SUCCESS && sppConnected) {
    return true;
  }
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

bool up() { return classicNow ? sppConnected.load() : leConnected.load(); }

bool write(const std::string& bytes) {
  if (!up()) return false;
  if (classicNow) return sppHandle && esp_spp_write(sppHandle, (int)bytes.size(), (uint8_t*)bytes.data()) == ESP_OK;
  if (!rxHandle) return false;
  const size_t step = std::max<size_t>(20, peerMtu > 3 ? peerMtu - 3 : 20);
  for (size_t off = 0; off < bytes.size(); off += step) {
    const uint16_t n = (uint16_t)std::min(step, bytes.size() - off);
    if (esp_ble_gattc_write_char(gattcIf, connId, rxHandle, n, (uint8_t*)bytes.data() + off, ESP_GATT_WRITE_TYPE_NO_RSP, ESP_GATT_AUTH_REQ_NONE) != ESP_OK)
      return false;
  }
  return true;
}

std::string read() {
  std::lock_guard<std::mutex> lock(mutex);
  return std::exchange(inbox, "");
}

void close() {
  if (classicNow) {
    if (sppConnected && sppHandle) {
      xEventGroupClearBits(events, kEvSppClose);
      esp_spp_disconnect(sppHandle);
      xEventGroupWaitBits(events, kEvSppClose, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));
    }
    sppConnected = false;
    sppHandle = 0;
  } else if (leConnected) {
    if (txHandle) esp_ble_gattc_unregister_for_notify(gattcIf, remoteBda, txHandle);
    xEventGroupClearBits(events, kEvClosed);
    esp_ble_gattc_close(gattcIf, connId);
    xEventGroupWaitBits(events, kEvClosed, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));
    leConnected = false;
  }
  txHandle = rxHandle = 0;
  ended = millis();
}

}  // namespace bt
