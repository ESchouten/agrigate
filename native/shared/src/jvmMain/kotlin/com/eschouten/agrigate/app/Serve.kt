// The app without its screens, for a computer that has none: the farm of a settings file, with the API and the web page.
//   Agrigate serve farm.json
// The settings are those of core/agrigate.h, with
//   "port": 8099     where the web page and the API are
//   "homeAssistant": {"address": "homeassistant.local", "user": "", "password": ""}   shows the machines there
//   "token": ""      what lets others in; without one only this computer's own programs are answered
// What the sources give to keep is in farm.kept.json next to it, a login that is in the place of a password too; what was
// read of a service on the internet in a folder next to it (crv/herd.json).
package com.eschouten.agrigate.app

import com.eschouten.agrigate.AppVersion
import com.eschouten.agrigate.api.ApiServer
import com.eschouten.agrigate.api.HomeAssistant
import com.eschouten.agrigate.api.Source
import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.api.sources
import com.eschouten.agrigate.host.CoreFarm
import com.eschouten.agrigate.host.ThisComputer
import com.eschouten.agrigate.link.DeviceRadio
import com.eschouten.agrigate.link.Radio
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.texts.useLanguage
import com.eschouten.agrigate.ui.HOME_ASSISTANT
import java.io.File
import kotlin.system.exitProcess
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.contentOrNull
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

/** How the sources are, for a log. */
fun inWords(sources: List<Source>) = sources.joinToString("; ") { "${it.name ?: it.driver}: ${it.message ?: if (it.online) "ok" else "not read yet"}" }

class Serve(settings: JsonObject, private val kept: Store, radio: Radio = DeviceRadio) {
  private val farm: CoreFarm
  private val server: ApiServer
  private val homeAssistant: HomeAssistant?
  val port get() = server.port
  val address get() = server.served.address

  init {
    useLanguage(settings.word("language"))
    val sources = settings["sources"]?.jsonArray.orEmpty().map { it.jsonObject }
    val files = AppSettings.fileNames(sources.mapIndexed { i, s -> Connection("$i", s.word("driver")) })
    val connections = sources.mapIndexed { i, s -> connection(s, files.getValue("$i")) }
    val whole = JsonObject(settings + mapOf(
      "version" to JsonPrimitive(AppVersion.NAME), "language" to JsonPrimitive(tr.code),
      "sources" to JsonArray(sources.zip(connections) { s, c ->
        JsonObject(s + ("address" to JsonPrimitive(c.address)) + ("memory" to (c.memory ?: JsonNull)) + ("login" to JsonPrimitive(c.login)) +
          ("stored" to (runCatching { json.parseToJsonElement(c.stored) }.getOrNull() ?: JsonNull)))
      }),
    ))
    val before = connections.associateBy { it.id }.toMutableMap()
    farm = CoreFarm(whole.toString(), connections, radio, ThisComputer) { c ->
      synchronized(before) {
        val old = before.put(c.id, c)
        if (old?.login != c.login) kept.putSecret(c.id, c.login.ifEmpty { null })
        if (old?.stored != c.stored) files.getValue("${connections.indexOfFirst { it.id == c.id }}").let { kept.putFile(it, c.stored) }
        if (old != c.copy(login = old?.login.orEmpty(), stored = old?.stored.orEmpty())) kept.putString(c.id, json.encodeToString(c))
      }
    }
    server = try {
      ApiServer(settings["port"]?.jsonPrimitive?.int ?: AppSettings.PORT, settings.word("token"), call = farm::call)
    } catch (e: Exception) {
      runBlocking { farm.close() }
      throw e
    }
    homeAssistant = (settings["homeAssistant"] as? JsonObject)?.let { at ->
      val id = kept.getString("homeAssistant") ?: Broker.newId().also { kept.putString("homeAssistant", it) }
      HomeAssistant(Broker(true, at.word("address"), at.word("user"), at.word("password"), id), farm) { linked ->
        println("$HOME_ASSISTANT: ${linked.error ?: tr.homeAssistantHas(linked.machines ?: 0)}")
      }
    }
  }

  /** A source as it was the last time. */
  private fun connection(source: JsonObject, file: String): Connection {
    val key = "${source.word("driver")} ${source.word("address").ifEmpty { source.word("user") }}"
    val before = kept.getString(key)?.let { json.decodeFromString<Connection>(it) } ?: Connection(key, address = source.word("address"))
    return before.copy(login = kept.getSecret(key).orEmpty(), stored = kept.getFile(file).orEmpty())
  }

  /** Tells what becomes of the sources. */
  suspend fun follow(said: (String) -> Unit) {
    var before = ""
    while (true) {
      val now = inWords(farm.sources())
      if (now != before) said(now)
      before = now
      delay(5.seconds)
    }
  }

  /** A robot gets back what it is owed. */
  suspend fun close() {
    homeAssistant?.close()
    farm.close()
    server.close()
  }

  companion object {
    /** Until it is told to end. */
    fun run(file: File) {
      val serve = try {
        Serve(json.parseToJsonElement(file.readText()).jsonObject, FileStore(File(file.absoluteFile.parentFile, file.nameWithoutExtension + ".kept.json")))
      } catch (e: Exception) {
        System.err.println("$file: ${e.message ?: e}")
        exitProcess(1)
      }
      Runtime.getRuntime().addShutdownHook(Thread { runBlocking { withTimeoutOrNull(15.seconds) { serve.close() } } })
      println("Agrigate ${AppVersion.NAME}: ${serve.address}")
      runBlocking { serve.follow(::println) }
    }

    private fun JsonObject.word(key: String) = this[key]?.jsonPrimitive?.contentOrNull.orEmpty()
  }
}
