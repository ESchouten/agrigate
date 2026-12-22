// core/agrigate.h through JNI (core/jni/agrigate_jni.cpp), for Android and the desktop. Text is UTF-8.
package com.eschouten.agrigate.host

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers

/** For calls that wait. */
internal val io: CoroutineDispatcher get() = Dispatchers.IO

internal object Core {
  init { loadCoreLibrary() }

  /** 0 when the settings are not right: error[0] says why. */
  external fun open(settings: ByteArray, error: Array<ByteArray?>): Long
  external fun stop(farm: Long)
  external fun close(farm: Long)
  external fun call(farm: Long, method: ByteArray, path: ByteArray, body: ByteArray, status: IntArray): ByteArray?
  external fun next(farm: Long, source: Int, now: Long, wait: Int): ByteArray?
  external fun answer(farm: Long, source: Int, now: Long, id: Int, status: Int, body: ByteArray)
  external fun opened(farm: Long, source: Int, now: Long)
  external fun received(farm: Long, source: Int, now: Long, data: ByteArray)
  external fun closed(farm: Long, source: Int, now: Long, why: ByteArray)
}
