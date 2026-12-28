// The app on a computer (macOS, Windows, Linux).
//   ./gradlew :composeApp:run                                       this computer's farm
//   ./gradlew :composeApp:run --args="--demo"                       the demo's (its words: app/AppStart.kt)
//   ./gradlew :composeApp:run --args="--demo 'setup=done farm=on'"
//   ./gradlew :composeApp:run --args="serve farm.json"              without its screens (app/Serve.kt)
//   AGRIGATE_SIMULATOR=<simulator script> ./gradlew :composeApp:run  a simulated robot instead of Bluetooth
package com.eschouten.agrigate.screens

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.ColorMatrix
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.painter.BitmapPainter
import androidx.compose.ui.graphics.painter.Painter
import androidx.compose.ui.graphics.toComposeImageBitmap
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.type
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Tray
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.application
import androidx.compose.ui.window.isTraySupported
import androidx.compose.ui.window.rememberWindowState
import com.eschouten.agrigate.AppVersion
import com.eschouten.agrigate.api.homeAssistant
import com.eschouten.agrigate.api.share
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.DesktopUpdates
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.FileStore
import com.eschouten.agrigate.app.OneApp
import com.eschouten.agrigate.app.Serve
import com.eschouten.agrigate.app.inWords
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.host.ThisComputer
import com.eschouten.agrigate.link.DeviceRadio
import com.eschouten.agrigate.link.Simulator
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.APP_NAME
import com.eschouten.agrigate.ui.Confirm
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.Sharing
import com.eschouten.agrigate.ui.Shell
import java.awt.Desktop
import java.awt.FileDialog
import java.awt.Frame
import java.awt.Toolkit
import java.awt.datatransfer.StringSelection
import java.awt.desktop.AppReopenedListener
import java.io.File
import java.io.FileOutputStream
import java.io.PrintStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import java.time.LocalDateTime
import java.time.temporal.ChronoUnit
import kotlin.time.Duration.Companion.hours
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

fun main(args: Array<String>) {
  DesktopUpdates.appRun(args)   // first: the installer's and updater's hooks run (and exit) here
  if (args.size == 2 && args[0] == "serve") return Serve.run(File(args[1]))
  ThisComputer.waited(args)
  val demo = demoWords(args)
  val showing = MutableStateFlow(ThisComputer.HIDDEN !in args)   // its window
  if (demo == null && !OneApp.first(FileStore.FOLDER, showing.value) { showing.value = true }) return
  if (ThisComputer.program != null) logTo(File(FileStore.FOLDER, "agrigate.log"))
  val store = FileStore()
  val shell = Shell(AppStart.app(DeviceHost(Platform.Desktop, Simulator.wanted() ?: DeviceRadio, ThisComputer), store, demo), sharing)
  val settings = shell.app.state.value.settings
  if (!settings.alwaysOn) showing.value = true
  log("started: ${AppVersion.NAME}" + if (ThisComputer.windows && ThisComputer.administrator) ", as an administrator" else "")
  CoroutineScope(Dispatchers.IO).launch { shell.share() }   // Settings > Web page and API
  CoroutineScope(Dispatchers.IO).launch { shell.homeAssistant() }   // Settings > Home Assistant
  if (Desktop.isDesktopSupported()) Desktop.getDesktop().addAppEventListener(AppReopenedListener { showing.value = true })   // a click in the Mac's Dock
  val icon = appIcon()
  val wide = settings.connections.size > 1   // room for two screens; one robot is fine as on a phone
  application {
    val state by shell.app.state.collectAsState()
    val shown by showing.collectAsState()
    val alwaysOn = state.settings.alwaysOn
    var quitting by remember { mutableStateOf(false) }
    val window = rememberWindowState(width = if (wide) 1120.dp else 440.dp, height = 860.dp)
    var update by remember { mutableStateOf<DesktopUpdates.Update?>(null) }
    LaunchedEffect(shown) { shell.front(shown) }
    LaunchedEffect(quitting) {
      if (!quitting) return@LaunchedEffect
      showing.value = false
      close(shell)   // out of sight, as a robot gets back what it is owed
      exitApplication()
    }
    if (demo == null) {
      LaunchedEffect(alwaysOn) { withContext(Dispatchers.IO) { ThisComputer.startAtSignIn(alwaysOn) } }
      LaunchedEffect(Unit) {
        shell.app.state.map { it.needsAdministrator(shell.app.host) }.distinctUntilChanged().collect { needed ->
          if (needed && withContext(Dispatchers.IO) { ThisComputer.again(*hidden(showing.value)) }) quitting = true
        }
      }
      LaunchedEffect(Unit) { follow(shell.app) }
      LaunchedEffect(Unit) {   // a newer signed release: now, and then daily
        while (true) {
          val found = DesktopUpdates.check()
          if (found == null || !shell.app.state.value.settings.alwaysOn) update = found
          else log("${found.version}: " + install(shell, found, silent = true, *hidden(showing.value)))
          delay(24.hours)
        }
      }
    }
    if (alwaysOn && isTraySupported) {
      val well = state.sources.count { it.error == null }
      val connected = tr.connected(well, state.sources.size)
      Tray(if (well == state.sources.size) icon else Grey(icon), tooltip = "$APP_NAME: $connected", onAction = { showing.value = true }) {
        Item(tr.open(APP_NAME)) { showing.value = true }
        Item(connected, enabled = false) {}
        Separator()
        Item(tr.quit) { quitting = true }
      }
    }
    if (shown && !quitting) Window(
      { if (alwaysOn) showing.value = false else quitting = true }, window, title = APP_NAME, icon = icon,
      onPreviewKeyEvent = { e -> e.type == KeyEventType.KeyDown && e.key == Key.Escape && shell.back() },
    ) {
      LaunchedEffect(Unit) { this@Window.window.toFront() }
      App(shell)
      update?.let { UpdatePrompt(shell, it) { update = null } }
    }
  }
}

private val sharing = object : Sharing {
  override fun text(text: String) = Toolkit.getDefaultToolkit().systemClipboard.setContents(StringSelection(text), null)

  override fun file(name: String, text: String) = FileDialog(null as Frame?, name, FileDialog.SAVE).run {
    file = name
    isVisible = true   // until it was chosen
    files.forEach { it.writeText(text) }
  }
}

private fun demoWords(args: Array<String>): String? {
  val i = args.indexOf("--demo")
  return if (i >= 0) args.getOrNull(i + 1) ?: "" else System.getenv("AGRIGATE_DEMO")
}

private fun hidden(shown: Boolean) = if (shown) emptyArray() else arrayOf(ThisComputer.HIDDEN)

/** What a program has to say that nobody watches, for who wants to know later what happened. */
private fun logTo(file: File) {
  file.parentFile.mkdirs()
  if (file.length() > 1_000_000) Files.move(file.toPath(), File(file.path + ".old").toPath(), REPLACE_EXISTING)
  PrintStream(FileOutputStream(file, true), true).let { System.setOut(it); System.setErr(it) }
}

private fun log(text: String) = println("${LocalDateTime.now().truncatedTo(ChronoUnit.SECONDS)} $text")

/** Tells in the log what becomes of the connections. */
private suspend fun follow(app: FarmApp) = app.state.map { inWords(it.sources) }.distinctUntilChanged().collect { if (it.isNotEmpty()) log(it) }

/** The app's own: in the taskbar, the window switcher and next to the clock; the Mac's Dock has icon.icns. */
private fun appIcon() = BitmapPainter(Shell::class.java.getResourceAsStream("/icon.png")!!.use { org.jetbrains.skia.Image.makeFromEncoded(it.readAllBytes()).toComposeImageBitmap() })

/** The same without its colour: something does not answer. */
private class Grey(private val icon: Painter) : Painter() {
  override val intrinsicSize get() = icon.intrinsicSize
  override fun DrawScope.onDraw() = with(icon) { draw(size, colorFilter = ColorFilter.colorMatrix(ColorMatrix().apply { setToSaturation(0f) })) }
}

private suspend fun close(shell: Shell) = withTimeoutOrNull(15.seconds) {
  shell.close()
  shell.app.close()
}

/** Installs it once nothing runs, and comes back started with [words]; or why not. */
private suspend fun install(shell: Shell, u: DesktopUpdates.Update, silent: Boolean, vararg words: String) =
  DesktopUpdates.install(u, silent, *words, idle = { shell.app.state.first { s -> s.machines.none { s.busy(it) } } }) { runBlocking { close(shell) } }

/** A newer release: installed when it is wanted, and the app closes for it only when nothing runs. */
@Composable
private fun UpdatePrompt(shell: Shell, u: DesktopUpdates.Update, done: () -> Unit) {
  var installing by remember { mutableStateOf(false) }
  var failed by remember { mutableStateOf<String?>(null) }
  val scope = rememberCoroutineScope()
  AppTheme {
    failed?.let { why -> AlertDialog(done, confirmButton = { TextButton(done) { Text(tr.close) } }, text = { Text(why) }) }
      ?: if (installing) AlertDialog({}, {}, title = { Text(tr.updateInstalling(u.version)) }, text = { LinearProgressIndicator(Modifier.fillMaxWidth()) })
      else DialogView(Confirm(Glyph.Refresh, tr.updateAvailable(u.version), tr.updateBody, tr.updateInstall, tr.later) {
        installing = true
        scope.launch {
          failed = tr.updateFailed(install(shell, u, silent = false))
          installing = false
        }
      }, done)
  }
}
