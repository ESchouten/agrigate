// The line over classic Bluetooth, on streams that are not Bluetooth.
package com.eschouten.agrigate.link

import java.io.Closeable
import java.io.PipedInputStream
import java.io.PipedOutputStream
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

class StreamLineTest {
  private val fromRobot = PipedOutputStream()
  private val toRobot = PipedInputStream()
  private val closed = CompletableDeferred<Unit>()
  private val line = PipedInputStream(fromRobot).let { input ->
    StreamLine { StreamLine.Streams(input, PipedOutputStream(toRobot), Closeable { fromRobot.close(); closed.complete(Unit) }) }
  }

  @Test fun carriesBytesBothWaysUntilTheRobotIsGone() = runBlocking {
    val opened = CompletableDeferred<Unit>()
    val heard = CompletableDeferred<ByteArray>()
    val running = launch(Dispatchers.Default) { line.run({ opened.complete(Unit) }) { heard.complete(it) } }
    withTimeout(5_000) {
      opened.await()
      line.send(byteArrayOf(9, 8))
      assertContentEquals(byteArrayOf(9, 8), ByteArray(2).also { toRobot.read(it) })
      fromRobot.write(byteArrayOf(1, 2, 3))
      fromRobot.flush()
      assertContentEquals(byteArrayOf(1, 2, 3), heard.await())
      fromRobot.close()
      running.join()
    }
  }

  @Test fun closesWhenItIsCancelled() = runBlocking {
    val opened = CompletableDeferred<Unit>()
    val running = launch(Dispatchers.Default) { line.run({ opened.complete(Unit) }) {} }
    withTimeout(5_000) {
      opened.await()
      running.cancelAndJoin()
      closed.await()
    }
  }
}
