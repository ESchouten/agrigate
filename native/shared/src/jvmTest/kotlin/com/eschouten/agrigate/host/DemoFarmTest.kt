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

  /** The commands, how each ended and what the robot shows then; and the steps of the last one. */
  private suspend fun told(app: FarmApp, commands: List<String>): Pair<List<String>, String> {
    app.front(true)
    app.until { machine("robot") != null }
    var steps = ""
    val following = CoroutineScope(Dispatchers.Default).launch {
      app.state.collect { s -> s.machine("robot")?.running?.let { steps = it.steps.joinToString(" ") } }
    }
    val said = commands.map { what ->
      val o = app.command("robot", what)
      val m = app.state.value.robot
      "$what: ${o.done.ifEmpty { o.problem }} ${m.state} schedule=${m.driving?.schedule} asks=${m.asks}"
    }
    following.cancel()
    app.close()
    return said to steps
  }

  private fun same(mode: String, schedule: String, vararg commands: String, steps: String = "") = runBlocking {
    val demo = told(AppStart.app(DeviceHost(Platform.Desktop), MemoryStore(), "setup=done ui=nl delay=30 mode=$mode schedule=$schedule"), commands.toList())
    val real = told(simulated(simulator("--mode", mode, "--schedule", schedule)), commands.toList())
    assertEquals(real.first, demo.first)
    if (steps.isNotEmpty()) assertEquals(listOf(steps, steps), listOf(demo.second, real.second))
  }

  @Test fun aRouteWithTheSchedule() = same("home", "on", "routes/C/start", steps = "connect logIn read scheduleOff menu select start answer")
  @Test fun aRouteWithoutTheSchedule() = same("home", "off", "routes/B/start", steps = "connect logIn read menu select start answer")
  @Test fun aDryRun() = same("home", "on", "routes/A/check", steps = "connect logIn read scheduleOff menu select home scheduleOn")
  @Test fun theSchedule() = same("home", "on", "schedule/off", "schedule/on")
  @Test fun aStopAndGoingOn() = same("driving", "off", "refresh", "routes/A/start", "routes/A/button", "answer/yes")
  @Test fun aStopAndTheEnd() = same("driving", "off", "stop", "answer/no")
  @Test fun itsOwnRoutesWhileItDrives() = same("driving", "off", "routes/steps/read")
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
