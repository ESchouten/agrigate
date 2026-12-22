// The robot's own panel: its display and its keys, connected only while the screen is open and the app
// is in front. A key is held for as long as a finger is on it, as on the robot: in manual control it
// drives meanwhile. Whoever holds it says so again and again (api/openapi.yaml), so a phone that is out
// of reach never keeps a robot driving.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.Panel
import com.eschouten.agrigate.api.command
import com.eschouten.agrigate.api.panel
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.app.said
import com.eschouten.agrigate.texts.tr
import kotlin.concurrent.Volatile
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull

/** [open]: this screen has the panel, or asks for it. [resume]: it had, when the app went to the background. */
internal data class PanelState(val ref: String, val open: Held? = null, val panel: Panel = Panel(), val error: String? = null, val resume: Boolean = false)

/** The connection, and the key that is down. */
internal class Held {
  lateinit var job: Job
  val pressing = Mutex()   // one key after another
  @Volatile var up: CompletableDeferred<Unit>? = null
}

/** [hold]: a finger came down on it, or left. */
data class PanelKey(val label: String, val testId: String, val enabled: Boolean, val hold: (Boolean) -> Unit)

/** What the robot shows as a picture, above its three soft keys. */
data class PanelCell(val label: String, val value: String, val on: Boolean, val glyph: Glyph?, val testId: String)

data class PanelView(
  val title: String,
  val name: String,
  /** Its display, line by line, with the row that is selected ("" when none is). */
  val lines: List<String>,
  val highlighted: String,
  val dimmed: Boolean,
  /** Of manual control and the way onto the charger; empty on other screens. */
  val cells: List<PanelCell>,
  /** In rows of three, as on the robot. */
  val keys: List<List<PanelKey>>,
  /** One of the two. */
  val connect: Action?,
  val disconnect: Action?,
  val error: String?,
  val info: String,
)

private const val AGAIN_MS = 300L

private fun Shell.connectPanel(ref: String) {
  if (ui.value.panel?.open != null) return
  val held = Held()
  held.job = scope.launch(start = CoroutineStart.LAZY) {
    val connection = app.state.value.connection(ref)
    val error = if (connection?.driver == ROBOT) {
      allowBluetooth()
      app.host.bluetoothProblem()?.let(::said)
    } else null
    val why = error ?: try {
      app.using(connection) { farm ->
        while (true) farm.panel(id(ref), ui.value.panel?.panel?.tag.orEmpty(), wait = 2).let { now -> panels { it.copy(panel = now) } }
        @Suppress("UNREACHABLE_CODE") ""
      }
    } catch (e: FarmError) {
      e.message
    }
    panels { if (it.open == held) PanelState(ref, error = why) else it }
  }
  ui.update { it.copy(panel = PanelState(ref, held)) }
  held.job.start()
}

private fun Shell.panels(change: (PanelState) -> PanelState) = ui.update { it.copy(panel = it.panel?.let(change)) }
private fun Shell.id(ref: String) = app.state.value.machine(ref)?.id ?: ref

/** The button for it, and leaving the screen. */
internal fun Shell.disconnectPanel() {
  val held = ui.value.panel?.open ?: return
  held.up?.complete(Unit)
  held.job.cancel()
  panels { PanelState(it.ref) }
}

internal fun Shell.pausePanel() {
  val had = ui.value.panel?.open != null
  disconnectPanel()
  panels { it.copy(resume = had) }
}

internal fun Shell.resumePanel() {
  ui.value.panel?.takeIf { it.resume }?.let { connectPanel(it.ref) }
}

private fun Shell.hold(ref: String, key: String, down: Boolean) {
  val held = ui.value.panel?.open ?: return
  held.up?.complete(Unit)
  held.up = null
  if (!down) return
  val up = CompletableDeferred<Unit>().also { held.up = it }
  scope.launch {
    try {
      held.pressing.withLock {
        app.using(app.state.value.connection(ref)) { farm ->
          do farm.command(id(ref), "panel/$key/down") while (withTimeoutOrNull(AGAIN_MS) { up.await() } == null)
          farm.command(id(ref), "panel/$key/up")
        }
      }
    } catch (e: FarmError) {
      say(e.message.orEmpty())
    }
  }
}

private val KEYS = listOf("soft1", "soft2", "soft3", "up", "startStop", "back", "down", "prog", "enter")

private fun label(key: String) = when (key) {
  "soft1" -> tr.softLeft
  "soft2" -> tr.softMiddle
  "soft3" -> tr.softRight
  "up" -> tr.keyUp
  "down" -> tr.keyDown
  "startStop" -> "Start/Stop"
  "back" -> "Esc"
  else -> key.replaceFirstChar { it.uppercase() }
}

internal fun Shell.panelView(s: FarmState, u: Ui, ref: String): PanelView {
  val state = u.panel?.takeIf { it.ref == ref } ?: PanelState(ref)
  val panel = state.panel
  val connected = state.open != null && panel.connected
  val connecting = state.open != null && !connected
  return PanelView(
    tr.panel, s.machine(ref)?.let { machineName(s, it) }.orEmpty(),
    (panel.screen?.takeIf { connected } ?: "\n   ${if (connected) "" else if (connecting) panel.progress?.let { tr.syncing(it.toInt()) } ?: tr.connectingDots else tr.notConnected}").split('\n'),
    panel.highlighted?.trim()?.takeIf { connected }.orEmpty(), !connected, if (connected) cells(panel) else emptyList(),
    panel.keys.ifEmpty { KEYS }.map { key -> PanelKey(label(key), "key-${key.lowercase()}", connected) { down -> hold(ref, key, down) } }.chunked(3),
    connect = if (connected) null else Action(if (connecting) tr.connectingDots else tr.connectPanel, "panel-connect", enabled = !connecting, busy = connecting) { connectPanel(ref) },
    disconnect = if (connected) Action(tr.liveDisconnect, "panel-disconnect") { disconnectPanel() } else null,
    error = state.error, info = tr.panelInfo,
  )
}

private fun cells(p: Panel): List<PanelCell> {
  p.manual?.let { m ->
    fun motor(on: Boolean?) = when (on) { true -> tr.on; false -> tr.off; null -> "?" }
    return listOf(
      PanelCell(tr.motorLeft, motor(m.left), m.left == true, null, "manual-left"),
      PanelCell(tr.direction, when (m.forward) { true -> tr.forward; false -> tr.backward; null -> "?" }, false, when (m.forward) { true -> Glyph.Forward; false -> Glyph.Backward; null -> null }, "manual-direction"),
      PanelCell(tr.motorRight, motor(m.right), m.right == true, null, "manual-right"),
    )
  }
  p.charger?.let { c ->
    return listOf(
      PanelCell(tr.chargerLeft, if (c.left) tr.chargerHere else "–", c.left, null, "charger-left"),
      PanelCell(tr.battery, listOfNotNull(c.volt?.let { Fmt.volts(it) }, c.amp?.let { "${Fmt.number(it, decimal = true)} A" }).joinToString(" · "), false, null, "charger-battery"),
      PanelCell(tr.chargerRight, if (c.right) tr.chargerHere else "–", c.right, null, "charger-right"),
    )
  }
  return emptyList()
}
