package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.LoggedRun
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Instant
import kotlinx.datetime.LocalDate

class RunLogTest {
  private val month = LocalDate(2026, 11, 1)
  private fun on(day: LocalDate, hour: Int) = Instant.fromEpochMilliseconds(Fmt.startOf(day)) + (hour * 60).minutes
  private fun run(day: LocalDate, hour: Int, route: String?, number: Int, min: Int? = 20) =
    LoggedRun(on(day, hour).toString(), min?.let { (on(day, hour) + it.minutes).toString() }, 60, route, number)

  private val runs = listOf(
    run(LocalDate(2026, 10, 31), 22, "2", 7),   // only tells that two more were not seen
    run(month, 6, "1", 10), run(month, 9, "2", 11, 13),
    run(LocalDate(2026, 11, 3), 6, "1", 12), run(LocalDate(2026, 11, 3), 7, null, 13, null),
    run(LocalDate(2026, 11, 4), 6, "10", 1),    // the robot counts from the start again
  )

  @Test fun theDaysOfAMonth() {
    val days = days(runs, month, LocalDate(2026, 11, 5))
    assertEquals(listOf(4, 0, 2, 1, 0), days.map { it.count })
    assertEquals(listOf(2, 0, 0, 0, 0), days.map { it.missed })
    assertEquals(listOf(33, 0, 20, 20, 0), days.map { it.minutes })
    assertEquals(30, days(runs, month, LocalDate(2026, 12, 24)).size)
    assertEquals(emptyList(), days(emptyList(), month, month))
    assertEquals(LocalDate(2026, 11, 3), days(runs.drop(3), month, LocalDate(2026, 11, 5)).first().date)   // before the log began there is nothing to tell
  }

  @Test fun asAFile() {
    val lines = csv(days(runs, month, LocalDate(2026, 11, 4))).split("\r\n")
    assertEquals(listOf("2026-11-01;1;1;0;0;2;4;33", "2026-11-02;0;0;0;0;0;0;0", "2026-11-03;1;0;0;1;0;2;20", "2026-11-04;0;0;1;0;0;1;20", ""), lines.drop(1))
    assertEquals(5, lines.first().split(';').drop(1).size - 2)
  }
}
