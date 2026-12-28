// What became of one connection: every animal it told of, what was read of it, and what went wrong. The core
// keeps it (core/src/SourceLog.h); it is followed for as long as somebody looks. The log of another Agrigate leads
// to those of the connections there.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.AppVersion
import com.eschouten.agrigate.api.Animal
import com.eschouten.agrigate.api.Event
import com.eschouten.agrigate.api.EventKind
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.api.LogLine
import com.eschouten.agrigate.api.Place
import com.eschouten.agrigate.api.Source
import com.eschouten.agrigate.api.moment
import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.tr
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** Of [source], as Screen.OfLog names it. [lines]: newest first; null: not known yet. */
internal data class Following(
  val source: String, val lines: List<LogLine>? = null, val there: List<Source> = emptyList(), val error: String? = null, val search: String = "",
)

private const val LINES = 500
private const val WAIT_S = 20

internal fun Shell.follow(source: String): Job = scope.launch {
  fun show(change: Following.() -> Following) = ui.update { u -> u.copy(log = u.log?.takeIf { it.source == source }?.change() ?: u.log) }
  while (true) try {
    val known = ui.value.log?.lines
    val new = app.log(source, known?.firstOrNull()?.seq ?: 0, if (known == null) 0 else WAIT_S).entries.asReversed()
    show { copy(lines = (new + lines.orEmpty()).take(LINES), error = null) }
    if (app.state.value.driverOf(source) == ANOTHER) {
      val there = try { app.sourcesOf(source) } catch (_: FarmError) { emptyList() }   // why is in the log itself
      show { copy(there = there) }
    }
  } catch (e: FarmError) {
    if (e.error != "closed") show { copy(error = if (e.error == "notFound") tr.noLogThere else e.message) }   // closed: it is opened anew
    delay(3_000)
  }
}

private fun FarmState.driverOf(source: String) = settings.connection(source)?.driver ?: sources.firstOrNull { it.id == source }?.driver

/** One source, and how it is: a tap opens its log, of a small device that of its own. [of]: it is another Agrigate's, this one's source of that id. */
internal fun Shell.sourceRow(u: Ui, source: Source, of: String? = null): Row {
  val name = source.name?.ifEmpty { null } ?: source.make
  return Row(
    "source-${source.id}", name, source.message?.takeIf { source.error != null } ?: if (source.online) tr.online else tr.notConnectedYet,
    glyph = Glyph.Server, tone = if (source.error != null) Tone.Error else null,
  ) {
    val id = if (of == null) source.id else "$of/sources/${source.id}"
    open(u, if (source.device) Screen.OfDevice(id, name) else Screen.OfLog(id, name))
  }
}

/** The lines of a log, each with when it was, the newest first: under their days, and a field to [search] them. */
internal fun logBlocks(lines: List<Pair<Long, Row>>, now: Long, search: String, label: String, footer: String, searched: (String) -> Unit): List<Block> = buildList {
  val words = search.lowercase().split(' ').filter { it.isNotEmpty() }
  val found = lines.filter { (_, row) -> "${row.title} ${row.subtitle}".lowercase().let { text -> words.all { it in text } } }
  add(Field("search", label, search, Field.Kind.Search, changed = searched))
  if (found.isEmpty()) add(Empty(Glyph.Search, tr.nothingFound, "", "source-log-none"))
  val days = found.groupBy({ (at, _) -> Fmt.dayTitle(at, now) }, { (_, row) -> row }).toList()
  days.forEachIndexed { i, (day, all) -> add(Rows(day, all, footer = if (i == days.lastIndex) footer else "")) }
}

/** Gives a log to another app as text, or copies it where that is not usual; null: this device cannot. */
internal fun Shell.shareLog(id: String, enabled: Boolean, text: () -> String): Action? = sharing?.let { give ->
  val copies = platform != Platform.Android
  Action(if (copies) tr.copy else tr.share, id, enabled = enabled, glyph = Glyph.Share) {
    give.text(text())
    if (copies) say(tr.copied)
  }
}

internal fun Shell.sourceLogPage(s: FarmState, u: Ui, of: Screen.OfLog, now: Long): Page {
  val log = u.log?.takeIf { it.source == of.source } ?: Following(of.source)
  val herd = s.animals.associateBy { it.key }
  val lines = log.lines.orEmpty()
  val rows = lines.mapIndexed { i, it -> (moment(it.time) ?: now) to lineRow(u, it, herd, of.name, lines.awayBefore(i)) }
  return Page("source-log", tr.logbookOf(of.name), buildList {
    log.error?.let { add(Note(Glyph.Error, it, Tone.Error, testId = "source-log-error")) }
    if (log.there.isNotEmpty()) add(Rows(tr.connectionsThere, log.there.map { sourceRow(u, it, of.source) }))
    when {
      rows.isNotEmpty() -> addAll(logBlocks(rows, now, log.search, tr.searchLog, tr.sourceLogKept(APP_NAME)) { text -> ui.update { it.copy(log = it.log?.copy(search = text)) } })
      log.lines != null -> add(Empty(Glyph.Logbook, tr.logbookEmpty, tr.sourceLogEmpty, "source-log-empty"))
      log.error == null -> add(Empty(Glyph.Pending, tr.waiting, "", "source-log-waiting"))
    }
  }, tools = listOfNotNull(shareLog("source-log-share", rows.isNotEmpty()) { rows.text(listOfNotNull(of.name, s.driverOf(of.source)), now) }))
}

/** As text, oldest first, for who looks into it: all of it, also when somebody searches. */
private fun List<Pair<Long, Row>>.text(source: List<String>, now: Long) = buildString {
  appendLine("$APP_NAME ${AppVersion.NAME}, ${source.joinToString()}, ${Fmt.stamp(now)}")
  this@text.asReversed().forEach { (at, row) -> appendLine("${Fmt.stamp(at)} ${listOf(row.title, row.subtitle).filter { it.isNotEmpty() }.joinToString(" · ")}") }
}

/** Of the line [i] that says that it answers again: how long it did not, in milliseconds. */
internal fun List<LogLine>.awayBefore(i: Int): Long? {
  if (this[i].kind != EventKind.Online) return null
  val gone = subList(i + 1, size).asSequence().filter { it.kind == EventKind.Offline || it.kind == EventKind.Online }.takeWhile { it.kind == EventKind.Offline }.lastOrNull()
  return moment(gone?.time)?.let { from -> moment(this[i].time)?.minus(from) }?.takeIf { it > 0 }
}

/** [away]: before it answered again. */
private fun Shell.lineRow(u: Ui, l: LogLine, herd: Map<String, Animal>, name: String, away: Long? = null): Row {
  fun row(glyph: Glyph, tone: Tone, title: String, vararg more: String?) = Row("line-${l.seq}", title, listOfNotNull(*more).joinToString(" · "), glyph = glyph, tone = tone)
  val row = when (l.kind) {
    EventKind.Online -> row(Glyph.Check, Tone.Ok, tr.online, away?.let { tr.wasAway(if (it < 60_000) Fmt.seconds(it) else Fmt.lasting(0, it)) })
    EventKind.Offline -> if (l.error == "loginRejected") row(Glyph.Lock, Tone.Error, tr.loginRejected, l.message) else row(Glyph.Error, Tone.Error, tr.notConnected, l.message)
    EventKind.Read -> row(Glyph.Refresh, Tone.Neutral, tr.reads(l.what.orEmpty()), l.count?.let { tr.wasRead(it.toInt(), l.what == "animals") } ?: tr.wasRead, l.message)
    EventKind.Failed -> row(Glyph.Error, Tone.Warn, tr.reads(l.what.orEmpty()), tr.notRead, l.message)
    EventKind.Note, EventKind.Unknown -> row(Glyph.Visibility, Tone.Neutral, tr.remark, l.message)
    else -> eventRow(Event(l.seq, l.time, l.kind, l.machine ?: Place(), l.animal, l.state, l.alarm), 0).let { event ->
      val animal = l.animal
      event.copy(
        subtitle = listOfNotNull(
          event.subtitle.ifEmpty { null }, l.machine?.let { title(it.id, it.name, it.kind) }?.takeIf { it != name },
          animal?.responder?.let { "${tr.responder.lowercase()} $it" }, tr.notInHerd.takeIf { animal != null && animal.id == null && herd.isNotEmpty() },
        ).joinToString(" · "),
        tap = herd[animal?.key]?.let { { open(u, Screen.OfAnimal(it.key)) } },
      )
    }
  }
  return row.copy(value = moment(l.time)?.let(Fmt::clockSeconds).orEmpty())
}
