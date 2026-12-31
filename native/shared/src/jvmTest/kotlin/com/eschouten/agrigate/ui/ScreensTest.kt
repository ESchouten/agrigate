// The screens as an app shows them, on the demo farm: what is on them, and what a tap does.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.host.Computer
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.link.UsbPcapLine
import java.io.File
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

class ScreensTest {
  private lateinit var shell: Shell
  private val shared = mutableListOf<String>()
  private val sharing = object : Sharing {
    override fun text(text: String) { shared += text }
    override fun file(name: String, text: String) { shared += "$name\n$text" }
  }

  private fun start(words: String, platform: Platform = Platform.Android, test: suspend () -> Unit) = runBlocking {
    shell = Shell(AppStart.app(DeviceHost(platform), MemoryStore(), "ui=en delay=5 scan=5 $words"), sharing)
    shell.front(true).join()
    test()
  }

  @AfterTest fun close() = runBlocking {
    shell.close()
    shell.app.close()
    FarmApp.current = null
  }

  private suspend fun until(seen: Display.() -> Boolean): Display = withTimeout(10_000) { shell.display.first { it.seen() } }
  private suspend fun page(id: String, seen: Page.() -> Boolean = { true }): Page = until { page?.let { it.id == id && it.seen() } == true }.page!!
  private suspend fun sheet(seen: RunSheet.() -> Boolean): RunSheet = until { sheet?.seen() == true }.sheet!!
  private suspend fun panel(seen: PanelView.() -> Boolean): PanelView = until { panel?.seen() == true }.panel!!
  private suspend inline fun <reified T : Dialog> dialog(): T = until { dialog is T }.dialog as T

  private val Page.rows get() = blocks.filterIsInstance<Rows>().flatMap { it.rows }
  private val Page.notes get() = blocks.filterIsInstance<Note>()
  private fun Page.row(testId: String) = rows.first { it.testId == testId }
  private fun Page.has(testId: String) = rows.any { it.testId == testId }
  private fun Page.note(testId: String) = notes.firstOrNull { it.testId == testId }
  private fun Page.fact(id: String) = header!!.facts.first { it.id == id }
  private fun Page.type(testId: String, text: String) = blocks.filterIsInstance<Field>().first { it.testId == testId }.changed(text)
  private fun Page.press(testId: String) {
    val action = (buttons + tools + blocks.filterIsInstance<Press>().map { it.action } + notes.flatMap { it.actions } + blocks.filterIsInstance<Rows>().mapNotNull { it.action }).first { it.testId == testId }
    assertTrue(action.enabled, testId)
    action.tap()
  }
  private fun Row.press() = tap!!()
  private fun RunSheet.press(testId: String) = buttons.first { it.testId == testId }.tap()

  @Test fun theFirstStart() = start("setup=no") {
    val welcome = until { welcome != null }.welcome!!
    assertFalse(shell.back())   // nothing before it
    welcome.start.tap()
    page("connect-kind") { has("connect-kind-$ROBOT") && has("connect-kind-$ANOTHER") && has("connect-kind-t4c") && !has("connect-kind-vc3") }.row("connect-kind-$ROBOT").press()
    val found = page("connect-find") { has("found-00:12:FF:51:4D:01") }
    assertFalse(found.buttons.first { it.testId == "connect-next" }.enabled)   // two: which one?
    found.row("found-00:12:FF:51:4D:00").press()
    page("connect-find") { rows.any { it.checked } }.press("connect-next")
    page("connect-details").type("field-pin", "9999")
    page("connect-details").press("connect-test")
    val wrong = page("connect-details") { note("connect-result") != null }.note("connect-result")!!
    assertEquals(Tone.Error, wrong.tone)
    assertTrue("rejects" in wrong.text, wrong.text)
    page("connect-details") { buttons.all { it.enabled } }.type("field-pin", "4321")
    page("connect-details") { note("connect-result") == null }.press("connect-test")
    page("connect-details") { note("connect-result")?.tone == Tone.Ok }.press("connect-done")
    assertEquals("Demo", page("home") { has("route-A") }.header!!.name)
    assertEquals(0, until { true }.depth)
  }

  @Test fun backThroughTheFirstStart() = start("setup=no") {
    until { welcome != null }.welcome!!.start.tap()
    page("connect-kind") { has("connect-kind-$ROBOT") }.row("connect-kind-$ROBOT").press()
    page("connect-find").press("connect-skip")
    val details = until { page?.id == "connect-details" }
    assertTrue(shell.back())
    val find = until { page?.id == "connect-find" }
    assertTrue(find.depth < details.depth && find.key != details.key)
    assertTrue(shell.back())
    page("connect-kind")
    assertTrue(shell.back())
    until { welcome != null }
  }

  /** A farm of one robot starts with that robot. */
  @Test fun homeOfOneRobot() = start("setup=done names=A:Feed+alley routes=ABC") {
    var home = page("home") { has("route-A") }
    assertEquals("Not connected yet", home.header!!.pill.text)
    assertEquals(listOf("route-A", "route-B", "route-C"), home.rows.filter { it.badge != null }.map { it.testId })
    assertEquals("Feed alley", home.row("route-A").title)
    home.header.pill.tap!!()
    home = page("home") { fact("schedule").value == "On" && !header!!.pill.busy }
    assertEquals("Updated just now", home.header!!.pill.text)
    assertEquals(listOf("21:00", "13.5 V"), listOf(home.fact("next").value, home.fact("battery").value))
    assertNotNull(home.note("home-widget-tip")).close!!.tap()
    page("home") { note("home-widget-tip") == null }
  }

  @Test fun theScheduleIsAskedBeforeItIsSwitched() = start("setup=done") {
    page("home") { has("route-A") }.header!!.pill.tap!!()
    page("home") { fact("schedule").tap != null }.fact("schedule").tap!!()
    val ask = dialog<Confirm>()
    assertEquals("Switch the schedule off?", ask.title)
    ask.confirmed()
    val after = until { toast != null }
    assertNull(after.dialog)
    assertEquals("Schedule is OFF", after.toast!!.text)
    page("home") { fact("schedule").value == "Off" }
  }

  @Test fun aDryRunAndThenForReal() = start("setup=done delay=60") {   // slow enough to see it happen
    page("home") { has("route-B") }.row("route-B").press()
    sheet { slide != null }.dry!!.tap()
    assertNull(sheet { progress != null }.close)   // it stays until the robot is done
    var done = sheet { result != null }
    assertEquals("Dry run succeeded", done.result!!.title)
    done.press("run-for-real")
    sheet { slide != null }.slide!!.tap()
    val progress = sheet { progress?.done?.contains("Route B chosen") == true }.progress!!
    assertTrue(progress.value > 0.5f && progress.headline.endsWith("..."))
    done = sheet { result != null }
    assertEquals("Route started" to true, done.result!!.title to done.result!!.ok)
    done.press("run-done")
    until { sheet == null }
    assertTrue(page("home").row("route-B").subtitle.startsWith("Last started"))
  }

  /** A route's button during a route stops it, and only a person's answer drives on. */
  @Test fun aStopAsksWhetherToFinish() = start("setup=done mode=driving") {
    page("home") { has("route-A") }.row("route-A").press()
    sheet { slide != null }.slide!!.tap()
    val asked = sheet { buttons.any { it.testId == "choice-yes" } }   // not the first with a result: that may still have the machine of before
    assertEquals(listOf("choice-yes", "choice-no", "choice-later"), asked.buttons.map { it.testId })
    asked.press("choice-later")
    page("home") { note("machine-asks")?.actions?.all { it.enabled } == true }.press("choice-no")   // on the page too, once the stop is over
    assertEquals("Route cancelled. The schedule stays off.", until { toast != null }.toast!!.text)
    page("home") { note("machine-asks") == null }
  }

  @Test fun aBusyRobotAndAWrongPin() = start("setup=done mode=menu") {
    page("home") { has("route-A") }.row("route-A").press()
    sheet { slide != null }.dry!!.tap()
    val busy = sheet { result != null }
    assertEquals(Tone.Warn to "Robot is busy", busy.result!!.tone to busy.result!!.title)
    assertEquals(listOf("run-close"), busy.buttons.map { it.testId })
    busy.press("run-close")
    shell.app.change { it.with(it.connection("robot")!!.copy(password = "1")) }
    page("home") { has("route-A") }.row("route-A").press()
    sheet { slide != null }.dry!!.tap()
    sheet { result?.title == "Wrong PIN" }.press("run-change-pin")
    dialog<TextDialog>().saved("4321")
    sheet { slide != null }   // ready to try again
    until { shell.app.state.value.settings.connection("robot")!!.password == "4321" }
  }

  @Test fun thePanel() = start("setup=done schedule=off") {
    page("home") { has("screen-panel") }.row("screen-panel").press()
    val closed = panel { connect != null }
    assertTrue(closed.dimmed && closed.keys.flatten().none { it.enabled })
    closed.connect!!.tap()
    var live = panel { disconnect != null }
    assertEquals("NextRun: 21:00:00", live.lines[1])
    for ((key, shows) in listOf("key-enter" to "MANUAL ROUTE", "key-enter" to "SAFETY WARNING", "key-soft1" to "MANUAL CONTROL")) {
      live.keys.flatten().first { it.testId == key }.run { hold(true); hold(false) }
      live = panel { lines.first().startsWith(shows) }
    }
    assertEquals(listOf("Left motor", "Direction", "Right motor"), live.cells.map { it.label })
    shell.front(false).join()   // away: the robot is let go, and taken again when it is back
    panel { disconnect == null }
    shell.front(true).join()
    panel { disconnect != null }
    shell.back()
    page("home")
  }

  @Test fun theMap() = start("setup=done") {
    page("home") { has("screen-map") }.row("screen-map").press()
    assertEquals("map-empty", page("map") { blocks.isNotEmpty() }.blocks.filterIsInstance<Empty>().single().testId)
    page("map").blocks.filterIsInstance<Empty>().single().action!!.tap()
    dialog<Confirm>().confirmed()
    val read = page("map") { has("map-route-1") && buttons.any { it.enabled } }
    assertEquals(listOf("1", "2", "3", "4"), read.rows.map { it.testId.substringAfterLast('-') })
    assertTrue(read.row("map-route-1").checked)
    fun Page.robots() = blocks.filterIsInstance<Drawn>().single().drawing.shapes.count { it is Filled && it.ink == Ink.Robot }
    assertEquals(0, read.robots())
    read.row("map-route-2").press()
    val second = page("map") { row("map-route-2").checked }
    assertTrue(second.blocks[second.scroll!!.to] is Drawn && second.scroll!!.id > read.scroll!!.id)   // to the map, below the routes
    second.press("map-follow")
    val followed = page("map") { note("map-status") != null }
    assertEquals("The robot is not driving now.", followed.note("map-status")!!.text)
    assertEquals("map-status", (followed.blocks[followed.scroll!!.to] as Note).testId)
    page("map") { robots() == 1 }.press("map-unfollow")
    page("map") { buttons.any { it.testId == "map-follow" } && note("map-status") == null }
    shell.back()
    page("home")
  }

  @Test fun theRobotOnTheMap() = start("setup=done delay=40") {
    page("home") { has("screen-map") }.row("screen-map").press()
    val ref = shell.app.state.value.machines.single().let(shell.app.state.value::ref)
    assertEquals("read", shell.app.command(ref, "routes/steps/read").done)
    assertEquals("started", shell.app.command(ref, "routes/A/start").done)
    page("map") { buttons.any { it.testId == "map-follow" && it.enabled } }.press("map-follow")
    val driving = page("map") { note("map-status")?.text?.startsWith("Route 1, step 4 of 10") == true }
    assertEquals("Route 1, step 4 of 10: follows the wall on the left, 8.0 m", driving.note("map-status")!!.text)
    val shapes = driving.blocks.filterIsInstance<Drawn>().single().drawing.shapes
    assertTrue(shapes.any { it is Stripe && it.ink == Ink.Done } && shapes.any { it is Filled && it.ink == Ink.Robot })
  }

  @Test fun drivingByHand() = start("setup=done") {
    page("home") { has("screen-by-hand") }.row("screen-by-hand").press()
    val closed = panel { connect != null }
    assertEquals(listOf("Left", "Direction", "Right", "Hold to drive"), closed.keys.flatten().map { it.label })
    assertTrue(closed.keys.flatten().none { it.enabled } && closed.more?.enabled == false)
    closed.connect!!.tap()
    var live = panel { more?.enabled == true }   // with its schedule off, past the robot's own question
    assertEquals(listOf("Off", "Forward", "Off"), live.cells.map { it.value })
    live.keys.flatten().first { it.testId == "hand-left" }.run { hold(true); hold(false) }
    live = panel { cells.first().value == "On" }
    live.more!!.tap()
    live = panel { more == null }
    assertEquals(listOf(true, false, true, true), live.keys.flatten().map { it.enabled })   // no direction there
    live.keys.flatten().first { it.testId == "hand-right" }.run { hold(true); hold(false) }
    panel { cells.last().value == "Here" }.disconnect!!.tap()
    panel { connect?.enabled == true }
    shell.back()
    page("home") { header!!.facts.first { it.testId == "fact-schedule" }.value == "On" }   // as it was
  }

  @Test fun theSettingsAndTheLogbook() = start("setup=done") {
    page("home") { has("route-A") }.press("home-settings")
    page("settings").row("row-logbook").press()
    assertNotNull(page("logbook").blocks.single() as? Empty)
    shell.back()
    page("settings").row("row-language").press()
    dialog<Choices>().choices.first { it.testId == "language-nl" }.tap()
    page("settings") { title == "Instellingen" }.row("row-connection-robot").press()
    page("connection").row("row-routes").press()
    page("routes").row("row-route-D").flip!!(false)
    page("routes") { row("row-route-D").on == false }.row("row-route-A").press()
    dialog<TextDialog>().saved(" Voergang ")
    page("routes") { row("row-route-A").title == "Voergang" }.row("row-read-routes").press()
    page("routes") { "deelroutes 2 3" in row("row-route-B").subtitle }
    shell.back()
    assertEquals("Voergang, Route B, Route C, Route D", page("connection").row("row-routes").subtitle)
    shell.back()
    shell.back()
    assertEquals(listOf("Voergang", "Route B", "Route C"), page("home") { !has("route-D") }.rows.filter { it.badge != null }.map { it.title })
    page("home").press("home-edit")
    page("routes").row("row-route-A").press()
    dialog<TextDialog>().run { assertEquals("Voergang", field.value) ; saved("") }
    page("routes") { row("row-route-A").title == "Route A" }
    shell.back()
    shell.app.command("robot", "schedule/off")
    page("home").press("home-settings")
    page("settings").row("row-logbook").press()
    page("logbook") { rows.isNotEmpty() }.press("logbook-clear")
    dialog<Confirm>().confirmed()
    page("logbook") { rows.isEmpty() }
  }

  @Test fun aSecondRobotAndTheFirstRemoved() = start("setup=done") {
    page("home") { has("route-A") }.press("home-settings")
    page("settings").row("row-add").press()
    page("connect-kind") { has("connect-kind-$ROBOT") }.row("connect-kind-$ROBOT").press()
    page("connect-find") { rows.singleOrNull()?.checked == true }.press("connect-next")   // the one that is there already is left out, the other chosen
    page("connect-details").type("field-name", "Barn 2")
    page("connect-details").type("field-pin", "4321")
    page("connect-details").press("connect-later")
    val home = page("home") { rows.count { it.testId.startsWith("machine-") } == 2 }
    assertEquals(listOf("Demo", "Barn 2"), home.rows.filter { it.testId.startsWith("machine-") }.map { it.title })
    home.row("machine-robot").press()
    page("machine") { has("route-A") }
    shell.back()
    home.press("home-settings")
    page("settings").row("row-connection-robot").press()
    page("connection").press("connection-remove")
    dialog<Confirm>().confirmed()
    page("settings") { !has("row-connection-robot") }
    shell.back()
    assertEquals("Barn 2", page("home") { has("route-A") }.header!!.name)
  }

  @Test fun theFarmWithAHerd() = start("setup=done farm=on") {
    val home = page("home") { has("row-animals") && has("machine-server.101") }
    assertEquals(listOf("4", "20", "1"), home.header!!.facts.map { it.value })   // machines, animals, one alarm
    assertEquals("Milking · 104 Bertha 12 · 4 min", home.row("machine-server.101").subtitle)
    assertEquals(Tone.Error, home.row("machine-server.103").tone)
    assertEquals(Tone.Neutral, home.row("machine-server.102").tone)   // only codes
    assertEquals("Idle · 26 min", home.row("machine-server.102").subtitle)
    home.row("machine-server.102").press()
    assertEquals(emptyList(), page("machine").blocks.filterIsInstance<Note>())
    shell.back()
    home.row("machine-server.103").press()
    assertEquals(listOf("Milk filter is blocked"), page("machine") { blocks.any { it is Note } }.blocks.filterIsInstance<Note>().map { it.title })
    shell.back()
    home.row("machine-server.101").press()
    val robot = page("machine") { has("animal-104") }
    assertEquals(listOf("158", "1812 kg", "3"), robot.header!!.facts.map { it.value })
    robot.row("animal-104").press()
    val bertha = page("animal")
    assertEquals("104 Bertha 12", bertha.title)
    assertEquals("Robot 1", bertha.row("row-at").title)
    shell.back()
    shell.back()
    page("home").row("row-animals").press()
    page("animals") { rows.size == 20 }.type("field-search", "kla")
    assertEquals("117 Klaartje", page("animals") { rows.size == 1 }.rows.single().title)
    shell.back()
    page("home").row("row-animals").press()
    page("animals") { rows.size == 20 }   // the search is over
  }

  /** One of the server's robots, reached itself too: they are one machine once the farmer says so. */
  @Test fun theSameMachineTwice() = start("setup=done farm=on") {
    page("home") { has("machine-server.101") }.press("home-settings")
    page("settings").row("row-add").press()
    page("connect-kind") { has("connect-kind-astronaut") }.row("connect-kind-astronaut").press()
    page("connect-details").type("field-address", "10.4.1.101")
    page("connect-details") { has("row-same") }.row("row-same").press()
    val which = dialog<Choices>()
    assertEquals(listOf("No other", "Robot 1", "Robot 2", "Robot 3"), which.choices.map { it.label })
    which.choices[2].tap()
    page("connect-details") { row("row-same").subtitle == "Robot 2" }.press("connect-later")
    val settings = withTimeout(10_000) { shell.app.state.first { it.settings.same.isNotEmpty() } }.settings
    val (robot, same) = settings.same.entries.single()
    assertEquals("astronaut" to "server.102", settings.connection(robot)!!.driver to same)
    page("home").press("home-settings")
    page("settings") { has("row-connection-$robot") }.row("row-connection-$robot").press()
    page("connection").row("row-same").press()
    dialog<Choices>().choices.first().tap()
    withTimeout(10_000) { shell.app.state.first { it.settings.same.isEmpty() } }
  }

  /** What became of a connection: every animal, every read and every fault, the newest first. */
  @Test fun theLogOfAConnection() = start("setup=done farm=on") {
    page("home") { has("machine-server.101") }.press("home-settings")
    page("settings").row("row-connection-server").press()
    page("connection").row("row-log").press()
    val log = page("source-log") { rows.size > 5 }
    assertEquals("Log of T4C", log.title)
    val now = log.rows.first()
    assertEquals("104 Bertha 12", now.title)
    assertTrue("Robot 1" in now.subtitle && "responder 2100" in now.subtitle, now.subtitle)
    assertEquals(listOf(Tone.Ok, Tone.Error), log.rows.filter { it.title in listOf("Connected", "Not connected") }.take(2).map { it.tone })
    assertTrue(log.rows.any { it.subtitle.startsWith("Read 20 animals") })
    log.type("field-search", "10.4 no answer")
    assertEquals("Not connected", page("source-log") { rows.size == 1 }.rows.single().title)
    page("source-log").tools.single().tap()   // all of it, not only what was found
    val text = shared.single().trim().lines()
    assertTrue(text[0].startsWith("Agrigate ") && ", T4C, t4c, 20" in text[0], text[0])
    assertTrue(text.size > log.rows.size && text.any { it.endsWith(" ${now.title} · ${now.subtitle}") } && text.any { " Not connected · " in it && "10.4" in it })
    assertEquals(text.drop(1).map { it.take(19) }.sorted(), text.drop(1).map { it.take(19) })   // the oldest first
    page("source-log").type("field-search", "nobody")
    page("source-log") { blocks.any { it is Empty && it.testId == "source-log-none" } }.type("field-search", "")
    page("source-log") { rows.size > 5 }.rows.first().press()
    assertEquals("Bertha 12", page("animal").title.substringAfter(' '))
    repeat(2) { shell.back() }
    page("connection")
    repeat(2) { shell.back() }
    page("home").row("machine-server.103").press()
    page("machine").blocks.filterIsInstance<Rows>().first { it.title == "Recently" }.action!!.tap()
    page("source-log") { rows.size > 5 }
  }

  /** Another Agrigate keeps the logs of its own connections; and it is one itself. */
  @Test fun aLogInTheBarn() = start("setup=done") {
    page("home") { has("route-A") }.press("home-settings")
    shell.app.change { it.copy(connections = listOf(Connection("barn", ANOTHER, "barn.local", name = "Barn"))) }
    page("settings") { has("row-connection-barn") }.row("row-connection-barn").press()
    page("connection").row("row-test").press()
    page("connection").row("row-log").press()
    page("source-log") { has("row-source-robot") }.row("row-source-robot").press()
    assertEquals("Connected", page("source-log") { rows.isNotEmpty() && title == "Log of Demo" }.rows.single().title)
    shell.back()
    assertEquals("Log of Barn", page("source-log") { has("row-source-robot") }.title)
  }

  /** The buttons on the wall tell what they did themselves, and where they crashed. */
  @Test fun theLogOfTheButtons() = start("setup=done") {
    page("home") { has("route-A") }.press("home-settings")
    shell.app.change { it.copy(connections = listOf(Connection("barn", ANOTHER, "agrigate-1a2b.local", name = "Barn"))) }
    page("settings") { has("row-connection-barn") }.row("row-connection-barn").press()
    page("connection") { has("row-device") }.row("row-device").press()
    val log = page("device-log") { rows.size == 10 }
    assertEquals("Buttons Barn", log.title)
    assertEquals("robot: refresh: read", log.rows.first().title)
    assertEquals(listOf(Tone.Warn, Tone.Error, Tone.Neutral), log.rows.mapNotNull { it.tone })
    assertTrue(log.note("device-crash")!!.run { title.startsWith("Crashed and started again") && "0x400d8a21" in text })
    log.type("field-search", "routes started")
    assertEquals("robot: routes/A/button: started", page("device-log") { rows.size == 1 }.rows.single().title)
    page("device-log").tools.single().tap()
    val text = shared.single().lines()
    assertTrue(text[0].startsWith("Agrigate demo, Barn, 20") && text[1].startsWith("started again after a crash in task loopTask"))
    assertTrue(text[2].endsWith(" robot: routes/A/button") && text.last { it.isNotEmpty() }.endsWith(" robot: refresh: read") && text.size == 13)
    shell.back()
    page("connection")
  }

  /** How often and how long the robot drove, a month at a time. */
  @Test fun theLogOfItsRuns() = start("setup=done") {
    page("home") { has("screen-runs") }.row("screen-runs").press()
    val month = page("runs") { has("row-count") && has("row-a-day") }
    val days = month.rows.filter { it.testId.startsWith("row-day-") }
    assertEquals(days.sumOf { it.value.substringBefore(' ').toInt() }, month.row("row-count").value.toInt())
    month.row("row-month").press()
    val months = dialog<Choices>().choices
    assertEquals(13 to 0, months.size to months.indexOfFirst { it.selected })
    months[0].tap()   // the same again
    assertEquals(month.row("row-count"), page("runs").row("row-count"))
    months[1].tap()   // of these the demo has every day but the first ones
    val before = page("runs") { has("row-count") && row("row-month").value == months[1].label }
    val day = before.rows.first { it.testId.startsWith("row-day-") && "Route 1: " in it.subtitle }
    assertTrue("9" in before.row("row-a-day").value)
    before.press("runs-share")
    val file = shared.single().lines()
    assertEquals("Runs ${day.testId.substring(8, 15)}.csv", file[0])
    assertEquals("Date;Route 1;Route 2;Not seen;Runs;Time [min]", file[1])
    assertEquals(day.testId.substring(8), file[file.size - 2].substringBefore(';'))
    day.press()
    assertTrue(page("run-day") { rows.isNotEmpty() }.rows.all { it.testId.startsWith("row-run-") || it.testId.startsWith("row-missed-") })
    shell.back()
    assertEquals(months[1].label, page("runs").row("row-month").value)
  }

  /** The web page has only its computer's farm, and that computer's access code. */
  @Test fun theWebPage() = start("setup=done", Platform.Web) {
    val home = page("home") { has("route-A") }
    assertNull(home.note("home-widget-tip"))
    home.press("home-settings")
    val settings = page("settings")
    assertTrue(settings.has("row-code") && !settings.has("row-add"))
    settings.row("row-source-robot").press()   // what became of that computer's connections
    page("source-log")
  }

  @Test fun aComputerThatShares() = start("setup=done", Platform.Desktop) {
    page("home") { has("route-A") }.press("home-settings")
    page("settings").row("row-api").flip!!(true)
    val code = page("settings") { row("row-api").on == true }.row("row-api-code").subtitle
    assertEquals(6, code.length)
    shell.served(Served("http://barn.local:8080", listOf(BooleanArray(1))))
    val shared = page("settings") { blocks.any { it is Qr } }
    assertTrue(shared.blocks.filterIsInstance<Rows>().any { "http://barn.local:8080" in it.footer })
    page("settings").row("row-always-on").flip!!(true)
    page("settings") { row("row-always-on").on == true }.row("row-api-code").press()
    dialog<TextDialog>().saved("")   // no code: for programs on this computer
    page("settings") { blocks.filterIsInstance<Rows>().any { "Only programs on this computer" in it.footer } }
  }

  @Test fun theFarmInHomeAssistant() = start("setup=done", Platform.Desktop) {
    page("home") { has("route-A") }.press("home-settings")
    fun Page.footer() = blocks.filterIsInstance<Rows>().first { it.title == "Home Assistant" }.footer
    val off = page("settings")
    assertFalse(off.has("row-ha-user"))
    off.row("row-ha").flip!!(true)   // where is it?
    dialog<TextDialog>().saved("homeassistant.local")
    assertEquals("homeassistant.local", page("settings") { row("row-ha").on == true }.row("row-ha-address").subtitle)
    val id = shell.app.state.value.settings.homeAssistant.id
    shell.linked(Linked(1))
    page("settings") { "1 machine" in footer() }
    shell.linked(Linked(error = "no answer"))
    page("settings") { footer() == "no answer" }.row("row-ha").flip!!(false)
    page("settings") { row("row-ha").on == false }.row("row-ha").flip!!(true)   // it knows by now, and stays the same farm there
    page("settings") { row("row-ha").on == true }
    assertEquals(id, shell.app.state.value.settings.homeAssistant.id)
    page("settings").row("row-ha-address").press()
    dialog<TextDialog>().saved("")
    page("settings") { row("row-ha").on == false }
  }

  /** The parlour's own computer, with a gate that is played back and a herd's file that is not there. */
  private class Parlour(override var administrator: Boolean) : Computer {
    override fun reaches(over: String) = over == "file" || over == "usbpcap"
    override fun read(address: String, file: String) = error("no $file in '$address'")
    override fun usb(hub: String) = UsbPcapLine(File("../../drivers/vc3/tests/autoselect.pcap").path)   // tests run in native/shared
  }

  private fun parlour(administrator: Boolean, test: suspend (Parlour) -> Unit) = runBlocking {
    val own = Parlour(administrator)
    shell = Shell(FarmApp(DeviceHost(Platform.Desktop, computer = own), MemoryStore().also { AppSettings(language = "en").save(it) }))
    shell.front(true).join()
    until { welcome != null }.welcome!!.start.tap()
    page("connect-kind") { has("connect-kind-here") && has("connect-kind-t4c") }.row("connect-kind-here").press()
    test(own)
  }

  /** What only an administrator reads is saved first, with what the computer does from then on; the app then restarts with those rights. */
  @Test fun thisComputerAsAnAdministrator() = parlour(administrator = false) { own ->
    val here = page("connect-here") { note("connect-administrator") != null }
    assertTrue(here.row("here-dairyplan").on == true && here.row("here-vc3").on == true && here.blocks.none { it is Field })
    assertEquals(listOf("connect-restart"), here.buttons.map { it.testId })
    here.press("connect-restart")
    val background = page("connect-background")
    assertTrue(background.row("row-always-on").on == true && background.row("row-api").on == true)
    assertFalse(shell.app.state.value.needsAdministrator(shell.app.host))   // nothing is saved yet
    background.press("connect-restart")
    withTimeout(10_000) { shell.app.state.first { it.needsAdministrator(shell.app.host) } }
    own.administrator = true
    assertFalse(shell.app.state.value.needsAdministrator(shell.app.host))
    val settings = shell.app.state.value.settings
    assertEquals(listOf("dairyplan", "vc3"), settings.connections.map { it.driver })
    assertTrue(settings.alwaysOn && settings.serving && settings.code.length == 6)
  }

  /** Each program has an outcome of its own; the one that does not work can be pointed out, or left out and added later. */
  @Test fun thisComputersOwnPrograms() = parlour(administrator = true) {
    page("connect-here").press("connect-test")
    val tried = page("connect-here") { row("here-dairyplan").tone == Tone.Error && row("here-vc3").tone == Tone.Ok && buttons.all { it.enabled } }
    assertEquals("no DairyPln\\DpDairy.dat in ''", tried.row("here-dairyplan").subtitle)
    tried.row("row-found").flip!!(false)
    page("connect-here") { row("row-found").on == false }.type("field-address-dairyplan", "D:\\Stal ")
    page("connect-here") { row("here-dairyplan").tone == null }.press("connect-test")
    assertEquals("no DairyPln\\DpDairy.dat in 'D:\\Stal'", page("connect-here") { row("here-dairyplan").tone == Tone.Error && buttons.all { it.enabled } }.row("here-dairyplan").subtitle)
    page("connect-here").row("here-dairyplan").flip!!(false)
    page("connect-here") { has("here-vc3") && buttons.first().testId == "connect-done" }.press("connect-done")
    assertTrue(shell.back())
    page("connect-here") { row("here-dairyplan").on == false }.press("connect-done")
    page("connect-background").row("row-api").flip!!(false)
    page("connect-background") { row("row-api").on == false }.press("connect-done")
    page("home").press("home-settings")
    val settings = shell.app.state.value.settings
    assertEquals(listOf("vc3"), settings.connections.map { it.driver })
    assertTrue(settings.alwaysOn && !settings.serving)

    page("settings").row("row-add").press()   // the herd is still to be had, the gate no more
    page("connect-kind") { has("connect-kind-here") }.row("connect-kind-here").press()
    page("connect-here") { has("here-dairyplan") && !has("here-vc3") }
    repeat(2) { shell.back() }

    page("settings").row("row-connection-${settings.connections.single().id}").press()
    page("connection") { row("row-found").on == true }.row("row-found").flip!!(false)
    dialog<TextDialog>().saved("\\\\.\\USBPcap1")
    page("connection") { row("row-found").let { it.on == false && it.subtitle == "\\\\.\\USBPcap1" } }.row("row-found").flip!!(true)
    page("connection") { row("row-found").on == true }
  }

  /** The real gate's telegrams, as they come by on its cable. */
  @Test fun theLogOfTheGate() = parlour(administrator = true) {
    page("connect-here").row("here-dairyplan").flip!!(false)
    page("connect-here") { row("here-dairyplan").on == false }.press("connect-later")
    page("connect-background").press("connect-done")
    page("home").press("home-settings")
    page("settings").row("row-connection-${shell.app.state.value.settings.connections.single().id}").press()
    page("connection").row("row-log").press()
    val log = page("source-log") { rows.size == 7 }   // each cow identified, and out at once
    assertEquals(listOf("55", "55", "43", "43", "245", "245", "Connected"), log.rows.map { it.title })
    assertEquals(listOf("Went out · Selection gate 1:4 · responder 55", "Identified · Selection gate 1:4 · responder 55"), log.rows.take(2).map { it.subtitle })
    assertTrue(log.rows.first().value.matches(Regex("\\d\\d:\\d\\d:\\d\\d")))
  }

  /** Anything on the network can be read by another computer as well: this one goes on only when that is said. */
  @Test fun aServerOnAComputer() = start("setup=no", Platform.Desktop) {
    until { welcome != null }.welcome!!.start.tap()
    page("connect-kind") { has("connect-kind-t4c") && !has("connect-kind-here") }.row("connect-kind-t4c").press()
    page("connect-details").type("field-address", "10.4.1.1")
    page("connect-details") { buttons.all { it.enabled } }.press("connect-test")
    val works = page("connect-details") { note("connect-result")?.tone == Tone.Ok }
    assertEquals("Connected to Lely T4C", works.note("connect-result")!!.title)
    works.press("connect-done")
    val background = page("connect-background")
    assertTrue(background.row("row-always-on").on == false && background.row("row-api").on == false)
    background.press("connect-done")
    page("home")
    assertFalse(shell.app.state.value.settings.run { alwaysOn || serving })
  }

  @Test fun aServiceOnTheInternet() = start("setup=done farm=on") {
    page("home") { has("row-robots") || rows.isNotEmpty() }.press("home-settings")
    page("settings") { has("row-add") }.row("row-add").press()
    page("connect-kind") { has("connect-kind-crv") }.row("connect-kind-crv").press()
    val details = page("connect-details")
    assertTrue(details.buttons.none { it.enabled })
    assertEquals(listOf("field-name", "field-user", "field-password"), details.blocks.filterIsInstance<Field>().map { it.testId })   // CRV says itself which farm it is
    details.type("field-user", " farmer@example.com ")
    details.type("field-password", "a password")
    page("connect-details") { buttons.all { it.enabled } }.press("connect-test")
    val works = page("connect-details") { note("connect-result")?.tone == Tone.Ok }
    assertEquals("Connected to CRV", works.note("connect-result")!!.title)
    works.press("connect-done")
    val added = withTimeout(10_000) { shell.app.state.first { s -> s.settings.connections.any { it.driver == "crv" } } }.settings.connections.first { it.driver == "crv" }
    assertEquals("farmer@example.com" to emptyMap(), added.user to added.farm)
    page("home").press("home-settings")
    page("settings") { has("row-connection-${added.id}") }.row("row-connection-${added.id}").press()
    val there = page("connection") { has("row-user") }
    assertFalse(there.has("row-address") || there.has("row-found") || there.has("row-farm-ubn"))
  }

  @Test fun whatIsReadOfAServer() = start("setup=done farm=on") {
    page("home") { has("row-robots") || rows.isNotEmpty() }.press("home-settings")
    page("settings") { has("row-connection-server") }.row("row-connection-server").press()
    page("connection") { has("row-read-presence") }.row("row-read-presence").flip!!(false)
    page("connection") { row("row-read-presence").on == false }.row("row-read-machines").flip!!(false)
    page("connection") { row("row-read-machines").on == false }.row("row-read-animals").flip!!(false)   // something has to be read
    assertEquals(setOf("animals"), shell.app.state.value.settings.connection("server")!!.read)
    page("connection").row("row-read-machines").flip!!(true)
    page("connection") { row("row-read-machines").on == true }.row("row-read-presence").flip!!(true)
    withTimeout(10_000) { shell.app.state.first { it.settings.connection("server")!!.read.isEmpty() } }
  }
}
