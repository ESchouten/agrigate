// What a person does with the app (scenarios/scenarios.json), in the Compose app on the demo's farm. The
// iOS app does the same list with the same test ids; ScenarioCoverageTest sees to it that neither misses
// one. Screenshots go to composeApp/build/screenshots/<language>/.
@file:OptIn(ExperimentalTestApi::class)

package com.eschouten.agrigate.screens

import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.toAwtImage
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.ComposeUiTest
import androidx.compose.ui.test.ExperimentalTestApi
import androidx.compose.ui.test.SemanticsMatcher
import androidx.compose.ui.test.assertTextEquals
import androidx.compose.ui.test.captureToImage
import androidx.compose.ui.test.getBoundsInRoot
import androidx.compose.ui.test.hasAnyDescendant
import androidx.compose.ui.test.hasClickAction
import androidx.compose.ui.test.hasScrollAction
import androidx.compose.ui.test.hasTestTag
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.isEnabled
import androidx.compose.ui.test.isRoot
import androidx.compose.ui.test.onAllNodesWithTag
import androidx.compose.ui.test.onFirst
import androidx.compose.ui.test.onLast
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.test.performTextReplacement
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.test.swipe
import androidx.compose.ui.test.v2.runDesktopComposeUiTest
import androidx.compose.ui.test.waitUntilAtLeastOneExists
import androidx.compose.ui.test.waitUntilDoesNotExist
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.dp
import com.eschouten.agrigate.app.AppStart
import com.eschouten.agrigate.app.MemoryStore
import com.eschouten.agrigate.host.DeviceHost
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.Note
import com.eschouten.agrigate.ui.Shell
import java.io.File
import javax.imageio.ImageIO
import kotlin.test.Test
import kotlin.test.assertFalse
import kotlin.test.assertTrue
import kotlinx.coroutines.runBlocking

private const val FIRST = "00:12:FF:51:4D:00"
private const val SECOND = "00:12:FF:51:4D:01"
private const val WAIT = 15_000L

// Other pictures (the same switches as the iOS simulator has): AGRIGATE_THEME=dark, AGRIGATE_FONT_SCALE=1.35,
// AGRIGATE_SHOTS=<folder>.
private val DARK = System.getenv("AGRIGATE_THEME") == "dark"
private val FONT_SCALE = System.getenv("AGRIGATE_FONT_SCALE")?.toFloatOrNull() ?: 1f
private val SHOTS = System.getenv("AGRIGATE_SHOTS") ?: "build/screenshots"

class ScenarioTest {
  /** The app on the demo's farm, as large as a phone (412 x 892 dp, twice as many pixels). */
  private fun scenario(words: String, language: String = "en", width: Int = 412, block: ComposeUiTest.(Shell) -> Unit) =
    runDesktopComposeUiTest(2 * width, 1784) {
      val shell = Shell(AppStart.app(DeviceHost(Platform.Android), MemoryStore(), "$words ui=$language delay=15 scan=200"))
      runBlocking { shell.front(true).join() }
      setContent {
        CompositionLocalProvider(LocalDensity provides Density(2f, FONT_SCALE)) { App(shell, DARK) }
      }
      try {
        block(shell)
      } finally {
        shell.close()
        runBlocking { shell.app.close() }
      }
    }

  private fun ComposeUiTest.waitFor(tag: String) = waitUntilAtLeastOneExists(hasTestTag(tag), WAIT)
  private fun ComposeUiTest.waitGone(tag: String) = waitUntilDoesNotExist(hasTestTag(tag), WAIT)
  private fun ComposeUiTest.waitEnabled(tag: String) = waitUntilAtLeastOneExists(hasTestTag(tag) and isEnabled(), WAIT)

  /** [tag] shows [text], itself or in a part of it (what can be tapped has the text of its parts, as on iOS). */
  private fun ComposeUiTest.waitText(tag: String, text: String) =
    waitUntilAtLeastOneExists(hasTestTag(tag) and (hasText(text, substring = true) or hasAnyDescendant(hasText(text, substring = true))), WAIT)

  private fun ComposeUiTest.has(tag: String) = onAllNodesWithTag(tag).fetchSemanticsNodes().isNotEmpty()

  private fun ComposeUiTest.tap(tag: String) {
    waitEnabled(tag)
    onAllNodesWithTag(tag).onFirst().performClick()
  }

  private fun ComposeUiTest.scrollTo(tag: String) {
    waitForIdle()
    onAllNodes(hasScrollAction()).onLast().performScrollToNode(hasTestTag(tag))
  }

  private fun ComposeUiTest.tapInList(tag: String) {
    scrollTo(tag)
    tap(tag)
  }

  private fun ComposeUiTest.type(tag: String, text: String) {
    waitFor(tag)
    onNodeWithTag(tag).performTextInput(text)
  }

  private fun ComposeUiTest.slide() {
    waitFor("slide-thumb")
    onNodeWithTag("slide-thumb").performTouchInput { swipe(center, Offset(center.x + 2000f, center.y), 400) }
  }

  /** Past the welcome, up to the outcome of the test with [pin]. */
  private fun ComposeUiTest.connectFirst(pin: String) {
    tap("welcome-start")
    tap("connect-kind-discovery")
    tap("found-$FIRST")
    tap("connect-next")
    type("field-pin", pin)
    tap("connect-test")
    waitFor("connect-result")
  }

  @Test fun first_start() = scenario("") {
    connectFirst("4321")
    tap("connect-done")
    waitFor("home")
    waitText("fact-schedule", tr.on)
  }

  @Test fun first_start_wrong_pin() = scenario("") { shell ->
    connectFirst("0000")
    waitText("connect-result", tr.thatFailed)
    assertFalse(shell.app.state.value.settings.onboarded)
  }

  @Test fun home_status() = scenario("setup=done") {
    waitText("home-pill", tr.notConnectedYet)
    tap("home-pill")
    waitText("fact-schedule", tr.on)
    waitText("fact-next", "21:00")
    waitText("fact-battery", "13.5 V")
  }

  @Test fun route_dry_run() = scenario("setup=done") {
    tap("route-A")
    tap("run-dry")
    waitFor("run-result")
    onNodeWithTag("run-result-title").assertTextEquals(tr.dryRunOk)
    waitFor("run-close")
    tap("run-for-real")
    waitFor("run-slide")
  }

  @Test fun route_start() = scenario("setup=done") {
    tap("route-B")
    slide()
    waitText("run-result-title", tr.routeStartedTitle)
    tap("run-done")
    waitGone("run-sheet")
    waitText("route-B", tr.lastStarted(""))
  }

  @Test fun route_stop() = scenario("setup=done mode=driving") {
    tap("route-A")
    slide()
    waitText("run-result-title", tr.routeStoppedTitle)
    tap("choice-later")
    waitGone("run-sheet")
    waitFor("machine-asks")
    tap("choice-no")
    waitGone("machine-asks")
  }

  @Test fun route_busy() = scenario("setup=done mode=question") {
    tap("route-A")
    slide()
    waitText("run-result-title", tr.robotBusy)
    waitFor("run-close")
    assertFalse(has("run-try-again"))
  }

  @Test fun schedule_toggle() = scenario("setup=done") {
    tap("home-pill")
    waitText("fact-schedule", tr.on)
    tap("fact-schedule")
    tap("confirm-ok")
    waitText("fact-schedule", tr.off)
  }

  @Test fun panel_keys() = scenario("setup=done schedule=off") { shell ->
    tapInList("screen-panel")
    tap("panel-connect")
    waitFor("panel-disconnect")
    waitUntil(timeoutMillis = WAIT) { lcdText().isNotBlank() }
    val before = lcdText()
    tap("key-enter")
    waitUntil(timeoutMillis = WAIT) { lcdText() != before }   // what a person sees, as on iOS
    tap("back")
    waitFor("home")
    assertTrue(shell.display.value.panel == null)
  }

  @Test fun drive_by_hand() = scenario("setup=done") { _ ->
    tapInList("screen-by-hand")
    tap("panel-connect")
    waitText("manual-left", "Off")
    waitEnabled("panel-charger")
    tap("hand-left")
    waitText("manual-left", "On")
    tapInList("panel-charger")
    waitText("charger-left", "Here")
    tap("panel-disconnect")
    waitFor("panel-connect")
    tap("back")
    waitText("fact-schedule", "On")
  }

  @Test fun barn_map() = scenario("setup=done") {
    readMap()
    tap("map-follow")
    waitText("map-status", tr.mapIdle)
    tapInList("map-route-2")
    waitUntil(timeoutMillis = WAIT) { onNodeWithTag("map-status").getBoundsInRoot().top < 100.dp }   // right below the title, the map under it
    tap("back")
    waitFor("home")
  }

  @Test fun change_step() = scenario("setup=done") {
    readMap()
    tapInList("map-step-8")
    waitFor("field-dialog")
    onNodeWithTag("field-dialog").performTextReplacement("7.90")
    tap("dialog-save")
    tap("confirm-ok")
    waitFor("map-changed")
    scrollTo("map-step-8")
    waitText("map-step-8", "7.90 m")
    tap("back")
    waitFor("home")
  }

  private fun ComposeUiTest.readMap() {
    tapInList("screen-map")
    tap("map-read")
    tap("confirm-ok")
    waitFor("map-drawing")
    waitEnabled("map-follow")
  }

  /** The robot's display, line by line. */
  private fun ComposeUiTest.lcdText(): String =
    onAllNodesWithTag("lcd").fetchSemanticsNodes().firstOrNull()?.config?.getOrNull(SemanticsProperties.ContentDescription)?.joinToString("\n").orEmpty()

  @Test fun settings_language() = scenario("setup=done", language = "nl") {
    tap("home-settings")
    tapInList("row-language")
    tap("language-en")
    waitUntilAtLeastOneExists(hasText("Settings"), WAIT)
  }

  @Test fun route_rename_hide() = scenario("setup=done") {
    tap("home-edit")
    tapInList("row-route-A")
    waitFor("field-dialog")
    onNodeWithTag("field-dialog").performTextReplacement("Feed alley")
    tap("dialog-save")
    tapInList("row-route-D-switch")
    tap("back")
    waitText("route-A", "Feed alley")
    waitGone("route-D")
  }

  @Test fun read_routes() = scenario("setup=done") {
    tap("home-edit")
    tapInList("row-read-routes")
    scrollTo("row-route-C")
    waitText("row-route-C", tr.routeParts("1 2 3"))
  }

  @Test fun add_machine() = scenario("setup=done") {
    tap("home-settings")
    tapInList("row-add")
    tap("connect-kind-discovery")
    tap("found-$SECOND")
    tap("connect-next")
    type("field-name", "Barn 2")
    type("field-pin", "4321")
    tap("connect-test")
    waitFor("connect-result")
    tap("connect-done")
    waitFor("home")
    waitUntilAtLeastOneExists(hasText("Barn 2"), WAIT)
    waitText("fact-machines", "2")
  }

  @Test fun farm_overview() = scenario("setup=done farm=on") { shell ->
    waitText("fact-machines", "4")
    waitText("fact-attention", "1")
    val alarmed = shell.app.state.value.machines.first { it.name == "Robot 3" }.let { "machine-" + shell.app.state.value.ref(it) }
    tapInList(alarmed)
    waitUntilAtLeastOneExists(hasTestTag("machine") and hasAnyDescendant(hasText("Milk filter is blocked")), WAIT)
    tap("back")
    waitGone("machine")
  }

  @Test fun herd_search() = scenario("setup=done farm=on") {
    tap("fact-animals")
    type("field-search", "Bertha")
    waitUntil(timeoutMillis = WAIT) { animals().size == 1 }
    tap(animals().single())
    waitFor("animal")
    tap("back")
    waitGone("animal")
    assertTrue(animals().size == 1)
  }

  private fun ComposeUiTest.animals(): List<String> =
    onAllNodes(SemanticsMatcher("an animal") { it.config.getOrNull(SemanticsProperties.TestTag)?.startsWith("animal-") == true })
      .fetchSemanticsNodes().map { it.config[SemanticsProperties.TestTag] }

  @Test fun logbook() = scenario("setup=done") {
    tap("route-A")
    tap("run-dry")
    tap("run-close")
    waitGone("run-sheet")
    tap("home-settings")
    tapInList("row-logbook")
    waitUntilAtLeastOneExists(hasText(tr.dryRun, substring = true), WAIT)
    tap("logbook-clear")
    tap("confirm-ok")
    waitFor("logbook-empty")
  }

  @Test fun connection_log() = scenario("setup=done farm=on") {
    tap("home-settings")
    tapInList("row-connection-server")
    tapInList("row-log")
    waitFor("source-log")
    waitUntilAtLeastOneExists(hasText(tr.notConnected), WAIT)
    type("field-search", "Bertha")
    waitUntilDoesNotExist(hasText(tr.notConnected), WAIT)
    onAllNodes(hasText("Bertha", substring = true) and hasClickAction()).onLast().performClick()
    waitFor("animal")
    tap("back")
    waitGone("animal")
    waitUntilDoesNotExist(hasText(tr.notConnected), WAIT)
  }

  // ---- pictures of the screens, in both languages ----

  private fun ComposeUiTest.shot(name: String, language: String) {
    waitForIdle()
    val picture = onAllNodes(isRoot()).onFirst().captureToImage().toAwtImage()
    val file = File("$SHOTS/$language/$name.png")
    file.parentFile.mkdirs()
    ImageIO.write(picture, "png", file)
  }

  private fun screenshots(l: String) {
    scenario("", l) {
      waitFor("welcome")
      shot("01-welcome", l)
      tap("welcome-start")
      waitFor("connect-kind")
      shot("02-connect-kind", l)
      tap("connect-kind-discovery")
      waitFor("found-$FIRST")
      tap("found-$FIRST")
      shot("03-connect-find", l)
      tap("connect-next")
      type("field-pin", "4321")
      tap("connect-test")
      waitFor("connect-result")
      shot("04-connect-details", l)
    }
    scenario("setup=done names=A:Voergang,B:Stal+2", l) {
      tap("home-pill")
      waitText("fact-schedule", tr.on)
      waitEnabled("route-A")   // it is done reading
      waitEnabled("home-pill")
      shot("05-home", l)
      tap("route-A")
      waitFor("run-slide")
      shot("06-route", l)
      tap("run-dry")
      waitFor("run-close")
      shot("07-route-done", l)
      tap("run-close")
      waitGone("run-close")
      tap("home-edit")
      waitFor("row-route-D")
      shot("16-routes", l)
    }
    scenario("setup=done", l) {
      tapInList("screen-panel")
      tap("panel-connect")
      waitFor("panel-disconnect")
      waitUntil(timeoutMillis = WAIT) { lcdText().isNotBlank() }
      shot("08-panel", l)
    }
    scenario("setup=done", l) { shell ->
      readMap()
      shell.app.state.value.run { ref(machines.single()) }.let { runBlocking { shell.app.command(it, "routes/A/start") } }
      waitEnabled("map-follow")
      tap("map-follow")
      waitUntil(timeoutMillis = WAIT) { shell.display.value.page?.blocks.orEmpty().any { b -> b is Note && b.testId == "map-status" && " 6 " in b.text } }
      shot("17-map", l)
    }
    scenario("setup=done", l) {
      tapInList("screen-by-hand")
      tap("panel-connect")
      waitEnabled("panel-charger")
      tap("hand-left")
      waitText("manual-left", tr.on)
      shot("08-by-hand", l)
    }
    scenario("setup=done farm=on", l) { shell ->
      waitText("fact-machines", "4")
      shot("09-farm", l)
      tapInList("machine-" + shell.app.state.value.let { s -> s.ref(s.machines.first { it.name == "Robot 3" }) })
      waitFor("machine")
      shot("10-machine", l)
      tap("back")
      waitGone("machine")
      scrollTo("header".takeIf { has(it) } ?: "fact-animals")
      tap("fact-animals")
      waitFor("animals")
      shot("11-herd", l)
      tap(animals()[2])
      waitFor("animal")
      shot("12-animal", l)
      tap("back")
      waitGone("animal")
      tap("back")
      waitGone("animals")
      tap("home-settings")
      waitFor("settings")
      shot("13-settings", l)
      tapInList("row-connection-robot")
      waitFor("connection")
      shot("14-connection", l)
      tap("back")
      waitGone("connection")
      tapInList("row-connection-server")
      tapInList("row-log")
      waitFor("source-log")
      shot("15-connection-log", l)
    }
  }

  /** A window with room for the farm and a machine next to each other. */
  @Test fun screenshots_wide() = scenario("setup=done farm=on", width = 1180) { shell ->
    waitText("fact-machines", "4")
    shot("20-wide", "en")
    tap("machine-" + shell.app.state.value.let { s -> s.ref(s.machines.first { it.name == "Robot 1" }) })
    waitFor("machine")
    shot("21-wide-machine", "en")
    tap("fact-animals")
    waitFor("animals")
    waitGone("machine")
    shot("22-wide-herd", "en")
    tap("home-settings")
    waitFor("settings")
    shot("23-wide-settings", "en")
  }

  @Test fun screenshots_nl() = screenshots("nl")
  @Test fun screenshots_en() = screenshots("en")
}
