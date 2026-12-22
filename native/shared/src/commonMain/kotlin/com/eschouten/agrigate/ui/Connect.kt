// The first start, and a machine or a server that is added later: what it is, where it is, what lets the
// app in, and a try to see that it works. On the web page there is only its computer's access code.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.Driver
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.Running
import com.eschouten.agrigate.api.about
import com.eschouten.agrigate.api.animals
import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.app.Outcome
import com.eschouten.agrigate.app.Problem
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.app.problem
import com.eschouten.agrigate.app.said
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.Found
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.tr
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

data class Welcome(val title: String, val lead: String, val features: List<Row>, val disclaimer: String, val start: Action)

internal fun Shell.welcome(u: Ui) = Welcome(
  tr.welcomeTitle, tr.welcomeLead(APP_NAME),
  listOf(
    Row("tap", tr.featureTapTitle, tr.featureTapBody, glyph = Glyph.Touch), Row("herd", tr.featureHerdTitle, tr.featureHerdBody, glyph = Glyph.Animal),
    Row("safe", tr.featureSafeTitle, tr.featureSafeBody, glyph = Glyph.Shield),
  ),
  tr.disclaimer, Action(tr.getStarted, "welcome-start") { connect(u) },
)

internal enum class ConnectStep { Kind, Find, Details }

/** [known]: the draft is a connection there is already, that gets another device. [work]: the search or the try that runs.
 *  [ownAddress]: the user gives the place of what is found by itself otherwise. */
internal data class Connecting(
  val step: ConnectStep, val draft: Connection = Connection(), val known: Boolean = false, val work: Job? = null, val ownAddress: Boolean = false,
  val searched: Boolean = false, val found: List<Found> = emptyList(), val trouble: String? = null,
  val seen: Running? = null, val outcome: Outcome? = null, val said: String = "",
) {
  val busy get() = work != null
}

private fun Shell.connecting(change: Connecting.() -> Connecting) = ui.update { it.copy(connect = it.connect?.change()) }
private fun Shell.draft(change: Connection.() -> Connection) = connecting { copy(draft = draft.change(), outcome = null) }

internal fun Shell.connect(from: Ui) {
  ui.value.connect?.work?.cancel()
  ui.update { it.copy(connect = Connecting(if (platform == Platform.Web) ConnectStep.Details else ConnectStep.Kind)) }
  open(from, Screen.Connect)
}

/** Straight to what [driver] needs to know. */
internal fun Shell.connectTo(from: Ui, driver: String) {
  ui.value.connect?.work?.cancel()
  ui.update { it.copy(connect = Connecting(ConnectStep.Details, Connection(driver = driver))) }
  open(from, Screen.Connect)
}

/** Another device for a robot that is there already. */
internal fun Shell.chooseDevice(from: Ui, c: Connection) {
  ui.update { it.copy(connect = Connecting(ConnectStep.Find, c, known = true)) }
  open(from, Screen.Connect)
  search()
}

private fun Shell.step(step: ConnectStep) = connecting { copy(step = step, outcome = null, trouble = null) }

/** False when it is over: back to where it started. */
internal fun Shell.connectBack(): Boolean {
  val c = ui.value.connect ?: return false
  c.work?.cancel()
  connecting { copy(work = null) }
  val before = if (c.step == ConnectStep.Details && c.draft.driver == ROBOT) ConnectStep.Find else ConnectStep.Kind
  if (c.step == ConnectStep.Kind || c.known || platform == Platform.Web) return false
  step(before)
  return true
}

/** One thing at a time, called off when it goes back. */
private fun Shell.work(work: suspend () -> Unit) {
  if (ui.value.connect?.busy != false) return
  val job = scope.launch(start = CoroutineStart.LAZY) {
    work()
    connecting { copy(work = null) }
  }
  connecting { copy(work = job) }
  job.start()
}

private fun Shell.search() = work {
  connecting { copy(trouble = null) }
  val c = ui.value.connect ?: return@work
  allowBluetooth()
  val problem = app.host.bluetoothProblem()
  val taken = app.state.value.settings.connections.filter { it.id != c.draft.id }.map { it.address }
  val found = try {
    app.state.value.driver(c.draft.driver).bluetooth?.takeIf { problem == null }?.let { app.host.find(it, c.draft.device?.name.orEmpty()) }.orEmpty().filter { it.address !in taken }
  } catch (e: CancellationException) {
    throw e
  } catch (e: Exception) {
    connecting { copy(trouble = tr.scanFailed(e.message ?: e.toString())) }
    emptyList()
  }
  connecting {
    val one = found.singleOrNull()?.takeIf { draft.address.isEmpty() }
    copy(searched = true, found = found, trouble = problem?.let(::said) ?: trouble, draft = if (one == null) draft else draft.copy(address = one.address, device = one.device))
  }
}

/** Connects once, with an app of its own that forgets everything: what is there already goes on. */
private fun Shell.attempt() = work {
  val web = platform == Platform.Web
  connecting { copy(draft = draft.copy(name = draft.name.trim(), address = draft.address.trim(), user = draft.user.trim(), password = draft.password.trim()), seen = null, outcome = null) }
  val draft = ui.value.connect?.draft ?: return@work
  val settings = AppSettings(if (web) emptyList() else listOf(draft), language = app.state.value.settings.language, code = if (web) draft.password else "")
  if (draft.driver == ROBOT && !web) allowBluetooth()
  val trial = FarmApp(app.host, MemoryStore().also { settings.save(it) })
  val following = scope.launch { trial.state.collect { s -> s.machine(draft.id)?.running?.let { seen -> connecting { copy(seen = seen) } } } }
  try {
    trial.front(true)
    var said = ""
    val outcome = when {
      web -> try {
        trial.using(null) { it.about("", 0) }
        Outcome("read")
      } catch (e: FarmError) {
        Outcome(problem = problem(e.error), message = e.message.orEmpty())
      }
      draft.driver == ROBOT -> trial.command(draft.id, "refresh")
      else -> trial.refresh().also { if (it.ok) said = trial.using(null) { farm -> tr.foundThere(trial.state.value.machines.size, farm.animals().size) } }
    }
    val learned = trial.state.value.settings.connection(draft.id) ?: draft
    if (draft.driver == ROBOT && outcome.ok) said = when (trial.state.value.machine(draft.id)?.cleaning?.schedule) { true -> tr.readyScheduleOn; false -> tr.readyScheduleOff; null -> tr.ready }
    connecting { copy(draft = learned, outcome = outcome, said = said) }
  } finally {
    following.cancel()
    withContext(NonCancellable) { trial.close() }
  }
}

private fun Shell.finish() {
  val draft = ui.value.connect?.draft ?: return
  val web = platform == Platform.Web
  val named = draft.copy(name = draft.name.trim().ifEmpty { draft.device?.name.orEmpty() }, address = draft.address.trim(), user = draft.user.trim(), password = draft.password.trim())
  val first = !app.state.value.settings.onboarded
  scope.launch {
    app.change { s -> (if (web) s.copy(code = named.password) else s.with(named)).copy(onboarded = true) }
    home()
    if (!first) say(tr.added(named.name.ifEmpty { app.state.value.driver(named.driver).name }))
  }
}

/** What a driver is, also when the farm did not say yet. */
internal fun FarmState.driver(id: String): Driver = drivers.firstOrNull { it.id == id } ?: when (id) {
  ROBOT -> Driver(id, id, over = "bluetooth", address = "optional", login = "pin")
  ANOTHER -> Driver(id, APP_NAME, over = "http", address = "required", login = "token")
  else -> Driver(id, id, over = "http", address = "required", login = "userOrKey")
}

internal fun kindOf(d: Driver): Pair<Glyph, String> = when {
  d.id == ANOTHER -> Glyph.Computer to tr.kindAnother
  d.over == "bluetooth" -> Glyph.Robot to tr.kindBluetooth
  d.over == "http" -> Glyph.Server to tr.kindServer
  d.over == "udp" -> Glyph.Milk to tr.kindLive
  else -> Glyph.Computer to tr.kindHere
}

internal fun passwordLabel(d: Driver) = when (d.login) {
  "pin" -> tr.pin
  "token" -> tr.accessCode
  "userOrKey" -> tr.passwordOrKey
  else -> tr.password
}

internal fun passwordKind(d: Driver) = if (d.login == "pin") Field.Kind.Pin else Field.Kind.Password

internal fun Shell.connectPage(s: FarmState, c: Connecting): Page = when (c.step) {
  ConnectStep.Kind -> Page(
    "connect-kind", tr.whatConnect, lead = tr.whatConnectHelp, progress = 1 / 3f,
    blocks = listOf(Rows("", s.drivers.filter { app.host.reaches(it.over) }.sortedBy { listOf("bluetooth", "http", "udp", "usbpcap", "file").indexOf(it.over) + if (it.id == ANOTHER) 9 else 0 }.map { d ->
      val (glyph, what) = kindOf(d)
      Row(d.id, if (d.id == ANOTHER) tr.anotherAgrigate else d.name, what, glyph = glyph, testId = "connect-kind-${d.id}") {
        draft { if (driver == d.id) this else Connection(id, d.id) }
        step(if (d.over == "bluetooth") ConnectStep.Find else ConnectStep.Details)
        if (d.over == "bluetooth") search()
      }
    }, cards = true)),
  )
  ConnectStep.Find -> findPage(c)
  ConnectStep.Details -> detailsPage(s, c)
}

private fun Shell.findPage(c: Connecting): Page {
  val ios = platform == Platform.Ios
  val blocks = buildList {
    add(Radar(c.busy, when { c.busy -> tr.scanning; c.found.isNotEmpty() -> tr.robotsFound(c.found.size); c.searched -> tr.noRobotFound; else -> "" }))
    c.trouble?.let { add(Note(Glyph.BluetoothOff, it, Tone.Error, testId = "scan-error")) }
    if (c.found.isNotEmpty()) add(Rows("", c.found.map { f ->
      Row(
        f.address, f.device.name.ifEmpty { app.state.value.driver(c.draft.driver).name }, listOfNotNull(f.address.takeIf { !ios }, bars(f.signal)?.let { tr.signal(it) }).joinToString(" · "),
        glyph = Glyph.Robot, checked = f.address == c.draft.address, testId = "found-${f.address}",
      ) { draft { if (address == f.address) this else copy(address = f.address, device = f.device, memory = null) } }
    }, cards = true))
    if (!c.busy && c.searched && c.found.isEmpty() && c.trouble == null) add(Note(Glyph.BluetoothSearching, tr.btScanHelp, testId = "scan-empty"))
    if (ios) add(Field("robot-name", tr.robotNameOptional, c.draft.device?.name.orEmpty(), help = tr.iphoneNameHelp) { text -> draft { copy(device = (device ?: Device()).copy(name = text)) } })
    add(Press(Action(tr.searchAgain, "scan-again", primary = false, enabled = !c.busy, glyph = Glyph.Refresh) { search() }))
  }
  val chosen = c.draft.address.isNotEmpty()
  val next = Action(tr.next, "connect-next", enabled = chosen) { step(ConnectStep.Details) }
  val skip = Action(tr.skip, "connect-skip", primary = false) { step(ConnectStep.Details) }
  val save = Action(tr.save, "connect-save", enabled = chosen) {
    val draft = c.draft
    change { it.with(draft) }
    back()
  }
  return Page("connect-find", tr.searchRobot, blocks, lead = tr.findLead, progress = if (c.known) null else 2 / 3f, buttons = if (c.known) listOf(save) else listOf(next, skip))
}

private fun Shell.detailsPage(s: FarmState, c: Connecting): Page {
  val web = platform == Platform.Web
  val driver = s.driver(if (web) ANOTHER else c.draft.driver)
  val near = driver.over == "bluetooth"
  val rights = app.host.needsAdministrator(driver.over)
  val blocks = buildList {
    if (!web && s.settings.onboarded) add(Field("name", tr.nameInApp, c.draft.name, hint = c.draft.device?.name?.ifEmpty { null } ?: tr.exampleBarn) { text -> draft { copy(name = text) } })
    val findsItself = driver.address == "optional" && !c.ownAddress && c.draft.address.isEmpty()
    if (!web && !near && driver.address == "optional") add(Rows("", listOf(Row("find-itself", tr.findItself, tr.findItselfHelp, on = findsItself, flip = { on ->
      connecting { copy(ownAddress = !on, draft = if (on) draft.copy(address = "") else draft, outcome = null) }
    }))))
    if (!web && !near && !findsItself) add(Field("address", tr.address, c.draft.address, Field.Kind.Address, addressHint(driver), if (driver.address == "optional") "" else addressHelp(driver)) { text -> draft { copy(address = text) } })
    if (driver.login.startsWith("user")) add(Field("user", tr.user, c.draft.user, help = if (driver.login == "userOrKey") tr.userOrKeyHelp else "") { text -> draft { copy(user = text) } })
    if (driver.login != "none") add(Field(if (near) "pin" else "password", passwordLabel(driver), c.draft.password, passwordKind(driver), help = when { near -> tr.btPinHelp; web -> tr.codeHelp; driver.login == "token" -> tr.tokenHelp; else -> "" }) { text -> draft { copy(password = text) } })
    if (rights) add(Note(Glyph.Lock, tr.administratorHelp(APP_NAME), testId = "connect-administrator"))
    if (c.busy) add(if (near) underway(c.seen) else Underway(tr.connecting + "...", 0.5f, emptyList()))
    c.outcome?.let { o ->
      add(if (o.ok) Note(Glyph.Check, c.said.ifEmpty { tr.ready }, Tone.Ok, tr.connectedWith(connectedTo(driver, c.draft)), "connect-result")
      else Note(if (o.problem == Problem.LoginRejected) Glyph.Lock else Glyph.Error, when {
        o.problem == Problem.LoginRejected && near -> tr.pinRejectedHelp(tr.btPinHelp)
        o.problem == Problem.NotFound && near -> "${o.message} ${tr.btReachHelp}"
        else -> o.message
      }, Tone.Error, tr.thatFailed, "connect-result"))
    }
  }
  val complete = web || near || c.draft.address.isNotBlank() || driver.address == "optional"
  return Page(
    "connect-details", if (web) tr.accessCode else if (near) tr.pin else if (driver.id == ANOTHER) tr.anotherAgrigate else driver.name, blocks,
    lead = if (web || near) "" else kindOf(driver).second, progress = if (web) null else 1f,
    buttons = if (rights) listOf(Action(tr.saveAndRestart, "connect-restart") { finish() })
    else if (c.outcome?.ok == true) listOf(Action(tr.doneToApp, "connect-done") { finish() }) else listOf(
      Action(if (c.busy) tr.busyDots else tr.testConnection, "connect-test", enabled = !c.busy && complete, busy = c.busy) { attempt() },
      Action(tr.testLater, "connect-later", primary = false, enabled = !c.busy && complete) { finish() },
    ),
  )
}

/** What the test reached: the robot's own name, the name given here, or else what the driver is. */
private fun connectedTo(d: Driver, c: Connection) =
  c.device?.name?.ifEmpty { null } ?: c.name.ifEmpty { if (d.over == "bluetooth") "" else if (d.id == ANOTHER) APP_NAME else d.name }

internal fun addressHint(d: Driver) = if (d.id == ANOTHER) "agrigate-clean-1a2b.local" else if (d.address == "optional") "" else "192.168.1.10"
internal fun addressHelp(d: Driver) = when {
  d.id == ANOTHER -> tr.anotherHelp
  d.address == "optional" -> tr.findsItselfHelp
  d.over == "udp" -> tr.robotAddressHelp
  else -> tr.serverAddressHelp
}

/** Null when the signal is not known. */
private fun bars(signal: Int) = when {
  signal <= -127 -> null
  signal >= -60 -> tr.signalStrong
  signal >= -75 -> tr.signalGood
  signal >= -88 -> tr.signalWeak
  else -> tr.signalVeryWeak
}
