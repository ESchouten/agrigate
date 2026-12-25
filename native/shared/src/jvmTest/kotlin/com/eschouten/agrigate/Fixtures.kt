// The app as the tests start it: on the real core with the simulated robot, or on the demo farm.
package com.eschouten.agrigate

import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmApp
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.app.Store
import com.eschouten.agrigate.host.Device
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.link.Simulator
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.withTimeout
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

const val PIN = "4321"

/** What is remembered of the simulated robot: its images are here, so a connection is quick, and route C has a name. */
val SYNCED = Json.parseToJsonElement("""{"lasting":{"images":"444953303031385434","names":{"C":"Voergang"}}}""").jsonObject

fun robot(password: String = PIN, memory: JsonObject? = SYNCED, address: String = "00:12:FF:51:4D:00") =
  Connection("robot", address = address, password = password, device = Device("Simulator", "ble"), memory = memory)

/** A robot of its own, started with [args]. */
fun simulator(vararg args: String, frameMs: Long = 0) = Simulator(System.getenv("SIMULATOR_SCRIPT"), args.toList(), frameMs, searchMs = 10)

fun simulated(simulator: Simulator, vararg connections: Connection = arrayOf(robot()), platform: Platform = Platform.Desktop, store: Store = MemoryStore()): FarmApp {
  AppSettings(connections.toList(), onboarded = true, language = "nl").save(store)
  return FarmApp(DeviceHost(platform, simulator), store)
}

/** What the robot saw, once the connection to it has ended. */
suspend fun Simulator.saw(): JsonObject = withTimeout(10_000) { Json.parseToJsonElement(report.await()).jsonObject }
fun JsonObject.word(key: String) = getValue(key).jsonPrimitive.content
val JsonObject.pressed get() = getValue("pressed").jsonArray.map { it.jsonPrimitive.content }

suspend fun FarmApp.until(seen: FarmState.() -> Boolean): FarmState = withTimeout(20_000) { state.first { it.seen() } }
val FarmState.robot: Machine get() = machine("robot")!!
