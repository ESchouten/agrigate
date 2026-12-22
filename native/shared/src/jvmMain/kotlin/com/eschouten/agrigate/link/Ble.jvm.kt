// Bluetooth LE on the desktop (btleplug), where a machine is always looked for first.
package com.eschouten.agrigate.link

import com.eschouten.agrigate.host.BluetoothProblem
import com.juul.kable.Peripheral
import com.juul.kable.PlatformScanner
import com.juul.kable.Scanner

internal fun bluetoothProblem(): BluetoothProblem? = null

internal fun peripheralAt(address: String): Peripheral? = null

internal fun scanner(): PlatformScanner = Scanner()

internal suspend fun connected(p: Peripheral) {}
