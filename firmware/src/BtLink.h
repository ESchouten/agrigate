// A line to a robot over the ESP32's Bluetooth (Bluedroid, the framework's stack, so both kinds run on
// one host): Bluetooth LE, or the classic serial port for a robot that has no LE. What its robots look
// like and how they are spoken to, "how", comes from the driver (core/agrigate.h, "bluetooth").
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Json.h"

struct BtRobot {
  std::string address, name;
  int rssi = 0;
  bool classic = false;
};

/** Arduino asks this before setup(): Bluetooth starts with its classic side only for a robot that needs it, or
 *  when none is chosen yet. Without it there is 20 KB more for the wifi. */
extern "C" bool btClassicInUse();

namespace bt {
/** Bluetooth on. A search or a connection does that too, but a device with its wifi on has no room for it
 *  then: [makeRoom] is called first. */
void start();
/** Bluetooth off, its memory free. No line may be in use. */
void release();
extern std::function<void()> makeRoom;
/** Called as a connection starts: a wifi that still looks for its network shares the radio, and makes it
 *  miss the robot. */
extern std::function<void()> quiet;

/** Every robot in reach, strongest first: over LE, and only when that finds none, and [classic], over classic
 *  Bluetooth (a classic search spoils one for LE next to it). */
std::vector<BtRobot> search(const agrigate::Json& how, bool classic);

/** The line, one at a time. [robot] without an address: the strongest in reach, which it then is. False, and
 *  why, when there is no connection. */
bool open(const agrigate::Json& how, BtRobot& robot, std::string& why);
bool up();
bool write(const std::string& bytes);
/** What arrived since the last time. */
std::string read();
void close();
}  // namespace bt
