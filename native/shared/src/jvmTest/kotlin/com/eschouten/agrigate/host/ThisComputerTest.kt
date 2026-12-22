// What a computer reads of its own, on the real core: a file, and USB traffic from a capture.
package com.eschouten.agrigate.host

import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.link.UsbPcapLine
import com.eschouten.agrigate.texts.useLanguage
import com.eschouten.agrigate.until
import java.io.File
import java.nio.file.Files
import java.util.Collections
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.async
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

class ThisComputerTest {
  private val folder = Files.createTempDirectory("own").toFile()
  private val capture = File("../../drivers/vc3/tests/autoselect.pcap").canonicalFile   // tests run in native/shared

  @AfterTest fun close() {
    useLanguage("")
    folder.deleteRecursively()
  }

  private suspend fun app(vararg connections: Connection): FarmApp {
    AppSettings(connections.toList(), onboarded = true, language = "en").let { settings ->
      return FarmApp(DeviceHost(Platform.Desktop, computer = ThisComputer), MemoryStore().also { settings.save(it) }).also { it.front(true) }
    }
  }

  @Test fun theGateFromACapture() = runBlocking {
    val app = app(Connection("gate", "vc3", capture.path))
    assertEquals("55", app.until { machines.singleOrNull()?.animal?.responder == "55" }.machines.single().animal?.responder)   // the last of the three cows
    app.close()
  }

  @Test fun aFileInItsFolder() = runBlocking {
    File(folder, "DpDairy.dat").writeText("nothing DairyPlan ever wrote")
    val app = app(Connection("herd", "dairyplan", folder.path))
    val wrong = app.until { sources.singleOrNull()?.error != null }.sources.single()
    assertEquals("unexpected", wrong.error, wrong.message)   // it was read, and is no such file
    app.close()
    val none = app(Connection("herd", "dairyplan", "$folder/elsewhere"))
    assertTrue("There is no DpDairy.dat in" in none.until { sources.singleOrNull()?.error != null }.sources.single().message!!)
    none.close()
  }

  /** Two hubs; the capture of the second stops at once, and is what is started again. */
  @Test fun aHubThatStopsDoesNotStopTheOther() = runBlocking {
    val told = File(folder, "told")
    val program = File(folder, "USBPcapCMD").apply {
      writeText("""
        #!/bin/sh
        echo "${'$'}*" >> $told
        case "${'$'}*" in
          --extcap-interfaces) echo 'interface {value=one}{display=1}'; echo 'interface {value=two}{display=2}';;
          *one*) cat $capture; exec sleep 60;;
          *) echo "no such device" >&2;;
        esac
      """.trimIndent())
      setExecutable(true)
    }
    val heard = Collections.synchronizedList(mutableListOf<ByteArray>())
    val line = UsbPcapLine("", program.path)
    suspend fun wrong() = runCatching { line.run({}) { heard.add(it) } }.exceptionOrNull()?.message.orEmpty()
    assertTrue("two" in wrong() && "no such device" in wrong())
    withTimeout(10_000) { while (heard.size < 40) delay(20) }
    assertEquals(1, told.readLines().count { "-d one" in it })
    assertTrue(told.readLines().count { "-d two" in it } == 2)
    val opened = CompletableDeferred<Unit>()
    val again = async { runCatching { line.run({ opened.complete(Unit) }) { heard.add(it) } } }   // two may stop again before it is called off
    opened.await()
    again.cancel()
    line.close()
    assertEquals(1, told.readLines().count { "-d one" in it })
  }
}
