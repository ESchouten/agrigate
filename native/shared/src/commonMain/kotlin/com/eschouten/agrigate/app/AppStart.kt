// How every app starts (Android, desktop, iOS, and their UI tests): with this device's farm, or in the
// demo with one that is made up (host/DemoFarm.kt), without Bluetooth or a network. The UI tests of
// both apps start it with the same words.
//
// Demo words (launch argument "--demo <words>", environment AGRIGATE_DEMO):
//   setup=done     past the welcome: a manure robot is there (PIN 4321)
//   farm=on        and a farm server, with milking robots and a herd
//   ui=nl|en       the app's language         names=A:Voergang,B:Stal+2   (+ is a space)
//   routes=ABC     the routes it shows        api=on   a computer: serve the page and the API
//   the robot:     planning=on|off  mode=home|menu|manual|driving|question|abort  lang=nl|en
//                  delay=<ms per step>  scan=<ms>
package com.eschouten.agrigate.app

import com.eschouten.agrigate.host.DemoHost
import com.eschouten.agrigate.host.Host

object AppStart {
  /** The app; [demo]: the demo's words, null for the real thing. */
  fun app(host: Host, store: Store, demo: String? = null): FarmApp {
    val words = demo?.let(::words)
    val app = if (words == null) FarmApp(host, store) else FarmApp(DemoHost(host.platform, words), MemoryStore().also { settings(words).save(it) })
    FarmApp.current = app
    return app
  }

  private fun words(demo: String): Map<String, String> =
    demo.split(' ').mapNotNull { word -> word.split('=', limit = 2).takeIf { it.size == 2 }?.let { it[0] to it[1] } }.toMap()

  private fun settings(words: Map<String, String>): AppSettings {
    val robot = DemoHost.FOUND.first()
    return AppSettings(
      connections = listOfNotNull(
        Connection(
          "robot", ROBOT, robot.address, password = DemoHost.PIN, name = robot.device.name, device = robot.device,
          routes = words["names"]?.split(',')?.associate { it.substringBefore(':') to it.substringAfter(':').replace('+', ' ') }.orEmpty(),
          hidden = words["routes"]?.let { shown -> listOf("A", "B", "C", "D").filter { it !in shown }.toSet() }.orEmpty(),
        ).takeIf { words["setup"] == "done" },
        Connection("server", "t4c", "10.4.1.1", name = "T4C").takeIf { words["farm"] == "on" },
      ),
      onboarded = words["setup"] == "done", language = words["ui"].orEmpty(), serving = words["api"] == "on", code = if (words["api"] == "on") DemoHost.PIN else "",
    )
  }
}
