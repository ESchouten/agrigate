// The simulated robot (drivers/discovery/tests/fake_robot_server.py) in place of Bluetooth: the whole app with
// the real core, without a robot. For the tests, and to try the desktop app:
//   AGRIGATE_SIMULATOR=../drivers/discovery/tests/fake_robot_server.py ./gradlew :composeApp:run
//   AGRIGATE_SIMULATOR_ARGS="--planning off"   (optional)
// The tests get the script in SIMULATOR_SCRIPT (build.gradle.kts). Its PIN is 4321.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.Found
import com.eschouten.agrigate.host.io
import java.io.DataInputStream
import java.io.IOException
import java.util.concurrent.TimeUnit
import kotlin.concurrent.thread
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** [frameMs], [searchMs]: a little delay, so that what happens is visible as on a real robot. */
class Simulator(private val script: String, private val args: List<String> = emptyList(), private val frameMs: Long = 40, private val searchMs: Long = 2_000) : Radio {
  /** What the robot of the last connection saw: its keys, its mode, the answer it got. */
  @Volatile var report = CompletableDeferred<String>()
    private set
  @Volatile private var process: Process? = null

  override fun problem() = null

  override suspend fun find(spec: Bluetooth, name: String): List<Found> {
    delay(searchMs)
    return listOf(Found("00:12:FF:51:4D:00", Device("Simulator", BLE), -48), Found("00:12:FF:51:4D:01", Device("Simulator", BLE), -71))
  }

  override fun line(spec: Bluetooth, address: String, device: Device): Line = object : Line {
    override suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit) {
      val said = CompletableDeferred<String>().also { report = it }
      val own = withContext(io) { ProcessBuilder(listOf("python3", script) + args).start() }
      thread(isDaemon = true, name = "simulator") {
        said.complete(own.errorStream.bufferedReader().readLines().lastOrNull { it.startsWith("{") } ?: "{}")
      }
      try {
        process = own
        opened()
        coroutineScope {
          val closing = launch { try { awaitCancellation() } finally { runCatching { own.outputStream.close() } } }
          withContext(io) { read(DataInputStream(own.inputStream), received) }
          closing.cancel()
        }
      } finally {
        process = null
        withContext(NonCancellable + io) {
          runCatching { own.outputStream.close() }
          if (!own.waitFor(2, TimeUnit.SECONDS)) own.destroyForcibly()
        }
      }
    }

    /** Each frame: its length in 2 bytes, little-endian, then the bytes. */
    private fun read(input: DataInputStream, received: (ByteArray) -> Unit) {
      try {
        while (true) {
          val frame = ByteArray(input.readUnsignedByte() or (input.readUnsignedByte() shl 8)).also(input::readFully)
          Thread.sleep(frameMs)
          received(frame)
        }
      } catch (_: IOException) {   // it ended
      }
    }

    override suspend fun send(data: ByteArray) = withContext(io) {
      try {
        process?.outputStream?.run {
          write(byteArrayOf((data.size and 0xff).toByte(), (data.size shr 8).toByte()) + data)
          flush()
        }
        Unit
      } catch (_: IOException) {   // gone: run() says so
      }
    }
  }

  companion object {
    /** The simulator the environment asks for, else null. */
    fun wanted(): Simulator? = System.getenv("AGRIGATE_SIMULATOR")?.takeIf { it.isNotBlank() }?.let { script ->
      Simulator(script, System.getenv("AGRIGATE_SIMULATOR_ARGS").orEmpty().split(' ').filter { it.isNotEmpty() })
    }
  }
}
