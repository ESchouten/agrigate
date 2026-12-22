// What a device brings to the app: a farm, and Bluetooth. A phone or computer runs the core itself
// (host/DeviceHost), the web page asks the computer that serves it, the demo makes one up (host/DemoFarm).
package com.eschouten.agrigate.host

import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.HttpFarm
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Connection
import kotlinx.serialization.Serializable

/** Web: the app as a page in a browser, served by the app on a computer. */
enum class Platform {
  Android, Ios, Desktop, Web;

  val hasWidgets get() = this == Android || this == Ios
}

/** Why Bluetooth cannot be used right now. */
enum class BluetoothProblem { Off, Denied, Unsupported }

/** A machine as Bluetooth knows it: [kind] "ble" or "classic" ("" = not known); [name] is what it calls
 *  itself, which finds it where its address is hidden (Apple). */
@Serializable data class Device(val name: String = "", val kind: String = "")

/** A machine in reach. [signal] in dBm, -127 when that is not known. */
data class Found(val address: String, val device: Device, val signal: Int)

interface Host {
  val platform: Platform

  /** The farm of these [settings]. [learned]: one of its connections, with what is new to keep in it. */
  fun open(settings: AppSettings, learned: (Connection) -> Unit = {}): Farm

  /** Whether what is [over] this ([com.eschouten.agrigate.api.Driver.over]) can be read from here. */
  fun reaches(over: String): Boolean = over == "http" || over == "udp" || over == "bluetooth"

  /** Whether that takes an administrator's rights that the app does not have. */
  fun needsAdministrator(over: String): Boolean = false

  /** Null when Bluetooth can be used (or that is not known). */
  fun bluetoothProblem(): BluetoothProblem? = null

  /** What is in reach over Bluetooth, the strongest first. */
  suspend fun find(bluetooth: Bluetooth, name: String): List<Found> = emptyList()
}

/** The web page: everything is the farm of the computer at [base]. */
class WebHost(private val base: String) : Host {
  override val platform = Platform.Web
  override fun open(settings: AppSettings, learned: (Connection) -> Unit): Farm = HttpFarm(base, settings.code)
}
