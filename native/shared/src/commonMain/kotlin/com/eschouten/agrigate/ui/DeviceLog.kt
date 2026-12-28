// The log of a small device itself, the buttons on a wall: what they did with the robot, their wifi and memory, and
// where they crashed the last time. So that whoever stands there with a phone needs no cable and computer: it is
// asked for as long as somebody looks, and shared as text. The device keeps only a little (firmware/src/LogRing.h).
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.DeviceLog
import com.eschouten.agrigate.api.FarmError
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.tr
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** Of [source], as Screen.OfDevice names it: its log up to [last], newest first. [device]: as it answered last, at [heard]. */
internal data class Listening(
  val source: String, val lines: List<DeviceLine> = emptyList(), val last: Long = 0, val device: DeviceLog? = null, val heard: Long = 0,
  val error: String? = null, val search: String = "",
)

/** [level]: ESP-IDF's, "E" and "W" for an error and a warning; "" for a line of the firmware's own. */
internal data class DeviceLine(val seq: Long, val at: Long, val level: String, val text: String)

private const val LINES = 2000
private const val PAUSE_MS = 2_000L   // not more often: its wifi and the robot's Bluetooth share one radio
private const val START = "---- start "
private val LINE = Regex("(?:([EWIDV]) )?\\((\\d+)\\) (.*)")

/** The [lines] of a device that is on for [uptimeMs] now, oldest first, with when each was. It has no clock of its own:
 *  a line says how long it was on then. What comes before a start is of the run before, which ended just then. */
internal fun timed(lines: List<String>, uptimeMs: Long, now: Long): List<DeviceLine> {
  var on = now - uptimeMs
  var next = now   // when the line after it was
  var ended = false
  return lines.asReversed().map { line ->
    val (level, ms, text) = LINE.matchEntire(line)?.destructured ?: return@map DeviceLine(0, next, "", line)
    if (ended) on = next - ms.toLong()
    ended = text.startsWith(START)
    next = on + ms.toLong()
    DeviceLine(0, next, level, text)
  }.asReversed()
}

internal fun Shell.listen(source: String): Job = scope.launch {
  fun show(change: Listening.() -> Listening) = ui.update { u -> u.copy(device = u.device?.takeIf { it.source == source }?.change() ?: u.device) }
  while (true) try {
    var said = app.device(source, ui.value.device?.last ?: 0)
    val new = StringBuilder()
    while (said.log.isNotEmpty()) {   // the rest of it: an answer is small
      new.append(said.log)
      said = app.device(source, said.last)
    }
    val lines = timed(new.lines().filter { it.isNotBlank() }, said.uptimeMs, now())
    show {
      val seq = this.lines.firstOrNull()?.seq ?: 0
      copy(lines = (lines.mapIndexed { i, l -> l.copy(seq = seq + 1 + i) }.asReversed() + this.lines).take(LINES), last = said.last, device = said, heard = now(), error = null)
    }
    delay(PAUSE_MS)
  } catch (e: FarmError) {
    if (e.error != "closed") show { copy(error = e.message) }
    delay(3_000)
  }
}

internal fun Shell.devicePage(u: Ui, of: Screen.OfDevice, now: Long): Page {
  val log = u.device?.takeIf { it.source == of.source } ?: Listening(of.source)
  val copies = platform != Platform.Android
  val share = sharing?.let { give ->
    Action(if (copies) tr.copy else tr.share, "device-share", enabled = log.device != null, glyph = Glyph.Share) {
      give.text(log.text(of.name))
      if (copies) say(tr.copied)
    }
  }
  return Page("device-log", tr.deviceLogOf(of.name), tools = listOfNotNull(share), blocks = buildList {
    log.error?.let { add(Note(Glyph.Error, it, Tone.Error, testId = "device-error")) }
    log.device?.crash?.let {
      val title = if (it.restarted) tr.crashedAt(Fmt.whenText(log.heard - log.device.uptimeMs, now)) else tr.crashedBefore
      add(Note(Glyph.Alarm, it.text, if (it.restarted) Tone.Error else Tone.Warn, title, testId = "device-crash"))
    }
    when {
      log.lines.isNotEmpty() -> addAll(logBlocks(log.lines.map { it.at to lineRow(it) }, now, log.search, tr.searchLines, tr.deviceLogKept) { text -> ui.update { it.copy(device = it.device?.copy(search = text)) } })
      log.device != null -> add(Empty(Glyph.Logbook, tr.deviceLogEmpty, tr.deviceLogKept, "device-log-empty"))
      log.error == null -> add(Empty(Glyph.Pending, tr.waiting, "", "device-log-waiting"))
    }
  })
}

private fun lineRow(l: DeviceLine): Row {
  val (glyph, tone) = when {
    l.level == "E" || l.text.startsWith("crash ") -> Glyph.Error to Tone.Error
    l.level == "W" -> Glyph.Alarm to Tone.Warn
    l.text.startsWith(START) -> Glyph.Restart to Tone.Neutral
    else -> null to null
  }
  return Row("line-${l.seq}", l.text.removePrefix("---- "), value = Fmt.clockSeconds(l.at), glyph = glyph, tone = tone)
}

/** As text, oldest first, for who looks into it. */
private fun Listening.text(name: String) = buildString {
  appendLine("$APP_NAME ${device?.version}, $name, ${Fmt.stamp(heard)}, on for ${device?.uptimeMs} ms")
  device?.crash?.let { appendLine((if (it.restarted) "started again after a crash " else "an older crash ") + it.text) }
  lines.asReversed().forEach { appendLine("${Fmt.stamp(it.at)} ${it.level} ${it.text}".replace("  ", " ")) }
}
