// The wifi, once a network is set (Menus.cpp): the device stays on it, is found there by its name, learns
// the time there, and answers the API (ApiServer.h).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace network {

/** "agrigate-1a2b", with ".local" behind it on the network: a name of its own that never changes (the
 *  end of its address), so two never swap names after a restart. */
std::string name();
bool up();
/** How strong it comes in, in dBm: -50 is strong, -85 hardly there. */
int signal();

/** Keeps it connected, and the API on; a few times a second. */
void tick();
/** Off, its memory free; it comes back by itself with tick(). */
void off();
/** A search for its network stops, until the next one. */
void quiet();

struct Found {
  std::string name;
  int rssi;
  bool open;
};
/** The networks in reach, strongest first. */
std::vector<Found> search();
/** Connects with these within 20 s, or not. */
bool join(const std::string& name, const std::string& password);
/** The router's WPS button hands over its network. [stop]: asked all the time. 1: it did, and it is connected;
 *  0: it did not; -1: stopped. */
int wps(bool (*stop)(), std::string& name, std::string& password);

/** As long as one of these is there the device does nothing else: the robot is let go, the API is off, and
 *  Bluetooth's memory is free. For wifi searches and https: with the screen they do not fit next to it. Within
 *  another one it changes nothing. */
struct Alone {
  Alone();
  ~Alone();
};
}  // namespace network
