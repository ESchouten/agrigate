// The log: over USB, and for GET /api/log and /api/log/live (ApiServer.cpp). The device's own lines and
// ESP-IDF's (Bluetooth, wifi) go into 4 KB that a crash or restart keeps; a power cut does not.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

/** A line of the device's own: with the milliseconds since the start before it, as ESP-IDF's have. */
void say(const char* format, ...) __attribute__((format(printf, 1, 2)));

/** What is free of the heap (ESP.getFreeHeap() also counts memory that cannot hold bytes). */
size_t heapFree();
/** The memory margin, of the heap and of the task that has the least: Bluetooth, wifi and the screen share little. */
void sayMemory(const char* where);

namespace logged {
/** First of all: into the log go the version, why it restarted, and after a crash where. */
void start(const char* version);
/** Where the oldest whole line starts. */
uint32_t first();
/** Whether there is more after [at]. */
bool more(uint32_t at);
/** Copies up to [max] bytes from [at] on into [out], and moves [at] past them. */
size_t read(uint32_t& at, char* out, size_t max);
/** The same, only whole lines. */
size_t readLines(uint32_t& at, char* out, size_t max);
/** Where in the firmware the last crash was, also after a power cut; "" when there was none. */
std::string crash();
/** Whether this start came after it. */
bool crashed();
}  // namespace logged
