// The demo's robot does as the real one: the same commands on both, the demo on the left, the core with
// the simulated robot on the right. And the farm it makes up is one the app can show.
package com.eschouten.agrigate.host

import com.eschouten.agrigate.api.MachineKind
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.robot
import com.eschouten.agrigate.simulated
import com.eschouten.agrigate.simulator
import com.eschouten.agrigate.until
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking

class DemoFarmTest {
  @AfterTest fun reset() {
    FarmApp.current = null
  }

  /** The commands, how each ended and what the robot shows then; and the steps it took, but the last ones may have been too quick to see. */
  private suspend fun told(app: FarmApp, commands: List<String>): Pair<List<String>, String> {
    app.front(true)
    app.until { machine("robot") != null }
    var steps = ""
    val following = CoroutineScope(Dispatchers.Default).launch {
      app.state.collect { s -> s.machine("robot")?.running?.let { r -> steps = maxOf(steps, r.steps.filter { it != "syncing" }.joinToString(" "), compareBy { it.length }) } }
    }
    val said = commands.map { what ->
      val o = app.command("robot", what)
      val m = app.state.value.robot
      "$what: ${o.done.ifEmpty { o.problem }} ${m.state} schedule=${m.cleaning?.schedule} asks=${m.cleaning?.asks}"
    }
    following.cancel()
    app.close()
    return said to steps
  }

  private fun same(mode: String, planning: String, vararg commands: String, steps: String = "") = runBlocking {
    val demo = told(AppStart.app(DeviceHost(Platform.Desktop), MemoryStore(), "setup=done ui=nl delay=30 mode=$mode planning=$planning"), commands.toList())
    val real = told(simulated(simulator("--mode", mode, "--planning", planning)), commands.toList())
    assertEquals(real.first, demo.first)
    if (steps.isNotEmpty()) for ((_, seen) in listOf(demo, real)) assertTrue(steps.startsWith(seen) && "menu" in seen, seen)
  }

  @Test fun aRouteWithTheSchedule() = same("home", "on", "routes/C/start", steps = "linked loggedIn ready scheduleOff menu selected startPressed answered")
  @Test fun aRouteWithoutTheSchedule() = same("home", "off", "routes/B/start", steps = "linked loggedIn ready menu selected startPressed answered")
  @Test fun aDryRun() = same("home", "on", "routes/A/check", steps = "linked loggedIn ready scheduleOff menu selected scheduleOn restored")
  @Test fun theSchedule() = same("home", "on", "schedule/off", "schedule/on")
  @Test fun aStopAndGoingOn() = same("driving", "off", "refresh", "routes/A/start", "routes/A/button", "answer/yes")
  @Test fun aStopAndTheEnd() = same("driving", "off", "stop", "answer/no")
  @Test fun nothingToStop() = same("home", "on", "stop")

  @Test fun theFarm() = runBlocking {
    val app = AppStart.app(DeviceHost(Platform.Desktop), MemoryStore(), "setup=done farm=on delay=0")
    app.front(true)
    val s = app.until { machines.size == 4 && animals.isNotEmpty() && events.isNotEmpty() && drivers.isNotEmpty() }
    assertEquals(listOf(MachineKind.ManureRobot) + List(3) { MachineKind.MilkingRobot }, s.machines.map { it.kind })
    assertEquals(s.animals.size, s.animals.map { it.key }.toSet().size)
    assertTrue(s.machines.mapNotNull { it.animal }.all { a -> s.animals.any { it.key == a.key } })
    app.close()
  }
}
