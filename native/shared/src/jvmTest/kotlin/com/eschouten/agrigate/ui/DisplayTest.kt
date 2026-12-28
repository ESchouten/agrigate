// Pictures of the robot's display that are drawn by the page they are on, as their numbers are not known.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.EventKind
import com.eschouten.agrigate.api.LogLine
import com.eschouten.agrigate.api.Panel
import com.eschouten.agrigate.api.Panel.Display.Picture
import com.eschouten.agrigate.api.Panel.Display.Text
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotEquals
import kotlin.test.assertTrue

class DisplayTest {
  private fun page(title: String, vararg pictures: Picture) = Panel.Display(texts = listOf(Text(25, 3, title)), pictures = pictures.toList())
  private fun Drawing.says() = shapes.filterIsInstance<Letters>().map { it.text }
  private fun Drawing.dots() = shapes.filter { it !is Letters }.flatMap { if (it is Filled) it.dots else (it as Stripe).dots }

  @Test fun theRobotAtItsCharger() {
    fun at(left: Boolean) = drawing(page("HANDM. LADER", Picture(49, 16, if (left) 90 else 91), Picture(if (left) 9 else 87, 14, 92)), Panel.Charger(left, !left))
    for (side in listOf(true, false)) {
      assertEquals(listOf("HANDM. LADER"), at(side).says())   // no number of a picture
      assertTrue(at(side).dots().all { it.x in 0f..128f && it.y in 0f..64f })
    }
    assertTrue(at(true).dots().any { it.x < 40 } && at(true).dots().none { it.x > 80 })   // the battery is on the side of the charger
    assertTrue(at(false).dots().any { it.x > 87 } && at(false).dots().none { it.x < 47 })
    assertEquals(listOf("HANDBEDIENING", "90"), drawing(page("HANDBEDIENING", Picture(49, 16, 90))).says().sorted().reversed())   // elsewhere it is not known
  }

  @Test fun theWheelTurns() {
    val three = (93..95).map { drawing(page("Calibrate Gyro", Picture(54, 38, it))) }
    for (wheel in three) assertEquals(listOf("Calibrate Gyro"), wheel.says())
    assertEquals(3, three.toSet().size)
    assertEquals(three[0], drawing(page("Calibrate Gyro", Picture(54, 38, 96))))
    assertNotEquals(three[0], three[1])
  }

  @Test fun howLongItWasAway() {
    fun line(minute: Int, kind: EventKind) = LogLine(minute.toLong(), "2026-12-28T10:${minute.toString().padStart(2, '0')}:00.000Z", kind)
    val lines = listOf(line(50, EventKind.Online), line(40, EventKind.Offline), line(35, EventKind.Note), line(20, EventKind.Offline), line(10, EventKind.Online))   // the newest first
    assertEquals(listOf(30 * 60_000L, null, null, null, null), lines.indices.map { lines.awayBefore(it) })
  }
}
