// The first screen and a machine's own. A farm of one machine starts with that machine; one with more
// machines or a herd with all of them.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.Animal
import com.eschouten.agrigate.api.Event
import com.eschouten.agrigate.api.EventKind
import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.api.MachineKind
import com.eschouten.agrigate.api.MachineState
import com.eschouten.agrigate.api.moment
import com.eschouten.agrigate.app.ANOTHER
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.host.Platform
import com.eschouten.agrigate.texts.tr
import kotlin.math.round

internal fun Shell.homePage(s: FarmState, u: Ui, now: Long): Page {
  val alone = s.machines.singleOrNull()?.takeIf { s.animals.isEmpty() }
  if (alone != null) return machinePage(s, u, alone, now, first = true)
  val read = s.machines.mapNotNull { moment(it.updated) }.maxOrNull()
  val attention = s.machines.count { tone(it) == Tone.Error || tone(it) == Tone.Warn }
  val header = Header(
    tr.myFarm, "",
    when {
      s.needsCode -> Pill(tr.codeWrong, Tone.Error)
      s.trouble != null -> Pill(tr.notConnected, Tone.Error, tap = { refresh() })
      u.refreshing -> Pill(tr.busyDots, Tone.Neutral, busy = true)
      read == null -> Pill(tr.notConnectedYet, Tone.Idle, tap = { refresh() })
      else -> Pill(tr.updated(Fmt.ago(read, now)), Tone.Neutral, tap = { refresh() })
    },
    listOf(
      Fact("machines", tr.machines, "${s.machines.size}"),
      Fact("animals", tr.animals, if (s.animals.isEmpty()) "–" else "${s.animals.size}", tap = { open(u, Screen.Animals) }.takeIf { s.animals.isNotEmpty() }),
      Fact("attention", tr.attention, "$attention", if (attention > 0) Tone.Warn else Tone.Ok),
    ),
  )
  val blocks = buildList {
    if (s.needsCode) add(Note(Glyph.Lock, tr.codeHelp, Tone.Error, tr.codeWrong, "home-code", listOf(Action(tr.accessCode, "home-code-enter") { askCode(s) })))
    else s.trouble?.let { add(Note(Glyph.Error, it, Tone.Error, tr.notConnected)) }
    addAll(troubles(s, u))
    herdTip(s, u)?.let { add(it) }
    alwaysOnTip(s)?.let { add(it) }
    if (s.machines.isEmpty() && s.animals.isEmpty() && s.trouble == null) add(
      if (s.settings.connections.isEmpty() && platform != Platform.Web) Empty(Glyph.Robot, tr.nothingYet, tr.nothingYetHelp, "home-empty", Action(tr.add, "home-add", glyph = Glyph.Add) { connect(u) })
      else Empty(Glyph.Pending, tr.waiting, tr.waitingHelp, "home-waiting"),
    )
    for ((group, machines) in s.machines.groupBy { it.group.orEmpty() }.toList().sortedBy { it.first }) {
      add(Rows(group.ifEmpty { tr.machines }, machines.map { m -> machineRow(s, u, m, now) }, cards = true))
    }
    if (s.animals.isNotEmpty()) add(Rows(tr.herd, listOf(Row("animals", tr.animals, herdLine(s.animals), glyph = Glyph.Animal) { open(u, Screen.Animals) }), cards = true))
    widgetTip(s)?.let { add(it) }
  }
  return Page("home", APP_NAME, blocks, header, back = false, tools = listOf(settingsTool(u)), refresh = Refresh(u.refreshing) { refresh() })
}

private fun Shell.settingsTool(u: Ui) = Action(tr.settings, "home-settings", glyph = Glyph.Settings) { open(u, Screen.Settings) }

/** The sources that are not well: a tap goes to where that is put right. A robot nobody asked anything yet is fine. */
private fun Shell.troubles(s: FarmState, u: Ui) = s.sources.filter { it.error != null }.map { source ->
  val connection = s.settings.connection(source.id)
  Note(
    if (source.error == "loginRejected") Glyph.Lock else Glyph.Error, source.message.orEmpty(), Tone.Error, source.name?.ifEmpty { null } ?: source.make, "trouble-${source.id}",
    tap = connection?.let { { open(u, Screen.OfConnection(it.id)) } },
  )
}

private fun Shell.machineRow(s: FarmState, u: Ui, m: Machine, now: Long): Row {
  val ref = s.ref(m)
  return Row(
    ref, machineName(s, m), if (s.busy(m)) tr.busyDots else line(m, now), glyph = glyph(m.kind), tone = tone(m), busy = s.busy(m), testId = "machine-$ref",
  ) { open(u, Screen.OfMachine(ref)) }
}

/** What the farm calls it, else what it is: an address says nothing. */
internal fun machineName(s: FarmState, m: Machine): String = m.name.ifEmpty { m.id }.takeIf { it != m.id || m.kind != MachineKind.ManureRobot }
  ?: s.sources.firstOrNull { it.id == m.sources.firstOrNull()?.source }?.make?.ifEmpty { null } ?: tr.kind(m.kind)

internal fun glyph(kind: MachineKind) = when (kind) {
  MachineKind.MilkingRobot -> Glyph.Milk
  MachineKind.Gate -> Glyph.Gate
  else -> Glyph.Robot
}

private fun tone(m: Machine): Tone = when {
  m.state == MachineState.Alarm || m.state == MachineState.Emergency || m.alarms.any { it.severity == "error" } -> Tone.Error
  m.state == MachineState.Assistance || m.state == MachineState.Paused || m.alarms.isNotEmpty() -> Tone.Warn
  m.state == MachineState.Working -> Tone.Ok
  else -> Tone.Neutral
}

/** A machine that is only spoken to when somebody asks is as it was then; another is as it is now. */
private fun onRequest(m: Machine) = m.cleaning != null

/** A machine in one line. */
private fun line(m: Machine, now: Long): String {
  val read = moment(m.updated)
  if (onRequest(m)) {
    if (read == null) return tr.notConnectedYet
    val c = m.cleaning!!
    return listOfNotNull(
      if (c.asks != null) tr.finishRouteQ else c.schedule?.let(tr::scheduleShort),
      c.nextRun?.ifEmpty { null }?.let { tr.nextRunLower(Fmt.hm(it)) }, Fmt.ago(read, now),
    ).joinToString(" · ")
  }
  if (!m.online) return listOfNotNull(tr.state(MachineState.Offline, m.kind), read?.let { Fmt.ago(it, now) }).joinToString(" · ")
  val alarm = m.alarms.firstOrNull()?.let { it.text ?: it.code }
  val animal = m.animal?.let { if (m.visitSince != null || m.state == MachineState.Unknown) called(it) else null }
  val since = if (m.state == MachineState.Unknown) m.animal?.since else m.visitSince ?: m.stateSince
  return listOfNotNull(tr.state(m.state, m.kind).takeIf { m.state != MachineState.Unknown }, alarm ?: animal, moment(since)?.let { if (m.state == MachineState.Unknown) Fmt.ago(it, now) else Fmt.lasting(it, now) }).joinToString(" · ").ifEmpty { tr.kind(m.kind) }
}

// ---- one machine ----

/** [first]: it is the first screen, as the farm has nothing else. */
internal fun Shell.machinePage(s: FarmState, u: Ui, m: Machine, now: Long, first: Boolean): Page {
  val ref = s.ref(m)
  val busy = s.busy(m)
  val connection = s.connection(ref)
  val blocks = buildList {
    if (first) {
      if (s.needsCode) add(Note(Glyph.Lock, tr.codeHelp, Tone.Error, tr.codeWrong, "home-code", listOf(Action(tr.accessCode, "home-code-enter") { askCode(s) })))
      addAll(troubles(s, u).filter { !busy })
      herdTip(s, u)?.let { add(it) }
      alwaysOnTip(s)?.let { add(it) }
    }
    m.cleaning?.asks?.let {
      add(Note(Glyph.Stop, tr.finishRouteBody, Tone.Warn, tr.finishRouteQ, "machine-asks", listOf(
        Action(tr.finishRoute, "choice-yes", enabled = !busy) { tell(ref, "answer/yes") },
        Action(tr.dontFinishRoute, "choice-no", primary = false, enabled = !busy) { tell(ref, "answer/no") },
      )))
    }
    for (a in m.alarms) add(Note(Glyph.Alarm, listOfNotNull(a.code, moment(a.time)?.let { Fmt.whenText(it, now) }).joinToString(" · "), if (a.severity == "info") Tone.Neutral else if (a.severity == "warning") Tone.Warn else Tone.Error, a.text ?: tr.state(MachineState.Alarm, m.kind)))
    m.animal?.let { a ->
      val since = moment(m.visitSince ?: a.since)
      add(Rows(if (m.visitSince != null) tr.nowInside else tr.lastRead, listOf(animalRow(s, u, a, since?.let { if (m.visitSince != null) Fmt.lasting(it, now) else Fmt.clock(it, now) }.orEmpty())), cards = true))
    }
    if (m.can("start")) add(routes(s, u, m, ref, busy, now))
    val own = listOfNotNull(
      Row("by-hand", tr.byHand, tr.byHandSubtitle, glyph = Glyph.Touch, testId = "screen-by-hand") { open(u, Screen.OfPanel(ref, byHand = true)) }.takeIf { m.can("manual") },
      Row("panel", tr.panelTitle, tr.panelSubtitle, glyph = Glyph.Dialpad, testId = "screen-panel") { open(u, Screen.OfPanel(ref)) }.takeIf { m.can("panel") },
    )
    if (own.isNotEmpty()) add(Rows(tr.ofRobot, own, cards = true))
    if (first) widgetTip(s)?.let { add(it) }
    val events = s.events.filter { it.machine.id == m.id && it.kind != EventKind.Unknown }.take(12)
    if (events.isNotEmpty()) add(Rows(tr.recently, events.map { eventRow(it, now) }))
    if (m.milking != null || m.identifies) add(Rows(tr.about, listOfNotNull(
      Row("kind", tr.kindTitle, value = tr.kind(m.kind)), m.group?.let { Row("group", tr.group, value = it) },
      moment(m.lastVisit)?.let { Row("last-visit", tr.lastVisit, value = Fmt.whenText(it, now)) },
    )))
  }
  return Page(
    if (first) "home" else "machine", if (first) APP_NAME else tr.kind(m.kind), blocks,
    Header(machineName(s, m), if (first || connection?.driver != ANOTHER) "" else tr.viaDevice(connection.address), pill(s, u, m, ref, busy, now), facts(m, ref, busy)),
    back = !first, tools = if (first) listOf(settingsTool(u)) else emptyList(),
    refresh = Refresh(u.refreshing) { read(m, ref) },
  )
}

private fun Shell.read(m: Machine, ref: String) = if (m.can("refresh")) tell(ref, "refresh", quiet = true) else refresh()

private fun Shell.pill(s: FarmState, u: Ui, m: Machine, ref: String, busy: Boolean, now: Long): Pill {
  val read = moment(m.updated)
  val again = { read(m, ref); Unit }
  return when {
    s.needsCode -> Pill(tr.codeWrong, Tone.Error)
    s.trouble != null -> Pill(tr.notConnected, Tone.Error, tap = again)
    busy -> Pill(if (m.running == null || m.running.step == "connect") tr.connecting + "..." else tr.busyDots, Tone.Neutral, busy = true)
    u.refreshing -> Pill(tr.busyDots, Tone.Neutral, busy = true)
    read == null -> Pill(tr.notConnectedYet, Tone.Idle, tap = again)
    onRequest(m) -> if (m.state == MachineState.Working) Pill(tr.wasBusy(Fmt.ago(read, now)), Tone.Warn, tap = again) else Pill(tr.updated(Fmt.ago(read, now)), Tone.Neutral, tap = again)
    !m.online -> Pill(listOf(tr.state(MachineState.Offline, m.kind), Fmt.ago(read, now)).joinToString(" · "), Tone.Idle, tap = again)
    else -> Pill(listOfNotNull(tr.state(m.state, m.kind), moment(m.stateSince)?.let { Fmt.lasting(it, now) }).joinToString(" · "), tone(m), tap = again)
  }
}

private fun Shell.facts(m: Machine, ref: String, busy: Boolean): List<Fact> {
  m.cleaning?.let { c ->
    val schedule = c.schedule
    return listOf(
      Fact(
        "schedule", tr.schedule, when (schedule) { true -> tr.on; false -> tr.off; null -> "–" }, when (schedule) { true -> Tone.Ok; false -> Tone.Idle; null -> null },
        tap = { ask(scheduleQuestion(ref, schedule == true)) }.takeIf { schedule != null && !busy && m.can("schedule") },
      ),
      Fact("next", tr.nextRun, c.nextRun?.ifEmpty { null }?.let { Fmt.hm(it) } ?: "–"),
      Fact("battery", tr.battery, c.batteryVolt?.let { Fmt.volts(it) } ?: "–"),
    )
  }
  m.milking?.let { k ->
    return listOf(
      Fact("count", tr.milkings, k.count?.let { Fmt.number(it) } ?: "–"), Fact("kg", tr.milk, k.kg?.let { "${Fmt.number(if (it < 100) it else round(it))} kg" } ?: "–"),
      Fact("failed", tr.failedMilkings, k.failed?.let { Fmt.number(it) } ?: "–"),
    )
  }
  return emptyList()
}

/** Asked before the schedule is switched. */
private fun Shell.scheduleQuestion(ref: String, on: Boolean) = Confirm(
  Glyph.Schedule, if (on) tr.scheduleOffQ else tr.scheduleOnQ, if (on) tr.scheduleOffBody else tr.scheduleOnBody, if (on) tr.switchOff else tr.switchOn, tr.cancel,
) { tell(ref, if (on) "schedule/off" else "schedule/on") }

private fun Shell.routes(s: FarmState, u: Ui, m: Machine, ref: String, busy: Boolean, now: Long): Rows {
  val connection = s.connection(ref)
  val shown = m.cleaning?.routes.orEmpty().filter { it.id !in connection?.hidden.orEmpty() }
  return Rows(
    tr.manualRoutes,
    shown.map { r ->
      val title = s.routeTitle(ref, r.id)
      val last = s.lastStart(ref, r.id)
      Row(
        r.id, title, if (last == null) tr.notStartedYet else tr.lastStarted(Fmt.whenText(last.at, now)), badge = r.id,
        play = tr.startRoute(title), enabled = !busy, testId = "route-${r.id}",
      ) { run(ref, r.id) }
    },
    footer = if (shown.isEmpty()) tr.allRoutesHidden else "",
    action = connection?.let { Action(tr.edit, "home-edit") { open(u, Screen.OfConnection(it.id)) } }, cards = true,
  )
}

/** Who reads only which responder is where, and nobody knows the herd: say which cow that is by adding what does,
 *  of the same make where there is one (the gate's own herd program). */
private fun Shell.herdTip(s: FarmState, u: Ui): Note? {
  if (platform == Platform.Web) return null
  val drivers = s.settings.connections.map { s.driver(it.driver) }
  val only = drivers.firstOrNull { it.reads == listOf("presence") } ?: return null
  if (drivers.any { "animals" in it.reads }) return null
  val make = only.name.substringBefore(' ')
  val herd = s.drivers.filter { "animals" in it.reads && app.host.reaches(it.over) && it.id != ANOTHER }.sortedByDescending { it.name.substringBefore(' ') == make }.firstOrNull()
  return Note(
    Glyph.Animal, tr.herdTip(only.name, herd?.name), title = tr.herdTipTitle, testId = "home-herd-tip",
    actions = listOf(Action(herd?.let { tr.addThis(it.name) } ?: tr.add, "home-herd-add") { if (herd == null) connect(u) else connectTo(u, herd.id) }),
  )
}

/** A computer that reads more than a robot over Bluetooth: it does that only while its window is open, until it is always on. */
private fun Shell.alwaysOnTip(s: FarmState): Note? {
  val settings = s.settings
  if (platform != Platform.Desktop || settings.alwaysOnTipSeen || (settings.alwaysOn && settings.serving)) return null
  if (settings.connections.none { s.driver(it.driver).over != "bluetooth" }) return null
  return Note(
    Glyph.Computer, tr.alwaysOnTip(APP_NAME), title = tr.alwaysOnTipTitle, testId = "home-always-on-tip",
    actions = listOf(Action(tr.turnOnBoth, "home-always-on") {
      change { it.copy(alwaysOn = true) }
      if (!settings.serving) serve(true)
    }),
    close = Action(tr.close, "home-always-on-tip-close", glyph = Glyph.Close) { change { it.copy(alwaysOnTipSeen = true) } },
  )
}

private fun Shell.widgetTip(s: FarmState): Note? = if (s.settings.widgetTipSeen || !platform.hasWidgets || s.machines.none { it.can("start") }) null else Note(
  Glyph.Widgets, if (platform == Platform.Ios) tr.widgetTipIos(APP_NAME) else tr.widgetTipAndroid(APP_NAME), testId = "home-widget-tip",
  close = Action(tr.close, "home-widget-tip-close", glyph = Glyph.Close) { change { it.copy(widgetTipSeen = true) } },
)

private fun eventRow(e: Event, now: Long): Row {
  val (glyph, tone) = when (e.kind) {
    EventKind.Alarm -> Glyph.Alarm to Tone.Error
    EventKind.State -> Glyph.Pending to Tone.Neutral
    EventKind.Refused -> Glyph.Stop to Tone.Warn
    else -> Glyph.Animal to Tone.Neutral
  }
  val what = tr.event(e.kind)
  val of = e.animal?.let(::called) ?: e.alarm?.let { it.text ?: it.code } ?: e.state?.let { tr.state(it, e.machine.kind) }
  return Row("event-${e.seq}", of ?: what, if (of == null) "" else what, moment(e.time)?.let { Fmt.clock(it, now) }.orEmpty(), glyph, tone)
}

/** "104 Bertha 12", as far as that is known. */
internal fun called(a: Animal): String = listOfNotNull(a.number ?: a.responder.takeIf { a.name == null }, a.name).joinToString(" ").ifEmpty { a.lifeNumber ?: "?" }
