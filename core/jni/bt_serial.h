// Classic Bluetooth serial (RFCOMM to a service UUID, no pairing) through the system's own Bluetooth, for the
// desktop app: one implementation for each system, bt_<system>. Android has a Java API for it.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace btserial {

bool supported();

struct Nearby {
  std::string address;   // "00:12:ff:.."
  std::string name;      // "" when the system does not say
  int signal;            // dBm; kUnknown
};
constexpr int kUnknown = -127;

/** The devices nearby (and those the system remembers) whose address begins with [prefix], in lower case:
 *  a search of about [ms]. */
std::vector<Nearby> find(const std::string& prefix, int ms);

/** Connects to [service] (a UUID) of [address]: a handle from 0 on, or -1 and why in [error]. */
int64_t open(const std::string& address, const std::string& service, std::string& error);

/** Waits for data: the bytes read, or -1 once the line is closed. */
int read(int64_t h, uint8_t* buf, int n);
bool write(int64_t h, const uint8_t* data, int n);
/** Also ends a read that waits. */
void close(int64_t h);

// ---- for the implementations
bool parseAddress(const std::string& text, uint64_t& out);   // "00:12:ff:..": 48 bits
std::string addressText(uint64_t a);
bool parseUuid(const std::string& text, uint8_t out[16]);    // the bytes in the order they are written

}  // namespace btserial
