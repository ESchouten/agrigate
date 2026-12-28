package com.eschouten.agrigate.link

import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import kotlin.concurrent.thread
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class NamesTest {
  private val here = InetAddress.getByName("127.0.0.1")

  /** Answers to who asks for [name], as the buttons do: the question back, with an address. The first time it does not hear it. */
  private fun <T> device(name: String, use: (Int) -> T): T = DatagramSocket(0, here).use { socket ->
    thread(isDaemon = true) {
      var asked = 0
      runCatching {
        while (true) {
          val p = DatagramPacket(ByteArray(1500), 1500).also(socket::receive)
          val b = p.data.copyOf(p.length)
          if (name.split('.').joinToString("") { it.length.toChar() + it } != String(b, 12, b.size - 17) || asked++ == 0) continue
          b[2] = 0x84.toByte()
          b[7] = 1
          val answer = b + byteArrayOf(0xc0.toByte(), 12, 0, 1, 0, 1, 0, 0, 0, 120, 0, 4, 127, 0, 0, 1)
          socket.send(DatagramPacket(answer, answer.size, p.socketAddress))
        }
      }
    }
    use(socket.localPort)
  }

  @Test
  fun theDeviceOfThatNameAnswers() = device("agrigate-1a2b.local") { port ->
    assertEquals("127.0.0.1", ask("agrigate-1a2b.local", here, listOf(here), port))
    assertNull(ask("agrigate-3c4d.local", here, listOf(here), port))
  }

  @Test
  fun everyoneOnASmallNetworkIsAsked() {
    val hotspot = everyone(InetAddress.getByName("192.168.43.1"), 24).map { it.hostAddress }
    assertEquals(listOf("224.0.0.251", "192.168.43.2", "192.168.43.3"), hotspot.take(3))
    assertTrue(hotspot.size == 254 && hotspot.last() == "192.168.43.254", hotspot.toString())
    assertEquals(listOf("172.20.10.1", "172.20.10.14"), everyone(InetAddress.getByName("172.20.10.5"), 28).map { it.hostAddress }.let { listOf(it[1], it.last()) })
    assertEquals(listOf("224.0.0.251"), everyone(InetAddress.getByName("10.0.0.7"), 16).map { it.hostAddress })   // too many for that
  }
}
