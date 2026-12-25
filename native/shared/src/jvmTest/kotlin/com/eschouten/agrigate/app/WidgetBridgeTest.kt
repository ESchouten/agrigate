// What the widgets show, and a tap on one.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.PIN
import com.eschouten.agrigate.host.DemoHost
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.pressed
import com.eschouten.agrigate.robot
import com.eschouten.agrigate.saw
import com.eschouten.agrigate.simulated
import com.eschouten.agrigate.simulator
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.texts.useLanguage
import com.eschouten.agrigate.until
import kotlin.test.AfterTest
import kotlin.test.BeforeTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

class WidgetBridgeTest {
  private val store = MemoryStore()

  @BeforeTest fun english() = useLanguage("en")
  @AfterTest fun reset() {
    FarmApp.current = null
    useLanguage("")
  }

  /** As the app leaves it for the widgets: set up, and closed. */
  private suspend fun setUp(host: DeviceHost) {
    AppSettings(listOf(robot().copy(name = "Barn")), onboarded = true, language = "en").save(store)
    val app = FarmApp(host, store)
    app.front(true)
    app.until { machine("robot") != null }
    app.close()
  }

  @Test fun theScheduleSwitch() = runBlocking {
    val host = DeviceHost(Platform.Android, simulator("--schedule", "on"))
    setUp(host)
    assertEquals(null, WidgetBridge.bar(store, "robot").scheduleOn)   // not known yet: no switch
    val lines = mutableListOf<String>()
    assertTrue(WidgetBridge.setSchedule(host, store, "robot", false) { lines += WidgetBridge.bar(store, "robot").status }.ok)
    assertEquals("Schedule off: connecting...", lines.first())   // while it runs
    val bar = WidgetBridge.bar(store, "robot")
    assertEquals(false to "Schedule off", bar.scheduleOn to bar.status)   // what the robot showed after
    assertEquals(null, store.getString("w.busy.robot"))
    val entry = Log.load(store).first()
    assertEquals(LogKind.Schedule to true, entry.kind to entry.widget)
  }

  @Test fun aSecondTapWhileOneRunsDoesNothing() = runBlocking {
    val host = DemoHost(Platform.Android)
    store.putString("w.robots", """[{"uid":"robot","name":"Barn","routes":[{"l":"A","t":"Feed alley"}],"schedule":true}]""")
    store.putString("w.busy.robot", "${System.currentTimeMillis()}")
    store.putString("w.status.robot", "08:00  Schedule off: connecting...")
    assertEquals("Schedule off: connecting...", WidgetBridge.bar(store, "robot").status)
    val o = WidgetBridge.setSchedule(host, store, "robot", false) {}
    assertFalse(o.ok)
    assertEquals(null, WidgetBridge.scheduleNotice(o))
    assertEquals(true, WidgetBridge.bar(store, "robot").scheduleOn)
  }

  /** The robot switches the schedule back on after the route: the widget keeps showing it on. */
  @Test fun aRouteFromTheWidget() = runBlocking {
    val host = DeviceHost(Platform.Android, simulator("--schedule", "on"))
    setUp(host)
    var redrawn = 0
    val o = WidgetBridge.tap(host, store, "robot", "c") { redrawn++ }
    assertTrue(o.ok, o.message)
    assertEquals(2, redrawn)
    val bar = WidgetBridge.bar(store, "robot")
    assertEquals("Barn" to true, bar.title to bar.scheduleOn)
    assertTrue(bar.status.startsWith("Schedule on"), bar.status)
    assertEquals("Voergang", bar.routes[2].title)
    assertTrue(WidgetBridge.tile(store, "robot", "C").detail.startsWith("Started"))
    assertTrue(Log.load(store).first().widget)
    assertEquals(1, WidgetBridge.choices(store, tile = false).size)
    assertEquals(4, WidgetBridge.choices(store, tile = true).size)
  }

  /** Driving, or its own question on the screen: nothing pressed, never answered. */
  @Test fun theSwitchOnABusyRobotPressesNothing() = runBlocking {
    for (mode in listOf("driving", "question")) {
      val robot = simulator("--mode", mode)
      val host = DeviceHost(Platform.Android, robot)
      setUp(host)
      val o = WidgetBridge.setSchedule(host, store, null, false) {}
      assertEquals(Problem.Busy, o.problem, mode)
      assertEquals(WidgetNotice(tr.scheduleChangeFailed, o.message), WidgetBridge.scheduleNotice(o))
      assertTrue(robot.saw().pressed.isEmpty())
    }
  }

  /** The app that runs does the work of a tap, and shows it. */
  @Test fun theRunningAppDoesIt() = runBlocking {
    val app = simulated(simulator(), robot(PIN), platform = Platform.Ios, store = store)
    var redrawn = 0
    app.redraw = { redrawn++ }
    app.front(true)
    withTimeout(5_000) { while (WidgetBridge.robots(store).isEmpty()) delay(10) }
    FarmApp.current = app
    app.name("robot", "A", "Wachtruimte")
    withTimeout(5_000) { while (WidgetBridge.tile(store, "robot", "A").title != "Wachtruimte" || redrawn < 2) delay(10) }
    assertTrue(WidgetBridge.tap(app.host, store, "robot", "A") {}.ok)
    assertEquals(LogKind.Route, app.state.value.log.first().kind)
    assertTrue(redrawn > 0)
    app.close()
  }

  private fun known(more: String) = store.putString("w.robots", """[{"uid":"r1","name":"Stal","routes":[{"l":"A","t":"Voergang"}]$more}]""")

  @Test fun theBarShowsTheScheduleWhenItIsKnown() {
    known("")
    store.putString("w.status.r1", "08:12  Voergang started")
    assertEquals("08:12  Voergang started" to null, WidgetBridge.bar(store, "r1").let { it.status to it.scheduleOn })
    known(""","schedule":true,"next":"21:00"""")
    assertEquals("Schedule on · next 21:00" to true, WidgetBridge.bar(store, "r1").let { it.status to it.scheduleOn })
    known(""","schedule":false""")
    assertEquals("Schedule off", WidgetBridge.bar(store, "r1").status)
  }

  @Test fun theNextRunIsDroppedOnceItHasPassed() {
    val nine = 1_794_517_200_000L
    known(""","schedule":true,"next":"21:00","nextAt":$nine""")
    var bar = WidgetBridge.bar(store, "r1", nine - 60_000)
    assertEquals("Schedule on · next 21:00" to nine, bar.status to bar.changesAt)   // the widgets redraw then
    bar = WidgetBridge.bar(store, "r1", nine)
    assertEquals("Schedule on" to null, bar.status to bar.changesAt)
  }

  @Test fun aNoticeOnlyWhenAStartFailed() {
    known("")
    assertEquals(null, WidgetBridge.notice(store, "r1", "a", Outcome("started")))
    assertEquals(null, WidgetBridge.notice(store, "r1", "a", Outcome("stopped", message = "x")))
    assertEquals(null, WidgetBridge.notice(store, "r1", "a", Outcome(problem = Problem.Cancelled)))   // removed in the app
    assertEquals(WidgetNotice("Voergang not started", "No."), WidgetBridge.notice(store, "r1", "a", Outcome(problem = Problem.NotFound, message = "No.")))
    assertEquals(WidgetNotice("Route B not started", tr.widgetTimedOut), WidgetBridge.notice(store, "r1", "B", null))
  }
}
