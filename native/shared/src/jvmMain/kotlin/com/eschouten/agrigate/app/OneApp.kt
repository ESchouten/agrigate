// One of it at a time for a user: two would each talk to the machines, and write the same settings.
package com.eschouten.agrigate.app

import java.io.File
import java.net.StandardProtocolFamily
import java.net.UnixDomainSocketAddress
import java.nio.ByteBuffer
import java.nio.channels.ServerSocketChannel
import java.nio.channels.SocketChannel
import java.nio.file.Files
import kotlin.concurrent.thread

object OneApp {
  /** False when one runs already; [shows]: that one then shows its window, by its own [show]. */
  fun first(folder: File, shows: Boolean, show: () -> Unit): Boolean {
    val address = UnixDomainSocketAddress.of(File(folder, "app.sock").path)
    val runs = runCatching { SocketChannel.open(address).use { if (shows) it.write(ByteBuffer.wrap(byteArrayOf(1))) } }.isSuccess
    if (runs) return false
    runCatching {   // a Windows that has no such sockets: then there may be two
      folder.mkdirs()
      Files.deleteIfExists(address.path)
      val server = ServerSocketChannel.open(StandardProtocolFamily.UNIX).bind(address)
      thread(isDaemon = true, name = "one app") {
        while (true) runCatching { if (server.accept().use { it.read(ByteBuffer.allocate(1)) } > 0) show() }
      }
    }
    return true
  }
}
