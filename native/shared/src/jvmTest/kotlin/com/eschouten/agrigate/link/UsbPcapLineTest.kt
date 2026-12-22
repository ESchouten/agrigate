package com.eschouten.agrigate.link

import java.util.concurrent.atomic.AtomicInteger
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

class UsbPcapLineTest {
  /** The farm it is handed to is closed right after it (CoreFarm). */
  @Test fun nothingComesOnceItIsClosed() = runBlocking {
    val began = AtomicInteger()
    val ended = AtomicInteger()
    val line = UsbPcapLine("../../drivers/vc3/tests/autoselect.pcap")   // tests run in native/shared
    val run = launch(Dispatchers.IO) {
      line.run({}) {
        began.incrementAndGet()
        Thread.sleep(20)
        ended.incrementAndGet()
      }
    }
    withTimeout(10_000) { while (began.get() == 0) delay(1) }
    run.cancelAndJoin()
    val handedOn = ended.get()
    assertEquals(handedOn, began.get())
    delay(100)
    assertEquals(handedOn, began.get())
  }
}
