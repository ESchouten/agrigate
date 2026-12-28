// A map of the barn, made of nothing but the robot's own routes (api/openapi.yaml, RouteSteps). They are laid out
// step by step from the charger, where the robot faces up; what it follows, keeps a distance from or bumps into
// is a wall. The same wall is met on many passes, that never agree to the decimeter: per side of an alley it is
// one straight wall, open where a route drives through it. In meters, to the right and down.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.OwnRoute
import com.eschouten.agrigate.api.RouteStep
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.round
import kotlin.math.sign
import kotlin.math.sin

/** Half of what it cleans, 0.9 m wide. */
internal const val HALF = 0.45
private const val ALLEY = 1.4       // two walls on the same side that are closer than this are one
private const val PASSAGE = 0.7     // half of what is open where a route drives through a wall

/** A place on the way; [heading] in degrees, 0 is up, 90 to the right. */
internal data class Spot(var x: Double, var y: Double, val heading: Double) {
  /** Across a wall that runs [up] (x), or one that does not (y); and along it. */
  fun across(up: Boolean) = if (up) x else y
  fun along(up: Boolean) = if (up) y else x
  fun moveAcross(up: Boolean, to: Double) { if (up) x = to else y = to }
}

/** A step as it lies in the barn. [wall]: so far to the right of the robot's middle there is one, below 0 to the left. */
internal class Stretch(val step: RouteStep, val spots: List<Spot>, val wall: Double?) {
  val told = spots.last().copy()               // where it ends by the steps alone
  var against: Pair<Boolean, Double>? = null   // it lies against a wall that runs up or not, there
  val length get() = spots.length()
  /** Where the robot is at [part], 0..1, of it. */
  fun at(part: Double): Spot {
    val total = length
    if (total < 0.01) return spots[min(spots.lastIndex, (part * spots.size).toInt())]
    var left = part * total
    for ((a, b) in spots.zipWithNext()) {
      val d = hypot(b.x - a.x, b.y - a.y)
      if (d > 0 && left <= d) return (left / d).let { k -> Spot(a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.heading + (b.heading - a.heading) * k) }
      left -= d
    }
    return spots.last()
  }
}

/** Where a route lies: from the charger and back, the same but for the last bit ([Short]), from it, up to it, or not known. */
internal enum class Lies { Around, Short, From, Back, Unknown }

internal class Way(val number: Int, val stretches: List<Stretch>, val lies: Lies) {
  val known get() = lies != Lies.Unknown && stretches.isNotEmpty()
  val spots get() = stretches.flatMap { it.spots }
  val length get() = stretches.sumOf { it.length }
}

/** [side]: where the robot drives, seen from it: 1 right of it or below it, -1 the other side, 0 both. */
internal data class Wall(val up: Boolean, val side: Int, val at: Double, val from: Double, val to: Double)

internal class Barn(routes: List<OwnRoute>) {
  val ways: List<Way> = routes.filter { it.steps.isNotEmpty() }.map(::layOut)
  val walls: List<Wall>
  /** Which way the barn lies from the charger: 1 down, -1 up. */
  private val far = ways.filter { it.known }.flatMap { it.spots }.let { all -> if (all.maxOfOrNull { it.y } ?: 0.0 > -(all.minOfOrNull { it.y } ?: 0.0)) 1 else -1 }
  /** The far end of the barn; null: no route runs along it. */
  private val end: Double?

  init {
    end = toOneEnd()
    var found = emptyList<Wall>()
    repeat(2) {   // with the tracks against the walls it is clear where the routes really drive through one
      found = findWalls()
      ways.filter { it.known }.forEach(::layAgainst)
    }
    walls = found
    for (s in ways.filter { it.known }.flatMap { it.spots }) for (w in walls) {   // never in a wall
      if (s.along(w.up) !in w.from..w.to) continue
      val d = s.across(w.up) - w.at
      val side = if (w.side != 0) w.side.toDouble() else if (d < 0) -1.0 else 1.0
      if (d * side > -2 * HALF && d * side < HALF) s.moveAcross(w.up, w.at + side * HALF)
    }
  }

  fun way(number: Int?) = ways.firstOrNull { it.number == number }

  /** Where the water comes from: next to where the robot fills its tank. */
  val water: Dot? get() = ways.firstOrNull { it.known && it.stretches.first().step.kind == "water" }?.stretches?.first()?.let { s ->
    val p = s.spots.maxBy { hypot(it.x - s.spots[0].x, it.y - s.spots[0].y) }
    val t = p.heading * PI / 180
    val d = (if (s.step.side == "left") -1 else 1) * (HALF + 0.9)
    Dot((p.x + cos(t) * d).toFloat(), (p.y + sin(t) * d).toFloat())
  }

  // ---- the way of a route

  private fun layOut(route: OwnRoute): Way {
    val steps = route.steps
    val starts = steps.first().kind == "water"   // that is at the charger
    val ends = steps.last().kind == "charger"
    var all = walk(if (starts && ends) guess(steps) else steps, 0.0)
    val last = all.last().spots.last()
    val lies = when {
      starts && ends -> Lies.Around
      starts -> Lies.From
      // without water it began at the charger when it comes back to just before that, facing the same way
      ends && abs(last.x) < 2 && last.y in -1.0..5.0 && cos(last.heading * PI / 180) > 0.7 -> Lies.Short
      ends -> Lies.Back
      else -> Lies.Unknown
    }
    when (lies) {
      Lies.Around -> close(all)
      Lies.Short -> last.run { x = 0.0; y = 0.0 }   // the last step drives on to the charger, it does not tell how far
      Lies.Back -> {   // laid back from its end, where it faces up
        all = walk(steps, -quarters(all.last().spots.last().heading) * 90.0)
        val (x, y) = all.last().spots.last().let { it.x to it.y }
        for (s in all.flatMap { it.spots }) { s.x -= x; s.y -= y }
      }
      else -> {}
    }
    return Way(route.number, all, lies)
  }

  /** Dead reckoning. The barn is square: along a wall its heading is a multiple of 90 degrees. */
  private fun walk(steps: List<RouteStep>, from: Double): List<Stretch> {
    var x = 0.0
    var y = 0.0
    var heading = from
    var walled = false   // the step before ran along a wall
    var followed: Double? = null   // that it was against
    return steps.map { step ->
      val spots = mutableListOf(Spot(x, y, heading))
      fun go(meters: Double) {
        x += meters * sin(heading * PI / 180)
        y -= meters * cos(heading * PI / 180)
        spots += Spot(x, y, heading)
      }
      var wall: Double? = null
      val along = step.kind == "followWall" || step.kind == "alongWall"
      if (step.kind == "corner") {
        step.back?.takeIf { it != 0.0 }?.let { go(-it) }
        val turn = (step.angle ?: 0.0) / TURNS
        repeat(TURNS) {
          heading += turn / 2
          val on = abs(turn) * PI / 180 * (step.radius ?: 0.0)
          val was = heading
          heading += turn / 2
          x += on * sin(was * PI / 180)
          y -= on * cos(was * PI / 180)
          spots += Spot(x, y, heading)
        }
      } else {
        if (along) heading = quarters(heading) * 90.0
        else if (!walled) heading += step.gyro ?: 0.0   // since the last corner: after a wall that is the turn the wall already gave
        spots += Spot(x, y, heading)
        step.distance?.takeIf { it != 0.0 }?.let(::go)
        if (step.kind == "charger") {   // it drives on along the wall that it followed up to there
          spots += Spot(x, y, heading)
          wall = followed
        } else if (along && step.side != null) wall = max(HALF, step.wall ?: 0.0) * if (step.side == "right") 1 else -1   // that is from its middle
        step.back?.takeIf { it != 0.0 }?.let { go(-it) }
      }
      walled = along
      followed = wall.takeIf { step.kind == "followWall" }
      Stretch(step, spots, wall)
    }
  }

  /** A distance that the robot does not tell: with which it ends nearest to where it began. */
  private fun guess(steps: List<RouteStep>): List<RouteStep> {
    val all = steps.toMutableList()
    val open = all.indices.filter { all[it].distance == null && all[it].kind in listOf("followWall", "alongWall", "straight") }
    fun ends(i: Int, distance: Double): Spot {
      all[i] = all[i].copy(distance = distance)
      return walk(all, 0.0).last().spots.last()
    }
    for (i in open) all[i] = all[i].copy(distance = 0.0)
    repeat(if (open.isEmpty()) 0 else 30) {
      for (i in open) {
        val was = all[i].distance!!
        val a = ends(i, 0.0)
        val b = ends(i, 1.0)
        val dx = b.x - a.x
        val dy = b.y - a.y
        val q = dx * dx + dy * dy
        all[i] = all[i].copy(distance = if (q > 0) (-(a.x * dx + a.y * dy) / q).coerceIn(0.0, 150.0) else was)
      }
    }
    return all
  }

  /** It ends where it began: what is left of the error is spread along the way. */
  private fun close(all: List<Stretch>) {
    val total = max(all.sumOf { it.length }, 0.01)
    val gap = all.last().spots.last().copy()
    var run = 0.0
    for (s in all) {
      var (px, py) = s.spots[0]
      for (p in s.spots) {
        run += hypot(p.x - px, p.y - py)
        px = p.x
        py = p.y
        p.x -= gap.x * run / total
        p.y -= gap.y * run / total
      }
    }
  }

  // ---- the end wall

  /** The steps of a route that follow the far end, and where that is by them. */
  private fun alongEnd(way: Way): Map<Stretch, Double> {
    val most = way.spots.maxOf { it.y * far }
    return way.stretches.filter { s ->
      val q = quarters(s.spots.last().heading)
      s.step.kind == "followWall" && abs(q) % 2 == 1 && sin(q * PI / 2) * s.wall!! * far > 0 && most > 20 && s.spots[0].y * far > most - 5
    }.associateWith { (it.spots[1].y + it.spots.last().y) / 2 + far * HALF }
  }

  /** All routes run along the same one: the way in between gives way a little. */
  private fun toOneEnd(): Double? {
    val hits = ways.filter { it.known }.associateWith(::alongEnd).filterValues { it.isNotEmpty() }
    if (hits.isEmpty()) return null
    val all = hits.values.map { it.values.average() }.sorted()
    val end = (all[(all.size - 1) / 2] + all[all.size / 2]) / 2
    for ((way, its) in hits) {
      val fix = mutableListOf<Pair<Double, Double>>()   // so far along the route, so much to move
      if (way.lies != Lies.Back) fix += 0.0 to 0.0
      var run = 0.0
      for (s in way.stretches) {
        val length = s.length
        its[s]?.let { fix += run to end - it; fix += run + length to end - it }
        run += length
      }
      if (way.lies != Lies.From) fix += run to 0.0
      run = 0.0
      for (s in way.stretches) {
        var (px, py) = s.spots[0]
        for (p in s.spots) {
          run += hypot(p.x - px, p.y - py)
          px = p.x
          py = p.y
          p.y = far * min((p.y + between(fix, run)) * far, end * far - HALF)
        }
      }
    }
    return end
  }

  private fun between(fix: List<Pair<Double, Double>>, at: Double): Double {
    if (at <= fix[0].first) return fix[0].second
    for ((a, b) in fix.zipWithNext()) if (at <= b.first) {
      val w = b.first - a.first
      return if (w > 0) a.second + (b.second - a.second) * (at - a.first) / w else b.second
    }
    return fix.last().second
  }

  // ---- the walls

  /** A wall as one step of a [way] met it, so far along that ([run]) and that far from the charger ([away]). [told]:
   *  where it is by the steps alone; [touch]: it was against it. */
  private class Met(
    val way: Way, val run: Double, val away: Double, val up: Boolean, val side: Int, val at: Double, val told: Double, val from: Double, val to: Double, val touch: Boolean, val by: Stretch?,
  ) {
    /** What it drove along tells it best (0.1 m), and what it met soon after the charger: it goes off by 1 % of its way. */
    val sure = 1 / ((if (touch && by != null) 0.01 else 0.09) + (away / 100).pow(2))
    val bump get() = by == null
    val length get() = to - from
  }
  private class Piece(var from: Double, var to: Double, var bump: Boolean, var along: Double)
  private class Line(val up: Boolean, var side: Int, var at: Double, val parts: List<Met>) {
    val from = parts.minOf { it.from }
    val to = parts.maxOf { it.to }
    val length = parts.sumOf { it.length }
    var open = emptyList<Double>()
    var pieces = mutableListOf<Piece>()
  }

  private fun met(): List<Met> {
    val seen = mutableListOf<Met>()
    for (way in ways.filter { it.known }) {
      var run = 0.0
      for (s in way.stretches) {
        val before = run
        run += s.length
        fun away(since: Double) = when (way.lies) { Lies.Around -> min(since, way.length - run); Lies.Back -> way.length - run; else -> since }
        val b = s.spots.last()
        val q = quarters(b.heading)
        val up = abs(q) % 2 == 0
        if (s.wall != null) {
          val a = s.spots[1]
          val off = (if (up) cos(q * PI / 2) else sin(q * PI / 2)) * s.wall
          val from = min(a.along(up), b.along(up))
          val to = max(a.along(up), b.along(up))
          if (to - from > 0.2) seen += Met(way, run, away(before), up, if (off > 0) -1 else 1, (a.across(up) + b.across(up)) / 2 + off, s.told.across(up) + off, from, to, s.step.kind != "alongWall", s)
        }
        if (s.step.untilBump) {   // straight in front of it
          val ahead = if (up) -cos(q * PI / 2) else sin(q * PI / 2)
          seen += Met(way, run, away(run), !up, if (ahead > 0) -1 else 1, b.across(!up) + ahead * HALF, s.told.across(!up) + ahead * HALF, b.along(!up) - HALF, b.along(!up) + HALF, touch = true, by = null)
        }
      }
    }
    return seen.sortedByDescending { it.length }
  }

  /** One route was against both, soon after each other, in places too far apart for one wall: as the front of the
   *  cubicles and the wall behind them. */
  private fun differ(p: Line, q: Line) = p.parts.any { a ->
    a.touch && q.parts.any { b -> b.touch && a.way == b.way && abs(a.told - b.told) > 1 + 0.01 * abs(a.run - b.run) }
  }

  private fun join(walls: MutableList<Line>, same: (Line, Line) -> Boolean, make: (Line, Line) -> Pair<Int, Double>) {
    var again = true
    while (again) {
      again = false
      search@ for (i in walls.indices) for (j in i + 1..walls.lastIndex) {
        val p = walls[i]
        val q = walls[j]
        if (p.up != q.up || !same(p, q)) continue
        val (side, at) = make(p, q)
        walls[i] = Line(p.up, side, at, p.parts + q.parts)
        walls.removeAt(j)
        again = true
        break@search
      }
    }
  }

  private fun findWalls(): List<Wall> {
    fun apart(p: Line, q: Line) = max(p.from, q.from) - min(p.to, q.to)   // below 0: next to each other
    fun mean(p: Line, q: Line) = (p.at * p.length + q.at * q.length) / (p.length + q.length)
    val walls = met().map { Line(it.up, it.side, it.at, listOf(it)) }.toMutableList()
    for (near in listOf(ALLEY / 3, ALLEY))   // what is surely one first
      join(walls, { p, q -> p.side == q.side && abs(p.at - q.at) < near && apart(p, q) < 10 && !differ(p, q) }) { p, q -> p.side to mean(p, q) }
    walls.removeAll { w -> w.length < 3 && w.parts.none { it.bump } && w.parts.filter { it.touch }.sumOf { it.length } < 1 }   // that says too little
    for (w in walls) {
      w.at = w.parts.sumOf { it.at * it.sure } / w.parts.sumOf { it.sure }
      if (!w.up && w.side == -far && end != null && abs(w.at - end) < 2.5 && walls.none { abs(it.at - end) < abs(w.at - end) && differ(it, w) }) w.at = end
    }
    join(walls, { p, q -> p.side == q.side && abs(p.at - q.at) < ALLEY && apart(p, q) < 0 && !differ(p, q) }) { p, q -> p.side to if (p.length >= q.length) p.at else q.at }
    for (w in walls) w.parts.filter { it.touch }.minByOrNull { it.away }?.takeIf { it.away < 1 }?.let { w.at = it.at }   // at the charger: there the map begins
    // a thin wall between two alleys, seen from both sides
    join(walls, { p, q -> p.side + q.side == 0 && p.side != 0 && apart(p, q) <= 0 && (if (p.side > 0) p.at - q.at else q.at - p.at).let { it > -HALF && it < 1 } }) { p, q -> 0 to mean(p, q) }
    for (w in walls) {
      w.open = through(w)
      for (p in w.parts.sortedBy { it.from }) {   // only where it was really met: a longer piece in between is a passage
        val last = w.pieces.lastOrNull()
        val along = if (p.bump) 0.0 else p.length
        if (last != null && p.from - last.to < 2) {
          last.to = max(last.to, p.to)
          last.bump = last.bump || p.bump
          last.along += along
        } else w.pieces += Piece(p.from, p.to, p.bump, along)
      }
      // hardly followed, and others drive straight through it: a gate, or a small error
      w.pieces.removeAll { p -> p.along < 3 && w.open.any { it > p.from + PASSAGE && it < p.to - PASSAGE } }
    }
    closeAlleys(walls)
    for (w in walls) for (p in w.parts) if (p.touch) p.by?.against = w.up to w.at + p.side * HALF
    return pieces(walls)
  }

  /** Where the routes drive through the line of a wall. */
  private fun through(w: Line): List<Double> = buildList {
    for (way in ways.filter { it.known }) {
      var last = way.spots.first()
      var side = sign(last.across(w.up) - w.at).takeIf { way.lies != Lies.Back }   // at the charger: that is sure
      var at = 0.0   // where it last came to the other side
      for (s in way.stretches) for (p in s.spots) {
        val (a, b) = last.across(w.up) - w.at to p.across(w.up) - w.at
        if (sign(a) != sign(b)) at = last.along(w.up) + (p.along(w.up) - last.along(w.up)) * a / (a - b)
        last = p
        if (abs(b) < 2 * HALF && w.parts.none { it.by == s }) continue   // too near to tell on which side it is, unless it follows this one
        if (side != null && side != sign(b)) add(at)
        side = sign(b)
      }
    }
  }.sorted()

  /** One that the robot bumps into closes the alley: it reaches the walls beside it, and those reach it. */
  private fun closeAlleys(walls: List<Line>) {
    class Beside(val far: Double, val gap: Double, val wall: Line, val piece: Piece)
    for (w in walls) for (p in w.pieces.filter { it.bump }) for (way in listOf(-1, 1)) {
      val end = if (way < 0) p.from else p.to
      var best: Beside? = null
      for (v in walls) {
        if (v.up == w.up || v.side == way) continue
        val far = (v.at - end) * way
        if (far < -0.6 || far > 4 || best.let { it != null && far >= it.far }) continue
        for (g in v.pieces) {
          val gap = maxOf(g.from - w.at, w.at - g.to, 0.0)
          if (gap > 3.5 || v.open.any { it > min(w.at, g.to) - PASSAGE && it < max(w.at, g.from) + PASSAGE && (it < g.from || it > g.to) }) continue
          if (best.let { it == null || far < it.far || gap < it.gap }) best = Beside(far, gap, v, g)
        }
      }
      best?.run {
        if (way < 0) p.from = wall.at else p.to = wall.at
        piece.from = min(piece.from, w.at)
        piece.to = max(piece.to, w.at)
      }
    }
  }

  /** What there is to draw of them: open where a route drives through. */
  private fun pieces(walls: List<Line>): List<Wall> {
    val out = mutableListOf<Shown>()
    for (w in walls) {
      val whole = mutableListOf<Piece>()
      for (p in w.pieces.sortedBy { it.from }) {
        val last = whole.lastOrNull()
        if (last != null && p.from <= last.to) {
          last.to = max(last.to, p.to)
          last.bump = last.bump || p.bump
        } else whole += p
      }
      for (p in whole) {
        var from = p.from
        for (open in w.open.filter { it > p.from - PASSAGE && it < p.to + PASSAGE } + Double.POSITIVE_INFINITY) {
          val to = min(p.to, open - PASSAGE)
          if (to - from >= 0.8) out += Shown(w, from, to)
          from = max(from, open + PASSAGE)
        }
      }
    }
    for (p in out.filter { it.line.up }) for (q in out.filter { !it.line.up }) if (p.reaches(q.line.at) && q.reaches(p.line.at)) {   // a corner
      p.reach(q.line.at)
      q.reach(p.line.at)
    }
    return out.map { Wall(it.line.up, it.line.side, it.line.at, it.from, it.to) }
  }
  private class Shown(val line: Line, var from: Double, var to: Double) {
    /** It is there, or so near to it that the robot does not fit through, and none goes through. */
    fun reaches(at: Double) = at in from - 2 * HALF..to + 2 * HALF && (at in from..to || line.open.none { it > min(at, to) - HALF / 2 && it < max(at, from) + HALF / 2 })
    fun reach(at: Double) { from = min(from, at); to = max(to, at) }
  }

  /** What follows a wall lies against it as it is drawn. The rest moves along: the difference goes into the free
   *  parts, so that what keeps a distance from a wall stays straight. */
  private fun layAgainst(way: Way) {
    class Fix(val free: Double, val run: Double, val by: Double)
    class At(val stretch: Stretch, val spot: Spot, val free: Double, val run: Double)
    for (up in listOf(true, false)) {
      if (way.stretches.none { it.against?.first == up }) continue
      val fix = mutableListOf<Fix>()
      if (way.lies != Lies.Back) fix += Fix(0.0, 0.0, 0.0)
      val at = mutableListOf<At>()
      var free = 0.0
      var run = 0.0
      var last = way.stretches[0].spots[0]
      for (s in way.stretches) for (p in s.spots) {
        val d = hypot(p.x - last.x, p.y - last.y)
        run += d
        if (s.wall == null) free += d
        last = p
        at += At(s, p, free, run)
        s.against?.takeIf { it.first == up }?.let { fix += Fix(free, run, it.second - p.across(up)) }
      }
      if (way.lies != Lies.From) fix += Fix(free, run, 0.0)
      var i = 0
      for (a in at) {
        val wall = a.stretch.against?.takeIf { it.first == up }
        if (wall != null) {
          a.spot.moveAcross(up, wall.second)
          continue
        }
        while (i < fix.size && fix[i].run < a.run) i++
        val next = fix.getOrNull(i)
        val before = fix.getOrNull(i - 1)
        val by = if (next == null || before == null) (before ?: next)!!.by else {
          val w = next.free - before.free
          val k = if (w > 0.01) (a.free - before.free) / w else if (next.run > before.run) (a.run - before.run) / (next.run - before.run) else 1.0
          before.by + (next.by - before.by) * k
        }
        a.spot.moveAcross(up, a.spot.across(up) + by)
      }
    }
  }

  private companion object {
    const val TURNS = 12
    fun quarters(heading: Double) = round(heading / 90).toInt()
  }
}

private fun List<Spot>.length() = zipWithNext().sumOf { (a, b) -> hypot(b.x - a.x, b.y - a.y) }
