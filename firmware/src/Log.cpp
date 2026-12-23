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

static int print(const char* format, va_list args) {
  char b[256];
  const int n = vsnprintf(b, sizeof b, format, args);
  if (n <= 0) return n;
  const size_t size = std::min(size_t(n), sizeof b - 1);
  Serial.write((const uint8_t*)b, size);
  xSemaphoreTake(lock, portMAX_DELAY);
  ring.add(b, size);
  xSemaphoreGive(lock);
  return n;
}

static void put(const char* format, ...) {
  va_list args;
  va_start(args, format);
  print(format, args);
  va_end(args);
}

void say(const char* format, ...) {
  char b[200];
  va_list args;
  va_start(args, format);
  vsnprintf(b, sizeof b, format, args);
  va_end(args);
  put("(%lu) %s\n", (unsigned long)millis(), b);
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
  for (const TaskStatus_t& t : tasks)
    say("stack, %s: %u of %u left", t.pcTaskName, (unsigned)t.usStackHighWaterMark, (unsigned)heap_caps_get_allocated_size(t.pxStackBase));
}

namespace logged {

void start(const char* version) {
  lock = xSemaphoreCreateMutex();
  ring.begin();
  esp_log_set_vprintf(print);
  const esp_reset_reason_t why = esp_reset_reason();
  put("\n");
  say("---- start %s, reset reason %d", version, int(why));
  static esp_core_dump_summary_t crash;   // large for the stack
  if ((why != ESP_RST_PANIC && why != ESP_RST_INT_WDT && why != ESP_RST_TASK_WDT && why != ESP_RST_WDT) || esp_core_dump_get_summary(&crash) != ESP_OK) return;
  // the release's .elf turns the addresses into code: xtensa-esp32-elf-addr2line -pfiaC -e <elf> <addresses>
  put("(%lu) crash in task %s at 0x%08lx, backtrace:", (unsigned long)millis(), crash.exc_task, (unsigned long)crash.exc_pc);
  for (uint32_t i = 0; i < crash.exc_bt_info.depth; i++) put(" 0x%08lx", (unsigned long)crash.exc_bt_info.bt[i]);
  put("%s\n", crash.exc_bt_info.corrupted ? " (corrupted)" : "");
}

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

}  // namespace logged
