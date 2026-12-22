// Classic Bluetooth serial on the desktop, through the system's own Bluetooth (core/jni/bt_serial.h).
package com.eschouten.agrigate.link

import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.Found
import com.eschouten.agrigate.host.loadCoreLibrary
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

internal object DesktopBt {
  init { loadCoreLibrary() }

  val supported: Boolean by lazy { runCatching { isSupported() }.getOrDefault(false) }

  private external fun isSupported(): Boolean
  external fun find(prefix: ByteArray, ms: Int): ByteArray
  external fun open(address: ByteArray, service: ByteArray): Long
  external fun read(handle: Long, buf: ByteArray): Int
  external fun write(handle: Long, data: ByteArray): Boolean
  external fun close(handle: Long)
}

/** How long a search listens, like Android. */
private const val SEARCH_MS = 8_000

internal suspend fun findClassic(spec: Bluetooth): List<Found> {
  if (!DesktopBt.supported) return emptyList()
  val found = withContext(Dispatchers.IO) { DesktopBt.find(spec.prefix.encodeToByteArray(), SEARCH_MS) }
  return Json.parseToJsonElement(found.decodeToString()).jsonArray.map {
    val o = it.jsonObject
    Found(o["address"]!!.jsonPrimitive.content, Device(o["name"]!!.jsonPrimitive.content, CLASSIC), o["signal"]!!.jsonPrimitive.int)
  }
}

internal fun classicLine(spec: Bluetooth, address: String): Line = StreamLine {
  check(DesktopBt.supported) { "no classic Bluetooth on this computer" }
  val h = DesktopBt.open(address.lowercase().encodeToByteArray(), spec.classic.service.encodeToByteArray())
  StreamLine.Streams(
    input = object : InputStream() {
      override fun read(): Int = ByteArray(1).let { if (read(it, 0, 1) < 0) -1 else it[0].toInt() and 0xff }
      override fun read(b: ByteArray, off: Int, len: Int): Int {
        val buf = ByteArray(len)
        val n = DesktopBt.read(h, buf)
        if (n > 0) buf.copyInto(b, off, 0, n)
        return n
      }
    },
    output = object : OutputStream() {
      override fun write(b: Int) = write(byteArrayOf(b.toByte()), 0, 1)
      override fun write(b: ByteArray, off: Int, len: Int) {
        if (!DesktopBt.write(h, b.copyOfRange(off, off + len))) throw IOException("the line is closed")
      }
    },
    close = { DesktopBt.close(h) },
  )
}
