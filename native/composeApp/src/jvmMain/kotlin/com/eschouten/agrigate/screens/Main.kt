// The app on a computer (macOS, Windows, Linux).
//   ./gradlew :composeApp:run                                       this computer's farm
//   ./gradlew :composeApp:run --args="--demo"                       the demo's (its words: app/AppStart.kt)
//   ./gradlew :composeApp:run --args="--demo 'setup=done farm=on'"
//   AGRIGATE_SIMULATOR=<simulator script> ./gradlew :composeApp:run  a simulated robot instead of Bluetooth
package com.eschouten.agrigate.screens

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.graphics.toComposeImageBitmap
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.type
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.application
import androidx.compose.ui.window.rememberWindowState
import com.eschouten.agrigate.api.ApiServer
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.DesktopUpdates
import com.eschouten.agrigate.app.FileStore
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.link.DeviceRadio
import com.eschouten.agrigate.link.Simulator
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.APP_NAME
import com.eschouten.agrigate.ui.Confirm
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.Shell
import kotlin.time.Duration.Companion.hours
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeoutOrNull

fun main(args: Array<String>) {
  DesktopUpdates.appRun(args)   // first: the installer's and updater's hooks run (and exit) here
  val shell = Shell(AppStart.app(DeviceHost(Platform.Desktop, Simulator.wanted() ?: DeviceRadio), FileStore(), demoWords(args)))
  CoroutineScope(Dispatchers.IO).launch { shell.front(true) }
  ApiServer(shell).follow(CoroutineScope(Dispatchers.IO))   // Settings > Web page and API
  val icon = appIcon()
  val wide = shell.app.state.value.settings.connections.size > 1   // room for two screens; one robot is fine as on a phone
  application {
    var open by remember { mutableStateOf(true) }
    LaunchedEffect(open) {
      if (open) return@LaunchedEffect
      close(shell)   // out of sight, as a robot gets back what it is owed
      exitApplication()
    }
    Window(
      { open = false }, rememberWindowState(width = if (wide) 1120.dp else 440.dp, height = 860.dp), visible = open, title = APP_NAME, icon = icon,
      onPreviewKeyEvent = { e -> e.type == KeyEventType.KeyDown && e.key == Key.Escape && shell.back() },
    ) {
      App(shell)
      UpdatePrompt(shell)
    }
  }
}

private fun demoWords(args: Array<String>): String? {
  val i = args.indexOf("--demo")
  return if (i >= 0) args.getOrNull(i + 1) ?: "" else System.getenv("AGRIGATE_DEMO")
}

/** The window's own (taskbar, window switcher); the Mac's Dock has the app's icon.icns. */
private fun appIcon(): BitmapPainter? = Shell::class.java.getResourceAsStream("/icon.png")?.use {
  BitmapPainter(org.jetbrains.skia.Image.makeFromEncoded(it.readAllBytes()).toComposeImageBitmap())
}

private suspend fun close(shell: Shell) = withTimeoutOrNull(15.seconds) {
  shell.close()
  shell.app.close()
}

/** A newer signed release, looked for at the start and then daily. It asks, and the app closes for it only
 *  when nothing runs. */
@Composable
private fun UpdatePrompt(shell: Shell) {
  var update by remember { mutableStateOf<DesktopUpdates.Update?>(null) }
  var installing by remember { mutableStateOf(false) }
  var failed by remember { mutableStateOf<String?>(null) }
  val scope = rememberCoroutineScope()
  LaunchedEffect(Unit) {
    while (true) {
      DesktopUpdates.check()?.let { update = it }
      delay(24.hours)
    }
  }
  val u = update ?: return
  val why = failed
  val done = { update = null; failed = null }
  AppTheme {
    if (why != null) AlertDialog(done, confirmButton = { TextButton(done) { Text(tr.close) } }, text = { Text(why) })
    else if (installing) AlertDialog({}, {}, title = { Text(tr.updateInstalling(u.version)) }, text = { LinearProgressIndicator(Modifier.fillMaxWidth()) })
    else DialogView(Confirm(Glyph.Refresh, tr.updateAvailable(u.version), tr.updateBody, tr.updateInstall, tr.later) {
      installing = true
      scope.launch {
        val idle = suspend { shell.app.state.first { s -> s.machines.none { s.busy(it) } }; Unit }
        failed = tr.updateFailed(DesktopUpdates.install(u, idle) { runBlocking { close(shell) } })
        installing = false
      }
    }, done)
  }
}
