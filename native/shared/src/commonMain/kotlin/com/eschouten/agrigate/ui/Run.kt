// The sheet of one route: slide to start or a dry run, how far it is, and how it ended with the way out.
// The robot's question after a stop is only ever answered by who holds the phone.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.Machine
import com.eschouten.agrigate.api.Running
import com.eschouten.agrigate.app.FarmState
import com.eschouten.agrigate.app.Outcome
import com.eschouten.agrigate.app.Problem
import com.eschouten.agrigate.app.ROBOT
import com.eschouten.agrigate.app.said
import com.eschouten.agrigate.host.BluetoothProblem
import com.eschouten.agrigate.texts.tr
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/** [seen]: what the robot did so far; it stays when the command is over. */
internal data class Run(
  val ref: String, val route: String, val running: Boolean = false, val dry: Boolean = false, val scheduleBefore: Boolean? = null,
  val seen: Running? = null, val cancelling: Boolean = false, val outcome: Outcome? = null,
)

data class RunSheet(
  val route: String,
  val title: String,
  val subtitle: String,
  /** Closes it; null while it runs. */
  val close: (() -> Unit)?,
  /** Before the start: what is good to know, and the two ways to start. */
  val facts: List<Row> = emptyList(),
  val slide: Action? = null,
  val dry: Action? = null,
  /** While it runs. */
  val progress: Underway? = null,
  val keepOpen: String = "",
  /** How it ended. */
  val result: Result? = null,
  val buttons: List<Action> = emptyList(),
) {
  /** [done]: the steps that worked, then where it [stopped] (when it failed). [ok]: for the phone to buzz. */
  data class Result(val glyph: Glyph, val tone: Tone, val title: String, val body: String, val ok: Boolean, val details: String = "", val done: List<String> = emptyList(), val stopped: String = "", val message: String = "")
}

internal fun Shell.run(ref: String, route: String) = ui.update { it.copy(run = Run(ref, route)) }
internal fun Shell.closeRun() = ui.update { if (it.run?.running == true) it else it.copy(run = null) }
private fun Shell.runs(change: (Run) -> Run) = ui.update { it.copy(run = it.run?.let(change)) }

private fun Shell.start(dry: Boolean) {
  val run = ui.value.run?.takeIf { !it.running } ?: return
  runs { Run(it.ref, it.route, running = true, dry = dry, scheduleBefore = app.state.value.machine(it.ref)?.cleaning?.schedule) }
  scope.launch {
    val following = launch { app.state.collect { s -> s.machine(run.ref)?.running?.takeIf { it.what.startsWith("routes/") }?.let { seen -> runs { it.copy(seen = seen) } } } }
    val outcome = app.command(run.ref, "routes/${run.route}/" + if (dry) "check" else "button")
    following.cancel()
    runs { it.copy(running = false, outcome = outcome) }
  }
}

private fun Shell.cancelRun() {
  val run = ui.value.run ?: return
  runs { it.copy(cancelling = true) }
  scope.launch { app.cancel(run.ref) }
}

/** The answer to the robot's question. */
private fun Shell.answer(run: Run, yes: Boolean) {
  closeRun()
  tell(run.ref, if (yes) "answer/yes" else "answer/no")
}

internal fun Shell.runSheet(s: FarmState, run: Run?): RunSheet? {
  if (run == null) return null
  val machine = s.machine(run.ref)
  val title = s.routeTitle(run.ref, run.route)
  val close = { closeRun() }
  val sheet = RunSheet(
    run.route, title,
    when {
      run.dry && (run.running || run.outcome != null) -> tr.dryRunNoDrive
      title == tr.routeLetter(run.route) -> tr.manualRoute
      else -> tr.manualRouteLetter(run.route)
    },
    close.takeIf { !run.running },
  )
  val outcome = run.outcome
  return when {
    run.running -> sheet.copy(
      progress = underway(run.seen, run.dry, run.scheduleBefore, title).let { if (run.cancelling) it.copy(headline = tr.cancelling) else it }, keepOpen = tr.keepAppOpen,
      buttons = if (run.cancelling || run.seen?.cancellable != false) listOf(Action(tr.cancel, "run-cancel", primary = false, enabled = !run.cancelling) { cancelRun() }) else emptyList(),
    )
    outcome != null -> ended(sheet, s, run, machine, outcome, title)
    else -> sheet.copy(
      facts = listOf(
        Row("schedule", when (machine?.cleaning?.schedule) { true -> tr.sheetPlanningOn; false -> tr.sheetPlanningOff; null -> tr.sheetPlanningUnknown }, glyph = Glyph.Schedule),
        Row("safe", tr.sheetSafe, glyph = Glyph.Shield),
      ),
      slide = Action(tr.slideToStart, "run-slide") { start(false) }, dry = Action(tr.dryRunFirst, "run-dry", primary = false, glyph = Glyph.Science) { start(true) },
    )
  }
}

private fun Shell.ended(sheet: RunSheet, s: FarmState, run: Run, machine: Machine?, o: Outcome, title: String): RunSheet {
  val close = Action(tr.close, "run-close", primary = false) { closeRun() }
  val done = Action(tr.done, "run-done") { closeRun() }
  val again = { runs { Run(it.ref, it.route) } }
  if (o.problem == Problem.Cancelled) return sheet.copy(result = RunSheet.Result(Glyph.Restart, Tone.Ok, tr.cancelledTitle, tr.cancelledBody, true), buttons = listOf(done))
  if (o.ok) return when {
    o.done == "stopped" && machine?.cleaning?.asks != null -> sheet.copy(
      result = RunSheet.Result(Glyph.Stop, Tone.Warn, tr.routeStoppedTitle, tr.finishRouteQ + " " + tr.finishRouteBody, true),
      buttons = listOf(
        Action(tr.finishRoute, "choice-yes") { answer(run, true) }, Action(tr.dontFinishRoute, "choice-no", primary = false) { answer(run, false) },
        Action(tr.later, "choice-later", primary = false) { closeRun() },
      ),
    )
    o.done == "stopped" -> sheet.copy(result = RunSheet.Result(Glyph.Stop, Tone.Ok, tr.routeStoppedTitle, tr.routeStoppedMsg, true), buttons = listOf(done))
    run.dry -> sheet.copy(
      result = RunSheet.Result(Glyph.Science, Tone.Ok, tr.dryRunOk, tr.dryRunOkBody, true),
      buttons = listOf(Action(tr.startForReal, "run-for-real", glyph = Glyph.Play, tap = again), close),
    )
    else -> sheet.copy(
      result = RunSheet.Result(Glyph.Check, Tone.Ok, tr.routeStartedTitle, if (machine?.cleaning?.schedule == true) tr.drivingResumes else tr.drivingStaysOff, true), buttons = listOf(done),
    )
  }
  val connection = s.connection(run.ref)
  val near = connection == null || connection.driver == ROBOT
  val steps = run.seen?.steps.orEmpty().filter { it != "syncing" }
  fun result(glyph: Glyph, title: String, body: String, tone: Tone = Tone.Error, details: Boolean = steps.isNotEmpty()) = RunSheet.Result(
    glyph, tone, title, body, false, if (details) tr.details else "", if (details) steps.map { label(it, sheet.title) } else emptyList(),
    if (details) tr.stoppedAt(next(run.seen, run.dry, run.scheduleBefore)) else "", if (details && body != o.message) o.message else "",
  )
  val retry = Action(tr.tryAgain, "run-try-again", tap = again)
  return when (o.problem) {
    Problem.BluetoothOff -> sheet.copy(result = result(Glyph.BluetoothOff, o.message.removeSuffix("."), when (o.message) { said(BluetoothProblem.Off) -> tr.btOnHelp; said(BluetoothProblem.Denied) -> tr.btPermissionHelp(APP_NAME); else -> tr.btDeviceHelp }), buttons = listOf(retry, close))
    Problem.NotFound -> sheet.copy(result = result(Glyph.BluetoothOff, tr.robotUnreachable, if (near) tr.btReachHelp else tr.deviceUnreachable(connection.address), details = true), buttons = listOf(retry, close))
    Problem.LoginRejected -> sheet.copy(
      result = result(Glyph.Lock, tr.pinWrong, if (near) tr.btPinHelp else tr.codeHelp),
      buttons = listOfNotNull(connection?.let { c -> Action(if (near) tr.changePin else tr.changeCode, "run-change-pin") { askPassword(c) { again() } } } ?: retry, close),
    )
    Problem.Busy -> sheet.copy(result = result(Glyph.Pending, tr.robotBusy, tr.robotBusyHelp, Tone.Warn), buttons = listOf(close.copy(primary = true)))
    Problem.NoAnswer -> sheet.copy(result = result(Glyph.Visibility, tr.checkRobot, o.message, Tone.Warn), buttons = listOf(close.copy(primary = true)))
    else -> sheet.copy(result = result(Glyph.Error, tr.startFailed, o.message, details = true), buttons = listOf(retry, close))
  }
}

// ---- the steps, by the driver's words (drivers/discovery/PROTOCOL.md) ----

/** [dry]: null when it only reads. */
internal fun underway(seen: Running?, dry: Boolean?, schedule: Boolean?, title: String): Underway {
  val done = seen?.steps.orEmpty().filter { it != "syncing" }
  val total = when { dry == null -> 3; dry -> if (schedule != false) 8 else 6; else -> if (schedule != false) 8 else 7 }
  val part = (seen?.progress ?: 0.0) / 100   // of a step that takes long
  return Underway(next(seen, dry, schedule) + "...", ((done.size + 0.5 + part) / (total + 1)).coerceIn(0.05, 0.98).toFloat(), done.map { label(it, title) })
}

private fun label(step: String, title: String) = when (step) {
  "linked" -> tr.stepLinked
  "loggedIn" -> tr.stepGranted
  "ready" -> tr.stepScreenReady
  "scheduleOff" -> tr.stepPlanningOff
  "scheduleOn" -> tr.stepPlanningOn
  "menu" -> tr.stepMenu
  "selected" -> tr.stepSelected(title)
  "startPressed" -> tr.stepStartPressed
  "answered" -> tr.stepAnswered
  "restored" -> tr.stepRestored
  else -> step
}

/** What it is doing now. */
private fun next(seen: Running?, dry: Boolean?, schedule: Boolean?): String = when (seen?.steps?.lastOrNull()) {
  null -> tr.connecting
  "linked" -> tr.nextCheckPin
  "loggedIn" -> tr.nextWaitPanel
  "syncing" -> tr.syncing(seen.progress?.toInt() ?: 0)
  "ready" -> if (dry == null) tr.nextReadStatus else if (schedule == true) tr.nextPlanningOff else tr.nextOpenMenu
  "scheduleOff" -> tr.nextOpenMenu
  "scheduleOn" -> if (dry == true) tr.nextRestore else tr.nextOpenMenu
  "menu" -> tr.nextChooseRoute
  "selected" -> if (dry == true) tr.nextRestore else tr.nextPressStart
  "startPressed" -> tr.nextAnswer
  else -> tr.nextFinish
}
