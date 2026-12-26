// The farm on this device: the core (core/agrigate.h) answers the API and decides everything, this carries
// its bytes, a coroutine per source that asks what there is to do and does it. Core, [io] and the
// Bluetooth parts are per platform.
package com.eschouten.agrigate.host

import com.eschouten.agrigate.AppVersion
import com.eschouten.agrigate.api.Answer
import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.api.Farm
import com.eschouten.agrigate.api.json
import com.eschouten.agrigate.api.refused
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.link.DeviceRadio
import com.eschouten.agrigate.link.Line
import com.eschouten.agrigate.link.Radio
import com.eschouten.agrigate.link.UdpLine
import com.eschouten.agrigate.link.WebSocketLine
import com.eschouten.agrigate.link.reachable
import com.eschouten.agrigate.texts.tr
import io.ktor.client.HttpClient
import io.ktor.client.plugins.HttpTimeout
import io.ktor.client.plugins.timeout
import io.ktor.client.plugins.websocket.WebSockets
import io.ktor.client.request.header
import io.ktor.client.request.request
import io.ktor.client.request.setBody
import io.ktor.client.statement.bodyAsBytes
import io.ktor.http.HttpMethod
import io.ktor.http.setCookie
import kotlin.time.Clock
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.cancelChildren
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.add
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.decodeFromJsonElement
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonArray

/** A phone, or a [computer]; [radio]: its Bluetooth. */
class DeviceHost(override val platform: Platform, private val radio: Radio = DeviceRadio, private val computer: Computer? = null) : Host {
  override fun reaches(over: String) = super.reaches(over) || computer?.reaches(over) == true
  override fun needsAdministrator(over: String) = !super.reaches(over) && computer?.administrator == false
  override fun open(settings: AppSettings, learned: (Connection) -> Unit): Farm = CoreFarm(settings.core(AppVersion.NAME), settings.connections, radio, computer, learned)
  override fun bluetoothProblem() = radio.problem()
  override suspend fun find(bluetooth: Bluetooth, name: String) = radio.find(bluetooth, name)
}

/** [settings]: those of core/agrigate.h, whose sources are the [connections]. */
internal class CoreFarm(
  settings: String, connections: List<Connection>, private val radio: Radio, private val computer: Computer?, private val learned: (Connection) -> Unit,
) : Farm {
  private val farm: Long
  private val job = SupervisorJob()   // every call into the core runs in it, so that the last one ends before the core does
  private val scope = CoroutineScope(job + io)
  private val http by lazy { HttpClient { install(HttpTimeout); install(WebSockets) } }
  private val straight = lazy { HttpClient { install(HttpTimeout); followRedirects = false } }

  init {
    val error = arrayOfNulls<ByteArray>(1)
    farm = Core.open(settings.encodeToByteArray(), error)
    check(farm != 0L) { error[0]?.decodeToString().orEmpty() }
    connections.forEachIndexed { source, connection -> scope.launch { Carrier(source, connection).carry() } }
  }

  override suspend fun call(method: String, path: String, body: String): Answer {
    val answer = scope.async {
      val status = IntArray(1)
      val text = Core.call(farm, method.encodeToByteArray(), path.encodeToByteArray(), body.encodeToByteArray(), status)
      Answer(status[0], text?.decodeToString().orEmpty())
    }
    return try {
      answer.await()   // who stops waiting does not stop the call
    } catch (e: CancellationException) {
      currentCoroutineContext().ensureActive()
      refused(503, "closed", "this farm is closed")
    }
  }

  override suspend fun close() {
    Core.stop(farm)
    job.complete()
    job.join()
    Core.close(farm)
    http.close()
    if (straight.isInitialized()) straight.value.close()
  }

  private inner class Carrier(private val source: Int, private var connection: Connection) {
    private var line: Line? = null
    private var open: Job? = null
    private var usb: Line? = null   // the same every time: what of it still runs goes on

    suspend fun carry() = coroutineScope {
      while (true) {
        val task = json.parseToJsonElement((Core.next(farm, source, now(), 250) ?: continue).decodeToString()).jsonObject
        when (task.text("do")) {
          "request" -> launch { request(task) }
          "file" -> launch { file(task) }
          "open" -> {
            hangUp()
            open = launch { talk(task.getValue("line").jsonObject) }
          }
          "send" -> attempt { line?.send(task["text"]?.jsonPrimitive?.content?.encodeToByteArray() ?: task.text("hex").hexToByteArray()) }
          "close" -> {
            hangUp()
            usb?.close()
          }
          "login" -> learn(connection.copy(login = task.text("login"), password = ""))
          "store" -> learn(connection.copy(stored = task.getValue("stored").toString()))
          "keep" -> learn(connection.copy(memory = task.getValue("memory").jsonObject))
          "end" -> break
        }
      }
      hangUp()
      usb?.close()
      coroutineContext.cancelChildren()   // answers nobody waits for
    }

    private fun learn(more: Connection) {
      connection = more
      learned(more)
    }

    private suspend fun hangUp() {
      open?.cancelAndJoin()
      open = null
      line = null
    }

    /** null when [work] went well, else why not. */
    private suspend fun attempt(work: suspend () -> Unit): String? = try {
      work()
      null
    } catch (e: CancellationException) {
      throw e
    } catch (e: Throwable) {
      e.message ?: e.toString()
    }

    private suspend fun talk(to: JsonObject) {
      val why = attempt {
        val own = lineTo(to).also { line = it }
        own.run({ Core.opened(farm, source, now()) }) { Core.received(farm, source, now(), it) }
      }
      Core.closed(farm, source, now(), (why ?: tr.connectionDropped).encodeToByteArray())
    }

    private suspend fun lineTo(to: JsonObject): Line = when (val kind = to.text("kind")) {
      "bluetooth" -> {
        val spec = json.decodeFromJsonElement<Bluetooth>(to)
        if (connection.address.isEmpty()) {
          val found = radio.find(spec, connection.device?.name.orEmpty()).firstOrNull() ?: error(tr.nothingInReach)
          learn(connection.copy(address = found.address, device = found.device))
        }
        radio.line(spec, connection.address, connection.device ?: Device())
      }
      "websocket" -> WebSocketLine(http, to.text("url"), to.headers())
      "udp" -> UdpLine(to.text("host"), to.getValue("port").jsonPrimitive.int)
      "usbpcap" -> usb ?: own().usb(to.text("hub")).also { usb = it }
      else -> error(tr.notOnThisDevice)
    }

    private fun own() = computer ?: error(tr.notOnThisDevice)

    private suspend fun file(task: JsonObject) {
      var content = ByteArray(0)
      val why = attempt { content = own().read(task.text("address"), task.text("file")) }
      Core.answer(farm, source, now(), 0, if (why == null) 200 else 0, why?.encodeToByteArray() ?: content)
    }

    private suspend fun request(task: JsonObject) {
      var status = 0
      var body = ByteArray(0)
      val whole = task["whole"]?.jsonPrimitive?.booleanOrNull == true
      val why = attempt {
        val answer = (if (whole) straight.value else http).request(task.text("url")) {
          method = HttpMethod.parse(task.text("method"))
          url.host = reachable(url.host)
          task.headers().forEach { (name, value) -> header(name, value) }
          val limit = task.getValue("timeoutMs").jsonPrimitive.int.toLong()
          timeout {
            requestTimeoutMillis = limit
            socketTimeoutMillis = limit
            connectTimeoutMillis = minOf(limit, 15_000)
          }
          if (task.text("body").isNotEmpty()) setBody(task.text("body"))
        }
        body = answer.bodyAsBytes()
        if (whole) body = buildJsonObject {
          put("location", answer.headers["Location"].orEmpty())
          putJsonArray("cookies") { answer.setCookie().forEach { add("${it.name}=${it.value}") } }
          put("body", body.decodeToString())
        }.toString().encodeToByteArray()
        status = answer.status.value
      }
      Core.answer(farm, source, now(), task["id"]?.jsonPrimitive?.int ?: 0, status, why?.encodeToByteArray() ?: body)
    }
  }
}

private fun now() = Clock.System.now().toEpochMilliseconds()
private fun JsonObject.text(key: String) = this[key]?.takeIf { it != JsonNull }?.jsonPrimitive?.content.orEmpty()
private fun JsonObject.headers() = this["headers"]?.jsonObject?.mapValues { it.value.jsonPrimitive.content }.orEmpty()
