// The buttons' hardware and its libraries on a computer: as much of Arduino, ESP-IDF and M5Unified as the
// firmware uses, working for real (device.cpp). The headers the firmware includes all lead here (build.py).
#pragma once
#include <strings.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// ---- Arduino
uint32_t millis();
void delay(uint32_t ms);
void configTime(long offset, int daylight, const char* server1, const char* server2);
#ifdef __APPLE__
#define RTC_NOINIT_ATTR __attribute__((section("__DATA,rtc")))   // kept over a restart (device.cpp)
#else
#define RTC_NOINIT_ATTR __attribute__((section("rtc")))   // kept over a restart (device.cpp)
#endif

struct SerialPort {
  void begin(int) {}
  size_t write(const uint8_t* b, size_t n);
};
extern SerialPort Serial;
struct Chip {
  [[noreturn]] void restart();
};
extern Chip ESP;
extern volatile size_t heap;   // what is free of it
constexpr int MALLOC_CAP_8BIT = 4;
inline size_t heap_caps_get_free_size(int) { return heap; }
inline size_t heap_caps_get_largest_free_block(int) { return heap / 2; }
inline size_t heap_caps_get_minimum_free_size(int) { return heap; }

// ---- FreeRTOS: tasks are threads
using SemaphoreHandle_t = std::recursive_mutex*;
using TaskHandle_t = void*;
constexpr uint32_t portMAX_DELAY = ~0u;
constexpr uint32_t pdMS_TO_TICKS(uint32_t ms) { return ms; }
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new std::recursive_mutex; }
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return new std::recursive_mutex; }
inline int xSemaphoreTake(SemaphoreHandle_t m, uint32_t) { return m->lock(), 1; }
inline int xSemaphoreGive(SemaphoreHandle_t m) { return m->unlock(), 1; }
inline int xSemaphoreTakeRecursive(SemaphoreHandle_t m, uint32_t) { return m->lock(), 1; }
inline int xSemaphoreGiveRecursive(SemaphoreHandle_t m) { return m->unlock(), 1; }
int xTaskCreatePinnedToCore(void (*run)(void*), const char* name, uint32_t stack, void* with, int priority, TaskHandle_t* task, int core);
inline void vTaskDelay(uint32_t ms) { delay(ms); }
inline void vTaskDelete(TaskHandle_t) {}   // of itself, as its last word
struct TaskStatus_t {
  const char* pcTaskName;
  uint32_t usStackHighWaterMark;
};
inline uint32_t uxTaskGetNumberOfTasks() { return 1; }
inline uint32_t uxTaskGetSystemState(TaskStatus_t* tasks, uint32_t, uint32_t*) { return *tasks = {"loopTask", 2000}, 1; }

// ---- M5Unified: the screen and the buttons
namespace m5gfx {
struct rgb565_t { uint16_t raw; };
}  // namespace m5gfx
namespace m5 {
class Button_Class {
 public:
  bool isPressed() const { return down_; }
  bool wasPressed() const { return down_ && changed_; }
  bool wasReleased() const { return !down_ && changed_; }
  void update();
  volatile bool finger = false;   // of the test, on it

 private:
  volatile bool down_ = false, changed_ = false;
};
}  // namespace m5
struct Screen_ {
  uint16_t pixels[240][320];
  volatile int brightness = 0;
  void setBrightness(uint8_t b) { brightness = b; }
  void pushImage(int x, int y, int w, int h, const m5gfx::rgb565_t* px);
};
struct Speaker_ {
  struct Config { uint32_t sample_rate = 48000; size_t dma_buf_len = 256, dma_buf_count = 8; };
  Config config() const { return {}; }
  void config(const Config&) {}
  bool begin() { return running = true; }
  void end() { running = false; }
  bool isRunning() const { return running; }
  bool isPlaying() const { return false; }
  volatile bool running = false;
  volatile int tones = 0;
  void tone(int, int) { tones = tones + 1; }
};
struct Device {
  struct Config { bool internal_imu = true, internal_mic = true, internal_rtc = true, internal_spk = true; };
  Screen_ Display;
  Speaker_ Speaker;
  m5::Button_Class buttons[3];
  m5::Button_Class &BtnA = buttons[0], &BtnB = buttons[1], &BtnC = buttons[2];   // as in M5Unified: nowhere until M5 is made
  m5::Button_Class& getButton(size_t i) { return buttons[i]; }
  Config config() { return {}; }
  void begin(const Config&) {}
  void update();
};
extern Device M5;

// ---- the flash
class Preferences {
 public:
  bool begin(const char* space, bool readOnly);
  void end() {}
  std::string getString(const char* key, const char* otherwise);
  void putString(const char* key, const char* value);
  bool getBool(const char* key, bool otherwise) { return getString(key, otherwise ? "1" : "0") == "1"; }
  void putBool(const char* key, bool value) { putString(key, value ? "1" : "0"); }
};

/** A file in $M5_STATE. */
class File {
 public:
  File() = default;
  explicit File(FILE* f) : f_(f, [](FILE* f) { if (f) fclose(f); }) {}
  void setBufferSize(size_t) {}
  size_t print(const char* s) { return f_ && fputs(s, f_.get()) >= 0 ? strlen(s) : 0; }
  bool available() { const int c = fgetc(f_.get()); return ungetc(c, f_.get()) != EOF; }
  size_t readBytesUntil(char end, char* b, size_t size);

 private:
  std::shared_ptr<FILE> f_;
};
struct Files_ {
  bool begin(bool, const char* = "/littlefs", uint8_t = 10) { return true; }
  void end() {}
  bool exists(const char* path);
  bool remove(const char* path);
  File open(const char* path, const char* mode);
};
extern Files_ LittleFS;

// ---- wifi: networks in reach are in $M5_WIFI, as "name:password name:password"
enum { WIFI_STA, WIFI_OFF, WL_CONNECTED = 3, WIFI_AUTH_OPEN = 0, ESP_MAC_WIFI_STA = 0 };
enum arduino_event_id_t { ARDUINO_EVENT_WPS_ER_SUCCESS, ARDUINO_EVENT_WPS_ER_FAILED, ARDUINO_EVENT_WPS_ER_TIMEOUT, ARDUINO_EVENT_WPS_ER_PIN };
struct Address {
  std::string toString() { return "127.0.0.1"; }
};
class Wifi {
 public:
  int status();
  void mode(int m);
  void begin(const char* name, const char* password);
  void begin();
  void disconnect(bool off = false);
  int scanNetworks();
  std::string SSID(int i);
  std::string SSID();
  std::string psk();
  int RSSI() { return -48; }
  int RSSI(int i) { return -48 - 19 * i; }
  int encryptionType(int i);
  void scanDelete() {}
  Address localIP() { return {}; }
  int onEvent(void (*heard)(arduino_event_id_t));
  void removeEvent(int) {}
};
extern Wifi WiFi;
struct Mdns {
  bool begin(const char* name);
  void addService(const char*, const char*, int) {}
  void end();
};
extern Mdns MDNS;
int esp_read_mac(uint8_t* mac, int which);
enum { ESP_OK = 0, ESP_FAIL = -1, WPS_TYPE_PBC = 1 };
using esp_err_t = int;
inline const char* esp_err_to_name(esp_err_t) { return "failed"; }
struct esp_wps_config_t {
  int wps_type;
  struct { char manufacturer[65], model_number[33], model_name[33], device_name[33]; } factory_info;
};
esp_err_t esp_wifi_wps_enable(const esp_wps_config_t* how);
esp_err_t esp_wifi_wps_start(int);
esp_err_t esp_wifi_wps_disable();

/** To the server in $M5_RELEASES ("127.0.0.1:1234"), whatever host is asked for, and without encryption. */
class WiFiClientSecure {
 public:
  ~WiFiClientSecure() { stop(); }
  void setInsecure() {}
  void setHandshakeTimeout(int) {}
  bool connect(const char* host, int port, int ms);
  int lastError(char* why, size_t size) { return snprintf(why, size, "no answer"); }
  bool connected();
  int available();
  int read(uint8_t* b, size_t n);
  void print(const char* s);
  void stop();

 private:
  int fd_ = -1;
};
class Updater {
 public:
  bool begin(size_t size) { return size > 0; }
  size_t write(uint8_t*, size_t n) { return n; }
  bool end(bool) { return true; }
  bool hasError() { return false; }
  const char* errorString() { return "No Error"; }
  void abort() {}
};
extern Updater Update;

// ---- the rest of ESP-IDF
enum esp_reset_reason_t { ESP_RST_POWERON, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT };
esp_reset_reason_t esp_reset_reason();
struct esp_core_dump_summary_t {
  char exc_task[16];
  uint32_t exc_pc;
  struct { uint32_t bt[16], depth; bool corrupted; } exc_bt_info;
  uint8_t app_elf_sha256[10];
  struct { uint32_t exc_cause, exc_vaddr; } ex_info;
};
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t* crash);
inline esp_err_t esp_core_dump_image_get(size_t*, size_t*) { return ESP_FAIL; }
inline esp_err_t esp_flash_read(void*, void*, size_t, size_t) { return ESP_FAIL; }
inline void esp_log_set_vprintf(int (*)(const char*, va_list)) {}
struct esp_pthread_cfg_t {
  size_t stack_size;
  int prio, pin_to_core;
  const char* thread_name;
};
inline esp_pthread_cfg_t esp_pthread_get_default_config() { return {}; }
inline void esp_pthread_set_cfg(const esp_pthread_cfg_t*) {}

// ---- its web server (httpd.cpp)
enum { HTTP_GET = 1, HTTP_POST = 3, HTTP_ANY = -1 };
using httpd_method_t = int;
struct Httpd;
using httpd_handle_t = Httpd*;
struct httpd_req_t {
  httpd_handle_t handle;
  int method;
  char uri[513];
  size_t content_len;
  struct Aux* aux;
};
struct httpd_uri_t {
  const char* uri;
  httpd_method_t method;
  esp_err_t (*handler)(httpd_req_t*);
};
struct httpd_config_t {
  int stack_size = 4096, task_priority = 5, core_id = 0, server_port = 80, max_open_sockets = 7, max_uri_handlers = 8, max_resp_headers = 8;
  bool lru_purge_enable = false;
  bool (*uri_match_fn)(const char*, const char*, size_t) = nullptr;
};
#define HTTPD_DEFAULT_CONFIG() httpd_config_t()
bool httpd_uri_match_wildcard(const char*, const char*, size_t);
esp_err_t httpd_start(httpd_handle_t* server, const httpd_config_t* how);
esp_err_t httpd_stop(httpd_handle_t server);
esp_err_t httpd_register_uri_handler(httpd_handle_t server, const httpd_uri_t* uri);
esp_err_t httpd_queue_work(httpd_handle_t server, void (*work)(void*), void* with);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t* r, const char* name, char* value, size_t size);
int httpd_req_recv(httpd_req_t* r, char* b, size_t n);
esp_err_t httpd_resp_set_status(httpd_req_t* r, const char* line);
esp_err_t httpd_resp_set_type(httpd_req_t* r, const char* type);
esp_err_t httpd_resp_set_hdr(httpd_req_t* r, const char* name, const char* value);
esp_err_t httpd_resp_send(httpd_req_t* r, const char* b, ssize_t n);
esp_err_t httpd_resp_send_chunk(httpd_req_t* r, const char* b, ssize_t n);
esp_err_t httpd_req_async_handler_begin(httpd_req_t* r, httpd_req_t** copy);
esp_err_t httpd_req_async_handler_complete(httpd_req_t* r);

// ---- mbed TLS, by the openssl program
struct mbedtls_sha256_context { std::string* data; };
inline void mbedtls_sha256_init(mbedtls_sha256_context* c) { c->data = new std::string; }
inline void mbedtls_sha256_starts(mbedtls_sha256_context*, int) {}
inline void mbedtls_sha256_update(mbedtls_sha256_context* c, const uint8_t* b, size_t n) { c->data->append((const char*)b, n); }
void mbedtls_sha256_finish(mbedtls_sha256_context* c, uint8_t* hash);
inline void mbedtls_sha256_free(mbedtls_sha256_context* c) { delete c->data; }
void mbedtls_sha256(const uint8_t* b, size_t n, uint8_t* hash, int);
struct mbedtls_pk_context { std::string* key; };
enum { MBEDTLS_MD_SHA256 };
inline void mbedtls_pk_init(mbedtls_pk_context* c) { c->key = new std::string; }
inline int mbedtls_pk_parse_public_key(mbedtls_pk_context* c, const uint8_t* b, size_t n) { return c->key->assign((const char*)b, n), 0; }
int mbedtls_pk_verify(mbedtls_pk_context* c, int, const uint8_t* hash, size_t size, const uint8_t* signature, size_t n);
inline void mbedtls_pk_free(mbedtls_pk_context* c) { delete c->key; }
