// The JNI side of core/agrigate.h, for Android and the desktop. Kotlin's side: com.eschouten.agrigate.host.Core
// (native/shared/src/jniMain).
#include <cstdint>
#include <string>

#include "agrigate.h"
#include "text.h"

namespace {

/** Gives [said] back to the core. */
jbyteArray taken(JNIEnv* e, char* said) {
  if (!said) return nullptr;
  const jbyteArray a = bytes(e, said);
  agrigate_free(said);
  return a;
}

agrigate_farm* F(jlong farm) { return reinterpret_cast<agrigate_farm*>(farm); }

const uint8_t* data(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }

}  // namespace

#define JNI_FN(type, name) extern "C" JNIEXPORT type JNICALL Java_com_eschouten_agrigate_host_Core_##name

JNI_FN(jlong, open)(JNIEnv* e, jobject, jbyteArray settings, jobjectArray error) {
  char* why = nullptr;
  agrigate_farm* farm = agrigate_open(text(e, settings).c_str(), &why);
  if (!farm) e->SetObjectArrayElement(error, 0, taken(e, why));
  return reinterpret_cast<jlong>(farm);
}
JNI_FN(void, stop)(JNIEnv*, jobject, jlong farm) { agrigate_stop(F(farm)); }
JNI_FN(void, close)(JNIEnv*, jobject, jlong farm) { agrigate_close(F(farm)); }
JNI_FN(jbyteArray, call)(JNIEnv* e, jobject, jlong farm, jbyteArray method, jbyteArray path, jbyteArray body, jintArray status) {
  int32_t s = 0;
  char* answer = agrigate_call(F(farm), text(e, method).c_str(), text(e, path).c_str(), text(e, body).c_str(), &s);
  const jint got = s;
  e->SetIntArrayRegion(status, 0, 1, &got);
  return taken(e, answer);
}
JNI_FN(jbyteArray, next)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jint wait) { return taken(e, agrigate_next(F(farm), source, now, wait)); }
JNI_FN(void, answer)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jint id, jint status, jbyteArray body) {
  const std::string b = text(e, body);
  agrigate_answer(F(farm), source, now, id, status, data(b), (int32_t)b.size());
}
JNI_FN(void, opened)(JNIEnv*, jobject, jlong farm, jint source, jlong now) { agrigate_opened(F(farm), source, now); }
JNI_FN(void, received)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jbyteArray got) {
  const std::string b = text(e, got);
  agrigate_received(F(farm), source, now, data(b), (int32_t)b.size());
}
JNI_FN(void, closed)(JNIEnv* e, jobject, jlong farm, jint source, jlong now, jbyteArray why) { agrigate_closed(F(farm), source, now, text(e, why).c_str()); }
