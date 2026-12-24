// What the app remembers: its connections, a few choices. Immutable: FarmApp.change() makes the next one,
// so a screen never sees half a change.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.texts.tr
import kotlin.random.Random
import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import kotlinx.serialization.Transient
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.decodeFromJsonElement
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonArray
import kotlinx.serialization.json.putJsonObject
import kotlinx.serialization.json.add
import kotlinx.serialization.json.addJsonObject

/** The driver of a manure robot over Bluetooth, and of another Agrigate (GET /api/drivers has them all). */
const val ROBOT = "discovery"
const val ANOTHER = "agrigate"

/** The routes of a manure robot. */
val ROUTES = listOf("A", "B", "C", "D")

/** Whose machine it is: an id in the API is that of a source that is this machine itself, or begins with that of one that knows it. */
fun sourceOf(machine: String) = machine.substringBefore('.')

/** One source of the farm, as core/agrigate.h has it. */
@Serializable
data class Connection(
  val id: String,   // its source's in the API, and its machines' begin with it; the widgets refer to it
  val driver: String = ROBOT,
  val address: String = "",
  val user: String = "",
  @Transient val password: String = "",   // kept as a secret
  val name: String = "",
  /** Only these of what its driver can tell ("machines", "animals", "presence"); empty: everything. */
  val read: Set<String> = emptySet(),
  /** What the farm calls its machine's routes, and those this app does not show. */
  val routes: Map<String, String> = emptyMap(),
  val hidden: Set<String> = emptySet(),
  val device: Device? = null,
  /** What its driver wants to know the next time. */
  val memory: JsonObject? = null,
)

/** On a computer: the farm's machines are shown in Home Assistant, by way of its MQTT broker. */
@Serializable
data class Broker(
  val on: Boolean = false,
  val address: String = "",
  val user: String = "",
  @Transient val password: String = "",   // kept as a secret
  /** What this farm is called there. It never changes: Home Assistant knows the machines by it. */
  val id: String = "",
) {
  companion object {
    fun newId() = "agrigate-" + hex()
  }
}

private fun hex() = Random.nextInt(0x10000).toString(16).padStart(4, '0')

@Serializable
data class AppSettings(
  val connections: List<Connection> = emptyList(),
  /** Machines that two connections know, by their ids in the API: the first is the second. */
  val same: Map<String, String> = emptyMap(),
  val onboarded: Boolean = false,
  val widgetTipSeen: Boolean = false,
  val language: String = "",   // "" = as the phone, or "nl" / "en"
  /** On a computer: the farm stays open without a window, the app starts when the user signs in and updates by itself. */
  val alwaysOn: Boolean = false,
  /** On a computer: serve the web page and the API on [port], to who knows the [code]; without a code only to
   *  this computer's own programs. The web page: the code it was given. */
  val serving: Boolean = false,
  @SerialName("apiPort") val port: Int = PORT,
  @Transient val code: String = "",
  val homeAssistant: Broker = Broker(),
) {
  fun connection(id: String) = connections.firstOrNull { it.id == id }

  /** Begins with an access code: without one only this computer's own programs would get in. */
  fun serve(on: Boolean) = if (on == serving) this else copy(serving = on, code = code.ifEmpty { newCode() })

  /** For another connection: "t4c-1a2b", never that of one that was removed. */
  fun newId(driver: String) = generateSequence { "$driver-" + hex() }.first { connection(it) == null }

  fun with(c: Connection) = copy(connections = if (connection(c.id) == null) connections + c else connections.map { if (it.id == c.id) c else it })

  /** [machine] is [other], that another connection knows; null: it is not. */
  fun joined(machine: String, other: String?) = copy(same = if (other == null) same - machine else same + (machine to other))

  fun without(id: String) =
    copy(connections = connections.filter { it.id != id }, same = same.filter { (one, other) -> sourceOf(one) != id && sourceOf(other) != id })

  /** For agrigate_open. A robot over Bluetooth takes one at a time: only an app that is always on asks it how it
   *  is now and then (its driver: every 15 minutes), any other only speaks to it when somebody wants something. */
  fun core(version: String): String = buildJsonObject {
    put("version", version)
    put("language", tr.code)
    put("refreshSeconds", 60)
    putJsonArray("sources") {
      for (c in connections) addJsonObject {
        put("id", c.id)
        put("driver", c.driver)
        put("address", c.address)
        put("user", c.user)
        put("password", c.password)
        put("name", c.name)
        putJsonObject("routes") { c.routes.forEach { (route, name) -> put(route, name) } }
        if (c.read.isNotEmpty()) putJsonArray("read") { c.read.forEach { add(it) } }
        if (c.driver == ROBOT && !alwaysOn) put("refreshSeconds", 0)
        c.memory?.let { put("memory", it) }
      }
    }
    putJsonObject("same") { same.forEach { (one, other) -> put(one, other) } }
  }.toString()

  /** Saves it; of the secrets only those that [before] had otherwise. */
  fun save(store: Store, before: AppSettings = AppSettings()) {
    for (c in connections) if (before.connection(c.id)?.password.orEmpty() != c.password) store.putSecret(secret(c.id), c.password.ifEmpty { null })
    for (c in before.connections) if (connection(c.id) == null) store.putSecret(secret(c.id), null)
    if (code != before.code) store.putSecret(CODE, code.ifEmpty { null })
    if (homeAssistant.password != before.homeAssistant.password) store.putSecret(HOME_ASSISTANT, homeAssistant.password.ifEmpty { null })
    store.putString(KEY, json.encodeToString(this))
  }

  companion object {
    /** Where a computer shares its farm, unless it is told otherwise. */
    const val PORT = 8099
    private const val KEY = "settings"
    private const val CODE = "code"
    private const val HOME_ASSISTANT = "homeAssistant"
    private fun secret(id: String) = "pin.$id"

    /** An access code to begin with: short enough to type on a phone. */
    fun newCode() = Random.nextInt(100_000, 1_000_000).toString()

    fun load(store: Store): AppSettings {
      val saved = store.getString(KEY)?.let { runCatching { decoded(it) }.getOrNull() }
        ?: return before(store)?.also { it.save(store) } ?: AppSettings()
      return saved.copy(
        connections = saved.connections.map { it.copy(password = store.getSecret(secret(it.id)).orEmpty()) }, code = store.getSecret(CODE).orEmpty(),
        homeAssistant = saved.homeAssistant.copy(password = store.getSecret(HOME_ASSISTANT).orEmpty()),
      )
    }

    /** Up to 2.0.274 the port was kept as "port". */
    private fun decoded(text: String): AppSettings {
      val kept = json.parseToJsonElement(text).jsonObject
      val settings = json.decodeFromJsonElement<AppSettings>(kept)
      return kept["port"]?.let { settings.copy(port = it.jsonPrimitive.int).from8080() } ?: settings
    }

    /** Up to 2.0.274 a computer shared its farm at 8080, unless it was told otherwise. Now that is [PORT]: here, and at
     *  the computers this app knows. Once, so that who wants 8080 can still choose it. */
    private fun AppSettings.from8080() = copy(
      port = if (port == 8080) PORT else port,
      connections = connections.map { if (it.driver == ANOTHER) it.copy(address = it.address.replace(Regex(":8080/?$"), ":$PORT")) else it },
    )

    /** What Agrigate Clean kept (up to 1.6), a list of robots and flags of their own. */
    private fun before(store: Store): AppSettings? {
      val robots = store.getString("robots")?.let { runCatching { json.decodeFromString<List<OldRobot>>(it) }.getOrNull() } ?: return null
      val known = robots.filter { it.robotId != null || it.via.isNotEmpty() }
      val connections = known.map { it.connection(store.getSecret(secret(it.uid)).orEmpty()) }
      val active = store.getString("activeRobot")
      return AppSettings(
        connections = connections.sortedByDescending { it.id == active },
        onboarded = store.getString("onboarded") == "true",
        widgetTipSeen = store.getString("widgetTipSeen") == "true",
        language = store.getString("language").orEmpty(),
        serving = store.getString("api.on") == "true",
        port = store.getString("api.port")?.toIntOrNull() ?: PORT,
        code = connections.maxByOrNull { it.id == active }?.password.orEmpty().ifEmpty { newCode() },   // who knew the robot's PIN gets in as before
      ).from8080()
    }
  }
}

@Serializable
private data class OldRobot(
  val uid: String = "", val robotId: String? = null, val link: String = "", val robotName: String = "", val label: String = "", val via: String = "",
  val routes: String = "ABCD", val routeNames: Map<String, String> = emptyMap(), val routeParts: Map<String, String> = emptyMap(),
  val extra: Map<String, String> = emptyMap(), val snapshot: Snapshot? = null,
) {
  @Serializable data class Snapshot(val at: Long = 0, @SerialName("planning") val schedule: Boolean? = null, @SerialName("nextRide") val nextRun: String = "", val batteryMv: Int? = null)

  fun connection(password: String) = Connection(
    id = uid, driver = if (via.isEmpty()) ROBOT else ANOTHER, address = via.replace("agrigate-clean", "agrigate").ifEmpty { robotId.orEmpty() }, password = password,
    name = label.trim().ifEmpty { robotName }, routes = routeNames, hidden = ROUTES.filter { it !in routes }.toSet(),
    device = if (via.isEmpty()) Device(robotName, when (link) { "ble-serial" -> "ble"; "bt-serial" -> "classic"; else -> "" }) else null,
    memory = if (via.isEmpty()) memory() else null,
  )

  /** As the driver keeps it now (drivers/discovery/src/Discovery.cpp, remember()). */
  private fun memory(): JsonObject {
    val kept = extra["memory"]?.let { runCatching { json.parseToJsonElement(it) as JsonObject }.getOrNull() }.orEmpty()
    return buildJsonObject {
      putJsonObject("lasting") {
        put("images", kept["image"] ?: JsonPrimitive(extra["imageVersion"]))
        putJsonObject("runs") { routeParts.forEach { (route, runs) -> put(route, runs) } }
      }
      kept["owedPlanning"]?.let { schedule ->
        putJsonObject("owed") {
          put("schedule", schedule)
          put("at", kept["owedAt"] ?: JsonPrimitive(0))
        }
      }
      snapshot?.let { s ->
        putJsonObject("seen") {
          put("schedule", s.schedule)
          put("nextRun", s.nextRun)
          put("batteryVolt", s.batteryMv?.let { it / 1000.0 })
          put("at", s.at)
        }
      }
    }
  }
}
