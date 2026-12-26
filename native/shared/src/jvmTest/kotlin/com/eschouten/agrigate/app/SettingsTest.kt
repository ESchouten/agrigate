package com.eschouten.agrigate.app

import com.eschouten.agrigate.host.Device
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject

class SettingsTest {
  private val robot = Connection("abcd1234", address = "00:12:FF:51:4D:00", password = "4321")

  @Test fun aPasswordGoesToTheSecretsNotTheSettings() {
    val store = MemoryStore()
    val settings = AppSettings(listOf(robot), code = "246810", homeAssistant = Broker(true, "homeassistant.local", "agrigate", "geheim", Broker.newId()))
    settings.save(store)
    assertFalse(listOf("4321", "246810", "geheim").any { it in store.getString("settings")!! })
    assertEquals("4321", store.getSecret("pin.abcd1234"))
    assertEquals(settings, AppSettings.load(store))
  }

  @Test fun aConnectionThatIsRemovedLosesItsPassword() {
    val store = MemoryStore()
    val both = AppSettings(listOf(robot, Connection("other", ANOTHER, "barn.local", password = "9999")))
    both.save(store)
    val one = both.copy(connections = listOf(robot))
    one.save(store, both)
    assertNull(store.getSecret("pin.other"))
    assertEquals("4321", store.getSecret("pin.abcd1234"))
    assertEquals(one, AppSettings.load(store))
  }

  @Test fun whatASourceGaveToKeep() {
    val store = MemoryStore()
    val crv = Connection("one", "crv", user = "boer@example.com", login = "een token", stored = "{\"animals\":[]}", farm = mapOf("ubn" to "0000000"))
    val both = AppSettings(listOf(crv, crv.copy(id = "two", login = "nog een token", stored = "{\"round\":null}")))
    both.save(store)
    assertFalse("token" in store.getString("settings")!!)
    assertEquals(listOf("{\"animals\":[]}", "{\"round\":null}"), listOf("crv/herd.json", "crv/herd-2.json").map { store.getFile(it) })
    assertEquals(both, AppSettings.load(store))
    val source = Json.parseToJsonElement(both.core("2.0")).jsonObject.getValue("sources").jsonArray.first().jsonObject
    assertEquals(Json.parseToJsonElement("""{"login": "een token", "stored": {"animals": []}, "farm": {"ubn": "0000000"}}"""), JsonObject(source.filterKeys { it in setOf("login", "stored", "farm") }))
    // another password: the login is no longer good; the first that goes: its file is the other's now
    assertEquals("" to "nieuw", crv.withPassword("nieuw").run { login to password })
    both.without("one").save(store, both)
    assertNull(store.getSecret("login.one"))
    assertEquals(listOf("{\"round\":null}", null), listOf("crv/herd.json", "crv/herd-2.json").map { store.getFile(it) })
    assertEquals(both.without("one"), AppSettings.load(store))
  }

  @Test fun aConnectionThatGoesTakesWhatItsMachinesWereAlong() {
    val farm = AppSettings(listOf(Connection("server", "t4c"), Connection("box", "astronaut"), Connection("other", "astronaut")))
      .joined("box", "server.101").joined("other", "server.10.4")
    assertEquals(Json.parseToJsonElement("""{"box": "server.101", "other": "server.10.4"}"""), Json.parseToJsonElement(farm.core("2.0")).jsonObject["same"])
    assertEquals(mapOf("other" to "server.10.4"), farm.without("box").same)
    assertEquals(emptyMap(), farm.without("server").same)
    assertEquals(mapOf("box" to "server.101"), farm.joined("other", null).same)
  }

  @Test fun nothingKeptIsANewApp() = assertEquals(AppSettings(), AppSettings.load(MemoryStore()))
}
