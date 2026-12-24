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
import kotlinx.serialization.json.buildJsonObject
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
  /** What its driver has to be told of the farm, when the service does not say so itself ([com.eschouten.agrigate.api.Driver.farm]). */
  val farm: Map<String, String> = emptyMap(),
  /** What the source gave in the place of the password, that is then forgotten. A secret too. */
  @Transient val login: String = "",
  /** What was read of it (JSON), to be there at once the next time. Kept as a file. */
  @Transient val stored: String = "",
) {
  /** Another password: what was given for the one before is of no use any more. */
  fun withPassword(text: String) = copy(password = text, login = "")
}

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
        if (c.farm.isNotEmpty()) putJsonObject("farm") { c.farm.forEach { (what, value) -> put(what, value) } }
        if (c.login.isNotEmpty()) put("login", c.login)
        if (c.stored.isNotEmpty()) runCatching { json.parseToJsonElement(c.stored) }.onSuccess { put("stored", it) }
      }
    }
    putJsonObject("same") { same.forEach { (one, other) -> put(one, other) } }
  }.toString()

  /** Saves it; of the secrets only those that [before] had otherwise. */
  fun save(store: Store, before: AppSettings = AppSettings()) {
    for (id in (connections + before.connections).map { it.id }.distinct()) {
      val (now, old) = connection(id) to before.connection(id)
      if (now?.password.orEmpty() != old?.password.orEmpty()) store.putSecret(secret(id), now?.password?.ifEmpty { null })
      if (now?.login.orEmpty() != old?.login.orEmpty()) store.putSecret(login(id), now?.login?.ifEmpty { null })
    }
    val (files, there) = files() to before.files()
    for (name in files.keys + there.keys) if (files[name].orEmpty() != there[name].orEmpty()) store.putFile(name, files[name]?.ifEmpty { null })
    if (code != before.code) store.putSecret(CODE, code.ifEmpty { null })
    if (homeAssistant.password != before.homeAssistant.password) store.putSecret(HOME_ASSISTANT, homeAssistant.password.ifEmpty { null })
    store.putString(KEY, json.encodeToString(this))
  }

  /** What was read of the connections, by the name of its file. */
  private fun files() = fileNames(connections).entries.associate { (id, name) -> name to connection(id)?.stored.orEmpty() }

  companion object {
    /** Where a computer shares its farm, unless it is told otherwise. */
    const val PORT = 8099
    private const val KEY = "settings"
    private const val CODE = "code"
    private const val HOME_ASSISTANT = "homeAssistant"
    private fun secret(id: String) = "pin.$id"
    private fun login(id: String) = "login.$id"

    /** By the connection's id: "crv/herd.json", and "crv/herd-2.json" of a second one with that driver. */
    fun fileNames(connections: List<Connection>): Map<String, String> =
      connections.groupBy { it.driver }.flatMap { (driver, all) -> all.mapIndexed { i, c -> c.id to "$driver/herd${if (i == 0) "" else "-${i + 1}"}.json" } }.toMap()

    /** An access code to begin with: short enough to type on a phone. */
    fun newCode() = Random.nextInt(100_000, 1_000_000).toString()

    fun load(store: Store): AppSettings {
      val saved = store.getString(KEY)?.let { runCatching { json.decodeFromString<AppSettings>(it) }.getOrNull() } ?: return AppSettings()
      val files = fileNames(saved.connections)
      return saved.copy(
        connections = saved.connections.map {
          it.copy(password = store.getSecret(secret(it.id)).orEmpty(), login = store.getSecret(login(it.id)).orEmpty(), stored = store.getFile(files.getValue(it.id)).orEmpty())
        },
        code = store.getSecret(CODE).orEmpty(),
        homeAssistant = saved.homeAssistant.copy(password = store.getSecret(HOME_ASSISTANT).orEmpty()),
      )
    }
  }
}
