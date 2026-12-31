// The robot's own panel: its display and its keys, connected only while the screen is open and the app
// is in front. A key is held for as long as a finger is on it, as on the robot: in manual control it
// drives meanwhile. Whoever holds it says so again and again (api/openapi.yaml), so a phone that is out
// of reach never keeps a robot driving. Driving it by hand is the same panel, with only the keys for that.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.Panel
import com.eschouten.agrigate.api.command
import com.eschouten.agrigate.api.panel
import com.eschouten.agrigate.api.sources
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.app.said
import com.eschouten.agrigate.app.sourceOf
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
internal data class PanelState(
  val ref: String, val byHand: Boolean = false, val open: Held? = null, val panel: Panel = Panel(), val error: String? = null, val resume: Boolean = false,
)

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
  /** The same as the robot draws it, instead of those lines; null: it does not tell. */
  val drawing: Drawing?,
  val dimmed: Boolean,
  /** Of manual control and the way onto the charger; empty on other screens. */
  val cells: List<PanelCell>,
  /** In rows, as on the robot. */
  val keys: List<List<PanelKey>>,
  /** Under the keys. */
  val more: Action?,
  /** One of the two. */
  val connect: Action?,
  val disconnect: Action?,
  val error: String?,
  val info: String,
)

private const val AGAIN_MS = 300L

internal fun Shell.connectPanel(ref: String, byHand: Boolean) {
  if (ui.value.panel?.open != null) return
  val held = Held()
  held.job = scope.launch(start = CoroutineStart.LAZY) {
    val connection = app.state.value.connection(ref)
    val why = try {
      if (connection?.driver == ROBOT) {
        allowBluetooth()
        app.host.bluetoothProblem()?.let { throw FarmError("unreachable", said(it)) }
      }
      app.using(connection) { farm ->
        farm.command(id(ref), if (byHand) "manual/on" else "panel/open")
        do {
          val now = farm.panel(id(ref), ui.value.panel?.panel?.tag.orEmpty(), wait = 2)   // short: a phone that is gone does not keep it open
          panels { it.copy(panel = now) }
        } while (now.state != "closed")
        farm.sources().firstOrNull { it.id == sourceOf(ref) }?.message
      }
    } catch (e: FarmError) {
      e.message
    }
    panels { if (it.open == held) PanelState(ref, byHand, error = why) else it }
  }
  ui.update { it.copy(panel = PanelState(ref, byHand, held)) }
  held.job.start()
}

private fun Shell.panels(change: (PanelState) -> PanelState) = ui.update { it.copy(panel = it.panel?.let(change)) }
internal fun Shell.id(ref: String) = app.state.value.machine(ref)?.id ?: ref

/** The button for it, and leaving the screen. */
internal fun Shell.disconnectPanel() {
  val was = ui.value.panel ?: return
  val held = was.open ?: return
  held.up?.complete(Unit)
  held.job.cancel()
  tellPanel(was.ref, "panel/close", quietly = true)   // at once, not when it misses us
  panels { PanelState(it.ref, it.byHand) }
}

internal fun Shell.tellPanel(ref: String, what: String, body: String = "", quietly: Boolean = false) = scope.launch {
  try {
    app.using(app.state.value.connection(ref)) { it.command(id(ref), what, body) }
  } catch (e: FarmError) {
    if (!quietly) say(e.message.orEmpty())
  }
}

internal fun Shell.pausePanel() {
  val had = ui.value.panel?.run { open != null && !byHand } == true   // by hand only starts again with somebody there
  disconnectPanel()
  panels { it.copy(resume = had) }
}

internal fun Shell.resumePanel() {
  ui.value.panel?.takeIf { it.resume }?.let { connectPanel(it.ref, byHand = false) }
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

internal fun Shell.panelView(s: FarmState, u: Ui, of: Screen.OfPanel): PanelView {
  val (ref, byHand) = of
  val state = u.panel?.takeIf { it.ref == ref && it.byHand == byHand } ?: PanelState(ref, byHand)
  val panel = state.panel
  val connected = state.open != null && panel.open
  val connecting = state.open != null && !connected
  return PanelView(
    if (byHand) tr.byHand else tr.panel, s.machine(ref)?.name.orEmpty(),
    (panel.screen?.takeIf { connected } ?: "\n   ${if (connected) "" else if (connecting) s.machine(ref)?.running?.progress?.let { tr.syncing(it.toInt()) } ?: tr.connectingDots else tr.notConnected}").split('\n'),
    panel.highlighted?.trim()?.takeIf { connected }.orEmpty(), panel.display?.takeIf { connected }?.let { drawing(it, panel.charger) }, !connected,
    cells(if (byHand && panel.charger == null) panel.copy(manual = panel.manual ?: Panel.Manual()) else panel),
    if (byHand) handKeys(ref, panel) else panel.keys.ifEmpty { KEYS }.map { key -> PanelKey(label(key), "key-${key.lowercase()}", connected) { down -> hold(ref, key, down) } }.chunked(3),
    more = if (byHand && panel.charger == null) Action(tr.toCharger, "panel-charger", primary = false, enabled = panel.manual != null) { tellPanel(ref, "manual/charger") } else null,
    connect = if (connected) null else Action(if (connecting) tr.connectingDots else if (byHand) tr.startByHand else tr.connectPanel, "panel-connect", enabled = !connecting, busy = connecting) { connectPanel(ref, byHand) },
    disconnect = if (connected) Action(if (byHand) tr.done else tr.liveDisconnect, "panel-disconnect") { disconnectPanel() } else null,
    error = state.error, info = if (byHand) tr.byHandInfo else tr.panelInfo,
  )
}

/** The three soft keys and Start, called what they do on the robot's screens for driving it; they do nothing on others. */
private fun Shell.handKeys(ref: String, p: Panel): List<List<PanelKey>> {
  fun key(key: String, label: String, testId: String, enabled: Boolean = p.manual != null || p.charger != null) = PanelKey(label, testId, enabled) { down -> hold(ref, key, down) }
  return listOf(
    listOf(key("soft1", tr.left, "hand-left"), key("soft2", tr.direction, "hand-direction", enabled = p.manual != null), key("soft3", tr.right, "hand-right")),
    listOf(key("startStop", tr.holdToDrive, "hand-drive")),
  )
}

private fun cells(p: Panel): List<PanelCell> {
  p.manual?.let { m ->
    fun motor(on: Boolean?) = when (on) { true -> tr.on; false -> tr.off; null -> "–" }
    return listOf(
      PanelCell(tr.motorLeft, motor(m.left), m.left == true, null, "manual-left"),
      PanelCell(tr.direction, when (m.forward) { true -> tr.forward; false -> tr.backward; null -> "–" }, false, when (m.forward) { true -> Glyph.Forward; false -> Glyph.Backward; null -> null }, "manual-direction"),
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
