package com.eschouten.agrigate.app

import com.eschouten.agrigate.host.Device
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNull
import kotlin.test.assertTrue
import kotlinx.serialization.json.Json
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

  /** What Agrigate Clean 1.6 kept: nothing is asked again after the update. */
  @Test fun takesWhatAgrigateCleanKept() {
    val store = MemoryStore(mapOf(
      "robots" to """[
        {"uid":"aa","robotId":"00:12:FF:51:4D:00","link":"bt-serial","robotName":"schouten","label":"Stal 1","routes":"ABC","routeNames":{"A":"Voergang"},"routeParts":{"A":"1 2"},
         "extra":{"memory":"{\"image\":\"444953303031385434\",\"owedPlanning\":true,\"owedAt\":1794471130000}"},"snapshot":{"at":1794471120000,"planning":true,"nextRide":"21:00:00","batteryMv":13500}},
        {"uid":"bb","via":"agrigate-clean-1a2b.local","routes":"ABCD"},
        {"uid":"cc"}]""",
      "activeRobot" to "bb", "onboarded" to "true", "language" to "nl", "api.on" to "true", "api.port" to "8090",
    )).apply { putSecret("pin.aa", "4321"); putSecret("pin.bb", "1111") }
    val s = AppSettings.load(store)
    assertEquals(listOf("bb", "aa"), s.connections.map { it.id })   // the one in use first; the one that was never found is gone
    val (far, near) = s.connections
    assertEquals(Triple(ANOTHER, "agrigate-1a2b.local", "1111"), Triple(far.driver, far.address, far.password))
    assertEquals(Triple(ROBOT, "00:12:FF:51:4D:00", "4321"), Triple(near.driver, near.address, near.password))
    assertEquals("Stal 1", near.name)
    assertEquals(Device("schouten", "classic"), near.device)
    assertEquals(mapOf("A" to "Voergang"), near.routes)
    assertEquals(setOf("D"), near.hidden)
    assertEquals(
      Json.parseToJsonElement("""{"lasting":{"images":"444953303031385434","runs":{"A":"1 2"}},"owed":{"schedule":true,"at":1794471130000},"seen":{"schedule":true,"nextRun":"21:00:00","batteryVolt":13.5,"at":1794471120000}}""").jsonObject,
      near.memory,
    )
    assertTrue(s.onboarded && s.serving)
    assertEquals(8090 to "1111", s.port to s.code)   // who had the PIN of the robot in use gets in as before
    assertEquals(s, AppSettings.load(store))   // kept in the new way
  }

  /** It was shared at 8080 up to 2.0.274, by computers and to the phones that know them. */
  @Test fun aFarmMovesFrom8080Once() {
    fun kept(port: Int) = MemoryStore(mapOf("settings" to """{"serving":true,"port":$port,"connections":[
      {"id":"a","driver":"agrigate","address":"agrigate-1a2b.local:8080"},{"id":"b","driver":"agrigate","address":"agrigate-3c4d.local"},
      {"id":"c","driver":"t4c","address":"10.4.1.1:8080"}]}"""))
    val store = kept(8080)
    val moved = AppSettings.load(store)
    assertEquals(8099, moved.port)
    assertEquals(listOf("agrigate-1a2b.local:8099", "agrigate-3c4d.local", "10.4.1.1:8080"), moved.connections.map { it.address })
    moved.copy(port = 8080).save(store, moved)
    assertEquals(8080, AppSettings.load(store).port)   // chosen since
    assertEquals(8090, AppSettings.load(kept(8090)).port)

    val clean = AppSettings.load(MemoryStore(mapOf("robots" to """[{"uid":"a","via":"agrigate-clean-1a2b.local:8080"}]""", "api.on" to "true", "api.port" to "8080")))
    assertEquals(8099 to "agrigate-1a2b.local:8099", clean.port to clean.connections.single().address)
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
