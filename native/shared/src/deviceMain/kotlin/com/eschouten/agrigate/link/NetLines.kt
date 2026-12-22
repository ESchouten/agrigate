// The lines over the network: a WebSocket, and UDP with one host.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.host.io
import com.eschouten.agrigate.texts.tr
import io.ktor.client.HttpClient
import io.ktor.client.plugins.websocket.webSocket
import io.ktor.client.request.header
import io.ktor.network.selector.SelectorManager
import io.ktor.network.sockets.BoundDatagramSocket
import io.ktor.network.sockets.Datagram
import io.ktor.network.sockets.InetSocketAddress
import io.ktor.network.sockets.aSocket
import io.ktor.websocket.Frame
import io.ktor.websocket.WebSocketSession
import kotlinx.io.Buffer
import kotlinx.io.readByteArray

/** A message each way is one text message. */
internal class WebSocketLine(private val http: HttpClient, private val url: String, private val headers: Map<String, String>) : Line {
  private var session: WebSocketSession? = null

  override suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit) {
    http.webSocket(url, { this@WebSocketLine.headers.forEach { (name, value) -> header(name, value) } }) {
      session = this
      opened()
      for (frame in incoming) if (frame is Frame.Text || frame is Frame.Binary) received(frame.data)
    }
    error(tr.connectionDropped)
  }

  override suspend fun send(data: ByteArray) {
    session?.send(Frame.Text(true, data))
  }
}

/** A message is a datagram, only from [host]. */
internal class UdpLine(host: String, port: Int) : Line {
  private val to = InetSocketAddress(host, port)
  private var socket: BoundDatagramSocket? = null

  override suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit) {
    SelectorManager(io).use { selector ->
      aSocket(selector).udp().bind().use { own ->
        socket = own
        opened()
        for (datagram in own.incoming) {
          val from = (datagram.address as? InetSocketAddress)?.resolveAddress()
          if (from != null && from.contentEquals(to.resolveAddress())) received(datagram.packet.readByteArray())
        }
      }
    }
  }

  override suspend fun send(data: ByteArray) {
    socket?.send(Datagram(Buffer().apply { write(data) }, to))
  }
}
