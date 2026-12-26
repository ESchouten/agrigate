// The settings, one connection's own, and the logbook of what the app had done.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.AppVersion
import com.eschouten.agrigate.api.Driver
import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.AppSettings
import com.eschouten.agrigate.app.Broker
import com.eschouten.agrigate.app.Connection
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.LogEntry
import com.eschouten.agrigate.app.LogKind
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.appLanguages
import com.eschouten.agrigate.texts.tr
import kotlinx.coroutines.launch

internal fun Shell.settingsPage(s: FarmState, u: Ui, now: Long): Page {
  val settings = s.settings
  val blocks = buildList {
    if (platform == Platform.Web) {
      add(Rows(tr.connection, listOf(Row("code", tr.accessCode, dots(settings.code).ifEmpty { tr.noCode }, glyph = Glyph.Lock) { askCode(s) })))
      if (s.sources.isNotEmpty()) add(Rows(tr.connectionsThere, s.sources.map { sourceRow(u, it) }))
    } else add(Rows(tr.connections, settings.connections.map { c ->
      val driver = s.driver(c.driver)
      val source = s.sources.firstOrNull { it.id == c.id }
      Row("connection-${c.id}", c.name.ifEmpty { driver.name }, source?.message ?: where(s, c), glyph = kindOf(driver).first, tone = if (source?.error != null) Tone.Error else null) { open(u, Screen.OfConnection(c.id)) }
    } + Row("add", tr.add, tr.addHelp, glyph = Glyph.Add) { connect(u) }))
    add(Rows(tr.activity, listOf(
      Row("logbook", tr.logbook, s.log.firstOrNull()?.let { tr.lastEvent(it.title, Fmt.whenText(it.at, now)) } ?: tr.nothingStarted, glyph = Glyph.Logbook) { open(u, Screen.Logbook) },
    )))
    if (platform.hasWidgets) add(Rows(tr.widgets, listOf(Row("widgets", tr.routesOnHome, if (platform == Platform.Ios) tr.widgetHelpIos(APP_NAME) else tr.widgetHelpAndroid(APP_NAME), glyph = Glyph.Widgets))))
    if (platform == Platform.Desktop) {
      add(Rows(tr.thisComputer, listOf(
        Row("always-on", tr.alwaysOn, tr.alwaysOnHelp, glyph = Glyph.Computer, on = settings.alwaysOn, flip = { on -> change { it.copy(alwaysOn = on) } }),
      )))
      add(Rows(tr.webApi, listOf(
        Row("api", tr.webApi, if (settings.serving) tr.on else tr.off, glyph = Glyph.Phone, on = settings.serving, flip = { on -> change { it.serve(on) } }),
        Row("api-port", tr.apiPort, "${settings.port}", glyph = Glyph.Dialpad) { askPort(s) }, Row("api-code", tr.accessCode, settings.code.ifEmpty { tr.noCode }, glyph = Glyph.Lock) { askCode(s) },
      ), footer = when {
        !settings.serving -> tr.apiHelp
        u.served.error != null -> tr.apiFailed(u.served.error)
        settings.code.isEmpty() -> tr.apiHere(u.served.address)
        else -> u.served.address.ifEmpty { null }?.let { tr.apiFooter(it) }.orEmpty()
      }))
      if (settings.serving) u.served.qr?.let { add(Qr(it)) }
      add(homeAssistant(settings.homeAssistant, u.linked))
    }
    add(Rows(tr.language, listOf(Row("language", tr.language, languageName(settings.language), glyph = Glyph.Translate) {
      ask(Choices(tr.language, (listOf("") + appLanguages).map { code -> Choice(languageName(code), "language-${code.ifEmpty { "phone" }}", code == settings.language) { change { it.copy(language = code) } } }))
    })))
    add(Rows(tr.about, listOf(
      Row("about", APP_NAME, "${tr.version(AppVersion.NAME)}\n${tr.disclaimer}"),
      Row("reset", tr.resetSetup, tr.resetSetupSub, glyph = Glyph.Restart) {
        ask(Confirm(Glyph.Restart, tr.resetSetupQ, tr.resetSetupBody, tr.resetSetup, tr.cancel) {
          home()
          change { it.copy(onboarded = false) }
        })
      },
    )))
  }
  return Page("settings", tr.settings, blocks)
}

/** The farm in Home Assistant: switched on it needs to know where that is. */
private fun Shell.homeAssistant(b: Broker, linked: Linked): Rows {
  fun edit(change: (Broker) -> Broker) = change { it.copy(homeAssistant = change(it.homeAssistant)) }
  fun on(address: String) = edit { it.copy(on = address.isNotEmpty(), address = address, id = it.id.ifEmpty { Broker.newId() }) }
  fun askAddress() = askText(tr.address, b.address, Field.Kind.Address, "homeassistant.local", tr.homeAssistantAddressHelp, ::on)
  return Rows(HOME_ASSISTANT, listOf(
    Row("ha", HOME_ASSISTANT, if (b.on) tr.on else tr.off, glyph = Glyph.Server, on = b.on, flip = { on ->
      if (!on) edit { it.copy(on = false) } else if (b.address.isEmpty()) askAddress() else on(b.address)
    }),
  ) + if (!b.on) emptyList() else listOf(
    Row("ha-address", tr.address, b.address, glyph = Glyph.Computer) { askAddress() },
    Row("ha-user", tr.user, b.user.ifEmpty { "–" }, glyph = Glyph.Badge) { askText(tr.user, b.user) { text -> edit { it.copy(user = text) } } },
    Row("ha-password", tr.password, dots(b.password).ifEmpty { "–" }, glyph = Glyph.Lock) { askText(tr.password, b.password, Field.Kind.Password) { text -> edit { it.copy(password = text) } } },
  ), footer = when {
    !b.on -> tr.homeAssistantHelp
    linked.error != null -> linked.error
    linked.machines != null -> tr.homeAssistantHas(linked.machines)
    else -> tr.connecting + "..."
  })
}

private fun languageName(code: String) = when (code) {
  "nl" -> "Nederlands"
  "en" -> "English"
  else -> tr.languagePhone
}

private fun dots(secret: String) = "•".repeat(secret.length.coerceAtMost(12))

/** How it is reached. */
private fun Shell.where(s: FarmState, c: Connection): String = when {
  s.driver(c.driver).over != "bluetooth" -> c.address.ifEmpty { tr.searchedAutomatically }
  c.address.isEmpty() -> tr.searchedAutomatically
  else -> listOfNotNull(c.device?.name?.ifEmpty { null }, c.address.takeIf { platform != Platform.Ios }).joinToString(" · ").ifEmpty { tr.bluetooth }
}

private fun Shell.askText(title: String, value: String, kind: Field.Kind = Field.Kind.Text, hint: String = "", help: String = "", saved: (String) -> Unit) =
  ask(TextDialog(title, Field("dialog", title, value, kind, hint, help), tr.save, tr.cancel) { saved(it.trim()) })

private fun Shell.askPort(s: FarmState) = askText(tr.apiPort, "${s.settings.port}", Field.Kind.Pin, "${AppSettings.PORT}", tr.apiPortHelp) { text ->
  text.toIntOrNull()?.takeIf { it in 1024..65535 }?.let { port -> change { it.copy(port = port) } } ?: say(tr.apiPortHelp)
}

internal fun Shell.askCode(s: FarmState) = askText(tr.accessCode, s.settings.code, Field.Kind.Password, help = if (platform == Platform.Desktop) tr.ownCodeHelp else tr.codeHelp) { text ->
  change { it.copy(code = text) }
}

/** What lets the app in; [then] once it is saved. */
internal fun Shell.askPassword(c: Connection, then: () -> Unit = {}) {
  val driver = app.state.value.driver(c.driver)
  askText(passwordLabel(driver), c.password, passwordKind(driver)) { text ->
    edit(c.id) { it.withPassword(text) }
    then()
  }
}

private fun Shell.edit(id: String, change: (Connection) -> Connection) = change { s -> s.connection(id)?.let { s.with(change(it)) } ?: s }

internal fun Shell.connectionPage(s: FarmState, u: Ui, c: Connection): Page {
  val driver = s.driver(c.driver)
  val near = driver.over == "bluetooth"
  val source = s.sources.firstOrNull { it.id == c.id }
  val machine = s.machines.filter { m -> m.sources.any { it.source == c.id } }.singleOrNull()
  val busy = s.machines.any { m -> s.busy(m) && m.sources.any { it.source == c.id } }
  val name = c.name.ifEmpty { driver.name }
  fun askAddress() = askText(tr.address, c.address, Field.Kind.Address, addressHint(driver), addressHelp(driver)) { text -> edit(c.id) { it.copy(address = text) } }
  val blocks = buildList {
    source?.message?.let { add(Note(if (source.error == "loginRejected") Glyph.Lock else Glyph.Error, it, Tone.Error, testId = "connection-error")) }
    add(Rows(kindOf(driver).second, listOfNotNull(
      Row("name", tr.name, name, glyph = Glyph.Badge) { askText(tr.name, c.name, hint = tr.exampleBarn) { text -> edit(c.id) { it.copy(name = text) } } },
      if (near) Row("device", tr.bluetooth, where(s, c), glyph = Glyph.Bluetooth, enabled = !busy) { chooseDevice(u, c) }
      else if (driver.here) Row("found", tr.findItself, c.address.ifEmpty { tr.findItselfHelp }, glyph = Glyph.Computer, on = c.address.isEmpty(), flip = { on -> if (on) edit(c.id) { it.copy(address = "") } else askAddress() })
      else if (driver.home != null) null
      else Row("address", tr.address, where(s, c), glyph = Glyph.Server) { askAddress() },
      if (driver.login.startsWith("user")) Row("user", tr.user, c.user.ifEmpty { "–" }, glyph = Glyph.Phone) { askText(tr.user, c.user) { text -> edit(c.id) { it.copy(user = text) } } } else null,
      if (driver.login != "none") Row("password", passwordLabel(driver), dots(c.password).ifEmpty { if (near) tr.noPin else if (c.login.isNotEmpty() && source?.error != "loginRejected") tr.loggedIn else tr.noCode }, glyph = Glyph.Lock) { askPassword(c) } else null,
      sameMachine(s, driver, s.settings.same[c.id]) { other -> change { it.joined(c.id, other) } },
    ) + driver.farm.filter { source?.error == "unexpected" || !c.farm[it].isNullOrBlank() }.map { what ->
      Row("farm-$what", tr.farmField(what), c.farm[what].orEmpty().ifEmpty { tr.noCode }, glyph = Glyph.Badge) {
        askText(tr.farmField(what), c.farm[what].orEmpty(), help = tr.farmFieldHelp(what, driver.name)) { text -> edit(c.id) { it.copy(farm = it.farm + (what to text)) } }
      }
    } + listOfNotNull(
      machine?.takeIf { it.can("start") }?.let { m -> Row("routes", tr.manualRoutes, m.driving?.routes.orEmpty().joinToString { s.routeTitle(s.ref(m), it.id) }, glyph = Glyph.Play) { open(u, Screen.OfRoutes(s.ref(m))) } },
      Row("test", tr.testConnection, if (near) tr.testConnectionSub else tr.refreshAll, glyph = Glyph.Refresh, enabled = !busy, busy = busy) { if (machine?.can("refresh") == true) tell(c.id, "refresh") else refresh(loud = true) },
      Row("log", tr.logbook, tr.sourceLogHelp(animals = driver.reads.any { it != "machines" }), glyph = Glyph.Logbook) { open(u, Screen.OfLog(c.id, name)) },
      if (source?.device == true) Row("device", tr.deviceLog, tr.deviceLogHelp, glyph = Glyph.Phone) { open(u, Screen.OfDevice(c.id, name)) } else null,
    )))
    if (driver.reads.size > 1) add(reads(c, driver))
    add(Press(Action(tr.remove, "connection-remove", primary = false, enabled = !busy, glyph = Glyph.Delete, danger = true) {
      ask(Confirm(Glyph.Delete, tr.removeQ(name), tr.removeBody, tr.remove, tr.cancel) {
        back()
        change { it.without(c.id) }
      })
    }))
  }
  return Page("connection", name, blocks)
}

/** Which one it is of those that a server knows too: only the farmer can tell. */
internal fun Shell.sameMachine(s: FarmState, driver: Driver, same: String?, choose: (String?) -> Unit): Row? {
  val kind = driver.machine ?: return null
  val servers = s.sources.filter { s.driver(it.driver).machine == null }.map { it.id }
  val others = s.machines.filter { m -> m.kind == kind && (m.id == same || m.sources.any { it.source in servers }) }
  if (others.isEmpty() && same == null) return null
  return Row("same", tr.sameMachine, others.firstOrNull { it.id == same }?.let(::title) ?: same ?: tr.noOther, glyph = glyph(kind)) {
    ask(Choices(tr.sameMachine, listOf(Choice(tr.noOther, "same-none", same == null) { choose(null) }) + others.map { m -> Choice(title(m), "same-${m.id}", m.id == same) { choose(m.id) } }))
  }
}

/** What is read of it, everything or some: where two know the same, one of them is enough. */
private fun Shell.reads(c: Connection, driver: Driver): Rows {
  val read = c.read.ifEmpty { driver.reads.toSet() }
  return Rows(tr.dataTitle, driver.reads.map { what ->
    Row("read-$what", tr.reads(what), on = what in read, flip = { on ->
      val next = if (on) read + what else read - what
      if (next.isNotEmpty()) edit(c.id) { it.copy(read = if (next.size == driver.reads.size) emptySet() else next) }
    })
  }, footer = tr.dataHelp)
}

/** What the farm calls a machine's routes, and which of them this app shows. */
internal fun Shell.routesPage(s: FarmState, m: Machine): Page {
  val ref = s.ref(m)
  val busy = s.busy(m)
  val connection = s.connection(ref)
  val names = m.can("names")   // not yet when the Agrigate it is reached through is an older one
  val rows = m.driving?.routes.orEmpty().map { r ->
    val title = s.routeTitle(ref, r.id)
    val hidden = r.id in connection?.hidden.orEmpty()
    Row(
      "route-${r.id}", title,
      listOfNotNull(
        if (!names) null else if (r.name.isNullOrEmpty()) tr.tapToName else tr.routeTapToChange(r.id),
        r.runs?.let { if (it.isBlank()) tr.routeEmpty else tr.routeParts(it) },
      ).joinToString(" · "),
      badge = r.id, muted = hidden, on = connection?.let { !hidden },
      flip = connection?.let { { on -> edit(it.id) { c -> c.copy(hidden = if (on) c.hidden - r.id else c.hidden + r.id) } } },
      tap = {
        val help = if (connection?.driver == ANOTHER) tr.routeNameThere(connection.address) else ""
        askText(tr.routeNameTitle(r.id), r.name.orEmpty(), hint = tr.routeNameHint, help = help) { name -> scope.launch { say(app.name(ref, r.id, name).message) } }
      }.takeIf { names },
    )
  }
  val read = Row("read-routes", tr.readRoutes, tr.readRoutesSub, glyph = Glyph.Refresh, enabled = !busy, busy = busy) { tell(ref, "routes/read") }.takeIf { m.can("routes") }
  return Page("routes", tr.manualRoutes, listOf(Rows(title(m), rows + listOfNotNull(read), footer = if (names) tr.routesHelp else tr.namesLater + "\n" + tr.routesHelp)))
}

// ---- the logbook ----

internal fun Shell.logPage(s: FarmState, now: Long): Page = Page(
  "logbook", tr.logbook,
  if (s.log.isEmpty()) listOf(Empty(Glyph.Logbook, tr.logbookEmpty, tr.logbookEmptyHelp, "logbook-empty"))
  // newest first, so a day's are together
  else s.log.groupBy { Fmt.dayTitle(it.at, now) }.map { (day, entries) -> Rows(day, entries.map { logRow(s, it) }) },
  tools = if (s.log.isEmpty()) emptyList() else listOf(Action(tr.clearLogbook, "logbook-clear", glyph = Glyph.Delete) {
    ask(Confirm(Glyph.Delete, tr.clearLogbookQ, tr.clearLogbookBody, tr.clear, tr.cancel) { app.clearLog() })
  }),
)

private fun logRow(s: FarmState, e: LogEntry): Row {
  val (glyph, tone, label) = when (e.kind) {
    LogKind.Route -> Triple(Glyph.Check, Tone.Ok, tr.started)
    LogKind.DryRun -> Triple(Glyph.Science, Tone.Neutral, tr.dryRun)
    LogKind.Schedule -> Triple(Glyph.Schedule, Tone.Neutral, tr.schedule)
    LogKind.Failed -> Triple(Glyph.Error, Tone.Error, tr.failed)
    LogKind.Stopped -> Triple(Glyph.Stop, Tone.Neutral, tr.stoppedShort)
  }
  val robot = if (s.machines.count { it.driving != null } < 2) null else e.machine?.let { s.machine(it) }?.name
  return Row(
    "log-${e.at}", e.title,
    listOfNotNull(
      label, robot, e.detail.ifEmpty { null }, tr.viaWidget.takeIf { e.widget },
      Fmt.seconds(e.ms).takeIf { e.ms > 0 && (e.kind == LogKind.Route || e.kind == LogKind.DryRun || e.kind == LogKind.Schedule) },   // a stop waits for a person's answer
    ).joinToString(" · "),
    Fmt.hhmm(e.at), glyph, tone, badge = e.route, muted = e.kind != LogKind.Route,
  )
}
