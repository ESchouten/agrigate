// The map made of routes: which walls there are, and where the routes lie between them.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.OwnRoute
import com.eschouten.agrigate.api.RouteStep
import com.eschouten.agrigate.host.DemoRobot
import kotlin.math.abs
import kotlin.math.round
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
    assertEquals(1, outer.map { it.at }.distinct().size)   // three routes follow it, and one keeps 1.65 m from it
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

  /** It follows the front of the cubicles, and bumps into the wall 1.3 m behind it where there are none. */
  @Test fun theWallBehindTheCubicles() {
    val route = listOf(water, follow("left", 10.5), corner(90.0), follow("left", 5.0), straight(1.5), corner(-90.0), straight(1.3).copy(untilBump = true), corner(180.0), straight(11.3), corner(90.0), straight(6.5), corner(90.0), charger)
    val across = Barn(listOf(OwnRoute(1, route))).walls.filter { !it.up }.sortedBy { it.at }
    assertEquals(listOf(-11.3 - HALF, -10.0 - HALF), across.map { round(it.at * 100) / 100 })
    assertTrue(across.first().from > 5 && across.last().to < 6.5, "$across")
  }

  /** It comes through the wall that it follows from there. */
  @Test fun aPassageBesideWhichItGoesOn() {
    val along = OwnRoute(1, listOf(water, corner(180.0), follow("right", 20.0), corner(180.0), follow("left", 20.0), charger))
    val through = OwnRoute(2, listOf(straight(5.0), corner(-90.0), follow("left", 10.0), charger))
    val wall = Barn(listOf(along, through)).walls.filter { it.up && abs(it.at + HALF) < 0.1 }
    assertEquals(listOf(true, false, true), listOf(5.0, 10.0, 15.0).map { y -> wall.any { y in it.from..it.to } }, "$wall")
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

  /** Without water it began at the charger as well when it comes back to just before that: the charger is where it
   *  begins, and its last step drives the rest by itself. */
  @Test fun theLastStepDrivesToTheCharger() {
    val way = Barn(listOf(OwnRoute(1, listOf(follow("left", 20.0), corner(180.0), straight(22.5), corner(180.0), charger)))).ways.single()
    assertEquals(Lies.Short, way.lies)
    assertEquals(listOf(0.0, 0.0, -20.0), listOf(way.spots.first().x, way.spots.first().y, way.stretches[0].spots.last().y))
    assertEquals(2.5, way.stretches.last().length, 0.1)
    assertEquals(0.0, way.spots.last().y, 0.01)
  }

  /** Around a block of cubicles, 2.4 by 14 m: also its short sides, and where it drives along it to the charger. */
  @Test fun aBlockHasFourSides() {
    fun along(meters: Double) = listOf(straight(0.45), follow("left", meters), straight(0.45), corner(-90.0))
    val route = listOf(follow("left", 0.5), straight(0.9), corner(-90.0)) + along(2.4) + along(14.0) + along(2.4) + listOf(straight(0.45), follow("left", 10.0), charger)
    val sides = Barn(listOf(OwnRoute(1, route))).walls.map { w -> "${w.up} " + listOf(w.at, w.from, w.to).joinToString(" ") { "${round(it).toInt()}" } }
    assertEquals(setOf("true 0 -1 13", "true -3 -1 13", "false -1 -3 0", "false 13 -3 0"), sides.toSet(), "$sides")
  }

  /** What another route met soon after the charger is surer than what this one met at its end: both stay two walls. */
  @Test fun twoRoutesAndTheWallBehindTheCubicles() {
    fun front(meters: Double) = straight(meters).copy(untilBump = true)
    val one = listOf(front(3.0), corner(-90.0), follow("right", 6.0), corner(90.0), front(1.5), corner(180.0), follow("right", 14.0),
      corner(180.0), straight(12.0), corner(90.0), straight(6.0), corner(90.0), straight(5.0), corner(180.0), charger)
    val two = listOf(front(3.6), corner(90.0), follow("left", 6.0), corner(180.0), straight(6.0), corner(-90.0), straight(5.6), corner(180.0), charger)
    val across = Barn(listOf(OwnRoute(1, one), OwnRoute(2, two))).walls.filter { !it.up && it.side == 1 }.map { it.at }.distinct().sorted()
    assertEquals(2, across.size, "$across")
    assertTrue(across[1] - across[0] in 0.9..1.6, "$across")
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
    assertTrue(drawing.width.isFinite() && drawing.shapes.filterIsInstance<Stripe>().flatMap { it.dots }.all { it.x.isFinite() && it.y.isFinite() })
  }
}
