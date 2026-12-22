// Which screen is on top, what is over it, and what a tap does: the same in every app. An app draws
// [Shell.display] and calls the functions that come with it.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.Outcome
import com.eschouten.agrigate.app.immediateOrDefault
import io.ktor.http.Url
import kotlin.time.Clock
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.flow
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** Everything there is to draw: a [page], or one of the screens with a drawing of its own. */
data class Display(
  val page: Page? = null,
  val welcome: Welcome? = null,
  val panel: PanelView? = null,
  /** Of the screen: it stays the same as long as that does. */
  val key: String,
  /** How many screens are under it: more is further. */
  val depth: Int,
  val sheet: RunSheet? = null,
  val dialog: Dialog? = null,
  val toast: Toast? = null,
)

/** The screens above the first. */
internal sealed interface Screen {
  data class OfMachine(val ref: String) : Screen
  data class OfPanel(val ref: String) : Screen
  data object Animals : Screen
  data class OfAnimal(val key: String) : Screen
  data object Settings : Screen
  data class OfConnection(val id: String) : Screen
  data object Logbook : Screen
  data object Connect : Screen
}

internal data class Ui(
  val screens: List<Screen> = emptyList(),
  val dialog: Dialog? = null,
  val toast: Toast? = null,
  val refreshing: Boolean = false,
  val search: String = "",
  val run: Run? = null,
  val connect: Connecting? = null,
  val panel: PanelState? = null,
  val served: Served = Served(),
)

/** Where a computer serves the web page and the API (api/ApiServer): its [address]es and a [qr] code, or why not. */
data class Served(val address: String = "", val qr: List<BooleanArray>? = null, val error: String? = null)

fun interface Cancellable { fun cancel() }

/** [allowBluetooth]: asks the person for what this device wants to be asked for. */
class Shell(val app: FarmApp, internal val allowBluetooth: suspend () -> Unit = {}) {
  internal val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediateOrDefault())
  internal val ui = MutableStateFlow(Ui())
  internal val platform get() = app.host.platform
  private val clock = flow {
    while (true) {
      emit(now())
      delay(20_000)   // for "3 min ago"
    }
  }

  val display: StateFlow<Display> = combine(app.state, ui, clock) { s, u, _ -> display(s, u, now()) }
    .stateIn(scope, SharingStarted.Eagerly, display(app.state.value, ui.value, now()))

  /** Swift: [changed] on the main thread, now and whenever it changes, until cancelled. */
  fun watch(changed: (Display) -> Unit): Cancellable = scope.launch { display.collect { changed(it) } }.let { job -> Cancellable { job.cancel() } }

  internal fun now() = Clock.System.now().toEpochMilliseconds()

  private fun display(s: FarmState, u: Ui, now: Long): Display {
    val screen = u.screens.lastOrNull()
    val v = Display(key = screen?.toString() ?: if (s.settings.onboarded) "home" else "welcome", depth = u.screens.size, dialog = u.dialog, toast = u.toast, sheet = runSheet(s, u.run))
    return when (screen) {
      null -> if (s.settings.onboarded) v.copy(page = homePage(s, u, now)) else v.copy(welcome = welcome())
      is Screen.OfMachine -> s.machine(screen.ref)?.let { v.copy(page = machinePage(s, u, it, now, first = false)) }
      is Screen.OfPanel -> v.copy(panel = panelView(s, u, screen.ref))
      Screen.Animals -> v.copy(page = animalsPage(s, u))
      is Screen.OfAnimal -> s.animals.firstOrNull { it.key == screen.key }?.let { v.copy(page = animalPage(s, it, now)) }
      Screen.Settings -> v.copy(page = settingsPage(s, u, now))
      is Screen.OfConnection -> s.settings.connection(screen.id)?.let { v.copy(page = connectionPage(s, it)) }
      Screen.Logbook -> v.copy(page = logPage(s, now))
      Screen.Connect -> u.connect?.let { v.copy(key = "${v.key}-${it.step}", depth = v.depth + it.step.ordinal, page = connectPage(s, it)) }
    } ?: display(s, u.copy(screens = u.screens.dropLast(1)), now)   // what it was of is gone
  }

  // ---- where it is ----

  internal fun open(screen: Screen) = ui.update { it.copy(screens = it.screens + screen) }

  /** The system's own back too. False when there is nothing to go back to. */
  fun back(): Boolean {
    val u = ui.value
    when {
      u.dialog != null -> dismiss()
      u.run != null -> closeRun()
      u.screens.lastOrNull() == Screen.Connect && connectBack() -> {}
      u.screens.isEmpty() -> return false
      else -> {
        if (u.screens.last() is Screen.OfPanel) disconnectPanel()
        ui.update { it.copy(screens = it.screens.dropLast(1), search = if (it.screens.last() == Screen.Animals) "" else it.search) }
      }
    }
    return true
  }

  internal fun home() = ui.update { it.copy(screens = emptyList(), connect = null) }

  /** Whatever is answered, the dialog goes. */
  internal fun ask(dialog: Dialog) = ui.update {
    fun then(answered: () -> Unit) = { dismiss(); answered() }
    it.copy(dialog = when (dialog) {
      is Confirm -> dialog.copy(confirmed = then(dialog.confirmed))
      is TextDialog -> dialog.copy(saved = { text -> then { dialog.saved(text) }() })
      is Choices -> dialog.copy(choices = dialog.choices.map { c -> c.copy(tap = then(c.tap)) })
    })
  }
  fun dismiss() = ui.update { it.copy(dialog = null) }

  internal fun say(text: String) {
    if (text.isNotBlank()) ui.update { it.copy(toast = Toast(text, (it.toast?.id ?: 0) + 1)) }
  }

  // ---- the app around it ----

  /** The app's screens are there to see, or not. */
  suspend fun front(on: Boolean) {
    if (!on) pausePanel()
    app.front(on)
    if (on) resumePanel()
  }

  fun close() = scope.cancel()

  /** For the settings page of the computer that serves. */
  fun served(where: Served) = ui.update { it.copy(served = where) }

  /** A link from the QR code of a computer or the buttons: agrigate-clean://add?via=<address>&pin=<access code>.
   *  Adds that Agrigate, or changes the code of the one that is there already. False when it is no such link. */
  suspend fun openLink(link: String): Boolean {
    val url = runCatching { Url(link) }.getOrNull()?.takeIf { it.protocol.name == "agrigate-clean" && it.host == "add" } ?: return false
    val address = url.parameters["via"]?.ifBlank { null } ?: return false
    val code = url.parameters["pin"].orEmpty()
    app.change { s ->
      val known = s.connections.firstOrNull { it.driver == ANOTHER && it.address.equals(address, ignoreCase = true) }
      s.with((known ?: Connection(driver = ANOTHER, address = address)).copy(password = code)).copy(onboarded = true)
    }
    home()
    return true
  }

  // ---- what a tap has a machine do ----

  internal fun change(change: (com.eschouten.agrigate.app.AppSettings) -> com.eschouten.agrigate.app.AppSettings): Job = scope.launch { app.change(change) }

  /** Says how it went; [quiet]: only when it did not go well. */
  internal fun tell(ref: String, what: String, quiet: Boolean = false): Job = scope.launch {
    val o: Outcome = app.command(ref, what)
    if (!o.ok || !quiet) say(o.message)
  }

  internal fun refresh(loud: Boolean = false): Job = scope.launch {
    ui.update { it.copy(refreshing = true) }
    val o = app.refresh()
    ui.update { it.copy(refreshing = false) }
    if (!o.ok || loud) say(o.message)
  }
}
