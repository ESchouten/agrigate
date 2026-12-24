package com.eschouten.agrigate.app

import java.nio.file.Files
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class OneAppTest {
  private val folder = Files.createTempDirectory("one").toFile()

  @Test fun aSecondStartShowsTheFirst() {
    val shown = LinkedBlockingQueue<Unit>()
    assertTrue(OneApp.first(folder, shows = true) { shown.add(Unit) })
    assertFalse(OneApp.first(folder, shows = false) {})   // started when the user signs in: it runs already
    assertFalse(OneApp.first(folder, shows = true) {})
    assertTrue(shown.poll(5, TimeUnit.SECONDS) != null && shown.poll(200, TimeUnit.MILLISECONDS) == null)
  }
}
