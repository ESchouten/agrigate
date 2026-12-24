// The app as a web page, for a phone or computer in the barn's network that has no app: a computer there
// serves it next to the API (api/ApiServer.kt), and the farm is that computer's.
package com.eschouten.agrigate.screens

import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.window.ComposeViewport
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.Store
import com.eschouten.agrigate.host.WebHost
import com.eschouten.agrigate.ui.Shell
import kotlinx.browser.document
import kotlinx.browser.localStorage
import kotlinx.browser.window
import org.w3c.dom.events.Event

/** The settings and the logbook stay in this browser. */
private object BrowserStore : Store {
  override fun getString(key: String): String? = localStorage.getItem("agrigate.$key")
  override fun putString(key: String, value: String?) {
    if (value == null) localStorage.removeItem("agrigate.$key") else localStorage.setItem("agrigate.$key", value)
  }
}

@OptIn(ExperimentalComposeUiApi::class)
fun main() {
  val shell = Shell(AppStart.app(WebHost(window.location.origin), BrowserStore))
  document.addEventListener("visibilitychange") { _: Event -> shell.front(visible()) }   // a tab nobody sees lets go, as an app in the background does
  shell.front(visible())
  // the browser's back button goes back in the app, as long as there is somewhere to go back to
  window.history.pushState(null, "")
  window.onpopstate = { if (shell.back()) window.history.pushState(null, "") else window.history.back() }
  ComposeViewport(document.body!!) { App(shell) }
}

private fun visible(): Boolean = js("document.visibilityState === 'visible'")
