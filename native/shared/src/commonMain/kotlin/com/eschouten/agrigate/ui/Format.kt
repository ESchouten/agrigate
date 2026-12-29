// How times, voltages and the like are written, the same in every app.
package com.eschouten.agrigate.ui

import kotlinx.datetime.LocalDate
import kotlinx.datetime.TimeZone
import kotlinx.datetime.atStartOfDayIn
import kotlinx.datetime.toLocalDateTime
import com.eschouten.agrigate.texts.tr
import kotlin.math.abs
import kotlin.math.roundToLong
import kotlin.time.Instant

object Fmt {
  private val zone = TimeZone.currentSystemDefault()

  private fun local(at: Long) = Instant.fromEpochMilliseconds(at).toLocalDateTime(zone)

  /** "21:00:00" -> "21:00". */
  fun hm(hms: String): String {
    val p = hms.split(':')
    return if (p.size >= 2) "${p[0]}:${p[1]}" else hms
  }

  /** 13.46 -> "13,5" (NL) / "13.5" (EN); 158.0 -> "158" unless it has to have a [decimal]. */
  fun number(n: Double, decimal: Boolean = false): String {
    val tenths = (abs(n) * 10).roundToLong()
    val sign = if (n < 0 && tenths > 0) "-" else ""
    return if (tenths % 10 == 0L && !decimal) "$sign${tenths / 10}" else "$sign${tenths / 10}${tr.decimal}${tenths % 10}"
  }

  /** 12.5 -> "12,50 m" (NL) / "12.50 m" (EN): to the centimeter. */
  fun meters(n: Double): String {
    val cm = (abs(n) * 100).roundToLong()
    return "${cm / 100}${tr.decimal}${(cm % 100).toString().padStart(2, '0')} m"
  }

  fun volts(volt: Double) = "${number(volt, decimal = true)} V"

  /** 3240 -> "3,2 s" (NL) / "3.2 s" (EN). */
  fun seconds(ms: Long) = "${number(ms / 1000.0, decimal = true)} s"

  fun dateOf(at: Long): LocalDate = local(at).date

  /** When [day] begins. */
  fun startOf(day: LocalDate): Long = day.atStartOfDayIn(zone).toEpochMilliseconds()

  /** "Dec 2026" */
  fun month(day: LocalDate) = "${tr.months[day.month.ordinal]} ${day.year}".replaceFirstChar { it.uppercase() }

  fun hhmm(at: Long): String {
    val t = local(at)
    return "${t.hour.toString().padStart(2, '0')}:${t.minute.toString().padStart(2, '0')}"
  }

  /** "06:12:09", for what goes by the second. */
  fun clockSeconds(at: Long) = "${hhmm(at)}:${local(at).second.toString().padStart(2, '0')}"

  /** "2026-12-21 06:12:09", in a text that leaves the app. */
  fun stamp(at: Long) = "${local(at).date} ${clockSeconds(at)}"

  /** "vandaag 06:12", "gisteren 21:00", "3 nov 07:45". */
  fun whenText(at: Long, now: Long): String = "${day(at, now)} ${hhmm(at)}"

  /** "Vandaag", "Gisteren", "3 nov": a heading in the logbook. */
  fun dayTitle(at: Long, now: Long): String = day(at, now).replaceFirstChar { it.uppercase() }

  /** "zojuist", "5 min geleden", "2 uur geleden", else [whenText]. */
  fun ago(at: Long, now: Long): String {
    val s = (now - at) / 1000
    return when {
      s < 60 -> tr.justNow
      s < 3600 -> tr.minutesAgo((s / 60).toInt())
      s < 86400 -> tr.hoursAgo((s / 3600).toInt())
      else -> whenText(at, now)
    }
  }

  /** "4 min", "2 uur", "3 dagen": how long it is so already. */
  fun lasting(since: Long, now: Long): String {
    val s = (now - since) / 1000
    return when {
      s < 60 -> tr.justNow
      s < 3600 -> tr.minutes((s / 60).toInt())
      s < 86400 -> tr.hours((s / 3600).toInt())
      else -> tr.days((s / 86400).toInt())
    }
  }

  /** "06:12" of today, else "gisteren 21:00": for the end of a row. */
  fun clock(at: Long, now: Long): String = if (local(at).date == local(now).date) hhmm(at) else whenText(at, now)

  /** "2026-12-21" -> "21 dec", with its year when that is another one. */
  fun date(day: String, now: Long): String {
    val d = runCatching { LocalDate.parse(day.take(10)) }.getOrNull() ?: return day
    return written(d) + if (d.year == local(now).year) "" else " ${d.year}"
  }

  private fun day(at: Long, now: Long): String {
    val d = local(at).date
    return when (local(now).date.toEpochDays() - d.toEpochDays()) {
      0L -> tr.today
      1L -> tr.yesterday
      else -> written(d)
    }
  }

  private fun written(d: LocalDate) = "${d.day} ${tr.months[d.month.ordinal]}"
}
