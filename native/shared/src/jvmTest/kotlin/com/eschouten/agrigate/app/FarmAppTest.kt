// The whole app but its screens on the real core, with the simulated robot in place of Bluetooth.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.Answer
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.MachineState
import com.eschouten.agrigate.api.command
import com.eschouten.agrigate.api.panel
import com.eschouten.agrigate.host.DemoHost
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Host
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.pressed
import com.eschouten.agrigate.robot
import com.eschouten.agrigate.saw
import com.eschouten.agrigate.simulated
import com.eschouten.agrigate.simulator
import com.eschouten.agrigate.texts.useLanguage
import com.eschouten.agrigate.until
import com.eschouten.agrigate.word
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

class FarmAppTest {
  @AfterTest fun reset() = useLanguage("")

  @Test fun readsTheRobot() = runBlocking {
    val app = simulated(simulator())
    val o = app.command("robot", "refresh")
    assertEquals(Outcome("read", message = "Status bijgewerkt"), o)
    val m = app.state.value.robot
    assertEquals(true, m.driving?.schedule)
    assertEquals("21:00", m.driving?.nextRun)
    assertEquals(13.5, m.batteryVolt)
    assertEquals(MachineState.Idle, m.state)
    assertTrue(app.state.value.log.isEmpty())
    app.close()
  }

  @Test fun aRouteWithTheScheduleOn() = runBlocking {
    val robot = simulator("--schedule", "on")
    val app = simulated(robot)
    val steps = mutableListOf<List<String>>()
    val following = launch(Dispatchers.Default) { app.state.collect { s -> s.machine("robot")?.running?.let { steps += it.steps.take(it.done) } } }
    val o = app.command("robot", "routes/C/button")
    following.cancel()
    assertEquals(Outcome("started", message = "Voergang gestart. Het tijdpad gaat na de route weer aan."), o)
    val s = app.state.value
    assertEquals(LogKind.Route, s.log.single().kind)
    assertEquals("Voergang", s.log.single().title)
    assertNotNull(s.lastStart("robot", "C"))
    assertTrue(steps.any { "menu" in it }, steps.toString())
    app.close()
    val seen = robot.saw()
    assertEquals("driving", seen.word("mode"))
    assertEquals("2", seen.word("sel"))
    assertEquals("ja", seen.word("answer"))
  }

  /** A route's button during a route stops it; the robot then asks whether to finish, and only a person answers that. */
  @Test fun aRouteButtonDuringARouteStopsIt() = runBlocking {
    for ((answer, key, message) in listOf(Triple("yes", "soft1", "De robot rijdt de route verder."), Triple("no", "soft3", "Route afgebroken. Het tijdpad blijft uit."), Triple(null, null, ""))) {
      val robot = simulator("--mode", "driving")
      val app = simulated(robot)
      app.front(true)
      val o = app.command("robot", "routes/A/button")
      assertEquals("stopped", o.done, o.message)
      assertEquals("finishRoute", app.state.value.robot.asks)
      assertEquals(LogKind.Stopped, app.state.value.log.first().kind)
      if (answer != null) assertEquals(message, app.command("robot", "answer/$answer").message)
      app.close()
      assertEquals(listOfNotNull("start_stop", key), robot.saw().pressed)
    }
  }

  /** Cancelled before Start: nothing drives, the schedule is on again, nothing in the logbook. */
  @Test fun cancelPutsTheRobotBack() = runBlocking {
    val robot = simulator("--schedule", "on")
    val app = simulated(robot)
    val run = async(Dispatchers.Default) { app.command("robot", "routes/C/button") }
    app.until { machine("robot")?.running?.let { it.cancellable && it.done >= 3 } == true }
    app.cancel("robot")
    assertEquals(Problem.Cancelled, run.await().problem)
    assertTrue(app.state.value.log.isEmpty())
    app.close()
    val seen = robot.saw()
    assertEquals("home", seen.word("mode"))
    assertEquals("true", seen.word("schedule"))
  }

  @Test fun aDryRunStartsNothing() = runBlocking {
    val robot = simulator("--schedule", "on")
    val app = simulated(robot)
    assertEquals("checked", app.command("robot", "routes/B/check").done)
    assertEquals(LogKind.DryRun, app.state.value.log.single().kind)
    assertNull(app.state.value.lastStart("robot", "B"))
    app.close()
    assertEquals("home", robot.saw().word("mode"))
  }

  @Test fun aRobotThatIsBusyIsLeftAlone() = runBlocking {
    val robot = simulator("--mode", "driving")
    val app = simulated(robot)
    assertEquals(Problem.Busy, app.command("robot", "schedule/off").problem)
    assertEquals(LogKind.Failed, app.state.value.log.single().kind)
    app.close()
    assertTrue(robot.saw().pressed.isEmpty())
  }

  @Test fun theScheduleOffAndOn() = runBlocking {
    val app = simulated(simulator("--schedule", "on"))
    app.front(true)   // one connection for both
    assertEquals("Tijdpad staat UIT", app.command("robot", "schedule/off").message)
    assertEquals(false, app.state.value.robot.driving?.schedule)
    assertEquals("Tijdpad staat AAN", app.command("robot", "schedule/on").message)
    assertEquals(true, app.state.value.robot.driving?.schedule)
    assertEquals(listOf(LogKind.Schedule, LogKind.Schedule), app.state.value.log.map { it.kind })
    app.close()
  }

  @Test fun aWrongPinThenTheRightOne() = runBlocking {
    val app = simulated(simulator(), robot(password = "0000"))
    app.front(true)
    val o = app.command("robot", "refresh")
    assertEquals(Problem.LoginRejected, o.problem)
    assertEquals("De robot weigert de pincode.", o.message)
    app.until { sources.any { it.error == "loginRejected" } }
    app.change { it.with(it.connection("robot")!!.copy(password = "4321")) }   // the farm opens anew
    assertTrue(app.command("robot", "refresh").ok)
    app.close()
  }

  /** The first time the robot is searched, and one with other images than most sends them; the next time neither. */
  @Test fun remembersWhatItFoundOut() = runBlocking {
    val store = MemoryStore()
    val images = "444953303031395434"   // not the ones that most robots have: those are known
    val app = simulated(simulator("--version", images, frameMs = 5), robot(memory = null, address = "").copy(device = null), store = store)
    val shares = mutableListOf<Double>()
    val following = launch(Dispatchers.Default) { app.state.collect { s -> s.machine("robot")?.running?.progress?.let { shares += it } } }
    assertTrue(app.command("robot", "refresh").ok)
    following.cancel()
    assertTrue(shares.isNotEmpty() && shares == shares.sorted(), shares.toString())
    app.close()
    val kept = AppSettings.load(store).connection("robot")!!
    assertEquals("00:12:FF:51:4D:00", kept.address)
    assertEquals("Simulator", kept.device?.name)
    assertEquals(images, kept.memory!!.getValue("lasting").jsonObject.word("images"))

    val again = simulator("--version", images)
    val next = FarmApp(app.host.let { DeviceHost(it.platform, again) }, store)
    assertEquals(true, next.state.value.robot.driving?.schedule)   // as it was, before it is asked
    assertFalse(next.state.value.robot.online)
    assertTrue(next.command("robot", "refresh").ok)
    next.close()
    assertEquals("0", again.saw().word("images_sent"))
  }

  /** Without a window it goes on: who asks over the network gets an answer. */
  @Test fun alwaysOn() = runBlocking {
    val app = simulated(simulator())
    app.front(true)
    app.front(false)
    assertEquals(503, app.call("GET", "/api", "").status)
    app.change { it.copy(alwaysOn = true) }
    assertEquals(200, app.call("GET", "/api", "").status)
    app.until { machine("robot")?.driving?.schedule == true }   // the robot is asked by itself too
    app.close()
    assertEquals(503, app.call("GET", "/api", "").status)
  }

  /** In manual control the robot drives while the key is held: said again and again, then let go. */
  @Test fun aHeldKeyOnThePanel() = runBlocking {
    val robot = simulator("--mode", "manual")
    val app = simulated(robot)
    app.front(true)
    app.until { machine("robot") != null }
    app.using(app.state.value.connection("robot")) { farm ->
      val id = app.state.value.robot.id
      farm.command(id, "panel/open")
      assertNotNull(farm.panel(id, "", 0).manual)
      farm.command(id, "panel/startStop/down")
      delay(300)
      farm.command(id, "panel/startStop/down")
      delay(300)
      farm.command(id, "panel/startStop/up")
      delay(300)
    }
    app.close()
    val seen = robot.saw()
    val events = seen.getValue("drive").jsonArray.map { it.jsonPrimitive.int }   // 0 down, 1 still, 7 up
    assertTrue(events.first() == 0 && events.last() == 7 && events.count { it == 1 } > 3 && events.count { it != 1 } == 2, events.toString())
  }

  /** That opens the panel, too; done with it, the schedule is on as it was. */
  @Test fun drivingByHand() = runBlocking {
    val robot = simulator()
    val app = simulated(robot)
    app.front(true)
    app.until { machine("robot") != null }
    app.using(app.state.value.connection("robot")) { farm ->
      val id = app.state.value.robot.id
      assertEquals("manualOn", farm.command(id, "manual/on").done)
      assertNotNull(farm.panel(id, "", 0).manual)
      assertEquals("manualOff", farm.command(id, "manual/off").done)
    }
    app.close()
    assertEquals("true", robot.saw().word("schedule"))
  }

  /** The machines as they were before a command ended may be told after it: that is not how they are now. */
  @Test fun anAnswerThatComesLateChangesNothing() = runBlocking {
    val demo = DemoHost(Platform.Desktop)
    val before = CompletableDeferred<Unit>()   // they were asked for during the command
    val after = CompletableDeferred<Unit>()    // and are told after it
    val host = object : Host by demo {
      override fun open(settings: AppSettings, learned: (Connection) -> Unit): Farm {
        val farm = demo.open(settings, learned)
        return object : Farm by farm {
          override suspend fun call(method: String, path: String, body: String): Answer {
            val answer = farm.call(method, path, body)
            if (path == "/api/machines" && "schedule/off" in answer.body && before.complete(Unit)) after.await()
            return answer
          }
        }
      }
    }
    val store = MemoryStore()
    AppSettings(listOf(robot()), onboarded = true, language = "nl").save(store)
    val app = FarmApp(host, store)
    app.front(true)
    app.until { machines.isNotEmpty() }
    assertTrue(app.command("robot", "schedule/off").ok)
    before.await()
    val seen = mutableSetOf<Boolean?>()
    val following = launch(Dispatchers.Default) { app.state.collect { seen += it.robot.driving?.schedule } }
    after.complete(Unit)
    delay(300)
    following.cancel()
    assertEquals(setOf<Boolean?>(false), seen)
    app.close()
  }

  /** Without a word to the robot, so also with Bluetooth off; it is there the next time. */
  @Test fun aRouteGetsAName() = runBlocking {
    val store = MemoryStore()
    val app = simulated(simulator(), store = store)
    app.front(true)
    app.until { machine("robot") != null }
    assertEquals(Outcome("named"), app.name("robot", "A", "Wachtruimte"))
    assertEquals(listOf("Wachtruimte", "Route B", "Voergang"), listOf("A", "B", "C").map { app.state.value.routeTitle("robot", it) })
    assertEquals("Een naam heeft hooguit 40 tekens.", app.name("robot", "B", "x".repeat(41)).message)
    assertNull(app.state.value.robot.updated)
    app.close()
    val next = FarmApp(app.host, store)
    assertTrue(next.name("robot", "C", "").ok)
    assertEquals(listOf("Wachtruimte", "Route B", "Route C"), listOf("A", "B", "C").map { next.state.value.routeTitle("robot", it) })
    assertTrue(next.state.value.log.isEmpty())
    next.close()
  }

  @Test fun theRoutesAreRead() = runBlocking {
    val app = simulated(simulator("--schedule", "off"))
    assertEquals("Routes gelezen", app.command("robot", "routes/read").message)
    assertEquals(4, app.state.value.robot.driving!!.routes.count { it.runs != null })
    app.close()
  }
}
