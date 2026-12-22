// The home-screen widgets (Android AppWidget, iOS WidgetKit) on the shared module: what they
// show and what a tap does. The platform only draws [WidgetBar] / [WidgetTile] and calls [tap] /
// [setPlanning].
//
//   bar   the routes of one manure robot, plus its schedule (as last seen by the app, a tap
//         switches it) or last result
//   tile  one route of one robot, plus its last result
//
// Kept in the app's store (iOS: the App Group, so the widget extension reads it too):
//   w.robots          JSON [{uid, name, routes: [{l: "A", t: "Voergang"}], planning, next, seen}]
//   w.status.<uid>    last result line for that robot ("07:18  Voergang gestart")
//   w.route.<uid>.<A> last result for that route, short ("Gestart 07:18")
//   w.busy.<uid>      when a widget tap for that robot started (epoch ms): a second tap does nothing
//   w.robot.<id>, w.route.<id>   which robot / route a placed widget shows (Android)
// uid: FarmState.ref.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.api.moment
import com.eschouten.agrigate.host.Host
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.APP_NAME
import com.eschouten.agrigate.ui.Fmt
import com.eschouten.agrigate.ui.machineName
import kotlin.time.Clock
import kotlin.time.Instant
import kotlinx.datetime.DateTimeUnit
import kotlinx.datetime.LocalDateTime
import kotlinx.datetime.LocalTime
import kotlinx.datetime.plus
import kotlinx.datetime.toInstant
import kotlinx.datetime.toLocalDateTime
import kotlinx.serialization.Serializable

@Serializable data class WidgetRoute(val l: String, val t: String)

/** [planning] / [next]: the schedule as the app last saw it (null / "" = not known), [seen]
 *  when (epoch ms; 0 = not known). */
@Serializable data class WidgetRobot(
  val uid: String,
  val name: String,
  val routes: List<WidgetRoute>,
  val planning: Boolean? = null,
  val next: String = "",
  val seen: Long = 0,
) {
  /** Route [l]'s name, or "Route A". */
  fun title(l: String) = routes.firstOrNull { it.l == l }?.t ?: tr.routeLetter(l)
}

data class WidgetButton(val route: String, val title: String)

/** [status]: what a running tap does, else the schedule when known, else the last result.
 *  [scheduleOn]: the schedule switch, null when not known (no switch shown). [changesAt]: when
 *  [status] changes by itself (the next run has passed: its time is dropped), epoch ms; null =
 *  not by itself. */
data class WidgetBar(
  val title: String,
  val robotUid: String?,
  val routes: List<WidgetButton>,
  val status: String,
  val scheduleOn: Boolean? = null,
  val changesAt: Long? = null,
)

data class WidgetTile(val robotUid: String?, val route: String, val title: String, val detail: String)

/** A notification after a widget start that did not work. */
data class WidgetNotice(val title: String, val body: String)

/** A choice when a widget is placed: [route] null for the bar. */
data class WidgetChoice(val label: String, val robotUid: String, val route: String?)

object WidgetBridge {
  /** A widget tap counts as running this long at most (the app may have been stopped halfway). */
  private const val BUSY_MS = 90_000L

  /** Keeps what the widgets show of the farm; false when that is what they show already. */
  fun publish(s: FarmState, store: Store): Boolean {
    val robots = s.machines.filter { it.cleaning != null && it.can("start") }.map { m ->
      val ref = s.ref(m)
      val cleaning = m.cleaning!!
      val hidden = s.connection(ref)?.hidden.orEmpty()
      WidgetRobot(
        ref, machineName(s, m), cleaning.routes.filter { it.id !in hidden }.map { WidgetRoute(it.id, s.routeTitle(ref, it.id)) },
        cleaning.schedule, cleaning.nextRun.orEmpty(), moment(m.updated) ?: 0,
      )
    }
    val before = robots(store).filter { old -> robots.none { it.uid == old.uid } && s.settings.connection(old.uid) != null }   // not heard of yet
    val shown = json.encodeToString(robots + before)
    if (shown == store.getString("w.robots")) return false
    store.putString("w.robots", shown)
    return true
  }

  fun robots(store: Store): List<WidgetRobot> =
    store.getString("w.robots")?.let { runCatching { json.decodeFromString<List<WidgetRobot>>(it) }.getOrNull() } ?: emptyList()

  /** The robot a widget was set up for, else the first. */
  fun robot(store: Store, uid: String?): WidgetRobot? = robots(store).let { all -> all.firstOrNull { it.uid == uid } ?: all.firstOrNull() }

  /** How a route's button did, from a widget or in the app. */
  fun report(store: Store, robotUid: String, route: String, title: String, o: Outcome, now: Long) = report(
    store, robotUid, route,
    when {
      o.problem == Problem.Cancelled -> "$title: ${tr.cancelledTitle}"
      !o.ok -> "$title: ${o.message}"
      o.done == "stopped" -> tr.routeStoppedTitle
      o.done == "checked" -> tr.dryRunDoneShort(title)
      else -> tr.routeStarted(title)
    },
    when {
      o.problem == Problem.Cancelled || o.done == "checked" -> ""
      o.problem == Problem.BluetoothOff -> tr.bluetoothOffShort
      !o.ok -> tr.failed
      o.done == "stopped" -> tr.stoppedShort
      else -> tr.started
    },
    now,
  )

  private fun report(store: Store, robotUid: String, route: String, line: String, short: String, now: Long) {
    line(store, robotUid, line, now)
    store.putString("w.route.$robotUid.$route", if (short.isEmpty()) "" else "$short ${Fmt.hhmm(now)}")
  }

  private fun line(store: Store, robotUid: String, line: String, now: Long = Clock.System.now().toEpochMilliseconds()) =
    store.putString("w.status.$robotUid", "${Fmt.hhmm(now)}  $line")

  private fun busySince(store: Store, robotUid: String) = store.getString("w.busy.$robotUid")?.toLongOrNull() ?: 0L

  fun bar(store: Store, robotUid: String?): WidgetBar = bar(store, robotUid, Clock.System.now().toEpochMilliseconds())

  /** The bar at [now]: once the next run has passed, the schedule shows without its time
   *  (Erik 2026-11-12). */
  fun bar(store: Store, robotUid: String?, now: Long): WidgetBar {
    val r = robot(store, robotUid)
    val planning = r?.planning
    val runAt = if (planning == true) nextRunAt(r.seen, r.next) else null
    val next = if (runAt != null && now >= runAt) "" else r?.next.orEmpty()
    val busy = r != null && now - busySince(store, r.uid) < BUSY_MS
    val last = r?.let { store.getString("w.status.${it.uid}") }
    return WidgetBar(
      r?.name ?: APP_NAME,
      r?.uid,
      r?.routes?.map { WidgetButton(it.l, it.t) } ?: listOf("A", "B", "C", "D").map { WidgetButton(it, tr.routeLetter(it)) },
      when {
        busy && last != null -> last.substringAfter("  ")   // without its time: the line stays short
        planning != null -> tr.widgetSchedule(planning, next)
        else -> last ?: tr.tapRouteToStart
      },
      planning,
      runAt?.takeIf { now < it },
    )
  }

  /** When the next run ("21:00") seen at [seen] takes place: that day if not before the time
   *  it was seen, else the day after (local time). Null when either is not known. */
  fun nextRunAt(seen: Long, next: String): Long? {
    if (seen <= 0) return null
    val p = Fmt.hm(next).split(':')
    val h = p.getOrNull(0)?.toIntOrNull() ?: return null
    val m = p.getOrNull(1)?.toIntOrNull() ?: return null
    if (h !in 0..23 || m !in 0..59) return null
    val zone = Fmt.zone
    val at = Instant.fromEpochMilliseconds(seen).toLocalDateTime(zone)
    val time = LocalTime(h, m)
    val day = if (time >= at.time) at.date else at.date.plus(1, DateTimeUnit.DAY)
    return LocalDateTime(day, time).toInstant(zone).toEpochMilliseconds()
  }

  fun tile(store: Store, robotUid: String?, route: String?): WidgetTile {
    val r = robot(store, robotUid)
    val l = route ?: r?.routes?.firstOrNull()?.l ?: "A"
    val last = r?.let { store.getString("w.route.${it.uid}.$l") }.orEmpty()
    return WidgetTile(
      r?.uid, l,
      r?.title(l) ?: tr.routeLetter(l),
      when {
        last.isNotEmpty() -> last
        robots(store).size > 1 && r != null -> r.name
        else -> tr.tapToStart
      },
    )
  }

  /** The notification for a widget tap that did not start the route: [out] null = it took
   *  too long. Null when it started, or when the tap stopped a running route on purpose. */
  fun notice(store: Store, robotUid: String?, route: String, out: Outcome?): WidgetNotice? {
    if (out != null && (out.ok || out.message.isEmpty())) return null
    val letter = route.uppercase()
    val title = robot(store, robotUid)?.title(letter) ?: tr.routeLetter(letter)
    return WidgetNotice(tr.widgetFailedTitle(title), out?.message ?: tr.widgetTimedOut)
  }

  /** The notification for a schedule tap that did not work ([out] null = it took too long). */
  fun planningNotice(out: Outcome?): WidgetNotice? =
    if (out != null && (out.ok || out.message.isEmpty())) null
    else WidgetNotice(tr.planningChangeFailed, out?.message ?: tr.noConnection)

  /** What can be chosen when a widget is placed (Android); empty: set up the app first. */
  fun choices(store: Store, tile: Boolean): List<WidgetChoice> {
    val all = robots(store)
    return if (tile) {
      all.flatMap { r -> r.routes.map { rt -> WidgetChoice(if (all.size > 1) "${r.name} · ${rt.t}" else rt.t, r.uid, rt.l) } }
    } else {
      all.map { WidgetChoice(it.name, it.uid, null) }
    }
  }

  /** A widget tap: what the app does for the [route]'s button. Shows "connecting" first and the
   *  result after it, through [refresh]. */
  suspend fun tap(host: Host, store: Store, robotUid: String?, route: String, refresh: () -> Unit): Outcome =
    run(host, store, robotUid, refresh) { robot, app ->
      val letter = route.uppercase()
      report(store, robot.uid, letter, tr.widgetConnecting(robot.title(letter)), tr.busyDots, Clock.System.now().toEpochMilliseconds())
      refresh()
      app.command(robot.uid, "routes/$letter/button", widget = true)
    }

  /** A tap on the bar's schedule switch: switch it [on], the opposite of what the widget
   *  showed (never "whatever the robot has"). */
  suspend fun setPlanning(host: Host, store: Store, robotUid: String?, on: Boolean, refresh: () -> Unit): Outcome =
    run(host, store, robotUid, refresh) { robot, app ->
      line(store, robot.uid, tr.widgetConnecting(tr.widgetSchedule(on, "")))
      refresh()
      app.command(robot.uid, if (on) "schedule/on" else "schedule/off", widget = true)
        .also { if (!it.ok) line(store, robot.uid, "${tr.planningChangeFailed}: ${it.message}") }
    }

  /** One widget tap, by the app when it runs, else by one for this tap only. Nothing (an outcome
   *  without a message) when the robot was removed in the app or a tap for it still runs. */
  private suspend fun run(
    host: Host, store: Store, robotUid: String?, refresh: () -> Unit, work: suspend (WidgetRobot, FarmApp) -> Outcome,
  ): Outcome {
    val now = Clock.System.now().toEpochMilliseconds()
    val robot = robot(store, robotUid)?.takeIf { robotUid == null || it.uid == robotUid }
    if (robot == null || now - busySince(store, robot.uid) < BUSY_MS) return Outcome(problem = Problem.Cancelled)
    store.putString("w.busy.${robot.uid}", "$now")
    val running = FarmApp.current
    val app = running ?: FarmApp(host, store)
    return try {
      work(robot, app)
    } finally {
      if (running == null) app.close()
      store.putString("w.busy.${robot.uid}", null)
      refresh()
    }
  }
}
