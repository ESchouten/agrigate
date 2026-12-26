// The app at a CRV that is made up here, on this computer: it logs in once, and keeps the login and the herd. What is
// asked there, and when, is in drivers/crv/tests.
package com.eschouten.agrigate.app

import com.eschouten.agrigate.api.Answer
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Host
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.simulator
import com.eschouten.agrigate.ui.Field
import com.eschouten.agrigate.ui.Note
import com.eschouten.agrigate.ui.Page
import com.eschouten.agrigate.ui.Rows
import com.eschouten.agrigate.ui.Shell
import com.eschouten.agrigate.ui.Tone
import com.sun.net.httpserver.HttpExchange
import com.sun.net.httpserver.HttpServer
import java.io.File
import java.net.InetSocketAddress
import java.nio.file.Files
import java.util.Base64
import java.util.concurrent.CopyOnWriteArrayList
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse
import kotlin.test.assertTrue
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.serialization.json.jsonObject

private const val LANDING = "https://crvbedrijf.nl/analysis/"
private const val PASSWORD = "een geheim&meer"

class CrvTest {
  private val folder = Files.createTempDirectory("crv").toFile()
  private val asked = CopyOnWriteArrayList<String>()
  private val server = HttpServer.create(InetSocketAddress("127.0.0.1", 0), 0).apply {
    createContext("/") { it.use(::answer) }
    start()
  }
  private val address = "http://127.0.0.1:${server.address.port}"
  private var state = ""

  @AfterTest fun stop() = server.stop(0)

  private fun answer(e: HttpExchange) {
    val what = e.requestURI.path.substringAfterLast('/')
    val body = e.requestBody.readAllBytes().decodeToString()
    asked += what
    var status = 200
    val text = when (what) {
      "auth" -> {
        state = Regex("state=([^&]+)").find(e.requestURI.rawQuery)!!.groupValues[1]
        e.responseHeaders.add("Set-Cookie", "A=1; Path=/")
        // an iPhone hands over all of them in one text
        e.responseHeaders.add("Set-Cookie", "B=2; Expires=Thu, 01 Jan 2099 00:00:00 GMT; Path=/, C=3; Path=/")
        "<form id=\"kc-form-login\" action=\"$address/auth/realms/CRV/login-actions/authenticate?a=1&amp;b=2\">"
      }
      "authenticate" -> {
        status = 302
        val good = e.requestHeaders.getFirst("Cookie") == "A=1; B=2; C=3" && e.requestURI.rawQuery == "a=1&b=2" && "username=boer%40example.com&password=een%20geheim%26meer&" in body
        e.responseHeaders.add("Location", if (good) "$LANDING#state=$state&code=c0de" else "$address/wrong")
        ""
      }
      "token" -> if ("code=c0de" in body) token(1) else if ("refresh_token=refresh-1" in body) token(2) else "{}".also { status = 400 }
      "helixs-token" -> "helixs"
      "me" -> """{"locations": [{"id": "00000", "type": "UBN", "name": "De Hoeve", "countryCode": "NL", "ubn": {"locationNumber": "0000000"}},
                                {"id": "00002", "type": "UBN", "countryCode": "NL", "ubn": {"locationNumber": "0000002"}}]}"""
      "animals" -> if ("locationId=00000&" !in e.requestURI.rawQuery || "customerNumber=NL_000000&" !in e.requestURI.rawQuery) "[]" else """[{"id": "a", "number": "15", "name": "DINA", "identificationNumber": "NL 100000001", "isMilking": true}]"""
      "fertility-animals" -> """[{"animalId": "a", "state": "PREGNANT", "lastInseminationDate": "2026-09-16", "expectedCalvingDate": "2027-06-23"}]"""
      else -> "[]"
    }
    val bytes = text.encodeToByteArray()
    e.sendResponseHeaders(status, if (bytes.isEmpty()) -1 else bytes.size.toLong())
    if (bytes.isNotEmpty()) e.responseBody.write(bytes)
  }

  private fun token(n: Int): String {
    val who = Base64.getUrlEncoder().withoutPadding().encodeToString("""{"customer_number": "NL_000000"}""".encodeToByteArray())
    return """{"access_token": "access", "id_token": "e30.$who.x", "expires_in": 7200, "refresh_token": "refresh-$n", "refresh_expires_in": 1209600}"""
  }

  /** This computer's own, but for where CRV is. */
  private fun host(): Host {
    val real = DeviceHost(Platform.Desktop, simulator())
    return object : Host by real {
      override fun open(settings: AppSettings, learned: (Connection) -> Unit) =
        real.open(settings.copy(connections = settings.connections.map { it.copy(address = address) })) { learned(it.copy(address = "")) }
    }
  }

  private fun store() = FileStore(File(folder, "settings.json"))
  private fun app() = FarmApp(host(), store())

  /** The screen as the farmer fills it in, at a CRV that has two places of theirs: only then one more is asked. */
  @Test fun logsInOnceAndKeepsTheHerd() = runBlocking {
    AppSettings(onboarded = true, language = "nl").save(store())
    val shell = Shell(app())
    shell.front(true).join()
    suspend fun page(seen: Page.() -> Boolean) = withTimeout(60_000) { shell.display.first { it.page?.seen() == true } }.page!!   // a pause before each question
    fun Page.fields() = blocks.filterIsInstance<Field>()
    fun Page.type(id: String, text: String) = fields().first { it.testId == id }.changed(text)
    suspend fun tries(tone: Tone): Note {
      page { id == "connect-details" && buttons.all { it.enabled } }.buttons.first { it.testId == "connect-test" }.tap()
      return page { blocks.any { it is Note && it.testId == "connect-result" && it.tone == tone } }.blocks.filterIsInstance<Note>().first { it.testId == "connect-result" }
    }
    page { id == "home" }.let { home -> (home.buttons + home.tools).first { it.testId == "home-settings" }.tap() }
    page { id == "settings" }.blocks.filterIsInstance<Rows>().flatMap { it.rows }.first { it.testId == "row-add" }.tap!!()
    fun Page.kinds() = blocks.filterIsInstance<Rows>().firstOrNull { group -> group.rows.any { it.testId == "connect-kind-crv" } }
    val kinds = page { id == "connect-kind" && kinds() != null }.kinds()!!
    assertTrue(kinds.title == "Melken en veestapel" && kinds.rows.any { it.testId == "connect-kind-t4c" })
    kinds.rows.first { it.testId == "connect-kind-crv" }.tap!!()
    page { id == "connect-details" }.type("field-user", "boer@example.com")
    page { id == "connect-details" }.type("field-password", PASSWORD)
    assertTrue("0000000 (De Hoeve), 0000002" in tries(Tone.Error).text)
    assertEquals(listOf("auth", "authenticate", "token", "helixs-token", "me"), asked)
    page { fields().any { it.testId == "field-farm-ubn" } }.type("field-farm-ubn", "0000000")
    tries(Tone.Ok)
    assertEquals(listOf("token", "helixs-token", "me", "animals", "fertility-animals"), asked.drop(5).take(5))   // not the password again
    for (step in listOf("connect-details", "connect-background")) page { id == step && buttons.any { it.testId == "connect-done" } }.buttons.first { it.testId == "connect-done" }.tap()
    withTimeout(4_000) { shell.app.state.first { it.settings.connections.isNotEmpty() && it.animals.isNotEmpty() } }   // what was read just now: it is not asked again
    shell.close()
    shell.app.close()
    FarmApp.current = null
    val kept = AppSettings.load(store()).connections.single()
    assertEquals("", kept.password)
    assertTrue("refresh-2" in kept.login)
    assertFalse(File(folder, "settings.json").readText().contains("geheim"))
    assertTrue(File(folder, "crv/herd.json").readText().contains("NL 100000001"))
    // the next time she is there at once, also without the internet
    server.stop(0)
    val again = app()
    again.front(true)
    assertEquals("2027-06-23", withTimeout(4_000) { again.state.first { it.animals.isNotEmpty() } }.animals.single().expectedCalving)
    again.close()
  }

  @Test fun aFarmWithoutAScreen() = runBlocking {
    val herd = """{"user": "boer@example.com", "customerNumber": "NL_000000", "ubn": "0000000", "locationId": "00000", "read": "2026-12-20T06:00:00.000Z", "animals": [{"id": "a", "number": "15", "name": "DINA"}]}"""
    File(folder, "crv").mkdirs()
    File(folder, "crv/herd.json").writeText(herd)
    val source = """{"driver": "crv", "address": "$address", "user": "boer@example.com"}"""
    val kept = FileStore(File(folder, "farm.kept.json"))
    kept.putSecret("crv $address", """{"user": "boer@example.com", "token": "refresh-0", "until": null}""")
    val serve = Serve(json.parseToJsonElement("""{"port": 0, "sources": [$source]}""").jsonObject, kept, simulator())
    val said = java.net.URI("http://127.0.0.1:${serve.port}/api/animals").toURL().readText()
    assertTrue("DINA" in said, said)
    withTimeout(20_000) { while (kept.getSecret("crv $address") != null) delay(50) }   // CRV does not take that one: it is forgotten
    assertEquals(listOf("token"), asked)
    serve.close()
  }

  /** The farm that is closed for a new password must not put its own login in the place of it. */
  @Test fun aPasswordThatIsTypedMeanwhile() = runBlocking {
    val told = mutableListOf<(Connection) -> Unit>()
    val host = object : Host {
      override val platform = Platform.Desktop
      override fun open(settings: AppSettings, learned: (Connection) -> Unit): Farm {
        told += learned
        return object : Farm {
          override suspend fun call(method: String, path: String, body: String): Answer = delay(20).let { Answer(503, "{}") }
        }
      }
    }
    val crv = Connection("crv-1a2b", "crv", user = "boer@example.com", password = "oud")
    val app = FarmApp(host, MemoryStore().also { AppSettings(listOf(crv), onboarded = true, language = "nl").save(it) })
    fun now() = app.state.value.settings.connections.single()
    app.front(true)
    app.change { it.with(now().withPassword("nieuw")) }
    assertEquals(2, told.size)
    told[0](crv.copy(password = "", login = "van oud", stored = "{}"))
    assertEquals(Triple("nieuw", "", "{}"), now().run { Triple(password, login, stored) })
    told[1](crv.copy(password = "", login = "van nieuw"))
    assertEquals("" to "van nieuw", now().run { password to login })
    delay(100)
    assertEquals(2, told.size)   // the farm knows: it is not opened again for it
    app.close()
  }
}

private fun HttpExchange.use(work: (HttpExchange) -> Unit) = try { work(this) } finally { close() }
