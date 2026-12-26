// The Android process: one app, which the screens and the home-screen widgets share.
// The package keeps the name it had: placed widgets and shortcuts are known by it.
package com.eschouten.agrigate

import android.app.Application
import android.content.Intent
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
    Shell(app, ::share, ::allowBluetooth).also { shell = it }
  }

  /** To a message, a mail, or whatever takes text. */
  private fun share(text: String) = startActivity(
    Intent.createChooser(Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text), null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
  )

  private suspend fun allowBluetooth() {
    val asked = CompletableDeferred<Unit>().also { bluetoothAsked = it }
    activity?.askBluetooth() ?: return
    asked.await()
  }
}
