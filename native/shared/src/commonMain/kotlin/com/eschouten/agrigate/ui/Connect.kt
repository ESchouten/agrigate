// The first start, and a machine or a server that is added later: what it is, where it is, what lets the
// app in, and a try to see that it works; on a computer also whether that goes on reading. On the web page
// there is only its computer's access code.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.Driver
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.MachineKind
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

internal enum class ConnectStep { Kind, Find, Details, Here, Background }

/** [known]: the draft is a connection there is already, that gets another device. [work]: the search or the try that runs. */
internal data class Connecting(
  val step: ConnectStep, val draft: Connection = Connection("", ""), val same: String? = null, val known: Boolean = false, val work: Job? = null,
  val searched: Boolean = false, val found: List<Found> = emptyList(), val trouble: String? = null,
  val seen: Running? = null, val outcome: Outcome? = null, val said: String = "",
  /** What a service has to be told of the farm shows only once it did not find that by itself. */
  val asksFarm: Boolean = false,
  /** Instead of the draft: this computer's own programs. [findsThem]: where they are is not asked. */
  val here: List<Part> = emptyList(), val findsThem: Boolean = true,
  /** What this computer does from then on. */
  val alwaysOn: Boolean = false, val serving: Boolean = false,
) {
  val busy get() = work != null
}

/** One of this computer's own programs. [on]: it is wanted. [ok]: how the last try went, which [said] what it found or what is wrong. */
internal data class Part(val connection: Connection, val on: Boolean = true, val ok: Boolean? = null, val said: String = "")

private fun Shell.connecting(change: Connecting.() -> Connecting) = ui.update { it.copy(connect = it.connect?.change()) }
private fun Shell.draft(change: Connection.() -> Connection) = connecting { copy(draft = draft.change(), outcome = null) }
private fun Shell.part(driver: String, change: Part.() -> Part) =
  connecting { copy(here = here.map { if (it.connection.driver == driver) it.change().copy(ok = null, said = "") else it }) }

internal fun Shell.connect(from: Ui) {
  ui.value.connect?.work?.cancel()
  ui.update { it.copy(connect = Connecting(if (platform == Platform.Web) ConnectStep.Details else ConnectStep.Kind)) }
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
  val before = when {
    c.step == ConnectStep.Background -> if (c.here.isEmpty()) ConnectStep.Details else ConnectStep.Here
    c.step == ConnectStep.Details && c.draft.driver == ROBOT -> ConnectStep.Find
    else -> ConnectStep.Kind
  }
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

/** An app of its own that forgets everything, to try [settings] with: what is there already goes on. */
private suspend fun Shell.trying(settings: AppSettings, work: suspend (FarmApp) -> Unit) {
  val trial = FarmApp(app.host, MemoryStore().also { settings.save(it) })
  try {
    trial.front(true)
    work(trial)
  } finally {
    withContext(NonCancellable) { trial.close() }
  }
}

/** Connects once. */
private fun Shell.attempt() = work {
  val web = platform == Platform.Web
  connecting { copy(draft = draft.trimmed(), seen = null, outcome = null) }
  val draft = ui.value.connect?.draft ?: return@work
  val settings = AppSettings(if (web) emptyList() else listOf(draft), language = app.state.value.settings.language, code = if (web) draft.password else "")
  if (draft.driver == ROBOT && !web) allowBluetooth()
  trying(settings) { trial ->
    val following = scope.launch { trial.state.collect { s -> s.machine(draft.id)?.running?.let { seen -> connecting { copy(seen = seen) } } } }
    try {
      var said = ""
      val outcome = when {
        web -> try {
          trial.using(null) { it.about("", 0) }
          Outcome("read")
        } catch (e: FarmError) {
          Outcome(problem = problem(e.error), message = e.message.orEmpty())
        }
        draft.driver == ROBOT -> trial.command(draft.id, "refresh")
        else -> trial.refresh().also {
          if (it.ok) said = trial.using(null) { farm ->
            val animals = farm.animals().size
            if ("machines" in app.state.value.driver(draft.driver).reads) tr.foundThere(trial.state.value.machines.size, animals) else tr.hereConnected(animals)
          }
        }
      }
      val learned = trial.state.value.settings.connection(draft.id) ?: draft
      if (draft.driver == ROBOT && outcome.ok) said = when (trial.state.value.machine(draft.id)?.driving?.schedule) { true -> tr.readyScheduleOn; false -> tr.readyScheduleOff; null -> tr.ready }
      connecting { copy(draft = learned, outcome = outcome, said = said, asksFarm = asksFarm || outcome.problem == Problem.Failed) }
    } finally {
      following.cancel()
    }
  }
}

/** Reads this computer's own programs once, each with an outcome of its own. */
private fun Shell.attemptHere() = work {
  connecting { copy(here = here.map { it.copy(connection = it.connection.trimmed(), ok = null, said = "") }) }
  val wanted = ui.value.connect?.here.orEmpty().filter { it.on }.map { it.connection }
  trying(AppSettings(wanted, language = app.state.value.settings.language)) { trial ->
    val outcome = trial.refresh()
    val seen = trial.state.value
    val animals = trial.using(null) { it.animals() }.size
    connecting {
      copy(here = here.map { part ->
        val source = seen.sources.firstOrNull { it.id == part.connection.id }
        when {
          !part.on -> part
          source == null || source.error != null -> part.copy(ok = false, said = source?.message ?: outcome.message)
          else -> part.copy(ok = true, said = if (seen.driver(source.driver).herd) tr.hereConnected(animals) else tr.hereConnected(gate = seen.machines.any { m -> m.sources.any { it.source == source.id } }))
        }
      })
    }
  }
}

private fun Connection.trimmed() =
  copy(name = name.trim(), address = address.trim(), user = user.trim(), password = password.trim(), farm = farm.mapValues { it.value.trim() })

/** Whether this computer has to go on reading it, which it does not do by itself yet: another Agrigate reads
 *  for itself, and a robot in reach is only spoken to when somebody wants something. */
private fun Shell.asksBackground(s: FarmState, c: Connecting) =
  platform == Platform.Desktop && !(s.settings.alwaysOn && s.settings.serving) && (c.here.isNotEmpty() || c.draft.driver != ANOTHER && s.driver(c.draft.driver).over != "bluetooth")

/** Out of what is asked of a connection: to the last question, or into the app. */
private fun Shell.onward(s: FarmState, c: Connecting, label: String, testId: String, primary: Boolean = true, enabled: Boolean = true) =
  if (!asksBackground(s, c)) Action(label, testId, primary, enabled) { finish() }
  else Action(if (primary) tr.next else label, testId, primary, enabled) {
    // who has the programs has to be on for them; anything on the network can also be read by another computer
    connecting { copy(alwaysOn = s.settings.alwaysOn || here.isNotEmpty(), serving = s.settings.serving || here.isNotEmpty()) }
    step(ConnectStep.Background)
  }

private fun Shell.finish() {
  val c = ui.value.connect ?: return
  val web = platform == Platform.Web
  val draft = c.draft.trimmed()
  val added = if (c.here.isEmpty()) listOf(draft.copy(name = draft.name.ifEmpty { draft.device?.name.orEmpty() })) else c.here.filter { it.on }.map { it.connection.trimmed() }
  val first = !app.state.value.settings.onboarded
  scope.launch {
    app.change { s ->
      val with = if (web) s.copy(code = draft.password) else added.fold(s) { all, one -> all.with(one) }.let { if (c.here.isEmpty()) it.joined(draft.id, c.same) else it }
      (if (c.step == ConnectStep.Background) with.copy(alwaysOn = c.alwaysOn).serve(c.serving) else with).copy(onboarded = true)
    }
    home()
    if (!first) say(tr.added(added.joinToString(", ") { it.name.ifEmpty { app.state.value.driver(it.driver).name } }))
  }
}

/** What a driver is, also when the farm did not say yet. */
internal fun FarmState.driver(id: String): Driver = drivers.firstOrNull { it.id == id } ?: when (id) {
  ROBOT -> Driver(id, id, over = "bluetooth", address = "optional", login = "pin", machine = MachineKind.ManureRobot)
  ANOTHER -> Driver(id, APP_NAME, over = "http", address = "required", login = "token")
  else -> Driver(id, id, over = "http", address = "required", login = "userOrKey")
}

internal fun kindOf(d: Driver): Pair<Glyph, String> = when {
  d.id == ANOTHER -> Glyph.Computer to tr.kindAnother
  d.over == "bluetooth" -> Glyph.Robot to tr.overBluetooth(d.machine ?: MachineKind.Unknown)
  d.home != null -> Glyph.Animal to tr.kindService
  d.over == "http" -> Glyph.Server to tr.kindServer
  d.over == "udp" -> Glyph.Milk to tr.kindLive
  else -> Glyph.Computer to tr.kindHere
}

/** A program of this very computer, which needs no address: it is looked for. */
internal val Driver.here get() = address == "optional" && over != "bluetooth" && home == null
private val Driver.herd get() = "animals" in reads

internal fun passwordLabel(d: Driver) = when (d.login) {
  "pin" -> tr.pin
  "token" -> tr.accessCode
  "userOrKey" -> tr.passwordOrKey
  else -> tr.password
}

internal fun passwordKind(d: Driver) = if (d.login == "pin") Field.Kind.Pin else Field.Kind.Password

internal fun Shell.connectPage(s: FarmState, c: Connecting): Page = when (c.step) {
  ConnectStep.Kind -> kindPage(s)
  ConnectStep.Find -> findPage(c)
  ConnectStep.Details -> detailsPage(s, c)
  ConnectStep.Here -> herePage(s, c)
  ConnectStep.Background -> backgroundPage(s, c)
}

private fun Shell.kindPage(s: FarmState): Page {
  val (own, elsewhere) = s.drivers.filter { app.host.reaches(it.over) }.partition { it.here }
  val missing = own.filter { d -> s.settings.connections.none { it.driver == d.id } }.sortedByDescending { it.herd }
  fun row(d: Driver): Row {
    val (glyph, what) = kindOf(d)
    return Row(d.id, if (d.id == ANOTHER) tr.anotherAgrigate else d.name, what, glyph = glyph, testId = "connect-kind-${d.id}") {
      connecting { (if (draft.driver == d.id) this else copy(draft = Connection(s.settings.newId(d.id), d.id), same = null, asksFarm = false)).copy(here = emptyList()) }
      step(if (d.over == "bluetooth") ConnectStep.Find else ConnectStep.Details)
      if (d.over == "bluetooth") search()
    }
  }
  // one choice for all of this computer's programs: together they say which cow is where
  val together = Row(
    "here", missing.joinToString(", ") { it.name }, "${tr.thisComputer}: ${missing.joinToString(", ") { tr.hereTitle(it.herd).lowercase() }}",
    glyph = Glyph.Computer, testId = "connect-kind-here",
  ) {
    connecting { copy(here = here.ifEmpty { missing.map { Part(Connection(s.settings.newId(it.id), it.id)) } }) }
    step(ConnectStep.Here)
  }
  val (others, farms) = elsewhere.partition { it.id == ANOTHER }
  val (robots, rest) = farms.partition { it.over == "bluetooth" }
  return Page(
    "connect-kind", tr.whatConnect, lead = tr.whatConnectHelp, progress = 1 / 3f,
    blocks = listOf(
      tr.groupManure to robots.map(::row),
      tr.groupMilking to rest.sortedWith(compareBy({ it.home != null }, { it.over })).map(::row) + listOfNotNull(together.takeIf { missing.isNotEmpty() }),
      tr.groupElsewhere to others.map(::row),
    ).filter { it.second.isNotEmpty() }.map { (title, rows) -> Rows(title, rows, cards = true) },
  )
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
  val blocks = buildList {
    if (!web && s.settings.onboarded) add(Field("name", tr.nameInApp, c.draft.name, hint = c.draft.device?.name?.ifEmpty { null } ?: tr.exampleBarn) { text -> draft { copy(name = text) } })
    if (!web && !near && driver.home == null) add(Field("address", tr.address, c.draft.address, Field.Kind.Address, addressHint(driver), addressHelp(driver)) { text -> draft { copy(address = text) } })
    if (driver.login.startsWith("user")) add(Field("user", tr.user, c.draft.user, help = when { driver.home != null -> tr.serviceUserHelp(driver.name); driver.login == "userOrKey" -> tr.userOrKeyHelp; else -> "" }) { text -> draft { copy(user = text) } })
    if (driver.login != "none") add(Field(if (near) "pin" else "password", passwordLabel(driver), c.draft.password, passwordKind(driver), hint = if (c.draft.login.isEmpty()) "" else tr.loggedIn,
      help = when { near -> tr.btPinHelp; web -> tr.codeHelp; driver.home != null -> tr.passwordOnce(APP_NAME); driver.login == "token" -> tr.tokenHelp; else -> "" }) { text -> draft { withPassword(text) } })
    if (c.asksFarm || c.draft.farm.isNotEmpty()) for (what in driver.farm) add(Field("farm-$what", tr.farmField(what), c.draft.farm[what].orEmpty(), help = tr.farmFieldHelp(what, driver.name)) { text -> draft { copy(farm = farm + (what to text)) } })
    sameMachine(s, driver, c.same) { other -> connecting { copy(same = other) } }?.let { add(Rows("", listOf(it))) }
    if (c.busy) add(if (near) underway(c.seen) else Underway(tr.connecting + "...", 0.5f, emptyList()))
    c.outcome?.let { o ->
      add(if (o.ok) Note(Glyph.Check, c.said.ifEmpty { tr.ready }, Tone.Ok, tr.connectedWith(c.draft.device?.name?.ifEmpty { null } ?: c.draft.name.ifEmpty { if (near) "" else driver.name }), "connect-result")
      else Note(if (o.problem == Problem.LoginRejected) Glyph.Lock else Glyph.Error, when {
        o.problem == Problem.LoginRejected && near -> tr.pinRejectedHelp(tr.btPinHelp)
        o.problem == Problem.NotFound && near -> "${o.message} ${tr.btReachHelp}"
        else -> o.message
      }, Tone.Error, tr.thatFailed, "connect-result"))
    }
  }
  val complete = web || near || if (driver.home == null) c.draft.address.isNotBlank()
  else c.draft.user.isNotBlank() && (c.draft.password.isNotBlank() || c.draft.login.isNotEmpty())
  return Page(
    "connect-details", if (web) tr.accessCode else if (near) tr.pin else if (driver.id == ANOTHER) tr.anotherAgrigate else driver.name, blocks,
    lead = if (web || near) "" else kindOf(driver).second, progress = if (web) null else if (asksBackground(s, c)) 2 / 3f else 1f,
    buttons = if (c.outcome?.ok == true) listOf(onward(s, c, tr.doneToApp, "connect-done")) else listOf(
      Action(if (c.busy) tr.busyDots else tr.testConnection, "connect-test", enabled = !c.busy && complete, busy = c.busy) { attempt() },
      onward(s, c, tr.testLater, "connect-later", primary = false, enabled = !c.busy && complete),
    ),
  )
}

/** This computer's own programs: found by themselves, and read together. */
private fun Shell.herePage(s: FarmState, c: Connecting): Page {
  val wanted = c.here.filter { it.on }
  val rights = needRights(s, c)
  val blocks = buildList {
    add(Rows("", c.here.map { part ->
      val d = s.driver(part.connection.driver)
      Row(
        d.id, tr.hereTitle(d.herd), part.said.ifEmpty { tr.hereReads(d.name, d.herd) }, glyph = if (d.herd) Glyph.Animal else Glyph.Gate,
        tone = part.ok?.let { if (it) Tone.Ok else Tone.Error }, enabled = !c.busy, on = part.on, flip = { on -> part(d.id) { copy(on = on) } }, testId = "here-${d.id}",
      )
    }, footer = if (c.here.size > 1) tr.hereTogether else ""))
    add(Rows("", listOf(Row("found", tr.findItself, tr.findItselfHelp, enabled = !c.busy, on = c.findsThem, flip = { on ->
      connecting { copy(findsThem = on, here = if (on) here.map { Part(it.connection.copy(address = ""), it.on) } else here) }
    }))))
    if (!c.findsThem) for (part in wanted) {
      val d = s.driver(part.connection.driver)
      add(Field("address-${d.id}", d.name, part.connection.address, Field.Kind.Address, help = addressHelp(d)) { text -> part(d.id) { copy(connection = connection.copy(address = text)) } })
    }
    if (rights) add(administratorNote())
    if (c.busy) add(Underway(tr.connecting + "...", 0.5f, emptyList()))
  }
  val any = wanted.isNotEmpty() && !c.busy
  return Page(
    "connect-here", tr.thisComputer, blocks, lead = tr.hereLead(APP_NAME), progress = if (asksBackground(s, c)) 2 / 3f else 1f,
    buttons = if (rights) listOf(onward(s, c, tr.saveAndRestart, "connect-restart"))
    else if (any && wanted.all { it.ok == true }) listOf(onward(s, c, tr.doneToApp, "connect-done")) else listOf(
      Action(if (c.busy) tr.busyDots else tr.testConnection, "connect-test", enabled = any, busy = c.busy) { attemptHere() },
      onward(s, c, tr.testLater, "connect-later", primary = false, enabled = any),
    ),
  )
}

/** A computer that is to read: also when nobody looks at the app, and for others too? */
private fun Shell.backgroundPage(s: FarmState, c: Connecting): Page {
  val rights = needRights(s, c)
  return Page(
    "connect-background", tr.backgroundTitle(APP_NAME),
    listOfNotNull(
      Rows("", listOf(
        Row("always-on", tr.alwaysOn, tr.alwaysOnHelp, glyph = Glyph.Computer, on = c.alwaysOn, flip = { on -> connecting { copy(alwaysOn = on) } }),
        Row("api", tr.webApi, tr.shareHelp, glyph = Glyph.Phone, on = c.serving, flip = { on -> connecting { copy(serving = on) } }),
      )),
      if (rights) administratorNote() else null,
    ),
    lead = tr.backgroundLead(APP_NAME), progress = 1f,
    buttons = listOf(Action(if (rights) tr.saveAndRestart else tr.doneToApp, if (rights) "connect-restart" else "connect-done") { finish() }),
  )
}

private fun Shell.needRights(s: FarmState, c: Connecting) = c.here.any { it.on && app.host.needsAdministrator(s.driver(it.connection.driver).over) }
private fun administratorNote() = Note(Glyph.Lock, tr.administratorHelp(APP_NAME), testId = "connect-administrator")

internal fun addressHint(d: Driver) = if (d.id == ANOTHER) "agrigate-1a2b.local" else if (d.here) "" else "192.168.1.10"
internal fun addressHelp(d: Driver) = when {
  d.id == ANOTHER -> tr.anotherHelp
  d.over == "file" -> tr.fileAddressHelp
  d.over == "usbpcap" -> tr.usbAddressHelp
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
