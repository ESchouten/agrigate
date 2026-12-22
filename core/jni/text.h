// Text between Java and C++, as UTF-8 bytes: a Java string's own "UTF" is another one.
#pragma once
#include <jni.h>

#include <string>
#include <string_view>

inline std::string text(JNIEnv* e, jbyteArray a) {
  std::string s(a ? (size_t)e->GetArrayLength(a) : 0, '\0');
  if (!s.empty()) e->GetByteArrayRegion(a, 0, (jsize)s.size(), reinterpret_cast<jbyte*>(&s[0]));
  return s;
}

inline jbyteArray bytes(JNIEnv* e, std::string_view s) {
  const jbyteArray a = e->NewByteArray((jsize)s.size());
  if (a) e->SetByteArrayRegion(a, 0, (jsize)s.size(), reinterpret_cast<const jbyte*>(s.data()));
  return a;
}
