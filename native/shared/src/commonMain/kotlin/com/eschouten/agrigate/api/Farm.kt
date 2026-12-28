// A farm behind the API (api/openapi.yaml), the same wherever it is answered: by the core on this
// device (host/CoreFarm), by another computer (HttpFarm), or made up (host/DemoFarm).
package com.eschouten.agrigate.api

import io.ktor.http.encodeURLParameter
import io.ktor.http.encodeURLPath
import io.ktor.http.encodeURLPathPart

class Answer(val status: Int, val body: String)

interface Farm {
  /** [path] with its query: "/api/events?after=12&wait=30". Never throws: what goes wrong is an answer too. */
  suspend fun call(method: String, path: String, body: String = ""): Answer

  /** Lets go of every machine; calls that wait end. */
  suspend fun close() {}
}

/** The API refused: [error] is its word for it ("busy", "loginRejected"), the message is for people. */
class FarmError(val error: String, message: String) : Exception(message)

fun refused(status: Int, error: String, message: String) = Answer(status, json.encodeToString(Refused(error, message)))

suspend inline fun <reified T> Farm.ask(method: String, path: String, body: String = ""): T {
  val answer = call(method, path, body)
  if (answer.status == 200 || answer.status == 202) {
    runCatching { json.decodeFromString<T>(answer.body) }.onSuccess { return it }
  } else {
    runCatching { json.decodeFromString<Refused>(answer.body) }.onSuccess { throw FarmError(it.error, it.message) }
  }
  throw FarmError("unexpected", "HTTP ${answer.status}")
}

/** With the [tag] of before: as soon as it says something else, or after [wait] seconds. */
suspend fun Farm.about(tag: String, wait: Int): About = ask("GET", "/api?wait=$wait&tag=${tag.encodeURLParameter()}")
suspend fun Farm.machines(): List<Machine> = ask<Machines>("GET", "/api/machines").machines
suspend fun Farm.animals(): List<Animal> = ask<Animals>("GET", "/api/animals").animals
suspend fun Farm.events(after: Long): List<Event> = ask<Events>("GET", "/api/events?after=$after").events
suspend fun Farm.sources(wait: Int = 0): List<Source> = ask<Sources>("GET", "/api/sources?wait=$wait").sources
/** [of]: "vc3", or "barn/sources/vc3" for one of another Agrigate, which is the source "barn" here. */
suspend fun Farm.log(of: String, after: Long, wait: Int): SourceLog = ask("GET", "/api/sources/${of.encodeURLPath()}/log?after=$after&wait=$wait")
/** Those of another Agrigate. */
suspend fun Farm.sourcesOf(another: String): List<Source> = ask<Sources>("GET", "/api/sources/${another.encodeURLPath()}/sources").sources
/** What became of another Agrigate that is a small device, after [after] in its log. */
suspend fun Farm.device(of: String, after: Long): DeviceLog = ask("GET", "/api/sources/${of.encodeURLPath()}/device?after=$after")
suspend fun Farm.drivers(): List<Driver> = ask<Drivers>("GET", "/api/drivers").drivers
suspend fun Farm.refresh(wait: Int): List<Source> = ask<Sources>("POST", "/api/refresh?wait=$wait").sources

/** Tells a machine [what]: "routes/A/start", "schedule/off", some with a [body]. Answers when that is done. */
suspend fun Farm.command(machine: String, what: String, body: String = ""): Done = ask("POST", "/api/machines/${machine.encodeURLPathPart()}/$what", body)
suspend fun Farm.routeSteps(machine: String, tag: String, wait: Int): RouteSteps =
  ask("GET", "/api/machines/${machine.encodeURLPathPart()}/routes/steps?wait=$wait&tag=${tag.encodeURLParameter()}")
/** Those that began at [from] or later, and before [to]. */
suspend fun Farm.runs(machine: String, from: String, to: String): List<LoggedRun> =
  ask<Runs>("GET", "/api/machines/${machine.encodeURLPathPart()}/runs?from=${from.encodeURLParameter()}&to=${to.encodeURLParameter()}").runs
suspend fun Farm.panel(machine: String, tag: String, wait: Int): Panel =
  ask("GET", "/api/machines/${machine.encodeURLPathPart()}/panel?wait=$wait&tag=${tag.encodeURLParameter()}")
