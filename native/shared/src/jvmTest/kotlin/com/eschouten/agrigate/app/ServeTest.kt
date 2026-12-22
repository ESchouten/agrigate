// The app without its screens, on the real core with the simulated robot.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.PIN
import com.eschouten.agrigate.SYNCED
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.HttpFarm
import com.eschouten.agrigate.api.command
import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.api.machines
import com.eschouten.agrigate.simulator
import java.net.BindException
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.jsonObject

class ServeTest {
  private fun settings(sources: String, more: String = "") = json.parseToJsonElement("""{"port": 0, "token": "geheim", $more "sources": [$sources]}""").jsonObject
  private val robot = """{"driver": "discovery", "password": "$PIN", "name": "Stal 1", "routes": {"A": "Voergang"}, "refreshSeconds": 0}"""

  private fun Serve.farm(token: String = "geheim"): Farm = HttpFarm("http://127.0.0.1:$port", token)

  @Test fun aRobotThatIsFoundAndKept() = runBlocking {
    val kept = MemoryStore(mapOf("discovery " to """{"id": "discovery ", "memory": $SYNCED}"""))
    Serve(settings(robot), kept, simulator("--schedule", "on")).apply {
      val machine = farm().machines().single()
      assertEquals(listOf("discovery", "Stal 1", "Voergang"), listOf(machine.id, machine.name, machine.driving!!.routes.first().name))
      assertEquals("started", farm().command("discovery", "routes/A/start").done)
      assertEquals("unauthorized", assertFailsWith<FarmError> { farm("fout").machines() }.error)
      close()
    }
    Serve(settings(robot), kept, simulator()).apply {   // the next time it knows where the robot is, and how it was
      assertEquals(true, farm().machines().single().driving!!.schedule)
      close()
    }
    assertTrue("00:12:FF:51:4D:00" in kept.getString("discovery ")!!)
  }

  @Test fun settingsThatAreNotRight() {
    val wrong = assertFailsWith<IllegalStateException> { Serve(settings("""{"driver": "nope"}"""), MemoryStore()) }
    assertTrue("no driver 'nope'" in wrong.message!!)
    val one = Serve(settings(""), MemoryStore())
    assertFailsWith<BindException> { Serve(json.parseToJsonElement("""{"port": ${one.port}, "token": "x"}""").jsonObject, MemoryStore()) }
    runBlocking { one.close() }
  }
}
