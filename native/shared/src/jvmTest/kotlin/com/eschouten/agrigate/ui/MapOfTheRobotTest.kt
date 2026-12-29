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

  /** From the list of its steps to the simulated robot's display and back. */
  @Test fun aStepIsChanged() = runBlocking {
    val robot = simulator("--schedule", "on")
    val shell = Shell(simulated(robot))
    shell.front(true).join()
    shell.app.until { machine("robot") != null }
    shell.app.command("robot", "routes/steps/read")
    shell.open(shell.ui.value, Screen.OfMap("robot"))
    suspend fun page(seen: Page.() -> Boolean) = withTimeout(60_000) { shell.display.first { it.page?.run { id == "map" && seen() } == true }.page!! }
    fun Page.steps() = blocks.filterIsInstance<Rows>().getOrNull(1)?.rows.orEmpty()
    suspend fun ask(typed: String) {
      (page { steps().any { it.id == "step-4" && it.enabled } }.steps()[3].tap!!)()
      (shell.ui.value.dialog as TextDialog).saved(typed)
    }

    val before = page { steps().isNotEmpty() }.steps()
    assertEquals(listOf("1. Vult water", "2. Volgt de muur links", "3. Draait 90° naar rechts", "4. Rijdt rechtuit"), before.take(4).map { it.title })
    assertEquals(listOf("", "20,00 m", "", "3,00 m"), before.take(4).map { it.subtitle })
    assertEquals(listOf(2, 4, 6, 8), before.indices.filter { before[it].tap != null }.map { it + 1 })
    for (wrong in listOf("ver", "4,5", "0")) {
      ask(wrong)
      assertEquals(null, shell.ui.value.dialog)
      assertEquals("Vul meters in, hooguit 1 meter korter of langer dan nu.", shell.ui.value.toast?.text)
    }
    ask("2,95")
    val sure = shell.ui.value.dialog as Confirm
    assertEquals("Stap 4 van route 1 naar 2,95 m?", sure.title)
    sure.confirmed()
    page { steps().getOrNull(3)?.subtitle == "2,95 m" }
    page { blocks.any { it is Note && it.testId == "map-changed" } }
    shell.close()
    shell.app.close()
    robot.saw().pressed.run { assertEquals(listOf(1, 0, 0), listOf("soft1", "soft2", "soft3").map { key -> count { it == key } }) }   // yes, once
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
    assertEquals(listOf("Route 1", "Route 2", "Route 4"), read.blocks.filterIsInstance<Rows>().first().rows.map { it.title })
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
