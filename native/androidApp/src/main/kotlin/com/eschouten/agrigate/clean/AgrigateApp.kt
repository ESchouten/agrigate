// The Android process: one app, which the screens and the home-screen widgets share.
// The package keeps the name it had: placed widgets and shortcuts are known by it.
package com.eschouten.agrigate.clean

import android.app.Application
import com.eschouten.agrigate.app.AndroidPlatform
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.PrefsStore
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.ui.Shell
import kotlinx.coroutines.CompletableDeferred

class AgrigateApp : Application() {
  private var shell: Shell? = null

  /** The activity there is now: it shows the system's question for Bluetooth. */
  var activity: MainActivity? = null
  var bluetoothAsked: CompletableDeferred<Unit>? = null

  override fun onCreate() {
    super.onCreate()
    AndroidPlatform.init(this)
  }

  /** [demo]: the demo's words (app/AppStart.kt), as in "adb shell am start ... --es demo 'setup=done'". */
  fun shell(demo: String? = null): Shell = shell ?: run {
    val app = AppStart.app(DeviceHost(Platform.Android), PrefsStore(this), demo)
    if (demo == null) app.redraw = { WidgetViews.refreshAll(this) }
    Shell(app, ::allowBluetooth).also { shell = it }
  }

  private suspend fun allowBluetooth() {
    val asked = CompletableDeferred<Unit>().also { bluetoothAsked = it }
    activity?.askBluetooth() ?: return
    asked.await()
  }
}
