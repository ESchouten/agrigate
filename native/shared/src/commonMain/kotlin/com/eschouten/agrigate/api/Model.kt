// What the API says (api/openapi.yaml), as Kotlin: its names, and null for what is not known. Every
// field has a default and a word that is new reads as Unknown, so an answer of a later generation reads too.
package com.eschouten.agrigate.api

import kotlin.time.Instant
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.Json

val json = Json { ignoreUnknownKeys = true; coerceInputValues = true; encodeDefaults = true }

/** A moment of the API ("2026-12-21T18:30:05.250Z") in milliseconds since 1970. */
fun moment(time: String?): Long? = time?.let { runCatching { Instant.parse(it).toEpochMilliseconds() }.getOrNull() }

@Serializable
data class About(
  val service: String = "", val api: Int = 0, val name: String? = null, val version: String? = null,
  val lastEvent: Long = 0, val tags: Tags = Tags(), val tag: String = "",
)

@Serializable
data class Tags(val machines: String = "", val animals: String = "", val sources: String = "")

@Serializable
enum class MachineKind {
  @SerialName("unknown") Unknown,
  @SerialName("milkingRobot") MilkingRobot,
  @SerialName("manureRobot") ManureRobot,
  @SerialName("feedingRobot") FeedingRobot,
  @SerialName("feedingStation") FeedingStation,
  @SerialName("gate") Gate,
}

@Serializable
enum class MachineState {
  @SerialName("unknown") Unknown,
  @SerialName("idle") Idle,
  @SerialName("working") Working,
  @SerialName("cleaning") Cleaning,
  @SerialName("paused") Paused,
  @SerialName("assistance") Assistance,
  @SerialName("alarm") Alarm,
  @SerialName("emergency") Emergency,
  @SerialName("offline") Offline,
}

@Serializable
data class Machine(
  val id: String = "", val name: String = "", val kind: MachineKind = MachineKind.Unknown, val group: String? = null,
  val online: Boolean = false, val updated: String? = null,
  val state: MachineState = MachineState.Unknown, val stateRaw: String? = null, val stateSince: String? = null, val language: String? = null,
  val alarms: List<Alarm> = emptyList(), val asks: String? = null, val batteryVolt: Double? = null,
  val identifies: Boolean = false, val animal: Animal? = null, val visitSince: String? = null, val lastVisit: String? = null,
  val milking: Milking? = null, val driving: Driving? = null,
  val can: List<String> = emptyList(), val running: Running? = null, val lastCommand: Ended? = null, val sources: List<KnownBy> = emptyList(),
) {
  fun can(what: String) = what in can

  /** It is only spoken to when there is something to say, and so as it was then. */
  val onRequest get() = can("refresh")
}

@Serializable data class KnownBy(val source: String = "", val id: String = "")
@Serializable data class Milking(val kg: Double? = null, val count: Double? = null, val failed: Double? = null)
@Serializable data class Alarm(val time: String? = null, val severity: String = "", val code: String? = null, val text: String? = null)

/** A command it carries out: [done] of its [steps], and the [progress] in percent of the next one when that takes long. */
@Serializable
data class Running(val what: String = "", val steps: List<String> = emptyList(), val done: Int = 0, val progress: Double? = null, val cancellable: Boolean = false) {
  /** What it does now; null: it is about to end. */
  val step get() = steps.getOrNull(done)
}

/** How a command ended: with what was [done], or the [error]. */
@Serializable data class Ended(val what: String = "", val done: String? = null, val error: String? = null, val message: String? = null, val at: String? = null)

/** Of a machine that drives: its routes, and when it drives them by itself. */
@Serializable
data class Driving(
  val schedule: Boolean? = null, val nextRun: String? = null, val nextRunAt: String? = null, val route: String? = null, val step: Int? = null,
  val stepSince: String? = null, val stepTakes: Double? = null, val routes: List<Route> = emptyList(),
)

/** [runs]: what it consists of on the machine ("1 2 3"), once that was read. */
@Serializable data class Route(val id: String = "", val name: String? = null, val runs: String? = null)

/** A run that is over, of the machine's own [route]: how many seconds it may have been shorter or longer is its [margin]. */
@Serializable data class LoggedRun(val begin: String = "", val end: String? = null, val margin: Int? = null, val route: String? = null, val number: Int = 0)
@Serializable data class Runs(val runs: List<LoggedRun> = emptyList())

/** The machine's own routes, by their numbers. */
@Serializable data class RouteSteps(val routes: List<OwnRoute> = emptyList(), val tag: String = "")
@Serializable data class OwnRoute(val number: Int = 0, val steps: List<RouteStep> = emptyList())

/** [kind]: water, followWall, alongWall, straight, corner, charger or other. In meters and degrees. */
@Serializable
data class RouteStep(
  val type: String = "", val kind: String = "other", val side: String? = null, val distance: Double? = null, val untilBump: Boolean = false,
  val angle: Double? = null, val radius: Double? = null, val wall: Double? = null, val gyro: Double? = null, val back: Double? = null,
)

/** An animal as a machine read her ([since]), or as the herd knows her (the lists, [at], [source]). */
@Serializable
data class Animal(
  val id: String? = null, val number: String? = null, val name: String? = null, val lifeNumber: String? = null,
  val workNumber: String? = null, val responder: String? = null, val birthDate: String? = null, val group: String? = null,
  val production: String = "unknown", val reproduction: String = "unknown", val reproductionRaw: String? = null,
  val lactation: Double? = null, val daysInMilk: Double? = null, val calvingDate: String? = null,
  val pregnantDays: Double? = null, val expectedCalving: String? = null, val dryOffDate: String? = null,
  val daysSinceInsemination: Double? = null, val daysSinceHeat: Double? = null, val inseminationsThisLactation: Double? = null,
  val doNotBreedDate: String? = null,
  val since: String? = null,
  val inseminations: List<Insemination> = emptyList(), val pregnancyChecks: List<PregnancyCheck> = emptyList(), val heats: List<Heat> = emptyList(),
  val at: Place? = null, val source: String? = null,
) {
  /** What stands for her in a path of the API, and in the app. */
  val key: String get() = number ?: responder ?: lifeNumber ?: ""
}

@Serializable data class Insemination(val date: String? = null, val type: String = "unknown", val sireName: String? = null, val sireCode: String? = null)
@Serializable data class PregnancyCheck(val date: String? = null, val result: String = "unknown")
@Serializable data class Heat(val date: String? = null, val method: String = "unknown")
@Serializable data class Place(val id: String = "", val name: String = "", val kind: MachineKind = MachineKind.Unknown, val since: String? = null)

@Serializable
enum class EventKind {
  @SerialName("unknown") Unknown,
  @SerialName("identified") Identified,
  @SerialName("visitStarted") VisitStarted,
  @SerialName("visitEnded") VisitEnded,
  @SerialName("refused") Refused,
  @SerialName("state") State,
  @SerialName("alarm") Alarm,
  // in a source's log also
  @SerialName("online") Online,
  @SerialName("offline") Offline,
  @SerialName("read") Read,
  @SerialName("failed") Failed,
  @SerialName("note") Note,
}

@Serializable
data class Event(
  val seq: Long = 0, val time: String? = null, val kind: EventKind = EventKind.Unknown, val machine: Place = Place(),
  val animal: Animal? = null, val state: MachineState? = null, val alarm: Alarm? = null,
)

/** What became of a source: something that happened there, how it is ([error], [message]), or that [what] was read. */
@Serializable
data class LogLine(
  val seq: Long = 0, val time: String? = null, val kind: EventKind = EventKind.Unknown, val what: String? = null, val count: Double? = null,
  val error: String? = null, val message: String? = null, val machine: Place? = null, val animal: Animal? = null, val state: MachineState? = null, val alarm: Alarm? = null,
)

/** Of a small device itself: some of its [log], as far as [last], and the last crash, which it keeps. */
@Serializable
data class DeviceLog(val version: String = "", val uptimeMs: Long = 0, val log: String = "", val last: Long = 0, val crash: Crash? = null) {
  /** [restarted]: that is why it started the last time. */
  @Serializable data class Crash(val text: String = "", val restarted: Boolean = false)
}

/** Where it comes from; [error]: unreachable, loginRejected, unexpected; [message]: for people. [device]: a small one, with a log of its own. */
@Serializable
data class Source(
  val id: String = "", val name: String? = null, val driver: String = "", val make: String = "", val address: String? = null,
  val online: Boolean = false, val error: String? = null, val message: String? = null, val reads: Map<String, Read> = emptyMap(), val device: Boolean = false,
) {
  /** That [what] was read from it, since the farm is open. */
  fun read(what: String) = reads[what]?.updated != null
}

@Serializable data class Read(val updated: String? = null, val error: String? = null, val message: String? = null)

/** A kind of source. [login]: none, pin, token, user, userOrKey. [address]: required or optional. [machine]: what it is
 *  itself; null: a server, or a program, that may know several. */
@Serializable
data class Driver(
  val id: String = "", val name: String = "", val reads: List<String> = emptyList(), val over: String = "", val port: Int? = null,
  val address: String = "", val login: String = "none", val machine: MachineKind? = null, val bluetooth: Bluetooth? = null,
  /** A service on the internet: its one address. */
  val home: String? = null,
  /** What it may have to be told of the farm, when the service does not say so itself: customerNumber, ubn. */
  val farm: List<String> = emptyList(),
)

/** How a machine is known and spoken to over Bluetooth. */
@Serializable
data class Bluetooth(val prefix: String = "", val ble: Ble = Ble(), val classic: Classic = Classic()) {
  @Serializable data class Ble(val service: String = "", val rx: String = "", val tx: String = "")
  @Serializable data class Classic(val service: String = "")
}

/** A robot's own panel. [state]: closed, opening or open. */
@Serializable
data class Panel(
  val state: String = "closed", val screen: String? = null, val highlighted: String? = null,
  val language: String? = null, val keys: List<String> = emptyList(), val manual: Manual? = null, val charger: Charger? = null, val tag: String = "",
  val display: Display? = null,
) {
  val open get() = state == "open"

  /** As it is drawn, in the pixels of the robot's own display. */
  @Serializable data class Display(
    val width: Int = 128, val height: Int = 64, val texts: List<Text> = emptyList(), val inverted: List<Area> = emptyList(),
    val frames: List<Area> = emptyList(), val pictures: List<Picture> = emptyList(),
  ) {
    @Serializable data class Text(val x: Int, val y: Int, val text: String)
    @Serializable data class Area(val x: Int, val y: Int, val width: Int, val height: Int)
    @Serializable data class Picture(val x: Int, val y: Int, val number: Int)
  }
  @Serializable data class Manual(val left: Boolean? = null, val right: Boolean? = null, val forward: Boolean? = null)
  @Serializable data class Charger(val left: Boolean = false, val right: Boolean = false, val volt: Double? = null, val amp: Double? = null)
}

@Serializable data class Machines(val machines: List<Machine> = emptyList(), val tag: String = "")
@Serializable data class Animals(val animals: List<Animal> = emptyList(), val tag: String = "")
@Serializable data class Events(val events: List<Event> = emptyList(), val last: Long = 0)
@Serializable data class SourceLog(val entries: List<LogLine> = emptyList(), val last: Long = 0)
@Serializable data class Sources(val sources: List<Source> = emptyList(), val tag: String = "")
@Serializable data class Drivers(val drivers: List<Driver> = emptyList())
@Serializable data class Done(val done: String? = null, val machine: Machine = Machine())
@Serializable data class Refused(val error: String = "", val message: String = "")
