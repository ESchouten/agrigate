#include "Log.h"

#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_heap_caps.h>
#include <esp_log.h>

#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <vector>

#include "LogRing.h"

RTC_NOINIT_ATTR static LogRing ring;
static SemaphoreHandle_t lock;

static void emit(const char* b, size_t size) {
  Serial.write((const uint8_t*)b, size);
  xSemaphoreTake(lock, portMAX_DELAY);
  ring.add(b, size);
  xSemaphoreGive(lock);
}

static int print(const char* format, va_list args) {
  char b[200];
  const int n = vsnprintf(b, sizeof b, format, args);
  if (n <= 0) return n;
  emit(b, std::min(size_t(n), sizeof b - 1));
  return n;
}

static void put(const char* format, ...) {
  va_list args;
  va_start(args, format);
  print(format, args);
  va_end(args);
}

void say(const char* format, ...) {
  char b[220];
  const int head = snprintf(b, sizeof b, "(%lu) ", (unsigned long)millis());
  if (head <= 0 || (size_t)head >= sizeof b - 1) return;
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(b + head, sizeof b - head - 1, format, args);
  va_end(args);
  size_t len = (size_t)head + (n > 0 ? std::min<size_t>(n, sizeof b - head - 2) : 0);
  b[len++] = '\n';
  emit(b, len);
}

size_t heapFree() { return heap_caps_get_free_size(MALLOC_CAP_8BIT); }

void sayMemory(const char* where) {
  std::vector<TaskStatus_t> tasks(uxTaskGetNumberOfTasks() + 2);   // one may start meanwhile
  tasks.resize(uxTaskGetSystemState(tasks.data(), tasks.size(), nullptr));
  const TaskStatus_t* least = nullptr;
  for (const TaskStatus_t& t : tasks)
    if (strncmp(t.pcTaskName, "IDLE", 4) && (!least || t.usStackHighWaterMark < least->usStackHighWaterMark)) least = &t;
  say("memory, %s: %u free, %u in one piece, once down to %u; the least stack left, of %s: %u", where,
      (unsigned)heapFree(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
      least ? least->pcTaskName : "?", least ? (unsigned)least->usStackHighWaterMark : 0);
}

namespace logged {

static esp_core_dump_summary_t last;   // the crash: large for the stack
static bool known = false, justNow = false;

void start(const char* version) {
  lock = xSemaphoreCreateMutex();
  ring.begin();
  esp_log_set_vprintf(print);
  const esp_reset_reason_t why = esp_reset_reason();
  put("\n");
  say("---- start %s, reset reason %d", version, int(why));
  known = esp_core_dump_get_summary(&last) == ESP_OK;
  justNow = known && (why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT);
  if (!justNow) return;
  const std::string where = crash();
  put("(%lu) crash ", (unsigned long)millis());
  for (size_t i = 0; i < where.size(); i += 200) put("%.200s", where.c_str() + i);
  put("\n");
}

// The .elf of the release that crashed turns the addresses into code: xtensa-esp32-elf-addr2line -pfiaC -e <elf>
// <addresses>. It is that one when its sha256 starts with what is said here.
std::string crash() {
  if (!known) return "";
  char b[160];
  snprintf(b, sizeof b, "in task %.15s at 0x%08lx, exception %lu of address 0x%08lx, elf %.16s, backtrace:", last.exc_task, (unsigned long)last.exc_pc,
           (unsigned long)last.ex_info.exc_cause, (unsigned long)last.ex_info.exc_vaddr, (const char*)last.app_elf_sha256);
  std::string all = b;
  for (uint32_t i = 0; i < last.exc_bt_info.depth; i++) {
    snprintf(b, sizeof b, " 0x%08lx", (unsigned long)last.exc_bt_info.bt[i]);
    all += b;
  }
  return all + (last.exc_bt_info.corrupted ? " (corrupted)" : "");
}

bool crashed() { return justNow; }

uint32_t first() {
  xSemaphoreTake(lock, portMAX_DELAY);
  const uint32_t at = ring.firstLine();
  xSemaphoreGive(lock);
  return at;
}

bool more(uint32_t at) { return ring.end != at; }

size_t read(uint32_t& at, char* out, size_t max) {
  xSemaphoreTake(lock, portMAX_DELAY);
  const size_t n = ring.read(at, out, max);
  xSemaphoreGive(lock);
  return n;
}

size_t readLines(uint32_t& at, char* out, size_t max) {
  xSemaphoreTake(lock, portMAX_DELAY);
  const size_t n = ring.readLines(at, out, max);
  xSemaphoreGive(lock);
  return n;
}

}  // namespace logged
