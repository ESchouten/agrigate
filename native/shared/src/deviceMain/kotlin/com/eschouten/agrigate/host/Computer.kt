// What only a computer can have the farm read besides: its own files and its own USB traffic.
package com.eschouten.agrigate.host

import com.eschouten.agrigate.link.Line

interface Computer {
  /** Whether it can read what is [over] "file" or "usbpcap" at all. */
  fun reaches(over: String): Boolean

  /** This program has the rights that takes. */
  val administrator: Boolean

  /** The file at [address], or in that folder; without an address it is [file] ("Folder\Name.dat") on one of the
   *  drives. Throws why not. */
  fun read(address: String, file: String): ByteArray

  /** The USB traffic of one root [hub], or of every one there is (""). */
  fun usb(hub: String): Line
}
