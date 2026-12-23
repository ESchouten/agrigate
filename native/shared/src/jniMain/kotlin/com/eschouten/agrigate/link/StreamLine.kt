// A line over a byte stream each way: classic Bluetooth serial.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.host.io
import java.io.Closeable
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.withContext

/** [open] connects, and gives the streams; closing them ends a read that waits. */
internal class StreamLine(private val open: () -> Streams) : Line {
  class Streams(val input: InputStream, val output: OutputStream, val close: Closeable)

  private var streams: Streams? = null

  override suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit) {
    val own = withContext(io) { open() }
    try {
      streams = own
      opened()
      coroutineScope {
        // at once: cancelled before it got its turn it would close nothing, and the read would wait for ever
        val closing = launch(start = CoroutineStart.UNDISPATCHED) { try { awaitCancellation() } finally { runCatching { own.close.close() } } }
        withContext(io) { read(own.input, received) }
        closing.cancel()
      }
    } finally {
      streams = null
      runCatching { own.close.close() }
    }
  }

  private fun read(input: InputStream, received: (ByteArray) -> Unit) {
    val buffer = ByteArray(1024)
    try {
      while (true) {
        val n = input.read(buffer)
        if (n < 0) return
        if (n > 0) received(buffer.copyOf(n))
      }
    } catch (_: IOException) {   // closed
    }
  }

  override suspend fun send(data: ByteArray) {
    val to = streams?.output ?: return
    withContext(io) {
      to.write(data)
      to.flush()
    }
  }
}
