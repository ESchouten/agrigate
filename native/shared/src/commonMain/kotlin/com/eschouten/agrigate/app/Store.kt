// Where the app keeps its settings and log: a small key-value store per platform (Android
// SharedPreferences, iOS UserDefaults in the app group so that the widgets see it too, a computer a
// file, the web page its browser). Tests use MemoryStore.
package com.eschouten.agrigate.app

interface Store {
  fun getString(key: String): String?

  /** null removes the key. */
  fun putString(key: String, value: String?)

  /** A secret (a robot's PIN). The phones keep it encrypted: Android with a key in the Android
   *  Keystore, iOS in the Keychain. Elsewhere it is a normal value. */
  fun getSecret(key: String): String? = getString("secret.$key")

  /** null removes it. */
  fun putSecret(key: String, value: String?) = putString("secret.$key", value)

  /** Something large, by its [name] ("crv/herd.json"). On a computer it is a file of that name. */
  fun getFile(name: String): String? = getString("file.$name")

  /** null removes it. */
  fun putFile(name: String, text: String?) = putString("file.$name", text)
}

class MemoryStore(initial: Map<String, String> = emptyMap()) : Store {
  private val map = initial.toMutableMap()
  override fun getString(key: String): String? = map[key]
  override fun putString(key: String, value: String?) {
    if (value == null) map.remove(key) else map[key] = value
  }
}
