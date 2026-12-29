#include "Config.h"

#include <Preferences.h>

#include <mutex>

#include "DiscoveryProtocol.h"   // kButtonsStore

static std::mutex mutex;

static const struct { const char* key; std::string Config::*text; } kTexts[] = {
    {"pin", &Config::pin}, {"addr", &Config::address}, {"name", &Config::name}, {"wssid", &Config::wifi}, {"wpass", &Config::wifiPassword},
    {"lang", &Config::robotLanguage}, {"speaks", &Config::language}, {"memory", &Config::memory}, {"updated", &Config::updated}};

static Config& kept() {
  static Config c = [] {
    Preferences flash;
    flash.begin(discovery::kButtonsStore, true);
    Config c;
    for (const auto& t : kTexts) c.*t.text = flash.getString(t.key, (c.*t.text).c_str()).c_str();
    c.classic = flash.getBool("classic", false);
    flash.end();
    return c;
  }();
  return c;
}

Config config() {
  std::lock_guard<std::mutex> lock(mutex);
  return kept();
}

void configure(const std::function<void(Config&)>& how) {
  std::lock_guard<std::mutex> lock(mutex);
  Config& c = kept();
  const Config before = c;
  how(c);
  bool changed = c.classic != before.classic;
  for (const auto& t : kTexts) changed = changed || c.*t.text != before.*t.text;
  if (!changed) return;
  Preferences flash;
  flash.begin(discovery::kButtonsStore, false);
  for (const auto& t : kTexts)
    if (c.*t.text != before.*t.text) flash.putString(t.key, (c.*t.text).c_str());
  if (c.classic != before.classic) flash.putBool("classic", c.classic);
  flash.end();
}
