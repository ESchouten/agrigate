// Which screen is on top, what is over it, and what a tap does: the same in every app. An app draws
// [Shell.display] and calls the functions that come with it.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.AppSettings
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
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.datetime.LocalDate

/** Everything there is to draw: a [page], or one of the screens with a drawing of its own. */
data class Display(
  val page: Page? = null,
  /** The first screen, when another is over it: for a window that has room for both. */
  val first: Page? = null,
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
  /** [byHand]: with only the keys to drive it, called what they do there. */
  data class OfPanel(val ref: String, val byHand: Boolean = false) : Screen
  data class OfRoutes(val ref: String) : Screen
  /** What it drove, by day. */
  data class OfRuns(val ref: String) : Screen
  data class OfRunDay(val ref: String, val day: LocalDate) : Screen
  /** Of the barn, with where the robot is. */
  data class OfMap(val ref: String) : Screen
  data object Animals : Screen
  data class OfAnimal(val key: String) : Screen
  data object Settings : Screen
  data class OfConnection(val id: String) : Screen
  data object Logbook : Screen
  /** What became of a connection. [source]: its id; or of one of another Agrigate that with "/sources/" and the id there. */
  data class OfLog(val source: String, val name: String) : Screen
  /** The log of a small device itself, which is that connection. */
  data class OfDevice(val source: String, val name: String) : Screen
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
  val map: MapState? = null,
  val runs: RunsState? = null,
  val log: Following? = null,
  val device: Listening? = null,
  val served: Served = Served(),
  val linked: Linked = Linked(),
)

/** Where a computer serves the web page and the API (api/ApiServer): its [address]es and a [qr] code, or why not. */
data class Served(val address: String = "", val qr: List<BooleanArray>? = null, val error: String? = null)

/** Whether Home Assistant has the farm (api/HomeAssistant): with so many [machines], or why not; neither: it is being connected to. */
data class Linked(val machines: Int? = null, val error: String? = null)

fun interface Cancellable { fun cancel() }

/** How something leaves the app. */
interface Sharing {
  /** To another app; copied where that is not usual (all but Android). */
  fun text(text: String)

  /** As a file [name]: to another app, or into a folder of a computer. */
  fun file(name: String, text: String)
}

/** [allowBluetooth]: asks the person for what this device wants to be asked for. [sharing]: null when it cannot. */
class Shell(val app: FarmApp, internal val sharing: Sharing? = null, internal val allowBluetooth: suspend () -> Unit = {}) {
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
    val under = if (screen != null && s.settings.onboarded) homePage(s, u.copy(screens = emptyList()), now) else null
    return when (screen) {
      null -> if (s.settings.onboarded) v.copy(page = homePage(s, u, now)) else v.copy(welcome = welcome(u))
      is Screen.OfMachine -> s.machine(screen.ref)?.let { v.copy(page = machinePage(s, u, it, now, first = false)) }
      is Screen.OfPanel -> v.copy(panel = panelView(s, u, screen))
      is Screen.OfRoutes -> s.machine(screen.ref)?.let { v.copy(page = routesPage(s, it)) }
      is Screen.OfMap -> s.machine(screen.ref)?.let { v.copy(page = mapPage(s, u, it, screen.ref, now)) }
      is Screen.OfRuns -> v.copy(page = runsPage(u, screen.ref, now))
      is Screen.OfRunDay -> v.copy(page = runDayPage(u, screen, now))
      Screen.Animals -> v.copy(page = animalsPage(s, u))
      is Screen.OfAnimal -> s.animals.firstOrNull { it.key == screen.key }?.let { v.copy(page = animalPage(s, u, it, now)) }
      Screen.Settings -> v.copy(page = settingsPage(s, u, now))
      is Screen.OfConnection -> s.settings.connection(screen.id)?.let { v.copy(page = connectionPage(s, u, it)) }
      Screen.Logbook -> v.copy(page = logPage(s, now))
      is Screen.OfLog -> v.copy(page = sourceLogPage(s, u, screen, now))
      is Screen.OfDevice -> v.copy(page = devicePage(u, screen, now))
      Screen.Connect -> u.connect?.let { v.copy(key = "${v.key}-${it.step}", depth = v.depth + it.step.ordinal, page = connectPage(s, it)) }
    }?.copy(first = under) ?: display(s, u.copy(screens = u.screens.dropLast(1)), now)   // what it was of is gone
  }

  // ---- where it is ----

  /** Over the page that was made of [from], in the place of what was there. */
  internal fun open(from: Ui, screen: Screen) = go(from.screens + screen)
  internal fun home() = go(emptyList())

  private fun go(screens: List<Screen>) {
    val left = ui.value.screens.filter { it !in screens }
    if (left.any { it is Screen.OfPanel || it is Screen.OfMap }) disconnectPanel()
    if (Screen.Connect in left) ui.value.connect?.work?.cancel()
    val log = screens.filterIsInstance<Screen.OfLog>().lastOrNull()?.source
    val map = screens.filterIsInstance<Screen.OfMap>().lastOrNull()?.ref
    val runs = screens.filterIsInstance<Screen.OfRuns>().lastOrNull()?.ref
    val device = screens.filterIsInstance<Screen.OfDevice>().lastOrNull()?.source
    ui.update { u ->
      u.copy(
        screens = screens, connect = u.connect.takeIf { Screen.Connect in screens }, search = if (Screen.Animals in left) "" else u.search,
        log = u.log?.takeIf { it.source == log } ?: log?.let(::Following), device = u.device?.takeIf { it.source == device } ?: device?.let(::Listening),
        map = u.map?.takeIf { it.ref == map } ?: map?.let(::MapState), runs = u.runs?.takeIf { it.ref == runs } ?: runs?.let { RunsState(it, monthOf(now())) },
      )
    }
    followLog()
  }

  private var following: Pair<Screen, Job>? = null

  /** The log, the map or the runs that are open; none while the app is not in front. */
  private fun followLog(front: Boolean = true) {
    val screen = ui.value.screens.lastOrNull { it is Screen.OfLog || it is Screen.OfDevice || it is Screen.OfMap || it is Screen.OfRuns }.takeIf { front }
    if (following?.first == screen) return
    following?.second?.cancel()
    following = when (screen) {
      is Screen.OfLog -> screen to follow(screen.source)
      is Screen.OfDevice -> screen to listen(screen.source)
      is Screen.OfMap -> screen to followMap(screen.ref)
      is Screen.OfRuns -> screen to followRuns(screen.ref)
      else -> null
    }
  }

  /** The system's own back too. False when there is nothing to go back to. */
  fun back(): Boolean {
    val u = ui.value
    when {
      u.dialog != null -> dismiss()
      u.run != null -> closeRun()
      u.screens.lastOrNull() == Screen.Connect && connectBack() -> {}
      u.screens.isEmpty() -> return false
      else -> go(u.screens.dropLast(1))
    }
    return true
  }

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

  private val turns = Mutex()

  /** The app's screens are there to see, or not: in the order it is told. */
  fun front(on: Boolean): Job = scope.launch {
    turns.withLock {
      if (!on) pausePanel()
      followLog(front = on)
      app.front(on)
      if (on) resumePanel()
    }
  }

  fun close() = scope.cancel()

  /** For the settings page of the computer that serves. */
  fun served(where: Served) = ui.update { it.copy(served = where) }
  fun linked(how: Linked) = ui.update { it.copy(linked = how) }

  /** A link from the QR code of a computer or the buttons: agrigate://add?via=<address>&pin=<access code>.
   *  Adds that Agrigate, or changes the code of the one that is there already. False when it is no such link. */
  suspend fun openLink(link: String): Boolean {
    val url = runCatching { Url(link) }.getOrNull()?.takeIf { it.protocol.name == "agrigate" && it.host == "add" } ?: return false
    val address = url.parameters["via"]?.ifBlank { null } ?: return false
    val code = url.parameters["pin"].orEmpty()
    app.change { s ->
      val known = s.connections.firstOrNull { it.driver == ANOTHER && it.address.equals(address, ignoreCase = true) }
      s.with((known ?: Connection(s.newId(ANOTHER), ANOTHER, address)).copy(password = code)).copy(onboarded = true)
    }
    home()
    return true
  }

  // ---- what a tap has a machine do ----

  internal fun change(change: (AppSettings) -> AppSettings): Job = scope.launch { app.change(change) }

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
