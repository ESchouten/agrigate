// core/agrigate.h through cinterop: the core is linked in as libcore.a. The same functions as on
// Android and the desktop (jniMain).
@file:OptIn(ExperimentalForeignApi::class)

package com.eschouten.agrigate.host

import com.eschouten.agrigate.core.agrigate_answer
import com.eschouten.agrigate.core.agrigate_call
import com.eschouten.agrigate.core.agrigate_close
import com.eschouten.agrigate.core.agrigate_closed
import com.eschouten.agrigate.core.agrigate_free
import com.eschouten.agrigate.core.agrigate_next
import com.eschouten.agrigate.core.agrigate_open
import com.eschouten.agrigate.core.agrigate_opened
import com.eschouten.agrigate.core.agrigate_received
import com.eschouten.agrigate.core.agrigate_stop
import kotlinx.cinterop.ByteVar
import kotlinx.cinterop.CPointer
import kotlinx.cinterop.CPointerVar
import kotlinx.cinterop.ExperimentalForeignApi
import kotlinx.cinterop.IntVar
import kotlinx.cinterop.alloc
import kotlinx.cinterop.memScoped
import kotlinx.cinterop.ptr
import kotlinx.cinterop.reinterpret
import kotlinx.cinterop.toCPointer
import kotlinx.cinterop.toKString
import kotlinx.cinterop.toLong
import kotlinx.cinterop.usePinned
import kotlinx.cinterop.addressOf
import kotlinx.cinterop.value
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.IO

/** For calls that wait. */
internal val io: CoroutineDispatcher get() = Dispatchers.IO

internal object Core {
  private fun of(farm: Long): CPointer<cnames.structs.agrigate_farm>? = farm.toCPointer()

  /** Gives the text back to the core. */
  private fun taken(text: CPointer<ByteVar>?): ByteArray? = text?.let { t -> t.toKString().encodeToByteArray().also { agrigate_free(t) } }

  fun open(settings: ByteArray, error: Array<ByteArray?>): Long = memScoped {
    val why = alloc<CPointerVar<ByteVar>>()
    val farm = agrigate_open(settings.decodeToString(), why.ptr)
    if (farm == null) error[0] = taken(why.value)
    farm.toLong()
  }

  fun stop(farm: Long) = agrigate_stop(of(farm))
  fun close(farm: Long) = agrigate_close(of(farm))

  fun call(farm: Long, method: ByteArray, path: ByteArray, body: ByteArray, status: IntArray): ByteArray? = memScoped {
    val got = alloc<IntVar>()
    taken(agrigate_call(of(farm), method.decodeToString(), path.decodeToString(), body.decodeToString(), got.ptr)).also { status[0] = got.value }
  }

  fun next(farm: Long, source: Int, now: Long, wait: Int): ByteArray? = taken(agrigate_next(of(farm), source, now, wait))

  fun answer(farm: Long, source: Int, now: Long, id: Int, status: Int, body: ByteArray) =
    if (body.isEmpty()) agrigate_answer(of(farm), source, now, id, status, null, 0)
    else body.usePinned { agrigate_answer(of(farm), source, now, id, status, it.addressOf(0).reinterpret(), body.size) }

  fun opened(farm: Long, source: Int, now: Long) = agrigate_opened(of(farm), source, now)

  fun received(farm: Long, source: Int, now: Long, data: ByteArray) {
    if (data.isNotEmpty()) data.usePinned { agrigate_received(of(farm), source, now, it.addressOf(0).reinterpret(), data.size) }
  }

  fun closed(farm: Long, source: Int, now: Long, why: ByteArray) = agrigate_closed(of(farm), source, now, why.decodeToString())
}
