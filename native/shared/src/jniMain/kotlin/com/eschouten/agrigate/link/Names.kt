// Names on the farm network (agrigate-1a2b.local). Not every system looks for them everywhere: a phone that is a hotspot
// itself asks the provider of its mobile data, and in a barn without wifi that hotspot is where the buttons are. So they
// are asked for here. In mDNS (RFC 6762, 6.7) a question from any port is answered to that port. It goes to the group that
// all listen to, and on a small network to every address too: a device that saves power often misses what is for all.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.host.io
import java.io.ByteArrayOutputStream
import java.net.DatagramPacket
import java.net.Inet4Address
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.InterfaceAddress
import java.net.MulticastSocket
import java.net.NetworkInterface
import kotlin.time.Duration.Companion.seconds
import kotlin.time.TimeSource
import kotlinx.coroutines.flow.channelFlow
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

private const val LOCAL = ".local"
private const val PORT = 5353
private const val TIMES = 8
private const val WAIT_MS = 400
private val KNOWN = 60.seconds
private val UNKNOWN = 10.seconds

private class Address(val of: String, val until: TimeSource.Monotonic.ValueTimeMark)

private val known = HashMap<String, Address>()
private val one = Mutex()   // looks at a time

/** What a [host] is reached by: the address of the device with that name, or the name when the system has to find it. */
internal suspend fun reachable(host: String): String = if (!host.endsWith(LOCAL)) host else one.withLock {
  known[host]?.takeIf { it.until.hasNotPassedNow() }?.let { return it.of }
  val found = asked(host)
  val there = found != null || withContext(io) { runCatching { InetAddress.getByName(host) }.isSuccess }
  known[host] = Address(found ?: host, TimeSource.Monotonic.markNow() + if (there) KNOWN else UNKNOWN)
  found ?: host
}

/** On every network that this device is on, or gives. */
private suspend fun asked(host: String): String? = channelFlow {
  val networks = runCatching { NetworkInterface.getNetworkInterfaces().toList().filter { it.isUp && !it.isLoopback && !it.isPointToPoint } }.getOrDefault(emptyList())
  for (network in networks) for (own in network.interfaceAddresses) {
    if (own.address is Inet4Address) launch(io) { runCatching { ask(host, own.address, everyone(own), network = network) }.getOrNull()?.let { send(it) } }
  }
}.firstOrNull()

internal fun ask(host: String, from: InetAddress, all: List<InetAddress>, port: Int = PORT, network: NetworkInterface? = null): String? =
  MulticastSocket(InetSocketAddress(from, 0)).use { socket ->
    if (network != null) socket.networkInterface = network
    socket.soTimeout = WAIT_MS
    val question = question(host)
    val answer = DatagramPacket(ByteArray(1500), 1500)
    repeat(TIMES) {
      for (to in all) runCatching { socket.send(DatagramPacket(question, question.size, to, port)) }
      if (runCatching { socket.receive(answer) }.isSuccess && answers(answer.data)) return answer.address.hostAddress
    }
    null
  }

internal fun everyone(own: InterfaceAddress): List<InetAddress> = everyone(own.address, own.networkPrefixLength.toInt())
internal fun everyone(own: InetAddress, prefix: Int): List<InetAddress> {
  val group = InetAddress.getByAddress(byteArrayOf(224.toByte(), 0, 0, 251.toByte()))
  if (prefix !in 24..30) return listOf(group)
  val a = own.address
  val size = 1 shl (32 - prefix)
  val last = a[3].toInt() and 0xff
  val first = last and (size - 1).inv()
  return listOf(group) + (first + 1..first + size - 2).filter { it != last }.map { InetAddress.getByAddress(byteArrayOf(a[0], a[1], a[2], it.toByte())) }
}

/** One question: the IPv4 address (A, 1) on the internet (IN, 1) of [host]. */
private fun question(host: String): ByteArray = ByteArrayOutputStream().apply {
  write(byteArrayOf(0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0))
  for (label in host.split('.')) {
    write(label.length)
    write(label.encodeToByteArray())
  }
  write(byteArrayOf(0, 0, 1, 0, 1))
}.toByteArray()

/** Only the device of that name answers, so where it comes from is the address. */
private fun answers(b: ByteArray): Boolean = b[2].toInt() and 0x80 != 0 && (b[6].toInt() or b[7].toInt()) != 0
