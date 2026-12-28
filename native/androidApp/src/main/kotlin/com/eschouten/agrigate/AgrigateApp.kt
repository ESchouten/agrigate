// The Android process: one app, which the screens and the home-screen widgets share.
// The package keeps the name it had: placed widgets and shortcuts are known by it.
package com.eschouten.agrigate

import android.app.Application
import android.content.ClipData
import android.content.Intent
import androidx.core.content.FileProvider
import com.eschouten.agrigate.app.AndroidPlatform
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.PrefsStore
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.ui.Sharing
import com.eschouten.agrigate.ui.Shell
import java.io.File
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
    Shell(app, sharing, ::allowBluetooth).also { shell = it }
  }

  /** To a message, a mail, or whatever else takes it. */
  private val sharing = object : Sharing {
    override fun text(text: String) = send(Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text))

    override fun file(name: String, text: String) {
      val file = File(cacheDir, "shared/$name").apply { parentFile!!.mkdirs(); writeText(text) }
      val uri = FileProvider.getUriForFile(this@AgrigateApp, "$packageName.shared", file)
      send(Intent(Intent.ACTION_SEND).setType("text/csv").putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION).apply { clipData = ClipData.newRawUri(name, uri) })
    }

    private fun send(what: Intent) = startActivity(Intent.createChooser(what, null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
  }

  private suspend fun allowBluetooth() {
    val asked = CompletableDeferred<Unit>().also { bluetoothAsked = it }
    activity?.askBluetooth() ?: return
    asked.await()
  }
}
