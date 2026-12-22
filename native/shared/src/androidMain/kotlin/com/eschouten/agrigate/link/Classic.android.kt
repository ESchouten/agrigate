// Classic Bluetooth on Android, for robots that speak the serial port profile instead of BLE:
// found by a classic discovery next to the BLE scan, reached over an RFCOMM socket as a byte
// stream (StreamLine).
package com.eschouten.agrigate.link

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.app.AndroidPlatform
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.Found
import java.io.IOException
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap
import kotlinx.coroutines.delay

/** How long a search listens for classic devices (an inquiry takes about 10 s in full). */
private const val DISCOVERY_MS = 8_000L

private fun adapter(c: Context): BluetoothAdapter? = (c.getSystemService(Context.BLUETOOTH_SERVICE) as? BluetoothManager)?.adapter

private fun device(i: Intent): BluetoothDevice? =
  if (Build.VERSION.SDK_INT >= 33) i.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
  else @Suppress("DEPRECATION") i.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE)

@SuppressLint("MissingPermission") // bluetoothProblem() checks the permissions first
internal suspend fun findClassic(spec: Bluetooth): List<Found> {
  if (!AndroidPlatform.isReady || bluetoothProblem() != null) return emptyList()
  val c = AndroidPlatform.context
  val adapter = adapter(c) ?: return emptyList()
  val found = ConcurrentHashMap<String, Found>()
  val receiver = object : BroadcastReceiver() {
    override fun onReceive(context: Context, i: Intent) {
      val d = device(i) ?: return
      // not LE only: this search runs only when BLE found nothing; an older board may say dual or unknown
      if (d.type == BluetoothDevice.DEVICE_TYPE_LE || !d.address.lowercase().startsWith(spec.prefix)) return
      val rssi = i.getShortExtra(BluetoothDevice.EXTRA_RSSI, (-127).toShort()).toInt()
      found[d.address] = Found(d.address, Device(d.name.orEmpty(), CLASSIC), rssi)
    }
  }
  val filter = IntentFilter(BluetoothDevice.ACTION_FOUND)
  // exported: the Bluetooth service that sends ACTION_FOUND is not the system itself, and a
  // receiver that is not exported would never hear it (only the system can send this action)
  if (Build.VERSION.SDK_INT >= 33) c.registerReceiver(receiver, filter, Context.RECEIVER_EXPORTED) else c.registerReceiver(receiver, filter)
  try {
    adapter.startDiscovery()
    delay(DISCOVERY_MS)
  } finally {
    adapter.cancelDiscovery()
    c.unregisterReceiver(receiver)
  }
  return found.values.toList()
}

@SuppressLint("MissingPermission") // the app checks bluetoothProblem() before it asks a machine for anything
internal fun classicLine(spec: Bluetooth, address: String): Line = StreamLine {
  val adapter = adapter(AndroidPlatform.context) ?: throw IOException("this device has no Bluetooth")
  adapter.cancelDiscovery() // a running discovery slows a connect down
  val socket = adapter.getRemoteDevice(address.uppercase()).createInsecureRfcommSocketToServiceRecord(UUID.fromString(spec.classic.service))
  try {
    socket.connect()
  } catch (e: IOException) {
    runCatching { socket.close() }
    throw e
  }
  StreamLine.Streams(socket.inputStream, socket.outputStream, socket)
}
