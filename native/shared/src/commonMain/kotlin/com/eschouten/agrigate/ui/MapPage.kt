// The map of the barn (Barn.kt), with where the robot is on it. The robot tells its route and the step it is at while
// somebody is connected to its panel; where it is within that step goes by the time it took so far, of what that step
// takes: the core remembers that of the times before (core/src/OwnRoutes.h).
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.Driving
import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.api.OwnRoute
import com.eschouten.agrigate.api.RouteStep
import com.eschouten.agrigate.api.moment
import com.eschouten.agrigate.api.routeSteps
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.texts.tr
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.round
import kotlin.math.sin
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

/** [shown]: the route that was chosen. [looks]: how often the map was asked for. */
internal data class MapState(
  val ref: String, val routes: List<OwnRoute>? = null, val barn: Barn? = null, val shown: Int? = null, val looks: Int = 0, val at: At? = null,
  val tick: Int = 0,
) {
  /** The step the robot is at, [since] then. [takes]: so many seconds, as far as that is known. */
  data class At(val route: Int, val step: Int, val since: Long, val takes: Double?)
}

private const val SPEED = 0.2        // meters and
private const val TURN = 20.0        // degrees in a second, when nobody knows how long a step takes
private const val LONGEST_MS = 900_000L
private const val STEPS = "routes/steps/"   // what is done with its routes, step by step:
private const val STEPS_READ = "${STEPS}read"
private const val STEP_CHANGE = "${STEPS}change"
private const val MOST_CHANGE = 1.0  // of a step at once, in meters: the driver takes no more
private const val TOLD_MS = 600_000L // so long it says that a step was changed

private fun Shell.maps(change: (MapState) -> MapState) = ui.update { it.copy(map = it.map?.let(change)) }
private fun Shell.following(u: Ui, ref: String) = u.panel?.takeIf { it.ref == ref && it.open != null }?.panel?.open == true

/** While the screen is there: its routes as they are read, and the step it is at. */
internal fun Shell.followMap(ref: String): Job = scope.launch {
  launch {
    var tag = ""
    while (true) try {
      app.using(app.state.value.connection(ref)) { farm ->
        while (true) {
          val now = farm.routeSteps(id(ref), tag, wait = 30)
          tag = now.tag
          val barn = Barn(now.routes)
          maps { it.copy(routes = now.routes, barn = barn) }
        }
      }
    } catch (_: FarmError) {   // again, in a while
      delay(3_000)
    }
  }
  while (true) {
    delay(250)
    val driving = app.state.value.machine(ref)?.driving?.takeIf { following(ui.value, ref) }
    val route = driving?.route?.trim()?.toIntOrNull()
    val step = driving?.step
    if (route != null && step != null) maps { it.moved(route, step, driving, now()) }
    else if (ui.value.map?.at != null) maps { it.copy(at = null) }
  }
}

private fun MapState.moved(route: Int, step: Int, driving: Driving, now: Long): MapState {
  if (at?.route == route && at.step == step) return copy(tick = tick + 1)
  val next = at?.route == route && at.step + 1 == step   // begun just now; else maybe long before the map was opened
  val since = moment(driving.stepSince)?.takeIf { !next && it in now - LONGEST_MS..now } ?: now
  return copy(at = MapState.At(route, step, since, driving.stepTakes), shown = if (at?.route != route && barn?.way(route) != null) route else shown)
}

internal fun Shell.mapPage(s: FarmState, u: Ui, m: Machine, ref: String, now: Long): Page {
  val state = u.map ?: MapState(ref)
  val barn = state.barn
  val live = following(u, ref)
  val connecting = u.panel?.open != null && !live
  val reading = m.running?.takeIf { it.what.startsWith(STEPS) }
  val way = barn?.run { way(state.shown) ?: ways.firstOrNull() }
  val at = state.at?.let { a -> barn?.way(a.route)?.stretches?.getOrNull(a.step - 1)?.let { it to a } }
  val read = Action(tr.readSteps, "map-read", primary = way == null, enabled = !s.busy(m) && !live && !connecting) {
    ask(Confirm(Glyph.Map, tr.readStepsQ, tr.readStepsBody, tr.readSteps, tr.cancel) { have(ref, STEPS_READ) })
  }
  var top = 0   // where the map begins, with what there is to say about it
  return Page(
    "map", tr.map,
    buildList {
      if (way != null) {
        add(Rows(tr.ownRoutes, barn.ways.map { w ->
          Row("own-${w.number}", tr.ownRoute(w.number), tr.ownRouteLine(w.stretches.size, round(w.length).toInt()), checked = w == way, testId = "map-route-${w.number}") { maps { it.copy(shown = w.number, looks = it.looks + 1) } }
        }, action = read))
        top = size
      }
      if (reading != null) {
        add(Underway(tr.doing(reading.step) + (reading.progress?.let { " ${it.toInt()}%" } ?: "") + "...", ((reading.progress ?: 0.0) / 100).coerceIn(0.03, 1.0).toFloat(), emptyList()))
        if (reading.cancellable) add(Press(Action(tr.cancel, "map-cancel", primary = false) { scope.launch { app.cancel(ref) } }))
      }
      m.lastCommand?.takeIf { reading == null && it.what.startsWith(STEPS) }?.let {
        if (it.error != null && it.error != "cancelled") add(Note(Glyph.Error, it.message.orEmpty(), Tone.Error, testId = "map-error"))
        else if (it.what == STEP_CHANGE && it.error == null && now - (moment(it.at) ?: 0) < TOLD_MS) add(Note(Glyph.Check, tr.stepChanged, Tone.Ok, testId = "map-changed"))
      }
      if (way == null) {
        if (state.routes != null && reading == null) add(Empty(Glyph.Map, tr.noMap, tr.noMapHelp, "map-empty", read))
        return@buildList
      }
      u.panel?.takeIf { it.ref == ref }?.error?.let { add(Note(Glyph.BluetoothOff, it, Tone.Error)) }
      val here = if (!live) null else if (state.at == null) Spot(0.0, 0.0, 0.0).takeIf { m.driving?.route == null } else at?.takeIf { barn.way(it.second.route)!!.known || it.second.route == way.number }
        ?.let { (stretch, a) -> stretch.at(((now - a.since).toDouble() / a.lasts(stretch)).coerceIn(0.0, 1.0)) }
      if (live) add(Note(Glyph.Robot, state.says(at), if (state.at == null) Tone.Neutral else Tone.Ok, testId = "map-status"))
      add(Drawn(barn.drawing(way, here, state.at?.takeIf { it.route == way.number }?.step), tr.mapOf(way.number), "map-drawing"))
      add(Note(Glyph.Visibility, listOfNotNull(tr.mapInfo, when (way.lies) { Lies.Back -> tr.mapFromEnd; Lies.Unknown -> tr.mapNowhere; else -> null }).joinToString(" ")))
      val changes = m.can("change")
      add(Rows(tr.stepsOf(way.number), way.stretches.map { it.step }.mapIndexed { i, step ->
        val far = step.distance?.takeIf { step.kind != "water" }
        Row("step-${i + 1}", "${i + 1}. ${line(step, far = false).replaceFirstChar { it.uppercase() }}", far?.let(Fmt::meters).orEmpty(), enabled = !s.busy(m) && !live && !connecting, testId = "map-step-${i + 1}",
          tap = far?.takeIf { changes }?.let { { askDistance(ref, way.number, i + 1, step, it) } })
      }, footer = if (changes) tr.stepsHelp else ""))
    },
    buttons = if (way == null || reading != null || !m.can("panel")) emptyList() else listOf(
      if (live) Action(tr.stopFollowing, "map-unfollow") { disconnectPanel() }
      else Action(if (connecting) tr.connectingDots else tr.followLive, "map-follow", enabled = !connecting && !s.busy(m), busy = connecting) {
        connectPanel(ref, byHand = false)
        maps { it.copy(looks = it.looks + 1) }
      },
    ),
    scroll = Scroll(top, state.looks),
  )
}

/** Has the robot do that, and shows how it goes. */
private fun Shell.have(ref: String, what: String, body: String = "") {
  tellPanel(ref, "$what?wait=0", body)
  maps { it.copy(looks = it.looks + 1) }
}

/** How far the robot has to drive in that step, instead of [now]. It is changed on the robot once that is confirmed. */
private fun Shell.askDistance(ref: String, route: Int, nr: Int, step: RouteStep, now: Double) {
  val shown = Fmt.meters(now)
  ask(TextDialog(tr.stepNr(nr, line(step, far = false)), Field("dialog", "", shown.removeSuffix(" m"), Field.Kind.Number, "m", tr.stepNow(shown, step.untilBump)), tr.changeStep, tr.cancel) { typed ->
    val to = typed.trim().replace(',', '.').toDoubleOrNull()?.let { round(it * 100) / 100 }
    if (to == null || to <= 0 || abs(to - now) > MOST_CHANGE + 0.001) say(tr.stepLimits)
    else if (abs(to - now) > 0.001) ask(Confirm(Glyph.Map, tr.changeStepQ(route, nr, Fmt.meters(to)), tr.changeStepBody(shown), tr.changeStep, tr.cancel) {
      have(ref, STEP_CHANGE, buildJsonObject { put("route", route); put("step", nr); put("from", now); put("distance", to) }.toString())
    })
  })
}

/** In milliseconds. */
private fun MapState.At.lasts(s: Stretch): Double =
  1000 * (takes?.takeIf { it > 0 } ?: max(1.5, s.length / SPEED + if (s.step.kind == "corner") abs(s.step.angle ?: 0.0) / TURN else 0.0))

private fun MapState.says(at: Pair<Stretch, MapState.At>?): String = when {
  this.at == null -> tr.mapIdle
  at == null -> tr.mapUnknown(this.at.route)
  else -> tr.mapStep(this.at.route, this.at.step, barn!!.way(this.at.route)!!.stretches.size, line(at.first.step))
}

/** What the robot does in it; [far]: how far, too. */
private fun line(s: RouteStep, far: Boolean = true): String {
  fun number(n: Double?, decimal: Boolean = true) = n?.takeIf { it != 0.0 }?.let { Fmt.number(abs(it), decimal) }.orEmpty()
  return tr.step(s.kind, if (s.kind == "corner") (s.angle ?: 0.0) < 0 else s.side == "left", if (far) number(s.distance) else "", number(s.angle, false), number(s.wall))
}

// ---- its drawing

private const val PAD = 2.2
private const val TALLEST = 1.7   // times as high as it is wide, at most: a barn is long

/** With [way] in it, the robot [here], and the part up to [step] as done. */
internal fun Barn.drawing(way: Way, here: Spot?, step: Int?): Drawing {
  val drawn = ways.filter { it.known || it == way }
  val spots = drawn.flatMap { it.spots }
  val left = spots.minOf { it.x } - PAD
  val top = spots.minOf { it.y } - PAD
  val height = spots.maxOf { it.y } + PAD - top
  val width = max(spots.maxOf { it.x } + PAD - left, height / TALLEST)
  val aside = left - (width - (spots.maxOf { it.x } + PAD - left)) / 2
  val scale = max(1.0, width / 20)   // of signs: they have to be seen on a phone
  fun dot(x: Double, y: Double) = Dot((x - aside).toFloat(), (y - top).toFloat())
  fun dots(all: List<Spot>) = all.map { dot(it.x, it.y) }
  /** Around ([x], [y]), turned by [degrees]. */
  fun turned(x: Double, y: Double, degrees: Double, size: Double, vararg at: Pair<Double, Double>): List<Dot> {
    val t = degrees * PI / 180
    return at.map { (dx, dy) -> dot(x + (dx * cos(t) - dy * sin(t)) * size, y + (dx * sin(t) + dy * cos(t)) * size) }
  }
  val shapes = mutableListOf<Shape>()
  for (w in drawn) shapes += Stripe(dots(w.spots), 0.9f, Ink.Floor, round = true)
  shapes += Stripe(dots(way.spots), 0.9f, Ink.Route, round = true)
  if (step != null && here != null) {
    val before = way.stretches.take(step - 1).flatMap { it.spots } + listOfNotNull(way.stretches.getOrNull(step - 1)?.spots?.first(), here)
    shapes += Stripe(dots(before), 0.35f, Ink.Done, round = true)
  }
  var run = 0.0
  var next = 3.0
  for ((a, b) in way.spots.zipWithNext()) {   // which way it goes
    val d = hypot(b.x - a.x, b.y - a.y)
    while (d > 0.01 && next <= run + d) {
      val k = (next - run) / d
      shapes += Stripe(turned(a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, atan2(b.x - a.x, a.y - b.y) * 180 / PI, scale, -0.26 to 0.2, 0.0 to -0.2, 0.26 to 0.2), (0.12 * scale).toFloat(), Ink.Label)
      next += 6 * scale
    }
    run += d
  }
  for (w in walls) shapes += Stripe(if (w.up) listOf(dot(w.at, w.from), dot(w.at, w.to)) else listOf(dot(w.from, w.at), dot(w.to, w.at)), (0.22 * scale).toFloat(), Ink.Wall)
  fun sign(x: Double, y: Double, ink: Ink, vararg icon: Pair<Double, Double>) {
    shapes += Filled(turned(x, y, 0.0, scale, -0.55 to -0.8, 0.55 to -0.8, 0.8 to -0.55, 0.8 to 0.55, 0.55 to 0.8, -0.55 to 0.8, -0.8 to 0.55, -0.8 to -0.55), ink)
    shapes += Filled(turned(x, y, 0.0, scale, *icon), Ink.Text)
  }
  // beside the track, where the robot has its contact
  val charger = -HALF - 0.9 * scale to 0.7
  if (drawn.any { it.known }) sign(charger.first, charger.second, Ink.Charger, 0.2 to -0.6, -0.4 to 0.12, 0.0 to 0.12, -0.2 to 0.6, 0.4 to -0.12, 0.0 to -0.12)
  water?.let {
    val over = 1.8 * scale - abs(it.y - charger.second)   // the two are near each other: not on top of each other
    val aside = if (over > 0 && abs(it.x - charger.first) < 1.8 * scale) (if (it.y > charger.second) over else -over) else 0.0
    sign(it.x.toDouble(), it.y + aside, Ink.Water, 0.0 to -0.6, 0.3 to -0.1, 0.42 to 0.2, 0.3 to 0.5, 0.0 to 0.62, -0.3 to 0.5, -0.42 to 0.2, -0.3 to -0.1)
  }
  here?.let { shapes += Filled(turned(it.x, it.y, it.heading, scale, 0.0 to -1.0, 0.3 to -0.75, 0.45 to -0.3, 0.45 to 0.75, -0.45 to 0.75, -0.45 to -0.3, -0.3 to -0.75), Ink.Robot) }
  return Drawing(width.toFloat(), height.toFloat(), shapes)
}
