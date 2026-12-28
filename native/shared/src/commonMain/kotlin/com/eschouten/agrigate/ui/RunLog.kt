// The log of a robot's runs, a month at a time: how often it drove and how long on each day, as a farm may have to show.
// Whoever is connected to the robot writes them down (core/src/RunLog.h).
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.LoggedRun
import com.eschouten.agrigate.api.moment
import com.eschouten.agrigate.api.runs
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.tr
import kotlin.time.Instant
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.datetime.DateTimeUnit
import kotlinx.datetime.LocalDate
import kotlinx.datetime.minus
import kotlinx.datetime.plus

/** Of [ref], in the [month] that begins on that day. [runs]: also those of just before it; null: not known yet. */
internal data class RunsState(val ref: String, val month: LocalDate, val runs: List<LoggedRun>? = null, val error: String? = null)

/** What it drove on a [date], and how many runs before the last of them nobody [missed] a look at. */
internal data class RunDay(val date: LocalDate, val runs: List<Seen>) {
  /** A [run], and so many before it that were not seen. */
  data class Seen(val run: LoggedRun, val missed: Int) {
    val begin = moment(run.begin) ?: 0
    val end = moment(run.end)
    val minutes = end?.let { ((it - begin) / 60_000.0).let { min -> (min + 0.5).toInt() } }
  }

  val missed = runs.sumOf { it.missed }
  val count = runs.size + missed
  val minutes = runs.sumOf { it.minutes ?: 0 }
}

private const val MONTHS = 13
private const val ROUGH_S = 300   // from here on a time is called rough
private const val MANY = 500      // the robot counts from the start again, rather than that so many were missed

internal fun monthOf(at: Long): LocalDate = Fmt.dateOf(at).let { LocalDate(it.year, it.month, 1) }

/** The days of [month] up to [today], from the first that there is a run of. */
internal fun days(runs: List<LoggedRun>, month: LocalDate, today: LocalDate): List<RunDay> {
  val seen = runs.mapIndexed { i, run -> RunDay.Seen(run, if (i == 0) 0 else (run.number - runs[i - 1].number - 1).takeIf { it in 1..MANY } ?: 0) }.groupBy { Fmt.dateOf(it.begin) }
  val first = seen.keys.minOrNull() ?: return emptyList()
  val end = month.plus(1, DateTimeUnit.MONTH)
  return generateSequence(maxOf(first, month)) { it.plus(1, DateTimeUnit.DAY) }.takeWhile { it < end && it <= today }.map { RunDay(it, seen[it].orEmpty()) }.toList()
}

/** While the screen is there: the runs of its month. */
internal fun Shell.followRuns(ref: String): Job = scope.launch {
  ui.map { u -> u.runs?.takeIf { it.ref == ref }?.month }.distinctUntilChanged().collectLatest { month -> if (month != null) readRuns(ref, month) }
}

private suspend fun Shell.readRuns(ref: String, month: LocalDate) {
  fun show(change: RunsState.() -> RunsState) = ui.update { u -> u.copy(runs = u.runs?.takeIf { it.ref == ref && it.month == month }?.change() ?: u.runs) }
  fun time(day: LocalDate) = Instant.fromEpochMilliseconds(Fmt.startOf(day)).toString()
  while (true) try {
    val runs = app.using(app.state.value.connection(ref)) { it.runs(id(ref), time(month.minus(2, DateTimeUnit.DAY)), time(month.plus(1, DateTimeUnit.MONTH))) }
    return show { copy(runs = runs, error = null) }
  } catch (e: FarmError) {
    if (e.error != "closed") show { copy(error = e.message) }
    delay(3_000)
  }
}

internal fun Shell.runsPage(u: Ui, ref: String, now: Long): Page {
  val state = u.runs?.takeIf { it.ref == ref } ?: RunsState(ref, monthOf(now))
  val today = Fmt.dateOf(now)
  val days = days(state.runs.orEmpty(), state.month, today)
  val began = state.runs?.firstOrNull()?.let { Fmt.dateOf(moment(it.begin) ?: now) }
  val whole = days.filter { it.date != began && it.date != today }.map { it.count }   // on the first day the log may have begun halfway
  val saves = platform == Platform.Desktop
  return Page(
    "runs", tr.runs,
    buildList {
      state.error?.let { add(Note(Glyph.Error, it, Tone.Error, testId = "runs-error")) }
      add(Rows("", listOfNotNull(
        Row("month", tr.month, value = Fmt.month(state.month)) { ask(months(state.month, monthOf(now))) },
        Row("count", tr.runsDriven, value = "${days.sumOf { it.count }}").takeIf { days.isNotEmpty() },
        Row("a-day", tr.runsADay, value = tr.fromTo(whole.minOrNull() ?: 0, whole.maxOrNull() ?: 0)).takeIf { whole.isNotEmpty() },
        Row("time", tr.timeDriven, value = lasting(days.sumOf { it.minutes })).takeIf { days.isNotEmpty() },
      )))
      when {
        days.isNotEmpty() -> add(Rows("", days.asReversed().map { day ->
          Row("day-${day.date}", Fmt.dayTitle(Fmt.startOf(day.date), now), day.line(), value = tr.nRuns(day.count), tap = { open(u, Screen.OfRunDay(ref, day.date)) }.takeIf { day.runs.isNotEmpty() })
        }, footer = tr.runsKept(APP_NAME)))
        state.runs != null -> add(Empty(Glyph.Logbook, tr.noRuns, tr.runsKept(APP_NAME), "runs-empty"))
        state.error == null -> add(Empty(Glyph.Pending, tr.waiting, "", "runs-waiting"))
      }
    },
    tools = listOfNotNull(sharing?.let { give ->
      Action(if (saves) tr.saveRuns else tr.shareRuns, "runs-share", enabled = days.isNotEmpty(), glyph = Glyph.Share) { give.file("${tr.runsDriven} ${state.month.toString().take(7)}.csv", csv(days)) }
    }),
  )
}

private fun Shell.months(shown: LocalDate, last: LocalDate) = Choices(tr.month, List(MONTHS) { last.minus(it, DateTimeUnit.MONTH) }.map { month ->
  Choice(Fmt.month(month), "month-${month.toString().take(7)}", month == shown) { if (month != shown) ui.update { it.copy(runs = it.runs?.copy(month = month, runs = null, error = null)) } }
})

private fun lasting(minutes: Int) = tr.hoursMinutes(minutes / 60, minutes % 60)
private fun route(name: String?) = tr.routeLetter(name ?: "?")
/** The routes of these runs, each with how often it was driven. */
private fun List<RunDay.Seen>.routes() = groupingBy { it.run.route }.eachCount().toList().sortedBy { (route, _) -> route?.toIntOrNull() ?: Int.MAX_VALUE }

private fun RunDay.line() = listOfNotNull(
  *runs.routes().map { (route, times) -> "${route(route)}: $times" }.toTypedArray(), lasting(minutes).takeIf { minutes > 0 }, tr.runsNotSeen(missed).takeIf { missed > 0 },
).joinToString(" · ")

/** One day: each run with when it was and how long. */
internal fun Shell.runDayPage(u: Ui, of: Screen.OfRunDay, now: Long): Page {
  val runs = days(u.runs?.runs.orEmpty(), LocalDate(of.day.year, of.day.month, 1), of.day).lastOrNull { it.date == of.day }?.runs.orEmpty()
  return Page("run-day", Fmt.dayTitle(Fmt.startOf(of.day), now), listOf(Rows("", runs.flatMap { listOfNotNull(missedRow(it).takeIf { _ -> it.missed > 0 }, runRow(it)) })))
}

private fun missedRow(seen: RunDay.Seen) = Row("missed-${seen.run.number}", tr.runsNotSeen(seen.missed), glyph = Glyph.Visibility, tone = Tone.Warn, muted = true)

private fun runRow(seen: RunDay.Seen): Row {
  val run = seen.run
  val margin = run.margin
  val remark = when {
    seen.end == null -> tr.runEndNotSeen
    margin == null -> tr.runBeginNotSeen
    margin * 1000L >= seen.end - seen.begin -> tr.runOutOfReach
    else -> null
  }
  val took = seen.minutes?.let(::lasting).orEmpty()
  return Row(
    "run-${run.number}-${run.route}", Fmt.hhmm(seen.begin) + seen.end?.let { " – ${Fmt.hhmm(it)}" }.orEmpty(), listOfNotNull(route(run.route), tr.runNumber(run.number), remark).joinToString(" · "),
    value = if (took.isNotEmpty() && (margin == null || margin >= ROUGH_S)) tr.about(took) else took, glyph = Glyph.Robot,
  )
}

/** A line for each day, as a spreadsheet takes it: how often each route was driven, and how long all of them took. */
internal fun csv(days: List<RunDay>): String {
  val routes = days.flatMap { it.runs }.routes().map { it.first }
  val head = listOf(tr.csvDate) + routes.map(::route) + listOf(tr.csvNotSeen, tr.runsDriven, tr.csvMinutes)
  val lines = days.map { day -> listOf(day.date) + routes.map { route -> day.runs.count { it.run.route == route } } + listOf(day.missed, day.count, day.minutes) }
  return (listOf(head) + lines).joinToString("") { it.joinToString(";") + "\r\n" }
}
