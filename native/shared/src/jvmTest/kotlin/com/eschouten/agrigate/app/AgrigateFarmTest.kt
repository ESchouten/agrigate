// The app in the place of Agrigate Farm, and one app at a time.
package com.eschouten.agrigate.app

import java.io.File
import java.nio.file.Files
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class AgrigateFarmTest {
  private val folder = Files.createTempDirectory("farm").toFile()
  private val file = File(folder, "Agrigate Farm/farm_server.json").apply { parentFile.mkdirs() }

  private fun movedIn(farm: String, before: AppSettings = AppSettings()): AppSettings {
    file.writeText(farm)
    val store = MemoryStore().also { before.save(it) }
    AgrigateFarm.moveIn(store, folder, folder)
    return AppSettings.load(store)
  }

  @Test fun itsSettingsMoveIn() {
    val s = movedIn("\uFEFF" + """{"token": "geheim", "listen": "0.0.0.0:8099", "sources": [
      {"driver": "vc3", "address": ""},
      {"driver": "t4c", "address": "10.4.1.1", "user": "", "password": "key", "contracts": ["milk", "cow"]},
      {"driver": "astronaut", "address": "10.4.1.101", "name": "Robot 1", "read": ["presence"]},
      {"driver": "astronaut", "address": "10.4.1.102"}]}""")
    assertTrue(s.alwaysOn && s.serving && s.onboarded)
    assertEquals(8099 to "geheim", s.port to s.code)
    val (gate, server, robot) = s.connections
    assertEquals(listOf("vc3", "t4c", "astronaut", "astronaut-2"), s.connections.map { it.id })
    assertEquals("vc3", gate.driver)
    assertEquals(Triple("10.4.1.1", "key", setOf("machines", "animals")), Triple(server.address, server.password, server.read))
    assertEquals("Robot 1" to setOf("presence"), robot.name to robot.read)
    assertTrue(""""read":["machines","animals"]""" in s.core("2.0"))
    assertFalse(file.exists())
    assertTrue(File(file.parentFile, "farm_server.moved.json").exists())
  }

  /** What this app had stays, also how others reach it; without an access code only this computer did. */
  @Test fun nextToWhatIsThere() {
    val robot = Connection("robot", address = "00:12:FF:51:4D:00", password = "4321")
    val shared = AppSettings(listOf(robot), onboarded = true, serving = true, port = 8080, code = "246810")
    val farm = """{"sources": [{"driver": "discovery", "address": "00:12:FF:51:4D:00"}, {"driver": "dairyplan"}]}"""
    val s = movedIn(farm, shared)
    assertEquals(listOf("discovery" to "4321", "dairyplan" to ""), s.connections.map { it.driver to it.password })
    assertEquals(8080 to "246810", s.port to s.code)
    assertEquals(8099 to "", movedIn(farm).let { it.port to it.code })
  }

  @Test fun aFileThatIsNoneStays() {
    assertEquals(AppSettings(), movedIn("{"))
    assertTrue(file.exists())
  }

  @Test fun aSecondStartShowsTheFirst() {
    val shown = LinkedBlockingQueue<Unit>()
    assertTrue(OneApp.first(folder, shows = true) { shown.add(Unit) })
    assertFalse(OneApp.first(folder, shows = false) {})   // started when the user signs in: it runs already
    assertFalse(OneApp.first(folder, shows = true) {})
    assertTrue(shown.poll(5, TimeUnit.SECONDS) != null && shown.poll(200, TimeUnit.MILLISECONDS) == null)
  }
}
