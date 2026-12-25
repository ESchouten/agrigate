// A computer that shares its farm, and an app that reaches the robot through it, each on the real core.
package com.eschouten.agrigate.api

import com.eschouten.agrigate.PIN
import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.LogKind
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.app.Outcome
import com.eschouten.agrigate.app.Problem
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.robot
import com.eschouten.agrigate.simulated
import com.eschouten.agrigate.simulator
import com.eschouten.agrigate.ui.Shell
import com.eschouten.agrigate.until
import java.io.File
import java.net.ConnectException
import java.net.HttpURLConnection
import java.net.Socket
import java.net.URI
import java.nio.file.Files
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue
import kotlinx.coroutines.runBlocking

class ApiServerTest {
  private val page = Files.createTempDirectory("page").toFile().also { File(it, "index.html").writeText("<html>the app</html>") }
  private val closing = mutableListOf<suspend () -> Unit>()
  private var time = 0L

  @AfterTest fun close() = runBlocking { closing.reversed().forEach { it() } }

  private suspend fun FarmApp.opened() = also {
    front(true)
    until { machines.isNotEmpty() }
    closing += { close() }
  }

  /** The app on the computer in the barn, with the robot; the port it serves on. */
  private suspend fun barn(vararg args: String, code: String = "246810"): Pair<FarmApp, Int> {
    val app = simulated(simulator(*args)).opened()
    app.change { it.copy(code = code) }
    val server = ApiServer(0, code, page, { time }, app::call)
    closing += { server.close() }
    return app to server.port
  }

  private suspend fun phone(port: Int, code: String = "246810") = simulated(simulator(), Connection("barn", ANOTHER, "127.0.0.1:$port", password = code))

  private fun raw(port: Int, method: String, path: String, code: String? = "246810"): Pair<Int, String> {
    val c = URI("http://127.0.0.1:$port$path").toURL().openConnection() as HttpURLConnection
    c.requestMethod = method
    if (code != null) c.setRequestProperty("Authorization", "Bearer $code")
    return c.responseCode to (if (c.responseCode < 400) c.inputStream else c.errorStream)?.bufferedReader()?.readText().orEmpty()
  }

  @Test fun aPhoneStartsARouteThroughTheBarnComputer() = runBlocking {
    val (barn, port) = barn("--schedule", "on")
    val phone = phone(port).opened()
    assertEquals("Voergang", phone.state.value.routeTitle("barn", "C"))   // as the barn calls it
    val o = phone.command("barn", "routes/C/button")
    assertEquals("Voergang gestart. Het tijdpad gaat na de route weer aan.", o.message)
    for (app in listOf(barn, phone)) assertEquals(LogKind.Route, app.state.value.log.single().kind)
  }

  /** Given on one phone it is kept in the barn, and everyone there has it. */
  @Test fun aNameForARouteFromAPhone() = runBlocking {
    val (barn, port) = barn()
    val phone = phone(port).opened()
    val other = phone(port).opened()
    val o = phone.name("barn", "A", "Wachtruimte")
    barn.until { routeTitle("robot", "A") == "Wachtruimte" }
    other.until { routeTitle("barn", "A") == "Wachtruimte" }
    assertEquals(Outcome("named"), o)
  }

  /** The barn's computer keeps the robot's log; a phone reads it there. */
  @Test fun aLogOfTheBarnOnThePhone() = runBlocking {
    val (barn, port) = barn()
    val phone = phone(port).opened()
    barn.command("robot", "refresh")
    assertEquals(listOf("robot"), phone.sourcesOf("barn").map { it.id })
    val log = phone.log("barn/sources/robot", after = 0, wait = 10)
    assertEquals(EventKind.Online, log.entries.first().kind)
    assertEquals(emptyList(), phone.log("barn/sources/robot", log.last, wait = 0).entries)
    assertEquals("notFound", assertFailsWith<FarmError> { phone.log("barn/sources/other", 0, 0) }.error)
  }

  @Test fun aStopFromThePhone() = runBlocking {
    val (barn, port) = barn("--mode", "driving")
    val phone = phone(port).opened()
    assertEquals("stopped", phone.command("barn", "routes/A/button").done)
    barn.until { robot.state == MachineState.Assistance }
    assertEquals("finishRoute", phone.until { machine("barn")?.state == MachineState.Assistance }.machine("barn")!!.asks)
  }

  @Test fun aWrongCodeIsRefusedAndManyCloseTheDoor() = runBlocking {
    val (_, port) = barn()
    val phone = phone(port, code = "1")
    assertEquals(Problem.LoginRejected, phone.command("barn", "refresh").problem)
    phone.close()
    repeat(9) { assertEquals(401, raw(port, "GET", "/api", "1").first) }   // a phone with an old code locks nobody out
    repeat(4) { assertEquals(401, raw(port, "GET", "/api", "guess$it").first) }
    assertEquals(429, raw(port, "GET", "/api").first)   // the right one too, for a minute
    time += 61_000
    assertEquals(200, raw(port, "GET", "/api").first)
    assertEquals(401, raw(port, "GET", "/api", code = null).first)   // the page asks before it knows one
  }

  /** Its own programs then; not a page of another site that is open on it, nor another computer. */
  @Test fun withoutACodeOnlyThisComputerIsAnswered() = runBlocking {
    val (_, port) = barn(code = "")
    assertEquals(200, raw(port, "GET", "/api", code = null).first)
    ApiServer.lan()?.let { (_, own) -> assertFailsWith<ConnectException> { Socket(own, port) } }
    fun status(vararg headers: String) = Socket("127.0.0.1", port).use { s ->
      s.getOutputStream().write("GET /api HTTP/1.1\r\n${headers.joinToString("") { "$it\r\n" }}Connection: close\r\n\r\n".toByteArray())
      s.getInputStream().bufferedReader().readLine().split(' ')[1].toInt()
    }
    assertEquals(200, status("Host: localhost:$port", "Origin: http://localhost:$port"))
    assertEquals(401, status("Host: localhost:$port", "Origin: https://example.com"))
    assertEquals(401, status("Host: example.com:$port"))
  }

  @Test fun theSameAddressInABrowserIsTheWebPage() = runBlocking {
    val (_, port) = barn()
    assertEquals(200 to "<html>the app</html>", raw(port, "GET", "/", code = null))
    File(page.parentFile, "outside.txt").writeText("x")
    assertEquals(404, raw(port, "GET", "/../outside.txt", code = null).first)
    assertEquals(404, raw(port, "GET", "/api/nothing").first)
    assertEquals(403, raw(port, "POST", "/api/sources/robot/setup").first)   // a server's user is made on the computer itself
  }

  @Test fun aComputerThatIsNotThere() = runBlocking {
    val phone = phone(1)
    val o = phone.refresh()
    assertEquals(Problem.NotFound, o.problem)
    assertTrue("127.0.0.1:1" in o.message || o.message.isNotBlank(), o.message)
    phone.close()
  }

  @Test fun theQrCodeAddsThatComputer() = runBlocking {
    val app = FarmApp(DeviceHost(Platform.Desktop, simulator()), MemoryStore())   // before its first setup
    val shell = Shell(app)
    assertFalse(shell.openLink("https://example.com"))
    assertTrue(shell.openLink("agrigate://add?via=agrigate-1a2b.local%3A8080&pin=$PIN"))
    assertTrue(shell.openLink("agrigate://add?via=agrigate-1a2b.local:8080&pin=1234"))   // scanned again: the new code
    val s = app.state.value.settings
    assertTrue(s.onboarded)
    assertEquals(Triple(ANOTHER, "agrigate-1a2b.local:8080", "1234"), s.connections.single().let { Triple(it.driver, it.address, it.password) })
    shell.close()
    app.close()
  }
}
