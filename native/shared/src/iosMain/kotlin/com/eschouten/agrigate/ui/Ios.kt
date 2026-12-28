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
import kotlinx.cinterop.BetaInteropApi
import kotlinx.coroutines.launch
import platform.Foundation.NSString
import platform.Foundation.NSTemporaryDirectory
import platform.Foundation.NSURL
import platform.Foundation.NSUTF8StringEncoding
import platform.Foundation.create
import platform.Foundation.dataUsingEncoding
import platform.Foundation.writeToFile
import platform.UIKit.UIActivityViewController
import platform.UIKit.UIApplication
import platform.UIKit.UIPasteboard
import platform.UIKit.popoverPresentationController

/** This iPhone or iPad. */
val device: Host = DeviceHost(Platform.Ios)

/** The store the app shares with its widgets; whoever opens it speaks the app's language. */
fun sharedStore(): Store = DefaultsStore().also { useLanguage(AppSettings.load(it).language) }

/** The app; [demo]: the demo's words (app/AppStart.kt), null for the real thing. [redraw]: the widgets
 *  have something else to show. */
fun startApp(demo: String?, redraw: () -> Unit): Shell {
  val app = AppStart.app(device, sharedStore(), demo)
  if (demo == null) app.redraw = redraw
  return Shell(app, IosSharing)
}

private object IosSharing : Sharing {
  override fun text(text: String) {
    UIPasteboard.generalPasteboard.string = text
  }

  @OptIn(BetaInteropApi::class)
  override fun file(name: String, text: String) {
    val path = NSTemporaryDirectory() + name
    NSString.create(string = text).dataUsingEncoding(NSUTF8StringEncoding)?.writeToFile(path, atomically = true)
    val screen = UIApplication.sharedApplication.keyWindow?.rootViewController ?: return
    val sheet = UIActivityViewController(listOf(NSURL.fileURLWithPath(path)), null)
    sheet.popoverPresentationController?.sourceView = screen.view   // an iPad's points at something
    screen.presentViewController(sheet, animated = true, completion = null)
  }
}

/** Out of sight; [left] once every robot has back what it is owed. */
fun Shell.leave(left: () -> Unit) {
  val leaving = front(false)
  scope.launch {
    leaving.join()
    left()
  }
}
