// What a person does with the app (scenarios/scenarios.json), in the SwiftUI app on the demo's farm. The
// Compose app does the same list with the same test ids (composeApp/src/jvmTest/.../ScenarioTest.kt); its
// ScenarioCoverageTest sees to it that neither misses one. The words are the shared module's, so both look
// for the same. Screenshots are attachments; run-ui-tests.sh takes them out of the test's result.
import Shared
import XCTest

private let first = "00:12:FF:51:4D:00"
private let second = "00:12:FF:51:4D:01"
private let patience: TimeInterval = 15

final class ScenarioTests: XCTestCase {
  private var app: XCUIApplication!
  private var tr: Tr { TextsKt.tr }

  override func setUp() {
    continueAfterFailure = false
  }

  private func launch(_ words: String, lang: String = "en") {
    TextsKt.useLanguage(choice: lang)
    app = XCUIApplication()
    app.launchEnvironment["AGRIGATE_DEMO"] = "\(words) ui=\(lang) delay=15 scan=200"
    app.launch()
  }

  private func el(_ id: String) -> XCUIElement { app.descendants(matching: .any).matching(identifier: id).firstMatch }

  @discardableResult private func waitFor(_ id: String, file: StaticString = #filePath, line: UInt = #line) -> XCUIElement {
    let e = el(id)
    let found = e.waitForExistence(timeout: patience)
    if !found { print("UI TREE when '\(id)' was missing:\n\(app.debugDescription)") }
    XCTAssertTrue(found, "no \(id)", file: file, line: line)
    return e
  }

  private func wait(_ e: XCUIElement, _ format: String, _ args: Any..., line: UInt = #line) {
    let there = expectation(for: NSPredicate(format: format, argumentArray: args), evaluatedWith: e)
    if XCTWaiter.wait(for: [there], timeout: patience) == .completed { return }
    print("UI TREE without \(format) \(args) of \(e):\n\(app.debugDescription)")
    XCTFail("not \(format) \(args): \(e)", line: line)
  }
  private func waitGone(_ id: String) { wait(el(id), "exists == false") }
  private func waitEnabled(_ id: String) { wait(waitFor(id), "isEnabled == true") }
  private func waitText(_ id: String, _ text: String) { wait(waitFor(id), "label CONTAINS %@", text) }

  private func waitAnywhere(_ text: String) {
    let q = app.descendants(matching: .any).matching(NSPredicate(format: "label CONTAINS %@", text)).firstMatch
    XCTAssertTrue(q.waitForExistence(timeout: patience), "no text \(text)")
  }

  private func tap(_ id: String) {
    waitEnabled(id)
    el(id).tap()
  }

  private func tapInList(_ id: String) { tapInList(el(id)) }

  /// Scrolls until it is on the screen, then taps it.
  private func tapInList(_ e: XCUIElement) {
    // isHittable is true already when only the top of it is on the screen, while tap() aims at its middle; so
    // scroll until all of it is in the window, above the home bar
    let visible = app.windows.firstMatch.frame.insetBy(dx: 0, dy: 40)
    for _ in 0..<8 where !(e.exists && e.isHittable && visible.contains(e.frame)) { app.swipeUp() }
    XCTAssertTrue(e.waitForExistence(timeout: patience), "not in the list")
    e.tap()
  }

  /// The switch itself: its element is around it, and not always as wide.
  private func flip(_ id: String, to on: Bool) {
    let e = el(id), inner = e.switches.firstMatch
    tapInList(inner.exists ? inner : e)
    wait(e, "value == %@", on ? "1" : "0")
  }

  private func back() { app.navigationBars.buttons.element(boundBy: 0).tap() }

  private func slide() {
    let start = waitFor("slide-thumb").coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
    start.press(forDuration: 0.1, thenDragTo: start.withOffset(CGVector(dx: 600, dy: 0)))
  }

  private func type(_ id: String, _ text: String, replace: Bool = false) {
    let f = waitFor(id)
    f.tap()
    if replace, let v = f.value as? String, !v.isEmpty { f.typeText(String(repeating: XCUIKeyboardKey.delete.rawValue, count: v.count)) }
    f.typeText(text)
  }

  /// One of a kind: a machine or an animal, by what is on it.
  private func one(_ kind: String, _ text: String = "") -> XCUIElement {
    let format = "identifier BEGINSWITH %@" + (text.isEmpty ? "" : " AND label CONTAINS %@")
    return app.buttons.matching(NSPredicate(format: format, argumentArray: text.isEmpty ? [kind + "-"] : [kind + "-", text])).firstMatch
  }

  private var display: String { el("lcd").label }

  private func shot(_ id: String, _ lang: String) {
    Thread.sleep(forTimeInterval: 0.6)   // let sheet and page transitions finish (else half-faded views)
    let a = XCTAttachment(data: XCUIScreen.main.screenshot().pngRepresentation, uniformTypeIdentifier: "public.png")
    a.name = "\(lang)-\(id)"
    a.lifetime = .keepAlways
    add(a)
  }

  /// Past the welcome, up to the outcome of the test with [pin].
  private func connectFirst(pin: String) {
    tap("welcome-start")
    tap("connect-kind-discovery")
    tap("found-\(first)")
    tap("connect-next")
    type("field-pin", pin)
    tap("connect-test")
    waitFor("connect-result")
  }

  // MARK: scenarios

  func test_first_start() {
    launch("")
    connectFirst(pin: "4321")
    tap("connect-done")
    waitFor("home")
    waitText("fact-schedule", tr.on)
  }

  func test_first_start_wrong_pin() {
    launch("")
    connectFirst(pin: "0000")
    waitAnywhere(tr.thatFailed)
  }

  func test_home_status() {
    launch("setup=done")
    waitText("home-pill", tr.notConnectedYet)
    tap("home-pill")
    waitText("fact-schedule", tr.on)
    waitText("fact-next", "21:00")
    waitText("fact-battery", "13.5 V")
  }

  func test_route_dry_run() {
    launch("setup=done")
    tap("route-A")
    tap("run-dry")
    waitFor("run-result")
    waitText("run-result-title", tr.dryRunOk)
    waitFor("run-close")
    tap("run-for-real")
    waitFor("run-slide")
  }

  func test_route_start() {
    launch("setup=done")
    tap("route-B")
    slide()
    waitText("run-result-title", tr.routeStartedTitle)
    tap("run-done")
    waitGone("run-sheet")
    waitText("route-B", tr.lastStarted(time: ""))
  }

  func test_route_stop() {
    launch("setup=done mode=driving")
    tap("route-A")
    slide()
    waitText("run-result-title", tr.routeStoppedTitle)
    tap("choice-later")
    waitGone("run-sheet")
    waitFor("machine-asks")
    tap("choice-no")
    waitGone("machine-asks")
  }

  func test_route_busy() {
    launch("setup=done mode=question")
    tap("route-A")
    slide()
    waitText("run-result-title", tr.robotBusy)
    waitFor("run-close")
    XCTAssertFalse(el("run-try-again").exists)
  }

  func test_schedule_toggle() {
    launch("setup=done")
    tap("home-pill")
    waitText("fact-schedule", tr.on)
    tap("fact-schedule")
    app.alerts.buttons[tr.switchOff].firstMatch.tap()
    waitText("fact-schedule", tr.off)
  }

  func test_panel_keys() {
    launch("setup=done schedule=off")   // with its schedule on the robot ignores Enter
    tapInList("screen-panel")
    tap("panel-connect")
    waitFor("panel-disconnect")
    wait(waitFor("lcd"), "label != ''")
    let before = display
    tap("key-enter")
    wait(el("lcd"), "label != %@", before)
    back()
    waitFor("home")
  }

  func test_barn_map() {
    launch("setup=done")
    tapInList("screen-map")
    tap("map-read")
    tap("confirm-ok")
    waitFor("map-drawing")
    tap("map-follow")
    waitText("map-status", tr.mapIdle)
    tapInList("map-route-2")
    back()
    waitFor("home")
  }

  func test_change_step() {
    launch("setup=done")
    tapInList("screen-map")
    tap("map-read")
    tap("confirm-ok")
    waitFor("map-drawing")
    tapInList("map-step-8")
    type("field-dialog", "7.90", replace: true)
    tap("dialog-save")
    tap("confirm-ok")
    waitFor("map-changed")
    back()
    waitFor("home")
  }

  func test_drive_by_hand() {
    launch("setup=done")
    tapInList("screen-by-hand")
    tap("panel-connect")
    waitText("manual-left", "Off")
    wait(waitFor("panel-charger"), "isEnabled == true")
    tap("hand-left")
    waitText("manual-left", "On")
    tapInList("panel-charger")
    waitText("charger-left", "Here")
    tap("panel-disconnect")
    waitFor("panel-connect")
    back()
    waitText("fact-schedule", "On")
  }

  func test_settings_language() {
    launch("setup=done", lang: "nl")
    tap("home-settings")
    tapInList("row-language")
    tap("language-en")
    XCTAssertTrue(app.navigationBars["Settings"].waitForExistence(timeout: patience))
  }

  func test_route_rename_hide() {
    launch("setup=done")
    tap("home-edit")
    tapInList("row-route-A")
    type("field-dialog", "Feed alley", replace: true)
    tap("dialog-save")
    waitGone("field-dialog")
    flip("row-route-D-switch", to: false)
    back()
    waitText("route-A", "Feed alley")
    waitGone("route-D")
  }

  func test_read_routes() {
    launch("setup=done")
    tap("home-edit")
    tapInList("row-read-routes")
    waitText("row-route-C", tr.routeParts(p: "1 2 3"))
  }

  func test_add_machine() {
    launch("setup=done")
    tap("home-settings")
    tapInList("row-add")
    tap("connect-kind-discovery")
    tap("found-\(second)")
    tap("connect-next")
    type("field-name", "Barn 2")
    type("field-pin", "4321")
    tap("connect-test")
    waitFor("connect-result")
    tap("connect-done")
    waitFor("home")
    waitAnywhere("Barn 2")
    waitText("fact-machines", "2")
  }

  func test_farm_overview() {
    launch("setup=done farm=on")
    waitText("fact-machines", "4")
    waitText("fact-attention", "1")
    tapInList(one("machine", "Robot 3"))
    waitFor("machine")
    waitAnywhere("Milk filter is blocked")
    back()
    waitGone("machine")
  }

  func test_herd_search() {
    launch("setup=done farm=on")
    tap("fact-animals")
    type("field-search", "Bertha")
    XCTAssertTrue(one("animal", "Bertha").waitForExistence(timeout: patience))
    wait(app.buttons.matching(NSPredicate(format: "identifier BEGINSWITH 'animal-' AND NOT label CONTAINS 'Bertha'")).firstMatch, "exists == false")
    one("animal", "Bertha").tap()
    waitFor("animal")
    back()
    waitGone("animal")
    XCTAssertTrue(one("animal", "Bertha").exists)
  }

  func test_logbook() {
    launch("setup=done")
    tap("route-A")
    tap("run-dry")
    tap("run-close")
    waitGone("run-sheet")
    tap("home-settings")
    tapInList("row-logbook")
    waitAnywhere(tr.dryRun)
    tap("logbook-clear")
    app.alerts.buttons[tr.clear].firstMatch.tap()
    waitFor("logbook-empty")
  }

  func test_connection_log() {
    launch("setup=done farm=on")
    tap("home-settings")
    tapInList("row-connection-server")
    tapInList("row-log")
    waitFor("source-log")
    waitAnywhere(tr.notConnected)
    type("field-search", "Bertha")
    let bertha = one("row-event", "Bertha")
    XCTAssertTrue(bertha.waitForExistence(timeout: patience))
    let other = app.descendants(matching: .any).matching(NSPredicate(format: "identifier BEGINSWITH 'row-' AND NOT label CONTAINS 'Bertha'")).firstMatch
    wait(other, "exists == false")
    bertha.tap()
    waitFor("animal")
    back()
    waitGone("animal")
    wait(other, "exists == false")
  }

  // MARK: pictures of the screens, in both languages

  private func screenshots(_ lang: String) {
    launch("", lang: lang)
    waitFor("welcome")
    shot("01-welcome", lang)
    tap("welcome-start")
    waitFor("connect-kind")
    shot("02-connect-kind", lang)
    tap("connect-kind-discovery")
    tap("found-\(first)")
    shot("03-connect-find", lang)
    tap("connect-next")
    type("field-pin", "4321")
    tap("connect-test")
    waitFor("connect-result")
    shot("04-connect-details", lang)
    app.terminate()
    launch("setup=done names=A:Voergang,B:Stal+2", lang: lang)
    tap("home-pill")
    waitText("fact-schedule", tr.on)
    waitEnabled("route-A")   // it is done reading
    waitEnabled("home-pill")
    shot("05-home", lang)
    tap("route-A")
    waitFor("run-slide")
    shot("06-route", lang)
    tap("run-dry")
    waitFor("run-close")
    shot("07-route-done", lang)
    tap("run-close")
    waitGone("run-close")
    tap("home-edit")
    waitFor("row-route-D")
    shot("16-routes", lang)
    app.terminate()
    launch("setup=done", lang: lang)
    tapInList("screen-panel")
    tap("panel-connect")
    waitFor("panel-disconnect")
    wait(waitFor("lcd"), "label != ''")
    shot("08-panel", lang)
    app.terminate()
    launch("setup=done", lang: lang)
    tapInList("screen-by-hand")
    tap("panel-connect")
    wait(waitFor("panel-charger"), "isEnabled == true")
    tap("hand-left")
    waitText("manual-left", lang == "nl" ? "Aan" : "On")
    shot("08-by-hand", lang)
    app.terminate()
    launch("setup=done farm=on", lang: lang)
    waitText("fact-machines", "4")
    shot("09-farm", lang)
    tapInList(one("machine", "Robot 3"))
    waitFor("machine")
    shot("10-machine", lang)
    back()
    waitGone("machine")
    app.terminate()
    launch("setup=done farm=on", lang: lang)
    tap("fact-animals")
    waitFor("animals")
    shot("11-herd", lang)
    one("animal").tap()
    waitFor("animal")
    shot("12-animal", lang)
    app.terminate()
    launch("setup=done farm=on", lang: lang)
    tap("home-settings")
    waitFor("settings")
    shot("13-settings", lang)
    tapInList("row-connection-robot")
    waitFor("connection")
    shot("14-connection", lang)
    back()
    waitGone("connection")
    tapInList("row-connection-server")
    tapInList("row-log")
    waitFor("source-log")
    shot("15-connection-log", lang)
  }

  func test_screenshots_nl() { screenshots("nl") }
  func test_screenshots_en() { screenshots("en") }
}
