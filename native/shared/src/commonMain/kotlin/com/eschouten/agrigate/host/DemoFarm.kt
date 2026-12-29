// A farm that is made up, for the demo, the UI tests of both apps and the pictures: it answers the API as
// the core does, with the texts of a real robot. Two manure robots in reach over Bluetooth (PIN 4321),
// and a farm server with milking robots and a herd, at whatever address is given.
package com.eschouten.agrigate.host

import com.eschouten.agrigate.api.About
import com.eschouten.agrigate.api.Alarm
import com.eschouten.agrigate.api.Animal
import com.eschouten.agrigate.api.Animals
import com.eschouten.agrigate.api.Answer
import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.api.Done
import com.eschouten.agrigate.api.DeviceLog
import com.eschouten.agrigate.api.Driver
import com.eschouten.agrigate.api.Drivers
import com.eschouten.agrigate.api.Driving
import com.eschouten.agrigate.api.Ended
import com.eschouten.agrigate.api.Event
import com.eschouten.agrigate.api.EventKind
import com.eschouten.agrigate.api.Events
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.Insemination
import com.eschouten.agrigate.api.KnownBy
import com.eschouten.agrigate.api.LogLine
import com.eschouten.agrigate.api.LoggedRun
import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.api.MachineKind
import com.eschouten.agrigate.api.MachineState
import com.eschouten.agrigate.api.Machines
import com.eschouten.agrigate.api.Milking
import com.eschouten.agrigate.api.Panel
import com.eschouten.agrigate.api.Place
import com.eschouten.agrigate.api.OwnRoute
import com.eschouten.agrigate.api.PregnancyCheck
import com.eschouten.agrigate.api.Read
import com.eschouten.agrigate.api.Route
import com.eschouten.agrigate.api.RouteStep
import com.eschouten.agrigate.api.RouteSteps
import com.eschouten.agrigate.api.Running
import com.eschouten.agrigate.api.Runs
import com.eschouten.agrigate.api.Source
import com.eschouten.agrigate.api.SourceLog
import com.eschouten.agrigate.api.Sources
import com.eschouten.agrigate.api.Tags
import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.api.refused
import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.app.ROUTES
import com.eschouten.agrigate.texts.tr
import io.ktor.http.Url
import kotlin.time.Clock
import kotlin.time.Duration
import kotlin.time.Duration.Companion.days
import kotlin.time.Duration.Companion.hours
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlin.time.Instant
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.serialization.Serializable

/** [words] (app/AppStart.kt) say how it is there. The robots stay as they are when a farm closes. */
class DemoHost(override val platform: Platform, private val words: Map<String, String> = emptyMap()) : Host {
  val robots = FOUND.associate { it.address to DemoRobot(words) }

  override fun open(settings: AppSettings, learned: (Connection) -> Unit): Farm = DemoFarm(settings, robots, learned)

  override suspend fun find(bluetooth: Bluetooth, name: String): List<Found> {
    delay(words["scan"]?.toLongOrNull() ?: 1_200)
    return FOUND
  }

  companion object {
    const val PIN = "4321"
    val FOUND = listOf(Found("00:12:FF:51:4D:00", Device("Demo", "ble"), -48), Found("00:12:FF:51:4D:01", Device("Demo 2", "ble"), -71))
  }
}

private const val CRV = "crv"

private fun ago(time: Duration) = Instant.fromEpochSeconds((Clock.System.now() - time).epochSeconds).toString()
private fun daysAgo(days: Int) = ago(days.days).take(10)

private class DemoFarm(private val settings: AppSettings, private val robots: Map<String, DemoRobot>, private val learned: (Connection) -> Unit) : Farm {
  private val own = settings.connections.filter { it.driver == ROBOT || it.driver == ANOTHER }
  private val servers = settings.connections - own.toSet()
  private val herd = if (servers.isEmpty()) emptyList() else demoHerd(servers.first().id)
  private val milking = servers.filter { it.driver != CRV }.take(1).flatMap { demoMilking(it.id, herd) }
  private val closed = MutableStateFlow(false)
  private val started = Clock.System.now() - 47.minutes

  private fun Connection.robot() = robots[address] ?: robots.values.first()   // the Agrigate in the barn has the first one

  private fun machines() = own.map { it.robot().machine(it) } + milking
  private fun sources() = own.map { c ->
    val robot = c.robot()
    val wrong = robot.seen.value.at != null && !allowed(c)
    Source(c.id, c.name, c.driver, if (c.driver == ROBOT) "Discovery" else "Agrigate", c.address, robot.seen.value.at != null, if (wrong) "loginRejected" else null, if (wrong) tr.pinRefused else null, mapOf("machines" to Read(robot.seen.value.at)), device = c.driver == ANOTHER)
  } + servers.map { c ->
    val reads = (if (c.driver == CRV) listOf("animals") else listOf("machines", "animals")).associateWith { Read(ago(9.seconds)) }
    Source(c.id, c.name.ifEmpty { null }, c.driver, if (c.driver == CRV) "CRV" else "Lely T4C", c.address, true, reads = reads)
  }

  private fun events(): List<Event> = milking.flatMap { m ->
    listOfNotNull(
      m.alarms.firstOrNull()?.let { Event(0, it.time, EventKind.Alarm, m.place(), state = m.state, alarm = it) },
      m.animal?.let { Event(0, it.since, EventKind.Identified, m.place(), it) },
      m.visitSince?.let { Event(0, it, EventKind.VisitStarted, m.place(), m.animal) },
    )
  }.sortedBy { it.time }.mapIndexed { i, e -> e.copy(seq = i + 1L) }

  /** What became of a source: a robot was read or not, a server was gone for a moment. */
  private fun log(id: String): List<LogLine> {
    val source = sources().firstOrNull { it.id == id } ?: throw FarmError("notFound", "no source $id")
    if (servers.none { it.id == id }) return listOfNotNull(source.reads["machines"]?.updated?.let { LogLine(1, it, if (source.online && source.error == null) EventKind.Online else EventKind.Offline, error = source.error, message = source.message) })
    val gone = if (tr.code == "nl") "geen antwoord van ${source.address}" else "no answer from ${source.address}"
    val lines = listOf(
      LogLine(0, ago(184.minutes), EventKind.Online),
      LogLine(0, ago(184.minutes), EventKind.Read, "machines", milking.size.toDouble()),
      LogLine(0, ago(183.minutes), EventKind.Read, "animals", herd.size.toDouble()),
      LogLine(0, ago(52.minutes), EventKind.Offline, error = "unreachable", message = gone),
      LogLine(0, ago(49.minutes), EventKind.Online),
    )
    return (lines + events().map { LogLine(0, it.time, it.kind, machine = it.machine, animal = it.animal, state = it.state, alarm = it.alarm) }).mapIndexed { i, l -> l.copy(seq = i + 1L) }
  }

  /** Those of another Agrigate [id]: the robot in the barn. */
  private fun there(id: String): List<Source> = sources().filter { it.id == id && it.driver == ANOTHER }.map { it.copy(id = "robot", name = "Demo", driver = ROBOT, make = "Discovery", device = false) }
    .ifEmpty { throw FarmError("notFound", "$id is no other Agrigate") }

  /** It is buttons on a wall, which crashed when they had been on for a day. */
  private fun device(id: String, after: Long): DeviceLog {
    there(id)
    val crash = "in task loopTask at 0x400d8a21, exception 28 of address 0x00000010, elf 1a2b3c4d5, backtrace: 0x400d8a1e 0x400d9c42 0x4008f1d6"
    val lines = listOf(
      "(86390120) robot: routes/A/button", "(86391310) Bluetooth: connected after 1190 ms", "(86393020) robot: routes/A/button: started",
      "(412) ---- start demo, reset reason 4", "(415) crash $crash", "(2210) API: http://192.168.43.17/api", "(2214) memory, wifi: 38140 free, 31732 in one piece, once down to 37420; the least stack left, of httpd: 1480",
      "W (61003) wifi: signal is weak", "(902020) robot: refresh", "(904110) robot: refresh: read",
    )
    return DeviceLog("demo", (Clock.System.now() - started).inWholeMilliseconds, lines.drop(after.toInt()).joinToString("") { "$it\n" }, lines.size.toLong(), DeviceLog.Crash(crash, restarted = true))
  }

  private fun tag(of: List<Any>) = of.hashCode().toUInt().toString(16)
  private fun about(): About {
    val tags = Tags(tag(machines()), tag(listOf(herd.size)), tag(listOf(machines().size, sources().map { it.error })))
    return About("agrigate", 3, version = "demo", lastEvent = if (milking.isEmpty()) 0 else events().size.toLong(), tags = tags, tag = tag(listOf(tags)))
  }

  override suspend fun close() {
    closed.value = true
  }

  /** What [now] says, once it says something else than [tag] or after [wait] seconds. */
  private suspend inline fun <T> news(tag: String?, wait: Int, crossinline now: () -> T, crossinline tagOf: (T) -> String): T {
    if (tag != null) withTimeoutOrNull(wait.seconds) { while (tagOf(now()) == tag && !closed.value) delay(50) }
    return now()
  }

  override suspend fun call(method: String, path: String, body: String): Answer {
    val url = Url("http://demo$path")
    val tag = url.parameters["tag"]?.ifEmpty { null }
    val wait = url.parameters["wait"]?.toIntOrNull() ?: 0
    val parts = url.segments.drop(1)
    return try {
      when {
        method == "POST" && parts.firstOrNull() == "refresh" -> {
          for (c in own) runCatching { c.robot().run("refresh", allowed(c)) }
          ok(Sources(sources()))
        }
        parts.isEmpty() -> ok(news(tag, wait, ::about) { it.tag })
        parts == listOf("machines") -> ok(Machines(machines(), about().tags.machines))
        parts == listOf("animals") -> ok(Animals(herd, about().tags.animals))
        parts == listOf("events") -> ok(Events(events().filter { it.seq > (url.parameters["after"]?.toLongOrNull() ?: 0) }, about().lastEvent))
        parts == listOf("sources") -> ok(Sources(sources(), about().tags.sources))
        parts.size == 3 && parts[0] == "sources" && parts[2] == "sources" -> ok(Sources(there(parts[1])))
        parts.size == 3 && parts[0] == "sources" && parts[2] == "device" -> ok(device(parts[1], url.parameters["after"]?.toLongOrNull() ?: 0))
        parts.size > 2 && parts[0] == "sources" && parts.last() == "log" -> {   // one there is as the connection to it
          val after = url.parameters["after"]?.toLongOrNull() ?: 0
          withTimeoutOrNull(wait.seconds) { while (log(parts[1]).none { it.seq > after } && !closed.value) delay(50) }
          val all = log(parts[1])
          ok(SourceLog(all.filter { it.seq > after }, all.size.toLong()))
        }
        parts == listOf("drivers") -> ok(Drivers(DRIVERS))
        parts.size > 2 && parts[0] == "machines" -> {
          val c = own.firstOrNull { c -> c.machine == parts[1] || c.name == parts[1] } ?: throw FarmError("notFound", "no ${parts[1]}")
          if (c.address.isEmpty()) learned(c.copy(address = DemoHost.FOUND.first().address, device = DemoHost.FOUND.first().device))
          val what = parts.drop(2).joinToString("/")
          if (what == "panel" && method == "GET") {
            ok(news(tag, wait, { c.robot().panel() }) { it.tag })
          } else if (what == "routes/steps" && method == "GET") {
            ok(news(tag, wait, { c.robot().steps() }) { it.tag })
          } else if (what == "runs" && method == "GET") {
            ok(Runs(demoRuns().filter { it.begin >= url.parameters["from"].orEmpty() && it.begin < (url.parameters["to"] ?: "9") }))
          } else if (method != "POST") {
            throw FarmError("notFound", "nothing at $method $path")
          } else {
            ok(Done(c.robot().run(what, allowed(c), body), c.robot().machine(c)))
          }
        }
        else -> throw FarmError("notFound", "no $path")
      }
    } catch (e: FarmError) {
      refused(if (e.error == "notFound") 404 else if (e.error == "loginRejected") 502 else 409, e.error, e.message.orEmpty())
    }
  }

  private fun allowed(c: Connection) = c.driver != ROBOT || c.password == DemoHost.PIN
  private inline fun <reified T> ok(answer: T) = Answer(200, json.encodeToString(answer))
}

/** The id of its robot: a connection's own, or what the Agrigate there calls it. */
private val Connection.machine get() = if (driver == ROBOT) id else "$id.robot"
private fun Machine.place() = Place(id, name, kind)

private val DRIVERS = listOf(
  Driver(ROBOT, "Discovery", listOf("machines"), "bluetooth", null, "optional", "pin", MachineKind.ManureRobot, Bluetooth("00:12:ff")),
  Driver("t4c", "Lely T4C", listOf("machines", "animals", "presence"), "http", 6969, "required", "userOrKey"),
  Driver("fullsense", "Fullwood FULLSENSE", listOf("machines", "animals", "presence"), "http", 12080, "required", "user"),
  Driver(CRV, "CRV", listOf("animals"), "http", null, "optional", "user", home = "https://crvbedrijf.nl", farm = listOf("customerNumber", "ubn")),
  Driver("astronaut", "Lely Astronaut", listOf("presence"), "udp", 6000, "required", "none", MachineKind.MilkingRobot),
  Driver("vc3", "GEA VC3", listOf("presence"), "usbpcap", null, "optional", "none"),
  Driver(ANOTHER, "Agrigate", listOf("machines", "animals"), "http", 80, "required", "token"),
)

private fun demoHerd(source: String): List<Animal> {
  val names = listOf("Bertha 12", "Klaartje", "Anna 45", "Roza", "Truus 8", "Jikke", "Corrie 31", "Neeltje", "Dora 5", "Sientje", "Geertje 17", "Mina", "Froukje", "Saakje 3", "Wietske", "Aaltje 22", "Lies", "Hinke", "Bontje 9", "Marie")
  return names.mapIndexed { i, name ->
    val dry = i % 9 == 4
    val pregnant = dry || i % 3 == 0
    val milkDays = if (dry) null else 20.0 + i * 37 % 290
    Animal(
      id = "${i + 1}", number = "${104 + i * 13}", name = name, lifeNumber = "NL ${512340000 + i * 4711}", responder = "${2100 + i * 7}",
      birthDate = daysAgo(1100 + i * 97), group = if (dry) "4" else "1", production = if (dry) "dry" else "milking",
      reproduction = if (pregnant) "pregnant" else if (i % 3 == 1) "inseminated" else "open", lactation = 1.0 + i % 5, daysInMilk = milkDays,
      calvingDate = daysAgo(milkDays?.toInt() ?: 340), pregnantDays = if (dry) 238.0 else if (pregnant) 60.0 + i * 4 else null,
      expectedCalving = if (pregnant) daysAgo(if (dry) -42 else i * 4 - 220) else null, daysSinceInsemination = if (pregnant || i % 3 == 1) 25.0 + i * 4 else null,
      inseminationsThisLactation = if (pregnant || i % 3 == 1) 1.0 + i % 2 else 0.0,
      inseminations = if (pregnant || i % 3 == 1) listOf(Insemination(daysAgo(25 + i * 4), "ai", "Dynamo")) else emptyList(),
      pregnancyChecks = if (pregnant) listOf(PregnancyCheck(daysAgo(2 + i), "pregnant")) else emptyList(),
      at = when (i) { 0 -> Place("$source.101", "Robot 1", MachineKind.MilkingRobot, ago(4.minutes)); 5 -> Place("$source.102", "Robot 2", MachineKind.MilkingRobot, ago(11.minutes)); else -> null },
      source = source,
    )
  }
}

private fun demoMilking(source: String, herd: List<Animal>): List<Machine> {
  fun robot(id: String, name: String, state: MachineState, animal: Animal?, visit: Duration?, milking: Milking, alarms: List<Alarm> = emptyList()) = Machine(
    "$source.$id", name, MachineKind.MilkingRobot, if (tr.code == "nl") "Stal 1" else "Barn 1", true, ago(9.seconds), state, stateSince = ago(visit ?: 26.minutes), alarms = alarms, identifies = true,
    animal = animal?.copy(since = animal.at?.since ?: ago(26.minutes), at = null), visitSince = if (state == MachineState.Working) ago(visit!!) else null,
    lastVisit = if (state == MachineState.Working) null else ago(26.minutes), milking = milking, sources = listOf(KnownBy(source, id)),
  )
  return listOf(
    robot("101", "Robot 1", MachineState.Working, herd[0], 4.minutes, Milking(1812.4, 158.0, 3.0)),
    robot("102", "Robot 2", MachineState.Idle, herd[5], null, Milking(1764.0, 151.0, 2.0)),
    robot("103", "Robot 3", MachineState.Alarm, herd[11], null, Milking(1290.6, 112.0, 9.0), listOf(Alarm(ago(26.minutes), "error", "4021", if (tr.code == "nl") "Melkfilter verstopt" else "Milk filter is blocked"))),
  )
}

/** Of the last six weeks: nine a day, of which one now and then was out of reach, or was not seen at all. */
private fun demoRuns(): List<LoggedRun> {
  val hours = listOf(4, 6, 8, 10, 12, 14, 16, 18, 20)   // UTC
  val today = Instant.parse(ago(0.days).take(10) + "T00:00:00Z")
  return (42 downTo 0).flatMap { day ->
    hours.mapIndexedNotNull { i, hour ->
      val n = (42 - day) * hours.size + i
      val minutes = if (i % 3 == 2) 13 else 21 + n % 3
      val begin = today - day.days + hour.hours
      LoggedRun(begin.toString(), (begin + minutes.minutes).toString(), if (n % 23 == 5) minutes * 60 else 60, if (i % 3 == 2) "2" else "1", 100 + n)
        .takeIf { (i != 4 || day % 7 != 3) && begin + minutes.minutes < Clock.System.now() }
    }
  }
}

/** A manure robot: its panel, as copied from a real one, and what the API has it do. */
class DemoRobot(words: Map<String, String> = emptyMap()) {
  /** As it was the last time somebody was connected to it. */
  data class Seen(val at: String? = null, val schedule: Boolean? = null, val screen: String = "", val runs: Boolean = false, val steps: Boolean = false)

  private val english = (words["lang"] ?: tr.code) == "en"
  private val language = if (english) "en" else "nl"
  private val pause = words["delay"]?.toLongOrNull() ?: 250L
  private var names = words["names"]?.split(',')?.associate { it.substringBefore(':') to it.substringAfter(':').replace('+', ' ') }.orEmpty()   // of its routes
  private var schedule = words["schedule"] != "off"
  private var mode = words["mode"] ?: "home"   // home, menu, main, safety, manual, charger, driving, question, abort
  private var resume = false                   // the schedule comes back on after the route, or driving by hand
  private var route = 0
  private var drove = Clock.System.now()       // when it drove off
  private var item = 3
  private var left = false
  private var right = false
  private var forward = true
  private var chargerLeft = true
  private val one = Mutex()
  private var cancelled = false
  private var open = false
  private var held: String? = null   // a key of its panel

  val seen = MutableStateFlow(Seen())
  private val running = MutableStateFlow<Running?>(null)
  private var last: Ended? = null
  private var own = OWN      // its own routes

  fun machine(c: Connection): Machine {
    val s = seen.value
    return Machine(
      c.machine, c.name.ifEmpty { "Discovery" }, MachineKind.ManureRobot, online = s.at != null, updated = s.at,
      state = when (s.screen) { "" -> MachineState.Unknown; "driving" -> MachineState.Working; "abort" -> MachineState.Assistance; else -> MachineState.Idle },
      stateRaw = OWN[0].steps[step() - 1].type.takeIf { s.screen == "driving" }, language = language.takeIf { s.at != null },
      asks = "finishRoute".takeIf { s.screen == "abort" }, batteryVolt = 13.5.takeIf { s.at != null },
      can = listOf("refresh", "start", "stop", "schedule", "answer", "routes", "names", "panel", "manual", "steps", "change", "runs"), running = running.value, lastCommand = last, sources = listOf(KnownBy(c.id, c.machine.removePrefix("${c.id}."))),
      driving = Driving(
        s.schedule, "21:00".takeIf { s.at != null }, route = "1".takeIf { s.screen == "driving" }, step = step().takeIf { s.screen == "driving" }, stepTakes = (24 * pause / 1000.0).takeIf { s.screen == "driving" },
        routes = ROUTES.zip(RUNS) { id, runs -> Route(id, names[id]?.ifEmpty { null }, if (s.runs) runs.filter(Char::isDigit).toList().joinToString(" ") else null) },
      ),
    )
  }

  /** Of route 1: each takes as long. */
  private fun step() = (1 + (Clock.System.now() - drove).inWholeMilliseconds / (24 * pause).coerceAtLeast(1)).coerceAtMost(OWN[0].steps.size.toLong()).toInt()

  /** Its own routes, once they were read. */
  fun steps(): RouteSteps = (if (seen.value.steps) own else emptyList()).let { RouteSteps(it, it.hashCode().toString()) }

  private fun look() {
    val shows = if (mode == "home") schedule else if (mode == "driving" && resume) true else seen.value.schedule
    seen.update { it.copy(at = ago(0.seconds), schedule = shows, screen = mode) }
  }

  // ---- the API

  suspend fun run(what: String, allowed: Boolean, body: String = ""): String {
    if (what.endsWith("/name")) {
      names = names + (what.split('/')[1] to json.decodeFromString<Route>(body).name.orEmpty())
      return "named"
    }
    if (what == "cancel") {
      cancelled = true
      return "cancelling"
    }
    if (what == "panel/close") {
      cancelled = true
      open = false
      if (byHand()) backToRoutes()
      return "closed"
    }
    if (what.startsWith("panel/") && what != "panel/open") return key(what.split('/')[1], what.split('/').getOrNull(2))
    return one.withLock {
      cancelled = false
      try {
        val steps = if (open) emptyList() else listOf("connect", "logIn", "read")
        running.value = Running(what, steps + plan(what), cancellable = !what.startsWith("answer") && what != "stop")
        for (step in steps) take(step, allowed)
        look()
        val done = act(what, body)
        last = Ended(what, done, at = ago(0.seconds))
        done
      } catch (e: FarmError) {
        last = Ended(what, error = e.error, message = e.message, at = ago(0.seconds))
        throw e
      } finally {
        look()
        running.value = null
      }
    }
  }

  private suspend fun take(step: String, allowed: Boolean = true) {
    delay(pause)
    if (cancelled) throw FarmError("cancelled", tr.cancelledBody)
    if (step == "logIn" && !allowed) throw FarmError("loginRejected", tr.pinRefused)
    running.update { it?.copy(done = it.done + 1, cancellable = it.cancellable && it.steps.getOrNull(it.done + 1) != "start") }
  }

  private fun byHand() = mode == "manual" || mode == "charger"

  /** What [what] takes, once it is connected. */
  private fun plan(what: String): List<String> {
    val parts = what.split('/')
    val menu = if (schedule) listOf("scheduleOff", "menu") else listOf("menu")
    val back = if (schedule) listOf("home", "scheduleOn") else listOf("home")
    return when {
      stops(what) -> if (mode == "driving") listOf("stop") else emptyList()
      what == "schedule/on" || what == "schedule/off" -> if (schedule == (parts[1] == "on")) emptyList() else listOf(if (schedule) "scheduleOff" else "scheduleOn")
      parts[0] == "answer" -> listOf("answer")
      what == "manual/off" -> if (!byHand()) emptyList() else if (resume) listOf("home", "scheduleOn") else listOf("home")
      parts[0] == "manual" -> (if (byHand()) emptyList() else (if (mode == "abort") listOf("answer", "menu") else menu) + "manual") + (if (parts[1] == "charger") listOf("charger") else emptyList())
      what == "routes/read" -> menu + back
      what == "routes/steps/read" -> menu + "steps" + back
      what == "routes/steps/change" -> menu + "change" + "steps" + back
      parts[0] == "routes" -> menu + "select" + if (parts.last() == "check") back else listOf("start", "answer")
      else -> emptyList()
    }
  }

  private fun stops(what: String) = what == "stop" || (what.endsWith("/button") && (mode == "driving" || mode == "abort"))

  /** Takes the steps of [what], and says what was done. */
  private suspend fun act(what: String, body: String): String {
    val from = when {   // where the robot can be told so; null: anywhere
      what == "refresh" || what == "panel/open" || what == "manual/off" -> null
      stops(what) -> listOf("driving", "abort")
      what.startsWith("answer/") -> listOf("abort")
      what.startsWith("manual/") -> listOf("home", "abort", "manual", "charger")
      else -> listOf("home")
    }
    if (from != null && mode !in from) throw FarmError("busy", tr.robotBusyNothingPressed)
    for (step in plan(what)) take(step)
    return when {
      what == "refresh" -> "read"
      what == "panel/open" -> "opened".also { open = true }
      stops(what) -> "stopped".also { mode = "abort" }
      what.startsWith("schedule/") -> {
        schedule = what == "schedule/on"
        if (schedule) "scheduleOn" else "scheduleOff"
      }
      what == "answer/yes" -> "continued".also { mode = "driving" }
      what == "answer/no" -> "ended".also { ended() }
      what == "manual/off" -> {
        if (byHand()) backToRoutes()
        open = false
        "manualOff"
      }
      what.startsWith("manual/") -> {
        if (!byHand()) resume = schedule && mode == "home"
        schedule = false
        open = true
        mode = if (what == "manual/charger") "charger" else "manual"
        if (mode == "charger") "charger" else "manualOn"
      }
      what == "routes/read" -> "read".also { seen.update { it.copy(runs = true) } }
      what == "routes/steps/read" -> "read".also { seen.update { it.copy(steps = true) } }
      what == "routes/steps/change" -> "changed".also { change(json.decodeFromString<StepChange>(body)) }
      what.endsWith("/check") -> "checked"
      else -> {
        resume = schedule
        mode = "driving"
        drove = Clock.System.now()
        "started"
      }
    }
  }

  @Serializable private data class StepChange(val route: Int, val step: Int, val distance: Double)
  private fun change(c: StepChange) {
    own = own.map { r -> if (r.number != c.route) r else r.copy(steps = r.steps.mapIndexed { i, s -> if (i + 1 == c.step) s.copy(distance = c.distance) else s }) }
  }

  private fun backToRoutes() {
    mode = "home"
    schedule = resume
  }

  /** The route that was stopped is not finished. */
  private fun ended() {
    mode = "home"
    schedule = false
  }

  // ---- the panel

  fun panel(): Panel {
    if (open) look()
    val p = if (!open) Panel(if (running.value?.what in listOf("panel/open", "manual/on", "manual/charger")) "opening" else "closed", keys = KEYS) else Panel(
      "open", screen(), when (mode) { "menu" -> "${ROUTES[route]} ->  ${RUNS[route]}"; "main" -> main()[item]; else -> null }, language, KEYS,
      if (mode == "manual") Panel.Manual(left, right, forward) else null,
      if (mode == "charger") Panel.Charger(chargerLeft, !chargerLeft, 13.5, 0.1) else null, display = display(),
    )
    return p.copy(tag = p.hashCode().toUInt().toString(16))
  }

  private fun t(nl: String, en: String) = if (english) en else nl
  private fun main() = if (english) listOf("Work", "Routes", "Test", "Settings", "Alarms", "Service") else listOf("Werken", "Routes", "Testen", "Instellingen", "Alarmen", "Service")

  private fun screen() = when (mode) {
    "home" -> "20:21:19 " + (if (schedule) " ON" else "OFF") +
      t("\nVlg rit: 21:00:00\nRoute  : 01\nActie  : ------------\nActienr:     -\nRitnr  :    10\nAccu   : 13500", "\nNextRun: 21:00:00\nRoute  : 01\nAction : ------------\nAct.nr :     -\nRunnr  :    10\nBattery: 13500")
    "main" -> main().joinToString("\n")
    "menu" -> t("HANDM. ROUTE", "MANUAL ROUTE") + RUNS.mapIndexed { i, runs -> "\n${ROUTES[i]} ->  $runs" }.joinToString("") + "\nReset Save >"
    "safety" -> t("VEILIGHEIDWAARSCHUW.\nHandmatige bediening\nis alleen toegestaan\nmet zicht op het\nvoertuig. Bevestig?\nJa Nee", "SAFETY WARNING\nManual operation is\npermitted only with a\nclear overview of the\nvehicle. Confirm?\nYes No")
    "manual" -> t("HANDBEDIENING", "MANUAL CONTROL") + "\nL R"
    "charger" -> t("HANDM. LADER", "MANUAL CHARGER") + "\n13.5 V\n0.1 A\nL R"
    "question" -> t("HANDM. ROUTE\nTijdpad na rijden\nroute aanzetten?\nJa Nee", "MANUAL ROUTE\nTimepath on after\ndriving route?\nYes No")
    "abort" -> t("ROUTE GESTOPT\nRoute stop gezet:\nroute afmaken?\nHAND\nJa Pauze Nee", "ROUTE STOPPED\nRoute stopped:\nfinish route?\nHAND\nYes Pause No")
    else -> t("ROUTE->TIJDPAD\nRoute  : 1\nRitnr  : 11\nActie  : WANDVOLG_DST", "ROUTE->TIMEPATH\nRoute  : 1\nRunnr  : 11\nAction : WANDVOLG_DST")
  }

  /** [screen] as a real one draws it: its title, its rows, and the keys at the bottom. */
  private fun display(): Panel.Display {
    val lines = screen().split('\n')
    val texts = mutableListOf<Panel.Display.Text>()
    val inverted = mutableListOf<Panel.Display.Area>()
    val frames = mutableListOf<Panel.Display.Area>()
    val pictures = mutableListOf<Panel.Display.Picture>()
    fun title(text: String) = texts.add(Panel.Display.Text(maxOf(1, 64 - 3 * text.length), 3, text))
    fun bottom(vararg names: String) = names.zip(if (names.size == 2) listOf(0, 85) else listOf(0, 42, 85)).forEach { (name, x) ->
      frames += Panel.Display.Area(x, 51, 42, 12)
      texts += Panel.Display.Text(x + 21 - 3 * name.length, 54, name)
    }
    if (mode != "main") frames += listOf(Panel.Display.Area(0, 0, 127, 12), Panel.Display.Area(0, 0, 127, 63))
    when (mode) {
      "home" -> {
        texts += listOf(Panel.Display.Text(4, 3, lines[0].take(8)), Panel.Display.Text(if (schedule) 111 else 105, 3, lines[0].drop(9).trim()))
        if (schedule) inverted += Panel.Display.Area(1, 1, 126, 11)
        for ((i, line) in lines.drop(1).withIndex()) {
          val value = line.substringAfter(": ").trim()
          texts += listOf(Panel.Display.Text(4, 14 + 8 * i, line.take(if (i == 2) 7 else 8).trimEnd()), Panel.Display.Text((if (i == 2) 120 else 106) - 6 * value.length, 14 + 8 * i, value))
        }
        pictures += Panel.Display.Picture(123, 15, 70)
      }
      "main" -> {
        texts += lines.mapIndexed { i, line -> Panel.Display.Text(6, 4 + 8 * i, line) }
        inverted += Panel.Display.Area(0, 4 + 8 * item, 128, 8)
      }
      "menu" -> {
        title(lines[0])
        texts += lines.subList(1, 5).mapIndexed { i, line -> Panel.Display.Text(25, 16 + 8 * i, line) }
        inverted += Panel.Display.Area(19, 16 + 8 * route, 90, 8)
        pictures += Panel.Display.Picture(123, 15, 71)
        bottom("Reset", "Save", ">")
      }
      "manual", "charger" -> {
        title(lines[0])
        if (mode == "charger") texts += lines.subList(1, 3).mapIndexed { i, line -> Panel.Display.Text(4, 28 + 8 * i, line) }
        pictures += listOf(Panel.Display.Picture(49, 16, 13), Panel.Display.Picture(123, 15, if (mode == "manual") 72 else 73))
        if (mode == "manual") pictures += Panel.Display.Picture(58, 53, if (forward) 16 else 15)
        if (if (mode == "manual") left else chargerLeft) inverted += Panel.Display.Area(1, 52, 41, 11)
        if (if (mode == "manual") right else !chargerLeft) inverted += Panel.Display.Area(86, 52, 41, 11)
        bottom("L", "R")
      }
      else -> {
        title(lines[0])
        val asks = mode != "driving"
        texts += (if (asks) lines.drop(1).dropLast(1) else lines.drop(1)).filter { it != "HAND" }.mapIndexed { i, line -> Panel.Display.Text(4, 14 + 8 * i, line) }
        if (asks) bottom(*lines.last().split(' ').toTypedArray())
      }
    }
    return Panel.Display(texts = texts, inverted = inverted, frames = frames, pictures = pictures)
  }

  private fun key(key: String, how: String?): String {
    if (!open) throw FarmError("busy", tr.notConnected)
    val still = how == "down" && held == key
    held = key.takeIf { how == "down" }
    if (still || how == "up") return how
    when (mode) {
      "home" -> when {
        key == "startStop" -> schedule = !schedule
        key == "enter" && !schedule -> mode = "menu"
        key == "back" && !schedule -> mode = "main"
      }
      "main" -> when (key) {
        "up" -> item = maxOf(0, item - 1)
        "down" -> item = minOf(5, item + 1)
        "enter" -> if (item == 0) mode = "home"
        "back" -> mode = "home"
      }
      "menu" -> when (key) {
        "up" -> route = maxOf(0, route - 1)
        "down" -> route = minOf(3, route + 1)
        "back" -> mode = "home"
        "startStop" -> mode = "question"
        "enter" -> mode = "safety"
      }
      "safety" -> if (key == "soft1") mode = "manual" else if (key == "soft3") mode = "menu"
      "manual" -> when (key) {
        "soft1" -> left = !left
        "soft2" -> forward = !forward
        "soft3" -> right = !right
        "enter" -> mode = "charger"
        "back" -> mode = "menu"
      }
      "charger" -> when (key) {
        "soft1", "soft3" -> chargerLeft = key == "soft1"
        "back" -> mode = "manual"
      }
      "question" -> if (key == "soft1" || key == "soft3") {
        resume = key == "soft1"
        mode = "driving"
        drove = Clock.System.now()
      }
      "driving" -> if (key == "startStop") mode = "abort"
      "abort" -> if (key == "soft1") mode = "driving" else if (key == "soft3") ended()
    }
    return if (how == null) "pressed" else "down"
  }

  companion object {
    private val RUNS = listOf("1  -  -", "2  3  -", "1  2  3", "4  -  -")

    /** Its routes step by step, in a barn that is made up: two alleys of 32 m with a passage. */
    private val WATER = RouteStep("WATERVULLEN", "water", "left", 0.0, back = 0.5)
    private val HOME = RouteStep("LADER_DRIVE", "charger")
    private fun follow(side: String, meters: Double, bump: Boolean = false) = RouteStep(if (bump) "WANDVOLG_END" else "WANDVOLG_DST", "followWall", side, meters, bump)
    private fun straight(meters: Double) = RouteStep("RECHTUIT_DST", "straight", distance = meters, gyro = 0.0)
    private fun corner(degrees: Double) = RouteStep("HOEK", "corner", angle = degrees, radius = 0.0)
    val OWN = listOf(
      OwnRoute(1, listOf(WATER, follow("left", 32.0, bump = true), corner(90.0), follow("left", 8.0, bump = true), corner(90.0), follow("left", 31.5), corner(90.0), straight(8.0), corner(90.0), HOME)),
      OwnRoute(2, listOf(WATER, corner(45.0), straight(1.7), corner(-45.0), RouteStep("ULTRA_L_DST", "alongWall", "left", 28.0, wall = 1.65), corner(90.0), straight(1.2), corner(90.0), follow("left", 28.7), corner(90.0), straight(2.4), corner(90.0), HOME)),
      OwnRoute(3, listOf(WATER, follow("left", 14.0), corner(90.0), straight(5.6), corner(90.0), follow("right", 13.5), corner(90.0), straight(5.6), corner(90.0), HOME)),
      OwnRoute(4, listOf(WATER, follow("left", 6.0), corner(180.0), straight(5.5), corner(180.0), HOME)),
    )
    private val KEYS = listOf("soft1", "soft2", "soft3", "up", "startStop", "back", "down", "prog", "enter")
  }
}
