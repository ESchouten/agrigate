package com.eschouten.agrigate.ui

import kotlin.test.Test
import kotlin.test.assertEquals

class DeviceLogTest {
  /** A device without a clock: its lines say how long it was on, of this run and of those before. */
  @Test fun whenALineOfTheButtonsWas() {
    val lines = timed(listOf("(1000) a", "(5000) b", "(400) ---- start 2.0.285, reset reason 4", "half a line", "E (600) wifi: c"), uptimeMs = 10_600, now = 1_000_000)
    assertEquals(listOf(985_800L, 989_800L, 989_800L, 990_000L, 990_000L), lines.map { it.at })
    assertEquals(listOf("", "", "", "", "E"), lines.map { it.level })
    assertEquals("wifi: c", lines.last().text)
  }
}
