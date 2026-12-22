// The farm at an MQTT broker, as Home Assistant finds it there.
package com.eschouten.agrigate.api

import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Broker
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.host.DemoHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.ui.Linked
import com.hivemq.client.mqtt.mqtt3.Mqtt3Client
import io.moquette.broker.Server
import io.moquette.broker.config.MemoryConfig
import io.moquette.broker.security.IAuthenticator
import java.net.ServerSocket
import java.util.Properties
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CopyOnWriteArrayList
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

class HomeAssistantTest {
  private val free = ServerSocket(0).use { it.localPort }
  private val broker = Server().apply {
    startServer(MemoryConfig(Properties().apply {
      put("host", "127.0.0.1"); put("port", "$free"); put("persistence_enabled", "false"); put("allow_anonymous", "false"); put("telemetry_enabled", "false")
    }), null, null, IAuthenticator { _, user, password -> user == "agrigate" && password.decodeToString() == "geheim" }, null)
  }
  private val at = Broker(true, "127.0.0.1:$free", "agrigate", "geheim", "agrigate-1a2b")

  /** What Home Assistant would have: what is at the broker, and the events. */
  private val there: MutableMap<String, String> = ConcurrentHashMap()
  private val events = CopyOnWriteArrayList<Pair<String, JsonObject>>()
  private val listener = Mqtt3Client.builder().identifier("ha").serverHost("127.0.0.1").serverPort(free)
    .simpleAuth().username("agrigate").password("geheim".toByteArray()).applySimpleAuth().buildBlocking().apply {
      connect()
      toAsync().subscribeWith().topicFilter("#").callback { m ->
        val (topic, said) = m.topic.toString() to m.payloadAsBytes.decodeToString()
        if (topic.endsWith("/event")) events += topic to parse(said) else if (said.isEmpty()) there -= topic else there[topic] = said
      }.send().join()
    }
  private val how = MutableStateFlow(Linked())

  @AfterTest fun stop() {
    listener.disconnect()
    broker.stopServer()
  }

  private fun parse(said: String) = json.parseToJsonElement(said).jsonObject
  private fun parts(machine: String) = parse(there.getValue("homeassistant/device/agrigate-1a2b/$machine/config")).getValue("components").jsonObject
  private suspend fun until(what: () -> Boolean) = withTimeout(20_000) { while (!what()) delay(20) }
  private suspend fun connected() = withTimeout(20_000) { how.first { it.machines != null } }.machines

  /** The demo's farm: a manure robot, and a server with milking robots. */
  private suspend fun <T> farm(vararg connections: Connection, work: suspend (Farm) -> T): T {
    val app = FarmApp(DemoHost(Platform.Desktop), MemoryStore().also { AppSettings(connections.toList(), onboarded = true, language = "nl").save(it) })
    app.front(true)
    return try { work(object : Farm { override suspend fun call(method: String, path: String, body: String) = app.call(method, path, body) }) } finally { app.close() }
  }
  private val robot = Connection("robot", ROBOT, DemoHost.FOUND.first().address, password = DemoHost.PIN, name = "Stal")
  private val server = Connection("t4c", "t4c", "10.4.1.1")

  @Test fun theMachinesAreThereAndGo() = runBlocking {
    farm(robot, server) { farm ->
      val link = HomeAssistant(at, farm) { how.value = it }
      assertEquals(4, connected())
      until { there["agrigate/agrigate-1a2b/status"] == "online" }
      assertEquals("Robot 1", parse(there.getValue("agrigate/agrigate-1a2b/machines/t4c_101")).getValue("name").jsonPrimitive.content)
      assertEquals(setOf("state", "problem", "animal", "event", "visit", "milk", "milkings", "failed"), parts("t4c_101").keys)
      assertEquals(setOf("state", "problem", "schedule", "next", "route", "battery"), parts("robot").keys)
      assertEquals("agrigate-1a2b.t4c.101.milk", parts("t4c_101").getValue("milk").jsonObject.getValue("unique_id").jsonPrimitive.content)
      link.close()   // the program ends: they stay, as unavailable
      until { there["agrigate/agrigate-1a2b/status"] == "offline" }
      assertTrue("homeassistant/device/agrigate-1a2b/robot/config" in there)
    }
    farm(robot) { farm ->   // the next time the server is no longer the farm's
      val link = HomeAssistant(at, farm) { how.value = it }
      until { there.keys.none { "t4c" in it } && there["agrigate/agrigate-1a2b/status"] == "online" }
      assertTrue("homeassistant/device/agrigate-1a2b/robot/config" in there)
      link.close(forget = true)
      until { there.isEmpty() }
    }
  }

  /** One gate, that reads an animal when it is told to; and is joined with another. */
  private class Gate : Farm {
    val events = MutableStateFlow(listOf(Event(1, "2026-12-22T10:00:00.000Z", EventKind.Identified, Place("vc3", "Poort"), Animal(number = "12"))))
    val machine = MutableStateFlow(Machine("vc3", "Poort", MachineKind.Gate, sources = listOf(KnownBy("vc3", "1"))))
    private fun about() = About(lastEvent = events.value.last().seq, tags = Tags(machine.value.id, "", "s"), tag = "${events.value.size} ${machine.value.id}")
    override suspend fun call(method: String, path: String, body: String): Answer {
      val answer = when (path.substringBefore('?')) {
        "/api" -> { while (about().tag == path.substringAfter("tag=").replace("%20", " ")) delay(10); json.encodeToString(about()) }
        "/api/machines" -> json.encodeToString(Machines(listOf(machine.value)))
        "/api/sources" -> json.encodeToString(Sources(listOf(Source("vc3"), Source("other"))))
        else -> json.encodeToString(Events(events.value.filter { it.seq > path.substringAfter("after=").toLong() }))
      }
      return Answer(200, answer)
    }
  }

  @Test fun onlyWhatHappensFromNowOnIsAnEvent() = runBlocking {
    val gate = Gate()
    val link = HomeAssistant(at, gate) { how.value = it }
    connected()
    gate.events.value += Event(2, "2026-12-22T10:05:00.000Z", EventKind.Refused, Place("vc3", "Poort"), Animal(number = "73", name = "JANNA 4"))
    until { events.isNotEmpty() }
    val (topic, said) = events.single()
    assertEquals("agrigate/agrigate-1a2b/machines/vc3/event", topic)
    assertEquals(listOf("refused", "73"), listOf(said.getValue("kind").jsonPrimitive.content, said.getValue("animal").jsonObject.getValue("number").jsonPrimitive.content))
    assertTrue(said.getValue("event_type") in parts("vc3").getValue("event").jsonObject.getValue("event_types").jsonArray)   // others Home Assistant ignores
    gate.machine.value = gate.machine.value.copy(id = "other.1", sources = listOf(KnownBy("vc3", "1"), KnownBy("other", "1")))   // "same machine as"
    until { "homeassistant/device/agrigate-1a2b/other_1/config" in there && there.keys.none { "vc3" in it } }
    link.close()
  }

  @Test fun aBrokerThatRefusesOrIsNotThere() = runBlocking {
    val refused = HomeAssistant(at.copy(password = "fout"), Gate()) { how.value = it }
    assertTrue("wachtwoord" in withTimeout(10.seconds) { how.first { it.error != null } }.error!!)
    refused.close()
    how.value = Linked()
    val nowhere = HomeAssistant(at.copy(address = "127.0.0.1:1"), Gate()) { how.value = it }
    assertTrue("127.0.0.1:1" in withTimeout(10.seconds) { how.first { it.error != null } }.error!!)
    nowhere.close(forget = true)
    assertFalse(there.keys.any { "status" in it })
  }
}
