// Names on the farm network (agrigate-1a2b.local). Android looks for one on a wifi it is on, but not on its own
// hotspot: with that it asks the provider of the mobile data. In a barn without wifi that hotspot is where the buttons
// are, so they are looked for by the service they give there: Android's service discovery does look on it.
package com.eschouten.agrigate.link

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.os.Build
import android.os.SystemClock
import com.eschouten.agrigate.app.AndroidPlatform
import com.eschouten.agrigate.host.io
import java.net.Inet4Address
import java.net.InetAddress
import kotlin.coroutines.resume
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

private const val LOCAL = ".local"
private const val SERVICE = "_http._tcp."
private const val LOOK_MS = 8_000L
private const val KNOWN_MS = 60_000L
private const val UNKNOWN_MS = 10_000L

private class Address(val of: String, val until: Long)

private val known = HashMap<String, Address>()
private val one = Mutex()   // looks at a time

/** What a [host] is reached by: its name, or its address when the system does not find it by that. */
internal suspend fun reachable(host: String): String = if (!host.endsWith(LOCAL)) host else one.withLock {
  known[host]?.takeIf { SystemClock.elapsedRealtime() < it.until }?.let { return it.of }
  if (withContext(io) { runCatching { InetAddress.getByName(host) }.isSuccess }) return host
  val found = withTimeoutOrNull(LOOK_MS) { discovered(host.removeSuffix(LOCAL))?.let { resolved(it) } }
  known[host] = Address(found ?: host, SystemClock.elapsedRealtime() + if (found == null) UNKNOWN_MS else KNOWN_MS)
  found ?: host
}

private val nsd get() = AndroidPlatform.context.getSystemService(Context.NSD_SERVICE) as NsdManager

private suspend fun discovered(name: String): NsdServiceInfo? = callbackFlow {
  val listener = object : NsdManager.DiscoveryListener {
    override fun onServiceFound(service: NsdServiceInfo) { if (service.serviceName.equals(name, ignoreCase = true)) trySend(service) }
    override fun onStartDiscoveryFailed(type: String, error: Int) { close() }
    override fun onStopDiscoveryFailed(type: String, error: Int) {}
    override fun onDiscoveryStarted(type: String) {}
    override fun onDiscoveryStopped(type: String) {}
    override fun onServiceLost(service: NsdServiceInfo) {}
  }
  nsd.discoverServices(SERVICE, NsdManager.PROTOCOL_DNS_SD, listener)
  awaitClose { runCatching { nsd.stopServiceDiscovery(listener) } }   // it throws when that never started
}.firstOrNull()

@Suppress("DEPRECATION")   // what takes its place is there from Android 14 on
private suspend fun resolved(service: NsdServiceInfo): String? = suspendCancellableCoroutine { waiting ->
  nsd.resolveService(service, object : NsdManager.ResolveListener {
    override fun onServiceResolved(service: NsdServiceInfo) {
      val all = if (Build.VERSION.SDK_INT >= 34) service.hostAddresses else listOf(service.host)
      if (waiting.isActive) waiting.resume(all.firstOrNull { it is Inet4Address }?.hostAddress)
    }
    override fun onResolveFailed(service: NsdServiceInfo, error: Int) { if (waiting.isActive) waiting.resume(null) }
  })
}
