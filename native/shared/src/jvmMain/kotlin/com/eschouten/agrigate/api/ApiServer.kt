// The app on a computer shares its farm: the API (api/openapi.yaml) and, at the same address in a browser,
// the web page, which is the app itself (composeApp's wasmJs build, in this app's resources) on
// that API. The JDK's own HTTP server, and http://agrigate-1a2b.local:<port> by mDNS (JmDNS),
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
import java.io.IOException
import java.net.Inet4Address
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.NetworkInterface
import java.security.MessageDigest
import java.util.concurrent.Executors
import javax.jmdns.JmDNS
import javax.jmdns.ServiceInfo
import kotlinx.coroutines.flow.distinctUntilChangedBy
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.runBlocking

/** Answers what the farm answers ([call]) on [port] (0: any free one) until it is closed, to who knows the [code];
 *  without one only to this computer. [page]: the web page's files, by default from the app's resources. */
class ApiServer(
  port: Int,
  private val code: String,
  private val page: File? = System.getProperty("compose.application.resources.dir")?.let { File(it, "web") },
  private val now: () -> Long = System::currentTimeMillis,
  private val call: suspend (method: String, path: String, body: String) -> Answer,
) : AutoCloseable {
  private val server = HttpServer.create(if (code.isEmpty()) InetSocketAddress(InetAddress.getLoopbackAddress(), port) else InetSocketAddress(port), 0)
  private var mdns: JmDNS? = null
  val port: Int get() = server.address.port
  val served: Served

  init {
    server.createContext("/") { it.use(::answer) }
    server.executor = Executors.newCachedThreadPool { work -> Thread(work, "api").apply { isDaemon = true } }   // most calls wait for news
    server.start()
    served = if (code.isEmpty()) Served("http://localhost:${this.port}") else shared()
  }

  /** Says on the network that it is here; how others get to it. */
  private fun shared(): Served {
    val lan = lan()
    val host = hostName(lan?.first)
    mdns = runCatching {
      JmDNS.create(lan?.second, host).also { it.registerService(ServiceInfo.create("_http._tcp.local.", host, port, "path=/api")) }
    }.getOrNull()
    val names = listOfNotNull("$host.local".takeIf { mdns != null }, lan?.second?.hostAddress).ifEmpty { listOf("localhost") }
    val via = "${names.first()}:$port"
    return Served(names.joinToString(" / ") { "http://$it:$port" }, qr("agrigate://add?via=${via.encodeURLParameter()}&pin=${code.encodeURLParameter()}"))
  }

  override fun close() {
    mdns?.let { m -> runCatching { m.unregisterAllServices(); m.close() } }
    server.stop(0)
  }

  private fun answer(ex: HttpExchange) {
    val path = ex.requestURI.rawPath
    val api = path == "/api" || path.startsWith("/api/")
    val file = if (api) null else pageFile(ex.requestURI.path)
    val answer = when {
      file != null -> null
      !api -> refused(404, "notFound", "nothing at $path")
      path.endsWith("/setup") -> refused(403, "forbidden", tr.setupHere)
      else -> refusal(ex) ?: runBlocking { call(ex.requestMethod, ex.requestURI.toString(), ex.requestBody.readBytes().decodeToString()) }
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

    /** "agrigate-1a2b": the end of the network address, like the buttons. */
    fun hostName(n: NetworkInterface?): String {
      val mac = runCatching { n?.hardwareAddress }.getOrNull()?.takeIf { it.size >= 2 } ?: return "agrigate"
      return "agrigate-%02x%02x".format(mac[mac.size - 2], mac[mac.size - 1])
    }
  }
}

/** Serves the app's farm as its settings say. */
suspend fun Shell.share() {
  var server: ApiServer? = null
  app.state.map { it.settings }.distinctUntilChangedBy { Triple(it.serving, it.port, it.code) }.collect { s ->
    server?.close()
    server = null
    served(
      if (!s.serving) Served()
      else try { ApiServer(s.port, s.code, call = app::call).also { server = it }.served } catch (e: IOException) { Served(error = e.message ?: e.toString()) },
    )
  }
}
