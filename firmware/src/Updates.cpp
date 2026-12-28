#include "Updates.h"

#include <Update.h>
#include <WiFiClientSecure.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Buttons.h"
#include "Bytes.h"
#include "Config.h"
#include "HttpLite.h"
#include "Log.h"
#include "ReleaseKey.h"
#include "Robot.h"
#include "Screens.h"
#include "WifiLink.h"

namespace updates {

static constexpr char kReleases[] = "https://github.com/ESchouten/agrigate/releases/latest/download/";
static constexpr char kManifest[] = "update.ini";   // the one fixed name: that of the firmware's file is in it
static constexpr char kBoard[] = "m5stack-core";
static constexpr uint32_t kEveryMs = 24UL * 3600 * 1000, kSilenceMs = 15000;

static bool quiet = false, pressed = false;   // quiet: any button ends what goes on

static bool stopped() {
  if (quiet && !pressed) {
    buttons::read();
    pressed = buttons::pressed();
  }
  return pressed;
}

/** What comes in, piece by piece, until [take] had enough, the other side is done, or it is silent for too long. */
static void receive(WiFiClientSecure& c, const std::function<bool(const uint8_t*, size_t)>& take, size_t piece = 256) {
  const std::unique_ptr<uint8_t[]> b(new uint8_t[piece]);
  for (uint32_t last = millis(); millis() - last < kSilenceMs && !stopped();) {
    const int n = c.available() > 0 ? c.read(b.get(), std::min<size_t>(piece, c.available())) : 0;
    if (n > 0) {
      if (!take(b.get(), n)) return;
      last = millis();
    } else if (!c.connected()) {
      return;
    } else {
      delay(2);
    }
  }
}

/** One line of the answer's head; "" at its end. */
static std::string line(WiFiClientSecure& c) {
  std::string s;
  receive(c, [&s](const uint8_t* b, size_t) {
    if (*b != '\r' && *b != '\n') s += (char)*b;
    return *b != '\n';
  }, 1);
  return s;
}

/** GET over https (HTTP/1.0: no answer in chunks), and on to where GitHub sends its downloads. True: [c] is at the
 *  body, of [size] bytes (-1: not told). */
static bool get(WiFiClientSecure& c, std::string url, long& size) {
  for (int hop = 0; hop < 5; hop++) {
    std::string host, path, value, on;
    if (!parseUrl(url, host, path)) return false;
    c.stop();
    c.setInsecure();   // what is trusted is the signature, not the connection
    c.setHandshakeTimeout(10);   // a hotspot without internet would hold it for minutes
    if (stopped()) return false;
    if (!c.connect(host.c_str(), 443, 10000)) {
      char why[100] = "";
      c.lastError(why, sizeof why);
      say("update: no connection with %s: %s", host.c_str(), why);
      return false;
    }
    c.print(("GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: agrigate\r\nConnection: close\r\n\r\n").c_str());
    const int code = statusCode(line(c));
    size = -1;
    for (std::string l = line(c); !l.empty(); l = line(c)) {
      if (headerValue(l, "Location", value)) on = value;
      if (headerValue(l, "Content-Length", value)) size = std::atol(value.c_str());
    }
    if (!isRedirect(code) || on.empty()) return code == 200;
    url = on;
  }
  return false;
}

static bool online() {
  if (network::up()) return true;
  const Config c = config();
  return network::join(c.wifi, c.wifiPassword);
}

static bool signedByUs(const Manifest& m) {
  const std::optional<std::string> signature = agrigate::unhex(m.sig);
  if (!signature) return false;
  const std::string message = signedMessage(m);
  uint8_t hash[32];
  mbedtls_sha256((const uint8_t*)message.data(), message.size(), hash, 0);
  mbedtls_pk_context key;
  mbedtls_pk_init(&key);
  const bool ok = mbedtls_pk_parse_public_key(&key, (const uint8_t*)kReleaseKey, sizeof kReleaseKey) == 0 &&
                  mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash, sizeof hash, (const uint8_t*)signature->data(), signature->size()) == 0;
  mbedtls_pk_free(&key);
  return ok;
}

Latest latest() {
  const network::Alone alone;
  std::string text;
  if (online()) {
    WiFiClientSecure c;
    long size = -1;
    if (get(c, std::string(kReleases) + kManifest, size))
      receive(c, [&](const uint8_t* b, size_t n) {
        text.append((const char*)b, n);
        return text.size() < 16384 && (size < 0 || (long)text.size() < size);   // a few hundred bytes per board
      });
    c.stop();
  }
  const Manifest m = parseManifest(text, kBoard);
  if (!m.complete()) return {};
  if (!isUpdate(m, kBoard, kBuild)) return {Is::Ours, m};
  return {signedByUs(m) ? Is::Newer : Is::Forged, m};
}

Failed install(const Manifest& m, bool quietly) {
  quiet = quietly;
  pressed = false;
  const network::Alone alone;
  sayMemory("update");
  WiFiClientSecure c;
  long size = -1, done = 0, shown = -1;
  if (!online() || !get(c, kReleases + m.file, size) || (size >= 0 && size != m.size) || !Update.begin((size_t)m.size)) return pressed ? Failed::Stopped : Failed::Broken;
  mbedtls_sha256_context sum;
  mbedtls_sha256_init(&sum);
  mbedtls_sha256_starts(&sum, 0);
  receive(c, [&](const uint8_t* b, size_t n) {
    n = std::min<size_t>(n, m.size - done);
    mbedtls_sha256_update(&sum, b, n);
    if (Update.write(const_cast<uint8_t*>(b), n) != n) return false;
    done += (long)n;
    if (done / 32768 != shown) screens::share(int(done / 1024), int(m.size / 1024));
    shown = done / 32768;
    return done < m.size;
  }, 2048);
  sayMemory("downloaded");
  uint8_t hash[32];
  mbedtls_sha256_finish(&sum, hash);
  mbedtls_sha256_free(&sum);
  c.stop();
  const bool right = agrigate::hex({(const char*)hash, sizeof hash}) == m.sha256;
  if (done != m.size || !right || !Update.end(true)) {
    Update.abort();
    return pressed ? Failed::Stopped : done == m.size && !right ? Failed::Forged : Failed::Broken;
  }
  configure([&m](Config& c) { c.updated = m.version; });
  ESP.restart();   // at once: Bluetooth and the robot's logic would only be started to be cut off
  return Failed::Broken;
}

bool tick() {
  static std::optional<uint32_t> last;
  if ((last && millis() - *last < kEveryMs) || !network::up() || buttons::inUse() || robot::owes()) return false;
  // no app reaches the device for half a minute then: not while the robot may have to be stopped
  if (const agrigate::Machine m = robot::seen().machine; m.running || m.state == agrigate::State::Working) return false;
  last = millis();
  quiet = true;
  pressed = false;
  const network::Alone alone;   // for both at once: in between, the robot would be read again
  const Latest found = latest();
  say("update: %s", pressed ? "stopped by a button" : found.is == Is::Unknown ? "no answer" : (found.release.version + (found.is == Is::Newer ? ", installing" : ", not needed")).c_str());
  if (found.is == Is::Newer && !pressed) {
    screens::busy(tx::newVersion + " " + found.release.version + " " + tx::autoUpdating, true);
    install(found.release, true);
  }
  quiet = false;
  return std::exchange(pressed, false);
}

}  // namespace updates
