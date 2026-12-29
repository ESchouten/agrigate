// The app without its screens: its farm, kept up to date, its settings, and what it has a machine do.
// Everything goes through here, whether a screen, a widget or a page in a browser asks, so there is one
// farm open at a time and one connection to a robot.
//
// The farm is open while the app is in front or always on, and as long as a command runs. Its settings change by
// change(): when that says something else to the farm, it is closed and opened anew.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.Animal
import com.eschouten.agrigate.api.Answer
import com.eschouten.agrigate.api.DeviceLog
import com.eschouten.agrigate.api.Done
import com.eschouten.agrigate.api.Driver
import com.eschouten.agrigate.api.Event
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.api.Refused
import com.eschouten.agrigate.api.Source
import com.eschouten.agrigate.api.SourceLog
import com.eschouten.agrigate.api.about
import com.eschouten.agrigate.api.animals
import com.eschouten.agrigate.api.command
import com.eschouten.agrigate.api.device
import com.eschouten.agrigate.api.drivers
import com.eschouten.agrigate.api.events
import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.api.log
import com.eschouten.agrigate.api.machines
import com.eschouten.agrigate.api.refresh
import com.eschouten.agrigate.api.refused
import com.eschouten.agrigate.api.sources
import com.eschouten.agrigate.api.sourcesOf
import com.eschouten.agrigate.host.BluetoothProblem
import com.eschouten.agrigate.host.Host
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.texts.useLanguage
import io.ktor.http.decodeURLPart
import kotlin.concurrent.Volatile
import kotlin.time.Clock
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.flow.updateAndGet
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

/** What went wrong, so that a screen can offer the way out. */
enum class Problem { BluetoothOff, NotFound, LoginRejected, Busy, NoAnswer, Cancelled, Failed }

/** How a command ended: what was [done], in the API's word ("started", "stopped"), or the [problem]; the [message] is for people. */
data class Outcome(val done: String = "", val problem: Problem? = null, val message: String = "") {
  val ok: Boolean get() = problem == null
}

/** Everything a screen shows, as one value. */
data class FarmState(
  val settings: AppSettings = AppSettings(),
  /** Also those of a source that did not answer yet: as they were the last time. */
  val machines: List<Machine> = emptyList(),
  val animals: List<Animal> = emptyList(),
  val sources: List<Source> = emptyList(),
  val drivers: List<Driver> = emptyList(),
  /** Newest first. */
  val events: List<Event> = emptyList(),
  val log: List<LogEntry> = emptyList(),
  /** What this app has a machine do now, by its [ref]. */
  val commands: Map<String, String> = emptyMap(),
  /** How many of those ended with what the machine showed then: [machines] asked for before that are older. */
  val answered: Int = 0,
  /** The web page: its computer does not answer, or wants the access code. */
  val trouble: String? = null,
  val needsCode: Boolean = false,
) {
  private fun of(source: String) = machines.filter { m -> m.sources.any { it.source == source } }

  /** What the app remembers a machine by (a widget, the logbook): the connection that has only this one, which is
   *  known before the machine is; else its id. */
  fun ref(machine: Machine): String = machine.sources.firstOrNull { of(it.source).size == 1 }?.source ?: machine.id

  fun machine(ref: String): Machine? = machines.firstOrNull { ref(it) == ref || it.id == ref } ?: of(ref).firstOrNull()

  /** By which a machine is reached; null on the web page, whose computer has them. */
  fun connection(ref: String): Connection? = settings.connection(sourceOf(ref))

  /** Whether one of its connections cannot be read with the rights the app has. */
  fun needsAdministrator(host: Host) = settings.connections.any { c -> drivers.any { it.id == c.driver && host.needsAdministrator(it.over) } }

  fun busy(machine: Machine): Boolean = machine.running != null || ref(machine) in commands

  fun routeTitle(ref: String, route: String): String =
    machine(ref)?.driving?.routes?.firstOrNull { it.id == route }?.name?.ifEmpty { null } ?: tr.routeLetter(route)

  /** The last time it was really started from here. */
  fun lastStart(ref: String, route: String): LogEntry? =
    log.firstOrNull { it.kind == LogKind.Route && it.route == route && (it.machine ?: settings.connections.firstOrNull()?.id) == ref }
}

class FarmApp(
  val host: Host,
  private val store: Store,
  private val now: () -> Long = { Clock.System.now().toEpochMilliseconds() },
) {
  private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
  private val _state = MutableStateFlow(FarmState(AppSettings.load(store), machines = kept(), log = Log.load(store)))
  val state: StateFlow<FarmState> = _state

  /** The home screen's widgets have something else to show. */
  @Volatile var redraw: () -> Unit = {}

  init { useLanguage(state.value.settings.language) }

  // ---- the settings ----

  private val saving = Mutex()
  private var saved = state.value.settings

  suspend fun change(change: (AppSettings) -> AppSettings) {
    _state.update { s -> s.copy(settings = change(s.settings).also { useLanguage(it.language) }) }
    save()
    settle()
  }

  private suspend fun save() = saving.withLock {
    val settings = state.value.settings
    if (settings != saved) settings.save(store, saved)
    saved = settings
    publish()
  }

  /** The farm found out something of a connection: where the machine is, or what to remember of it. [by]: as it was opened. */
  private fun learned(c: Connection, by: Connection?) {
    val before = state.value.settings
    _state.update { s ->
      val own = s.settings.connection(c.id)
      if (own == null || (own.address.isNotEmpty() && own.address != c.address)) s
      else {
        val more = own.copy(address = c.address, device = c.device, memory = c.memory, stored = c.stored)
        // not in the place of a password that was typed meanwhile
        val same = own.user == c.user && (own.password.isEmpty() || own.password == by?.password)
        s.copy(settings = s.settings.with(if (same) more.copy(login = c.login, password = c.password) else more))
      }
    }
    opened?.let { if (it.by == before.farm()) it.by = state.value.settings.farm() }   // the farm knows
    scope.launch { save() }
  }

  /** What of the settings is said to the farm. */
  private fun AppSettings.farm() =
    AppSettings(connections.map { it.copy(hidden = emptySet(), device = null, memory = null, login = "", stored = "") }, same, language = tr.code, alwaysOn = alwaysOn, code = code)

  // ---- the farm ----

  private class Opened(val farm: Farm, @Volatile var by: AppSettings) { var following: Job? = null }

  private val gate = Mutex()   // of the four below
  @Volatile private var opened: Opened? = null
  @Volatile private var front = false
  @Volatile private var closing = false
  private var working = 0

  /** The app's screens are there to see, or not. */
  suspend fun front(on: Boolean) {
    front = on
    if (on && opened == null) {
      save()   // what the farm gave to keep when it closed
      reload()
    }
    settle()
  }

  /** A widget may have done something meanwhile, in a process of its own. */
  private suspend fun reload() = saving.withLock {
    val settings = AppSettings.load(store)
    _state.update { it.copy(settings = settings, machines = kept(), log = Log.load(store)) }
    saved = settings
  }

  suspend fun close() {
    closing = true
    front(false)
    save()
    scope.cancel()
  }

  /** Opens, closes or opens anew, as it should be now; not while something runs. */
  private suspend fun settle() = gate.withLock {
    if (working > 0) return@withLock
    val want = state.value.settings.takeIf { !closing && (front || it.alwaysOn) }
    if (opened?.by != want?.farm()) shut()
    if (opened == null && want != null) open(want)
  }

  private fun open(settings: AppSettings): Farm {
    val o = Opened(host.open(settings) { learned(it, settings.connection(it.id)) }, settings.farm())
    opened = o
    o.following = scope.launch { follow(o.farm) }
    return o.farm
  }

  private suspend fun shut() {
    val o = opened ?: return
    o.following?.cancelAndJoin()
    o.farm.close()
    opened = null
    keep()
  }

  /** The farm stays open while [work] runs. In the background it is opened for it, with only that [connection]. */
  suspend fun <T> using(connection: Connection?, work: suspend (Farm) -> T): T {
    val farm = gate.withLock {
      val settings = state.value.settings
      (opened?.farm ?: open(if (connection == null) settings else settings.copy(connections = listOf(connection)))).also { working++ }
    }
    try {
      return work(farm)
    } finally {
      withContext(NonCancellable) {
        gate.withLock { working-- }
        settle()
      }
    }
  }

  // ---- what it says ----

  /** Asks for what is new, for as long as the farm is open. */
  private suspend fun follow(farm: Farm) {
    var machines = ""
    var sources = ""
    var animals = ""
    var animalsAt = 0L
    var event = 0L
    var tag = ""
    var later = false   // there is news of the herd, but not every second
    while (true) try {
      val about = farm.about(tag, if (tag.isEmpty()) 0 else if (later) ((animalsAt + HERD_MS - now()) / 1000 + 1).toInt().coerceIn(1, 30) else 30)
      if (about.tags.machines != machines || about.tags.sources != sources) look(farm)
      if (about.lastEvent != event) farm.events(event).let { new ->
        _state.update { s -> s.copy(events = (new.reversed() + s.events).distinctBy { it.seq }.take(EVENTS)) }
      }
      later = about.tags.animals != animals && now() - animalsAt < HERD_MS
      if (about.tags.animals != animals && !later) {
        farm.animals().let { herd -> _state.update { it.copy(animals = herd) } }
        animalsAt = now()
        animals = about.tags.animals
      }
      if (state.value.drivers.isEmpty()) farm.drivers().let { all -> _state.update { it.copy(drivers = all) } }
      machines = about.tags.machines
      sources = about.tags.sources
      event = about.lastEvent
      tag = about.tag
      _state.update { it.copy(trouble = null, needsCode = false) }
    } catch (e: FarmError) {
      if (e.error == "closed") return
      _state.update { it.copy(needsCode = e.error == "unauthorized", trouble = e.message) }
      if (e.error == "unauthorized") return   // until the settings have another code
      tag = ""
      delay(3_000)
    }
  }

  private val looking = Mutex()   // one look at a time: an older one would put back what was before a newer one

  private suspend fun look(farm: Farm) {
    looking.withLock {
      do {
        val answered = state.value.answered
        val sources = farm.sources()
        val machines = farm.machines()
        val now = _state.updateAndGet { s -> if (s.answered != answered) s else s.copy(machines = merged(machines, sources, s), sources = sources) }
      } while (now.answered != answered)
    }
    if (now() - keptAt > KEEP_MS) keep()
    publish()
  }

  /** What became of a source after line [after]; the sources of [another] Agrigate; and the log of one that is a small device.
   *  FarmError "closed" while the farm is. */
  suspend fun log(source: String, after: Long, wait: Int): SourceLog = farm().log(source, after, wait)
  suspend fun sourcesOf(another: String): List<Source> = farm().sourcesOf(another)
  suspend fun device(source: String, after: Long): DeviceLog = farm().device(source, after)
  private fun farm() = opened?.farm ?: throw FarmError("closed", "")

  /** The machines there are, and as they were last time those of a source that said nothing yet. */
  private fun merged(machines: List<Machine>, sources: List<Source>, before: FarmState): List<Machine> {
    val said = machines.flatMap { it.sources }.map { it.source } + sources.filter { it.read("machines") || it.read("presence") }.map { it.id }
    val order = before.settings.connections.map { it.id }.ifEmpty { sources.map { it.id } }
    val old = before.machines.filter { m -> m.sources.isNotEmpty() && m.sources.all { it.source in order && it.source !in said } }
    return (machines + old.map { it.copy(online = false, running = null) })
      .sortedBy { m -> m.sources.firstOrNull()?.let { order.indexOf(it.source) } ?: 0 }
  }

  private fun kept(): List<Machine> =
    store.getString(MACHINES)?.let { runCatching { json.decodeFromString<List<Machine>>(it) }.getOrNull() }.orEmpty().map { it.copy(online = false, running = null) }

  private var keptAt = 0L

  private fun keep() {
    keptAt = now()
    store.putString(MACHINES, json.encodeToString(state.value.machines))
  }

  /** The widgets show the machines as they are now. */
  private fun publish() {
    if (host.platform.hasWidgets && WidgetBridge.publish(state.value, store)) redraw()
  }

  // ---- what it is told ----

  /** Has a machine do [what] ("routes/A/button", "schedule/off", "refresh"), and says how that ended. [widget]: a widget asks. */
  suspend fun command(ref: String, what: String, widget: Boolean = false): Outcome {
    val began = now()
    _state.update { it.copy(commands = it.commands + (ref to what)) }
    val outcome = try {
      val problem = if (state.value.connection(ref)?.driver == ROBOT) host.bluetoothProblem() else null
      if (problem != null) Outcome(problem = Problem.BluetoothOff, message = said(problem)) else tell(ref, what)
    } finally {
      _state.update { it.copy(commands = it.commands - ref) }
    }
    note(ref, what, outcome, now() - began, widget)
    return outcome
  }

  /** What the farm calls a [route], "" for nothing. It is kept where the machine is reached, for everyone who asks there. */
  suspend fun name(ref: String, route: String, name: String): Outcome = tell(ref, "routes/$route/name", buildJsonObject { put("name", name) }.toString())

  private suspend fun tell(ref: String, what: String, body: String = ""): Outcome = try {
    using(state.value.connection(ref)) { farm ->
      val done = try {
        farm.command(id(ref), what, body)
      } catch (e: FarmError) {
        look(farm)   // how it is now, whatever went wrong
        if (e.error != "notFound") throw e
        meet(farm, ref)
        farm.command(id(ref), what, body)
      }
      took(done.machine)
      outcome(ref, what, done)
    }
  } catch (e: FarmError) {
    Outcome(problem = problem(e.error), message = e.message.orEmpty())
  }

  /** A farm that was opened just now hears of a machine once its source has answered. */
  private suspend fun meet(farm: Farm, ref: String) {
    if (state.value.machine(ref)?.online != true) farm.sources(wait = 20)
    look(farm)
    val source = state.value.sources.firstOrNull { it.id == sourceOf(ref) }
    source?.error?.let { throw FarmError(it, source.message.orEmpty()) }
  }

  private fun id(ref: String) = state.value.machine(ref)?.id ?: ref

  private fun took(machine: Machine) {
    _state.update { s -> s.copy(machines = s.machines.map { if (it.id == machine.id) machine else it }, answered = s.answered + 1) }
    keep()
  }

  private fun outcome(ref: String, what: String, done: Done): Outcome {
    val word = done.done.orEmpty()
    val title = what.split('/').getOrNull(1)?.let { state.value.routeTitle(ref, it) }.orEmpty()
    return Outcome(word, message = when (word) {
      "started" -> if (done.machine.driving?.schedule == true) tr.routeStartedResumes(title) else tr.routeStartedDot(title)
      "checked" -> tr.dryRunDone(title)
      "stopped" -> if (done.machine.asks != null) tr.finishLeftOpenMsg else tr.routeStoppedMsg
      "continued" -> tr.routeContinuesMsg
      "ended" -> tr.routeCancelledMsg
      "scheduleOn", "scheduleOff" -> tr.scheduleIs(word == "scheduleOn")
      "changed" -> tr.stepChanged
      "read" -> if (what == "refresh") tr.statusUpdated else tr.routesRead
      else -> ""
    })
  }

  /** Calls off what a machine is doing: what runs then ends with [Problem.Cancelled]. Not once a route started. */
  suspend fun cancel(ref: String) {
    runCatching { opened?.farm?.command(id(ref), "cancel") }
  }

  /** Reads everything again. */
  suspend fun refresh(): Outcome = try {
    val wrong = using(null) { farm ->
      var sources = farm.refresh(wait = 60)
      // a service on the internet is asked slowly
      repeat(3) { if (sources.any { s -> s.error == null && s.reads.values.any { it.updated == null && it.error == null } }) sources = farm.sources(wait = 60) }
      sources.also { look(farm) }
    }.firstOrNull { it.error != null }
    if (wrong == null) Outcome("read", message = tr.statusUpdated) else Outcome(problem = problem(wrong.error!!), message = wrong.message.orEmpty())
  } catch (e: FarmError) {
    Outcome(problem = problem(e.error), message = e.message.orEmpty())
  }

  /** The API as it is, for who asks this app over the network. */
  suspend fun call(method: String, path: String, body: String): Answer {
    if (method != "POST") return opened?.farm?.call(method, path, body) ?: refused(503, "closed", "this farm is closed")
    val began = now()
    val answer = using(null) { it.call(method, path, body) }
    val (name, what) = Regex("/api/machines/([^/?]+)/([^?]+).*").matchEntire(path)?.destructured ?: return answer
    val machine = name.decodeURLPart().let { asked -> state.value.machines.run { firstOrNull { it.id == asked } ?: singleOrNull { it.name == asked } } } ?: return answer
    val outcome = runCatching { json.decodeFromString<Done>(answer.body) }.getOrNull()?.takeIf { answer.status == 200 }?.let { outcome(state.value.ref(machine), what, it) }
      ?: runCatching { json.decodeFromString<Refused>(answer.body) }.getOrNull()?.takeIf { answer.status >= 400 }?.let { Outcome(problem = problem(it.error), message = it.message) }
    if (outcome != null) note(state.value.ref(machine), what, outcome, now() - began, false)
    return answer
  }

  // ---- the logbook ----

  private fun note(ref: String, what: String, o: Outcome, ms: Long, widget: Boolean) {
    val route = Regex("routes/(.)/(start|check|button)").matchEntire(what)?.groupValues?.get(1)
    val title = route?.let { state.value.routeTitle(ref, it) }.orEmpty()
    if (route != null && host.platform.hasWidgets) {
      WidgetBridge.report(store, ref, route, title, o, now())
      redraw()
    }
    if (o.problem == Problem.Cancelled) return   // nothing happened
    val (kind, said) = when {
      route != null -> when {
        !o.ok -> LogKind.Failed to title
        o.done == "stopped" -> LogKind.Stopped to tr.routeStoppedTitle
        o.done == "checked" -> LogKind.DryRun to title
        else -> LogKind.Route to title
      }
      what.startsWith("schedule/") -> if (o.ok) LogKind.Schedule to o.message else LogKind.Failed to tr.scheduleChangeFailed
      what == "stop" || what.startsWith("answer/") -> (if (o.ok) LogKind.Stopped else LogKind.Failed) to (if (o.ok && what != "stop") o.message else tr.routeStoppedTitle)
      else -> return
    }
    val log = Log.add(store, LogEntry(now(), kind, said, if (o.ok) "" else o.message, widget, route, ref, ms))
    _state.update { it.copy(log = log) }
  }

  fun clearLog() {
    Log.clear(store)
    _state.update { it.copy(log = emptyList()) }
  }

  companion object {
    /** The app that runs: a widget tapped meanwhile has it do the work. */
    @Volatile var current: FarmApp? = null

    private const val MACHINES = "machines"
    private const val EVENTS = 200
    private const val HERD_MS = 10_000L
    private const val KEEP_MS = 5_000L
  }
}

fun problem(error: String) = when (error) {
  "unreachable" -> Problem.NotFound
  "loginRejected", "unauthorized" -> Problem.LoginRejected
  "busy" -> Problem.Busy
  "noConfirmation" -> Problem.NoAnswer
  "cancelled" -> Problem.Cancelled
  else -> Problem.Failed
}

fun said(problem: BluetoothProblem) = when (problem) {
  BluetoothProblem.Off -> tr.btOff
  BluetoothProblem.Denied -> tr.btDenied
  BluetoothProblem.Unsupported -> tr.btUnsupported
}
