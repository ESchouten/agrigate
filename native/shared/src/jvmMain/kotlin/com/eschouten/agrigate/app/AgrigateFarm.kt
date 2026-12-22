// Agrigate Farm was a program of its own, until 2.0, for a Windows computer that is always on. This app takes its place:
// its sources, its access code and its port, and then takes it off the computer. (Its last version installs this app:
// tools/last_farm.py.)
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.host.ThisComputer
import java.io.File
import java.nio.file.Files
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

object AgrigateFarm {
  /** Takes over what there is in [roaming] and [local], Windows' folders for a user's programs; into [store]. */
  fun moveIn(store: Store, roaming: File? = System.getenv("APPDATA")?.let(::File), local: File? = System.getenv("LOCALAPPDATA")?.let(::File)) {
    val file = File(roaming ?: return, "Agrigate Farm/farm_server.json")
    if (!file.isFile) return
    val farm = runCatching { json.parseToJsonElement(file.readText().removePrefix("\uFEFF")).jsonObject }.getOrElse { return println("${file.name}: $it") }
    val before = AppSettings.load(store)
    before.withFarm(farm).save(store, before)
    Files.move(file.toPath(), File(file.parentFile, "farm_server.moved.json").toPath(), REPLACE_EXISTING)
    println("moved in: the settings of Agrigate Farm")
    val updater = File(local, "AgrigateFarm/Update.exe")
    if (updater.isFile) runCatching { ThisComputer.run(updater.path, "--uninstall", "--silent") }
    ThisComputer.notAtSignIn("Agrigate Farm")
  }

  internal fun AppSettings.withFarm(farm: JsonObject): AppSettings {
    val sources = farm["sources"]?.takeIf { it != JsonNull }?.jsonArray.orEmpty().map { connection(it.jsonObject) }
    val new = sources.filter { s -> connections.none { it.driver == s.driver && it.address == s.address } }
      .groupBy { it.driver }.flatMap { (driver, all) -> all.mapIndexed { i, s -> s.copy(id = if (i == 0) driver else "$driver-${i + 1}") } }   // as the core calls them
    val more = copy(connections = connections + new, onboarded = onboarded || new.isNotEmpty(), alwaysOn = true)
    return if (serving) more else more.copy(serving = true, port = farm.text("listen").substringAfterLast(':').toIntOrNull() ?: 8099, code = farm.text("token"))
  }

  private fun connection(source: JsonObject) = Connection(
    id = "", driver = source.text("driver"), address = source.text("address"), user = source.text("user"), password = source.text("password"), name = source.text("name"),
    read = (source["read"] ?: source["contracts"])?.takeIf { it != JsonNull }?.jsonArray.orEmpty().map { WORDS[it.word()] ?: it.word() }.toSet(),
    routes = source["routes"]?.takeIf { it != JsonNull }?.jsonObject.orEmpty().mapValues { it.value.word() },
  )

  /** What is read of a source, as its first settings called it. */
  private val WORDS = mapOf("milk" to "machines", "cow" to "animals", "identity" to "presence")

  private fun JsonElement.word() = jsonPrimitive.content
  private fun JsonObject.text(key: String) = this[key]?.takeIf { it != JsonNull }?.word().orEmpty()
}
