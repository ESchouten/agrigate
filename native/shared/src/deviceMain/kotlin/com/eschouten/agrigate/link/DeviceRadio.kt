// Bluetooth: LE, and classic serial for a robot that has no LE. Per platform (Ble.*.kt, Classic.*.kt):
// bluetoothProblem(), peripheralAt(), scanner(), connected(), findClassic(), classicLine().
package com.eschouten.agrigate.link

import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.host.BluetoothProblem
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.Found

const val CLASSIC = "classic"

/** This device's Bluetooth, or something in its place (the simulator). */
interface Radio {
  fun problem(): BluetoothProblem?

  /** What is in reach, the strongest first; [name]: also what is called that. */
  suspend fun find(spec: Bluetooth, name: String): List<Found>
  fun line(spec: Bluetooth, address: String, device: Device): Line
}

object DeviceRadio : Radio {
  override fun problem() = bluetoothProblem()

  /** Classic only when there is nothing over LE: that search spoils an LE one, and a robot that speaks both goes over LE. */
  override suspend fun find(spec: Bluetooth, name: String): List<Found> =
    findBle(spec, name).ifEmpty { findClassic(spec) }.sortedByDescending { it.signal }

  override fun line(spec: Bluetooth, address: String, device: Device): Line =
    if (device.kind == CLASSIC) classicLine(spec, address) else BleLine(spec, address, device)
}
