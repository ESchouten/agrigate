// The map on the simulated robot, through the core and its driver: its routes are read from its display, and it is
// followed while it drives one of them.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.pressed
import com.eschouten.agrigate.saw
import com.eschouten.agrigate.simulated
import com.eschouten.agrigate.simulator
import com.eschouten.agrigate.until
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

class MapOfTheRobotTest {
  @AfterTest fun reset() {
    FarmApp.current = null
  }

  @Test fun itsRoutesAreReadAndFollowed() = runBlocking {
    val robot = simulator("--schedule", "off", "--step-seconds", "2")
    val shell = Shell(simulated(robot))
    shell.front(true).join()
    shell.app.until { machine("robot") != null }
    shell.open(shell.ui.value, Screen.OfMap("robot"))
    suspend fun page(seen: Page.() -> Boolean) = withTimeout(60_000) { shell.display.first { it.page?.run { id == "map" && seen() } == true }.page!! }
    fun Page.status() = blocks.filterIsInstance<Note>().firstOrNull { it.testId == "map-status" }?.text.orEmpty()
    fun Page.press(testId: String) = buttons.first { it.testId == testId }.tap()

    assertEquals("Routes gelezen", shell.app.command("robot", "routes/steps/read").message)
    val read = page { blocks.any { it is Drawn } && buttons.any { it.testId == "map-follow" && it.enabled } }
    assertEquals(listOf("Route 1", "Route 2", "Route 4"), read.blocks.filterIsInstance<Rows>().single().rows.map { it.title })
    assertTrue(read.blocks.filterIsInstance<Drawn>().single().drawing.shapes.any { it is Stripe && it.ink == Ink.Wall })

    read.press("map-follow")   // first: the simulated robot begins anew with every connection
    page { status() == "De robot rijdt nu niet." }
    assertEquals("started", shell.app.command("robot", "routes/A/start").done)
    val driving = page { status().startsWith("Route 1, stap 5 van 10") }
    assertTrue(driving.blocks.filterIsInstance<Drawn>().single().drawing.shapes.any { it is Filled && it.ink == Ink.Robot })
    page { status().startsWith("Route 1, stap 6 van 10") }.press("map-unfollow")
    shell.close()
    shell.app.close()
    assertTrue(robot.saw().pressed.none { it == "soft2" || it == "prog" })
  }
}
