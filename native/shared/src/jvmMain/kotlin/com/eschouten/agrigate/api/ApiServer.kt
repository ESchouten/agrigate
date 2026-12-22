// The desktop app shares its farm: the API (api/openapi.yaml) and, at the same address in a browser,
// the web page, which is the app itself (composeApp's wasmJs build, in the desktop app's resources) on
// that API. The JDK's own HTTP server, and http://agrigate-clean-1a2b.local:<port> by mDNS (JmDNS),
// because many networks do not resolve a computer's own name. The name is fixed per computer (the end
// of its network address), so two devices never swap names.
package com.eschouten.agrigate.api

import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.Served
import com.eschouten.agrigate.ui.Shell
import com.google.zxing.BarcodeFormat
import com.google.zxing.EncodeHintType
import com.google.zxing.qrcode.QRCodeWriter
import com.sun.net.httpserver.HttpExchange
import com.sun.net.httpserver.HttpServer
import io.ktor.http.encodeURLParameter
import java.io.File
import java.net.Inet4Address
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.NetworkInterface
import java.security.MessageDigest
import java.util.concurrent.Executors
import javax.jmdns.JmDNS
import javax.jmdns.ServiceInfo
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.flow.distinctUntilChangedBy
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking

/** [page]: the web page's files, by default from the app's resources (compose.application.resources.dir). */
class ApiServer(
  private val shell: Shell,
  private val page: File? = System.getProperty("compose.application.resources.dir")?.let { File(it, "web") },
  private val now: () -> Long = System::currentTimeMillis,
) {
  private val app = shell.app
  private var server: HttpServer? = null
  private var mdns: JmDNS? = null
  private var name = ""   // how a phone reaches this computer, "agrigate-clean-1a2b.local:8080"
  private var address = ""

  /** Runs and stops with the settings, for as long as [scope] lives. */
  fun follow(scope: CoroutineScope) = scope.launch {
    var now: Pair<Int, Boolean>? = null   // what it runs on
    app.state.map { it.settings }.distinctUntilChangedBy { Triple(it.serving, it.port, it.code) }.collect { s ->
      val want = if (s.serving) s.port to s.code.isEmpty() else null
      if (want != now) {
        stop()
        if (s.serving) start(s.port) else shell.served(Served())
        now = want
      }
      if (server != null) shell.served(Served(address, if (s.code.isEmpty()) null else qr("agrigate-clean://add?via=${name.encodeURLParameter()}&pin=${s.code.encodeURLParameter()}")))
    }
  }

  /** Serves on [port] (0: any free one); the port it got. Without an access code only for this computer. */
  fun start(port: Int): Int {
    val here = app.state.value.settings.code.isEmpty()
    val s = try {
      HttpServer.create(if (here) InetSocketAddress(InetAddress.getLoopbackAddress(), port) else InetSocketAddress(port), 0)
    } catch (e: Exception) {
      shell.served(Served(error = e.message ?: e.toString()))
      return 0
    }
    s.createContext("/") { it.use(::answer) }
    s.executor = Executors.newCachedThreadPool { work -> Thread(work, "api").apply { isDaemon = true } }   // most calls wait for news
    s.start()
    server = s
    val got = s.address.port
    if (here) return got.also { address = "http://localhost:$it" }
    val lan = lan()
    val host = hostName(lan?.first)
    mdns = runCatching {
      JmDNS.create(lan?.second, host).also { it.registerService(ServiceInfo.create("_http._tcp.local.", host, got, "path=/api")) }
    }.getOrNull()
    val names = listOfNotNull("$host.local".takeIf { mdns != null }, lan?.second?.hostAddress).ifEmpty { listOf("localhost") }
    name = "${names.first()}:$got"
    address = names.joinToString(" / ") { "http://$it:$got" }
    return got
  }

  fun stop() {
    mdns?.let { m -> runCatching { m.unregisterAllServices(); m.close() } }
    mdns = null
    server?.stop(0)
    server = null
  }

  private fun answer(ex: HttpExchange) {
    val path = ex.requestURI.rawPath
    val api = path == "/api" || path.startsWith("/api/")
    val file = if (api) null else pageFile(ex.requestURI.path)
    val answer = when {
      file != null -> null
      !api -> refused(404, "notFound", "nothing at $path")
      else -> refusal(ex) ?: runBlocking { app.call(ex.requestMethod, ex.requestURI.toString(), ex.requestBody.readBytes().decodeToString()) }
    }
    val body = file?.readBytes() ?: answer!!.body.toByteArray()
    ex.responseHeaders.add("Content-Type", file?.let { TYPES[it.extension] ?: "application/octet-stream" } ?: "application/json")
    if (answer?.status == 401) ex.responseHeaders.add("WWW-Authenticate", "Bearer")
    ex.sendResponseHeaders(answer?.status ?: 200, body.size.toLong())
    ex.responseBody.write(body)
  }

  private val wrong = mutableSetOf<String>()   // the same again is a phone with an old code, not a guess
  private var closedUntil = 0L

  /** Not without the access code, and a few wrong ones close it for a minute: that code is short. */
  @Synchronized private fun refusal(ex: HttpExchange): Answer? {
    val code = app.state.value.settings.code
    if (code.isEmpty()) return if (fromHere(ex)) null else refused(401, "unauthorized", tr.onlyHere)
    if (now() < closedUntil) return refused(429, "unauthorized", tr.tooManyTries)
    val given = ex.requestHeaders.getFirst("Authorization").orEmpty().removePrefix("Bearer ").trim()
    if (MessageDigest.isEqual(given.toByteArray(), code.toByteArray())) return null.also { wrong.clear() }
    if (given.isNotEmpty() && wrong.add(given) && wrong.size == TRIES) {
      wrong.clear()
      closedUntil = now() + 60_000
    }
    return refused(401, "unauthorized", tr.codeWrong + ".")
  }

  /** One of this computer's programs asks; not a page of another site that is open in its browser. */
  private fun fromHere(ex: HttpExchange): Boolean {
    val host = ex.requestHeaders.getFirst("Host").orEmpty()
    return ex.remoteAddress.address.isLoopbackAddress && host.substringBeforeLast(':') in HERE && ex.requestHeaders.getFirst("Origin").let { it == null || it == "http://$host" }
  }

  /** A file of the web page ("/" is index.html), never one outside its folder. */
  private fun pageFile(path: String): File? {
    val root = page?.canonicalFile ?: return null
    return File(root, path.trimStart('/').ifEmpty { "index.html" }).canonicalFile.takeIf { it.isFile && it.startsWith(root) }
  }

  companion object {
    private const val TRIES = 5
    private val HERE = setOf("localhost", "127.0.0.1", "[::1]")
    private val TYPES = mapOf("html" to "text/html; charset=utf-8", "js" to "text/javascript", "mjs" to "text/javascript", "wasm" to "application/wasm", "png" to "image/png")

    private fun qr(text: String) = QRCodeWriter().encode(text, BarcodeFormat.QR_CODE, 0, 0, mapOf(EncodeHintType.MARGIN to 0)).let { m ->
      (0 until m.height).map { y -> BooleanArray(m.width) { x -> m.get(x, y) } }
    }

    /** This computer on the local network: the interface and its first private IPv4 address. */
    fun lan(): Pair<NetworkInterface, InetAddress>? = NetworkInterface.networkInterfaces().toList()
      .filter { it.isUp && !it.isLoopback && !it.isVirtual }
      .flatMap { n -> n.inetAddresses.toList().map { n to it } }
      .firstOrNull { (_, a) -> a is Inet4Address && a.isSiteLocalAddress }

    /** "agrigate-clean-1a2b": the end of the network address, like the buttons. */
    fun hostName(n: NetworkInterface?): String {
      val mac = runCatching { n?.hardwareAddress }.getOrNull()?.takeIf { it.size >= 2 } ?: return "agrigate-clean"
      return "agrigate-clean-%02x%02x".format(mac[mac.size - 2], mac[mac.size - 1])
    }
  }
}
