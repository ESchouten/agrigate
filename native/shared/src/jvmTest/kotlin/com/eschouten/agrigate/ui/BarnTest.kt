// The map made of routes: which walls there are, and where the routes lie between them.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.OwnRoute
import com.eschouten.agrigate.api.RouteStep
import com.eschouten.agrigate.host.DemoRobot
import kotlin.math.abs
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull
import kotlin.test.assertTrue

class BarnTest {
  private val demo = DemoRobot.OWN
  private fun follow(side: String, meters: Double?) = RouteStep("WANDVOLG_DST", "followWall", side, meters)
  private fun straight(meters: Double?) = RouteStep("RECHTUIT_DST", "straight", distance = meters)
  private fun corner(degrees: Double) = RouteStep("HOEK", "corner", angle = degrees)
  private val water = RouteStep("WATERVULLEN", "water", "left", 0.0, back = 0.5)
  private val charger = RouteStep("LADER_DRIVE", "charger")

  @Test fun anAlleyHasOneWallOnEachSide() {
    val barn = Barn(demo)
    val outer = barn.walls.filter { it.up && it.side == 1 && abs(it.at) < 1 }
    assertEquals(1, outer.map { it.at }.distinct().size)   // three routes follow it, and one keeps 1.2 m from it
    assertEquals(-HALF, outer.first().at, 0.001)
    val end = barn.walls.filter { !it.up && it.at < -30 }
    assertEquals(1, end.map { it.at }.distinct().size)
    assertEquals(-31.5 - HALF, end.first().at, 0.1)
  }

  @Test fun aPassageIsOpen() {
    val barn = Barn(demo)
    val between = barn.walls.filter { it.up && it.at in 2.0..4.0 }
    assertTrue(between.isNotEmpty())
    for (w in between) assertTrue(barn.way(3)!!.stretches[3].at(0.5).y !in w.from..w.to, "$w")   // route 3 drives through there
  }

  @Test fun noRouteDrivesInAWall() {
    val barn = Barn(demo)
    for (way in barn.ways) for (s in way.stretches.filter { it.step.kind == "followWall" }) for (p in s.spots.drop(1))
      for (w in barn.walls.filter { it.side != 0 && p.along(it.up) in it.from..it.to }) assertTrue(abs(p.across(w.up) - w.at) > HALF - 0.01, "${way.number} $p $w")
  }

  @Test fun itEndsWhereItBegan() {
    for (way in Barn(demo).ways) {
      assertEquals(Lies.Around, way.lies)
      assertEquals(0.0, way.spots.last().x, 0.05)
      assertEquals(0.0, way.spots.last().y, 0.05)
    }
  }

  /** The robot shows "e" for a distance that ends at a bump. */
  @Test fun aDistanceThatIsNotTold() {
    val way = Barn(listOf(OwnRoute(1, listOf(water, follow("left", 20.0), corner(180.0), straight(null), corner(180.0), charger)))).ways.single()
    assertEquals(19.5, way.stretches[3].length, 0.1)
  }

  @Test fun aRouteThatOnlyEndsAtTheCharger() {
    val way = Barn(listOf(OwnRoute(4, listOf(follow("right", 8.0), charger)))).ways.single()
    assertEquals(Lies.Back, way.lies)
    assertEquals(8.0, way.spots.first().y, 0.01)
  }

  @Test fun aRouteFromNowhereMakesNoWalls() {
    val barn = Barn(demo + OwnRoute(9, listOf(follow("right", 8.0), corner(90.0), follow("right", 5.0))))
    assertEquals(Barn(demo).walls, barn.walls)
    assertEquals(false, barn.way(9)!!.known)
  }

  @Test fun nothingToDraw() {
    val barn = Barn(listOf(OwnRoute(3)))
    assertTrue(barn.ways.isEmpty() && barn.walls.isEmpty())
    assertNull(barn.water)
  }

  /** Lengths of zero and corners alone neither end it nor have it divide by them. */
  @Test fun aRouteWithoutLength() {
    val barn = Barn(listOf(OwnRoute(1, listOf(water.copy(back = null), corner(90.0), straight(0.0), charger))))
    val drawing = barn.drawing(barn.ways.single(), barn.ways.single().stretches[2].at(0.5), 3)
    assertTrue(drawing.width.isFinite() && drawing.shapes.filterIsInstance<Line>().flatMap { it.dots }.all { it.x.isFinite() && it.y.isFinite() })
  }
}
