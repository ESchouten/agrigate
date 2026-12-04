// Minimal stand-in for BtLink.h so main.cpp can be built on a PC (not the real library).
#pragma once
#include <functional>
#include <vector>
#include "CleanDriver.h"
struct FoundRobot { std::string address, name; int rssi; bool classic; };
struct BtLink: driver::Transport { static std::vector<FoundRobot> scanAll(uint32_t ms = 5000); static void release(); static void start(); static std::function<void()> makeRoom, quiet; static std::function<void(const char*)> log; BtLink(std::string, bool = false);
 bool connect() override; bool write(const driver::Bytes&) override; void disconnect() override; void pump(uint32_t) override; uint32_t now() override;
 const std::string& address() const; bool classic() const; };
