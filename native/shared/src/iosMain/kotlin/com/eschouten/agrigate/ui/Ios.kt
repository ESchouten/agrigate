// What Swift would otherwise have to know of Kotlin: the app and its life, in a few calls.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.DefaultsStore
import com.eschouten.agrigate.app.Store
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Host
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.useLanguage
import kotlinx.coroutines.launch
import platform.UIKit.UIPasteboard

/** This iPhone or iPad. */
val device: Host = DeviceHost(Platform.Ios)

/** The store the app shares with its widgets; whoever opens it speaks the app's language. */
fun sharedStore(): Store = DefaultsStore().also { useLanguage(AppSettings.load(it).language) }

/** The app; [demo]: the demo's words (app/AppStart.kt), null for the real thing. [redraw]: the widgets
 *  have something else to show. */
fun startApp(demo: String?, redraw: () -> Unit): Shell {
  val app = AppStart.app(device, sharedStore(), demo)
  if (demo == null) app.redraw = redraw
  return Shell(app, { UIPasteboard.generalPasteboard.string = it })
}

/** Out of sight; [left] once every robot has back what it is owed. */
fun Shell.leave(left: () -> Unit) {
  val leaving = front(false)
  scope.launch {
    leaving.join()
    left()
  }
}
