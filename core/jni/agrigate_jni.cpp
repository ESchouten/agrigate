// The JNI side of core/agrigate.h, for Android and the desktop. Kotlin's side: com.eschouten.agrigate.host.Core
// (native/shared/src/jniMain). Text crosses as UTF-8 bytes: a Java string's own "UTF" is another one.
#include <jni.h>

#include <cstdint>
#include <string>

#include "agrigate.h"

namespace {

std::string str(JNIEnv* e, jbyteArray a) {
  std::string s(a ? (size_t)e->GetArrayLength(a) : 0, '\0');
  if (!s.empty()) e->GetByteArrayRegion(a, 0, (jsize)s.size(), reinterpret_cast<jbyte*>(&s[0]));
  return s;
}

/** Gives [text] back to the core. */
jbyteArray taken(JNIEnv* e, char* text) {
  if (!text) return nullptr;
  const jsize size = (jsize)std::char_traits<char>::length(text);
  const jbyteArray a = e->NewByteArray(size);
  if (a) e->SetByteArrayRegion(a, 0, size, reinterpret_cast<const jbyte*>(text));
  agrigate_free(text);
  return a;
}

agrigate_farm* F(jlong farm) { return reinterpret_cast<agrigate_farm*>(farm); }

const uint8_t* bytes(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

}  // namespace

#define JNI_FN(type, name) extern "C" JNIEXPORT type JNICALL Java_com_eschouten_agrigate_host_Core_##name

JNI_FN(jlong, open)(JNIEnv* e, jobject, jbyteArray settings, jobjectArray error) {
  char* why = nullptr;
  agrigate_farm* farm = agrigate_open(str(e, settings).c_str(), &why);
  if (!farm) e->SetObjectArrayElement(error, 0, taken(e, why));
  return reinterpret_cast<jlong>(farm);
}
JNI_FN(void, stop)(JNIEnv*, jobject, jlong farm) { agrigate_stop(F(farm)); }
JNI_FN(void, close)(JNIEnv*, jobject, jlong farm) { agrigate_close(F(farm)); }
JNI_FN(jbyteArray, call)(JNIEnv* e, jobject, jlong farm, jbyteArray method, jbyteArray path, jbyteArray body, jintArray status) {
  int32_t s = 0;
  char* answer = agrigate_call(F(farm), str(e, method).c_str(), str(e, path).c_str(), str(e, body).c_str(), &s);
  const jint got = s;
  e->SetIntArrayRegion(status, 0, 1, &got);
  return taken(e, answer);
}
JNI_FN(jbyteArray, next)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jint wait) { return taken(e, agrigate_next(F(farm), source, now, wait)); }
JNI_FN(void, answer)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jint id, jint status, jbyteArray body) {
  const std::string b = str(e, body);
  agrigate_answer(F(farm), source, now, id, status, bytes(b), (int32_t)b.size());
}
JNI_FN(void, opened)(JNIEnv*, jobject, jlong farm, jint source, jlong now) { agrigate_opened(F(farm), source, now); }
JNI_FN(void, received)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jbyteArray data) {
  const std::string b = str(e, data);
  agrigate_received(F(farm), source, now, bytes(b), (int32_t)b.size());
}
JNI_FN(void, closed)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jbyteArray why) { agrigate_closed(F(farm), source, now, str(e, why).c_str()); }
