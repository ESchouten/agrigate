// The JNI side of bt_serial.h, for the desktop. Kotlin's side: com.eschouten.agrigate.link.DesktopBt.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Bytes.h"
#include "Json.h"
#include "bt_serial.h"
#include "text.h"

namespace btserial {

bool parseAddress(const std::string& text, uint64_t& out) {
  unsigned b[6];
  if (sscanf(text.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) return false;
  out = 0;
  for (const unsigned v : b) out = out << 8 | v;
  return true;
}

std::string addressText(uint64_t a) {
  std::string text;
  for (int shift = 40; shift >= 0; shift -= 8) text += (text.empty() ? "" : ":") + agrigate::hex(std::string(1, (char)(a >> shift & 0xff)));
  return text;
}

bool parseUuid(const std::string& text, uint8_t out[16]) {
  std::string digits = text;
  digits.erase(std::remove(digits.begin(), digits.end(), '-'), digits.end());
  const auto uuid = agrigate::unhex(digits);
  if (!uuid || uuid->size() != 16) return false;
  memcpy(out, uuid->data(), 16);
  return true;
}

}  // namespace btserial

#define JNI_FN(type, name) extern "C" JNIEXPORT type JNICALL Java_com_eschouten_agrigate_link_DesktopBt_##name

JNI_FN(jboolean, isSupported)(JNIEnv*, jobject) { return btserial::supported(); }

JNI_FN(jbyteArray, find)(JNIEnv* e, jobject, jbyteArray prefix, jint ms) {
  agrigate::Json all = agrigate::Json::array();
  for (const btserial::Nearby& n : btserial::find(text(e, prefix), ms)) all.add(agrigate::Json::object({{"address", n.address}, {"name", n.name}, {"signal", n.signal}}));
  return bytes(e, all.dump());
}

JNI_FN(jlong, open)(JNIEnv* e, jobject, jbyteArray address, jbyteArray service) {
  std::string why;
  const int64_t h = btserial::open(text(e, address), text(e, service), why);
  if (h < 0) e->ThrowNew(e->FindClass("java/io/IOException"), why.c_str());
  return h;
}

JNI_FN(jint, read)(JNIEnv* e, jobject, jlong h, jbyteArray buf) {
  std::vector<uint8_t> b((size_t)e->GetArrayLength(buf));
  const int n = btserial::read(h, b.data(), (int)b.size());
  if (n > 0) e->SetByteArrayRegion(buf, 0, n, reinterpret_cast<const jbyte*>(b.data()));
  return n;
}

JNI_FN(jboolean, write)(JNIEnv* e, jobject, jlong h, jbyteArray data) {
  const std::string b = text(e, data);
  return btserial::write(h, reinterpret_cast<const uint8_t*>(b.data()), (int)b.size());
}

JNI_FN(void, close)(JNIEnv*, jobject, jlong h) { btserial::close(h); }
