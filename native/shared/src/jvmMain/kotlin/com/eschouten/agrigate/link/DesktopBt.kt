// Classic Bluetooth serial on the desktop, through the system's own Bluetooth in the core's JNI
// library (core/jni/bt_serial.h, one file per OS). Where the OS has none it finds nothing.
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

  val supported: Boolean by lazy { runCatching { nativeBtSupported() }.getOrDefault(false) }

  external fun nativeBtSupported(): Boolean
  external fun nativeBtFind(prefix: String, ms: Int): String
  external fun nativeBtOpen(address: String, service: String): Long
  external fun nativeBtRead(handle: Long, buf: ByteArray): Int
  external fun nativeBtWrite(handle: Long, data: ByteArray): Boolean
  external fun nativeBtClose(handle: Long)
}

/** How long a search listens, like Android. */
private const val SEARCH_MS = 8_000

internal suspend fun findClassic(spec: Bluetooth): List<Found> {
  if (!DesktopBt.supported) return emptyList()
  val found = withContext(Dispatchers.IO) { DesktopBt.nativeBtFind(spec.prefix, SEARCH_MS) }
  return Json.parseToJsonElement(found).jsonArray.map {
    val o = it.jsonObject
    Found(o["address"]!!.jsonPrimitive.content, Device(o["name"]!!.jsonPrimitive.content, CLASSIC), o["rssi"]!!.jsonPrimitive.int)
  }
}

internal fun classicLine(spec: Bluetooth, address: String): Line = StreamLine {
  check(DesktopBt.supported) { "no classic Bluetooth on this computer" }
  val h = DesktopBt.nativeBtOpen(address.lowercase(), spec.classic.service)
  StreamLine.Streams(
    input = object : InputStream() {
      override fun read(): Int = ByteArray(1).let { if (read(it, 0, 1) < 0) -1 else it[0].toInt() and 0xff }
      override fun read(b: ByteArray, off: Int, len: Int): Int {
        val buf = ByteArray(len)
        val n = DesktopBt.nativeBtRead(h, buf)
        if (n > 0) buf.copyInto(b, off, 0, n)
        return n
      }
    },
    output = object : OutputStream() {
      override fun write(b: Int) = write(byteArrayOf(b.toByte()), 0, 1)
      override fun write(b: ByteArray, off: Int, len: Int) {
        if (!DesktopBt.nativeBtWrite(h, b.copyOfRange(off, off + len))) throw IOException("the line is closed")
      }
    },
    close = { DesktopBt.nativeBtClose(h) },
  )
}
