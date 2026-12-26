// This computer's USB traffic (core/agrigate.h, "usbpcap"): Windows, with USBPcap installed.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.host.ThisComputer
import com.eschouten.agrigate.host.io
import com.eschouten.agrigate.texts.tr
import java.io.DataInputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.util.concurrent.ConcurrentHashMap
import kotlin.concurrent.thread
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.withContext

/** A capture per root hub, or a capture file played back in the place of [hub]. One that stops ends [run], which
 *  tells it; the others go on, and the next [run] starts only those that do not. */
internal class UsbPcapLine(private val hub: String, private val program: String = installed()) : Line {
  private val running = ConcurrentHashMap<String, AutoCloseable>()   // per hub what ends its capture
  @Volatile private var stopped = CompletableDeferred<String>()   // the first that did since run()

  override suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit) {
    stopped = CompletableDeferred()
    try {
      withContext(io) {
        if (File(hub).isFile) play(File(hub), received)
        else hubs().filterNot(running::containsKey).forEach { capture(it, received) }
      }
      opened()
      error(stopped.await())
    } catch (e: CancellationException) {
      close()
      throw e
    }
  }

  private fun hubs(): List<String> {
    if (hub.isNotEmpty()) return listOf(hub)
    val listed = try {
      ThisComputer.run(program, "--extcap-interfaces").second
    } catch (_: IOException) {
      error(tr.usbNotInstalled(program))
    }
    return Regex("""interface \{value=([^}]+)\}""").findAll(listed).map { it.groupValues[1] }.toList().ifEmpty { error(tr.usbNoHubs) }
  }

  /** At most 256 bytes of a packet: a serial adapter's are small, a disk's are not. USBPcap's smallest buffer: it
   *  hands on what it has when that is full, and a cow is only a few bytes. */
  private fun capture(hub: String, received: (ByteArray) -> Unit) {
    val process = ProcessBuilder(program, "-d", hub, "-A", "-s", "256", "-b", "4096", "-o", "-").start()
    val own = AutoCloseable(process::destroy)
    running[hub] = own
    thread(isDaemon = true, name = "usb $hub") {
      handOn(hub, own, process.inputStream, received)
      val why = runCatching { process.errorStream.readBytes().decodeToString().trim().takeLast(300) }.getOrDefault("")
      running.remove(hub, own)
      stopped.complete(tr.usbStopped(hub, why.ifEmpty { "?" }))
    }
  }

  /** Only its thread closes the file: closed under a read, that read goes on in whatever file is opened next. */
  private fun play(file: File, received: (ByteArray) -> Unit) {
    val own = AutoCloseable {}
    running[hub] = own
    thread(isDaemon = true, name = "usb $hub") { file.inputStream().use { handOn(hub, own, it, received) } }
  }

  private fun handOn(hub: String, own: AutoCloseable, stream: InputStream, received: (ByteArray) -> Unit) =
    packets(stream) { synchronized(running) { if (running[hub] === own) received(it) } }

  override suspend fun send(data: ByteArray) {}

  /** Nothing is handed on any more once this returns: what took it may be gone from then on. */
  override fun close() = synchronized(running) { running.keys.forEach { running.remove(it)?.close() } }

  companion object {
    private fun installed() = File(System.getenv("ProgramW6432") ?: "C:\\Program Files", "USBPcap\\USBPcapCMD.exe").path

    /** Those of a pcap stream: after its 24 bytes, each has 16 before it with its length in the third four. */
    internal fun packets(stream: InputStream, received: (ByteArray) -> Unit) {
      val input = DataInputStream(stream.buffered())
      try {
        input.skipNBytes(24)
        while (true) {
          input.skipNBytes(8)
          val length = Integer.reverseBytes(input.readInt())
          input.skipNBytes(4)
          if (length !in 0..65_535) return
          received(ByteArray(length).also(input::readFully))
        }
      } catch (_: IOException) {   // it ended
      }
    }
  }
}
