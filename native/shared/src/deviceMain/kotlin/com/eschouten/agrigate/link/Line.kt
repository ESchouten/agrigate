// A line to a machine or a server that stays open (core/agrigate.h, "open").
package com.eschouten.agrigate.link

interface Line {
  /** Opens it, and hands on what comes in until the other side is gone: then this returns, or throws why.
   *  Cancelled: it is closed from here, and closed when this ends. */
  suspend fun run(opened: () -> Unit, received: (ByteArray) -> Unit)

  suspend fun send(data: ByteArray)

  /** Ends what goes on after [run] returned (only the USB traffic of several hubs does). */
  fun close() {}
}
