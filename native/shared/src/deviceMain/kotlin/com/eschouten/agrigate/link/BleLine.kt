// A serial line over Bluetooth LE, through Kable (Apache 2.0): Android, iOS and desktop (btleplug).
// Bytes are written to RX, and come as notifications of TX.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.Found
import com.juul.kable.Advertisement
import com.juul.kable.Peripheral
import com.juul.kable.State
import com.juul.kable.WriteType
import com.juul.kable.characteristicOf
import kotlin.uuid.Uuid
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.firstOrNull
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

const val BLE = "ble"

private val Advertisement.called get() = name ?: peripheralName ?: ""

/** By the driver's addresses, by [name] (Apple hides the address), or by its service. */
private fun Bluetooth.matches(a: Advertisement, name: String): Boolean =
  (prefix.isNotEmpty() && a.identifier.toString().lowercase().startsWith(prefix)) ||
    (name.isNotEmpty() && a.called.lowercase().contains(name.lowercase())) || Uuid.parse(ble.service) in a.uuids

internal suspend fun findBle(spec: Bluetooth, name: String): List<Found> {
  val found = mutableMapOf<String, Found>()
  withTimeoutOrNull(5_000) {
    scanner().advertisements.collect { a ->
      if (spec.matches(a, name)) a.identifier.toString().let { found[it] = Found(it, Device(a.called, BLE), a.rssi) }
    }
  }
  return found.values.toList()
}

internal class BleLine(private val spec: Bluetooth, private val address: String, private val device: Device) : Line {
  private val service = Uuid.parse(spec.ble.service)
  private val rx = characteristicOf(service, Uuid.parse(spec.ble.rx))
  private val tx = characteristicOf(service, Uuid.parse(spec.ble.tx))
  private var peripheral: Peripheral? = null

  override suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit) {
    val p = peripheralAt(address) ?: Peripheral(
      withTimeoutOrNull(8_000) { scanner().advertisements.firstOrNull { it.identifier.toString() == address || (device.name.isNotEmpty() && spec.matches(it, device.name)) } }
        ?: error("$address is not in reach"),
    )
    try {
      // A robot in reach is connected within 1 to 3 s (measured): a try that takes longer fails sooner, and the
      // next one comes sooner (Erik 2026-11-18). Not withTimeout: its timeout is a CancellationException.
      withTimeoutOrNull(4_000) { p.connect() } ?: error("no connection within 4 s")
      runCatching { connected(p) }
      coroutineScope {
        val listening = CompletableDeferred<Unit>()
        val notifications = launch { p.observe(tx, onSubscription = { listening.complete(Unit) }).collect { received(it) } }
        withTimeoutOrNull(3_000) { listening.await() } ?: error("it did not open its data channel")
        peripheral = p
        opened()
        p.state.first { it is State.Disconnected }
        notifications.cancel()
      }
    } finally {
      peripheral = null
      withContext(NonCancellable) {
        runCatching { withTimeoutOrNull(3_000) { p.disconnect() } }
        runCatching { p.close() }
      }
    }
  }

  override suspend fun send(data: ByteArray) {
    peripheral?.write(rx, data, WriteType.WithoutResponse)
  }
}
