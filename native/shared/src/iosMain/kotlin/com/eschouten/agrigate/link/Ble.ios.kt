// Bluetooth on the iPhone: LE only, a machine found by a short search (its UUID there, else its name).
package com.eschouten.agrigate.link

import com.eschouten.agrigate.api.Bluetooth
import com.eschouten.agrigate.host.BluetoothProblem
import com.eschouten.agrigate.host.Found
import com.juul.kable.Peripheral
import com.juul.kable.PlatformScanner
import com.juul.kable.Scanner

/** iOS asks for the permission itself; a refusal shows as a machine that is not found. */
internal fun bluetoothProblem(): BluetoothProblem? = null

internal fun peripheralAt(address: String): Peripheral? = null

internal fun scanner(): PlatformScanner = Scanner()

internal suspend fun connected(p: Peripheral) {}

internal suspend fun findClassic(spec: Bluetooth): List<Found> = emptyList()

internal fun classicLine(spec: Bluetooth, address: String): Line = error("an iPhone has no classic Bluetooth")
