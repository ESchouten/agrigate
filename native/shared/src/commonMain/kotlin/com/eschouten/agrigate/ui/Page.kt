// What is on a screen, in the words both apps draw: a page is a header and a list of blocks. The apps
// have one renderer each (Compose, SwiftUI) and decide nothing: a tap is a function that comes along,
// and what it does is in ui/Shell.kt. A few screens have a drawing of their own: the welcome, a route's
// sheet (Run.kt) and the robot's panel (Panel.kt).
package com.eschouten.agrigate.ui

const val APP_NAME = "Agrigate"
internal const val HOME_ASSISTANT = "Home Assistant"

/** A colour with a meaning. Never the colour alone: there is a word or a [Glyph] with it. */
enum class Tone { Ok, Warn, Idle, Error, Brand, Neutral }

/** An icon: Material's in Compose, an SF Symbol in SwiftUI. */
enum class Glyph {
  Check, Stop, Science, BluetoothOff, BluetoothSearching, Bluetooth, Lock, Pending, Visibility, Error,
  Schedule, Shield, Touch, Robot, Add, Widgets, Translate, Logbook, Restart, Badge, Delete, Dialpad,
  Map, Phone, Computer, Server, Play, Refresh, Forward, Backward, Settings, Search, Animal, Milk, Gate, Alarm, Close, Share,
}

/** A button. */
data class Action(
  val label: String, val testId: String, val primary: Boolean = true, val enabled: Boolean = true, val glyph: Glyph? = null,
  val danger: Boolean = false, val busy: Boolean = false, val tap: () -> Unit,
)

data class Page(
  /** Its test id. */
  val id: String,
  val title: String,
  val blocks: List<Block>,
  /** The red header of a farm or a machine; without one there is only the title. */
  val header: Header? = null,
  /** False on the first screen: there is nothing to go back to. */
  val back: Boolean = true,
  /** Under the title: what to do here. Of a step in something also how far it is, 0..1. */
  val lead: String = "",
  val progress: Float? = null,
  /** Icons at the top right. */
  val tools: List<Action> = emptyList(),
  /** At the bottom, always in view. */
  val buttons: List<Action> = emptyList(),
  /** Pulled down. */
  val refresh: Refresh? = null,
  val scroll: Scroll? = null,
)

/** To the block [to], counted from 0, as a tap asked for that: again with every other [id]. */
data class Scroll(val to: Int, val id: Int)

data class Refresh(val busy: Boolean, val start: () -> Unit)

data class Header(val name: String, val note: String, val pill: Pill, val facts: List<Fact>)

/** How it is, in the header; a [tap] reads it again. */
data class Pill(val text: String, val tone: Tone, val busy: Boolean = false, val tap: (() -> Unit)? = null)

data class Fact(val id: String, val label: String, val value: String, val tone: Tone? = null, val tap: (() -> Unit)? = null) {
  val testId: String get() = "fact-$id"
}

sealed interface Block

/** A list under a [title]; [cards]: each a card of its own, larger. */
data class Rows(val title: String, val rows: List<Row>, val footer: String = "", val action: Action? = null, val cards: Boolean = false) : Block

data class Row(
  val id: String,
  val title: String,
  val subtitle: String = "",
  /** At the right. */
  val value: String = "",
  /** At the left, in a tile in the colour of [tone]; next to a [badge] small, before the subtitle. */
  val glyph: Glyph? = null,
  val tone: Tone? = null,
  /** A route's letter; [muted]: grey. */
  val badge: String? = null,
  val muted: Boolean = false,
  val checked: Boolean = false,
  val busy: Boolean = false,
  val enabled: Boolean = true,
  /** A play button at the right, and what a screen reader calls it. */
  val play: String? = null,
  /** A switch at the right. */
  val on: Boolean? = null,
  val flip: ((Boolean) -> Unit)? = null,
  val testId: String = "row-$id",
  val tap: (() -> Unit)? = null,
)

/** Something to know, with what can be done about it. */
data class Note(
  val glyph: Glyph, val text: String, val tone: Tone = Tone.Neutral, val title: String = "", val testId: String = "",
  val actions: List<Action> = emptyList(), val close: Action? = null, val tap: (() -> Unit)? = null,
) : Block

/** Instead of a list that has nothing in it. */
data class Empty(val glyph: Glyph, val title: String, val text: String, val testId: String, val action: Action? = null) : Block

/** [value] is what it starts with; from then on what is typed is the field's, and [changed] hears of it. */
data class Field(
  val id: String, val label: String, val value: String, val kind: Kind = Kind.Text, val hint: String = "", val help: String = "", val changed: (String) -> Unit = {},
) : Block {
  enum class Kind { Text, Number, Address, Password, Pin, Search }
  val testId: String get() = "field-$id"
}

/** How far something is that takes a while. */
data class Underway(val headline: String, val value: Float, val done: List<String>) : Block

/** The search for a machine over Bluetooth. */
data class Radar(val scanning: Boolean, val headline: String) : Block

data class Press(val action: Action) : Block

/** [says]: what it shows, for who cannot see it. */
data class Drawn(val drawing: Drawing, val says: String, val testId: String) : Block

/** A QR code: its rows of dark modules. */
data class Qr(val rows: List<BooleanArray>) : Block

// ---- over a page ----

sealed interface Dialog

data class Confirm(val glyph: Glyph, val title: String, val body: String, val ok: String, val cancel: String, val confirmed: () -> Unit) : Dialog
data class TextDialog(val title: String, val field: Field, val ok: String, val cancel: String, val saved: (String) -> Unit) : Dialog
data class Choices(val title: String, val choices: List<Choice>) : Dialog
data class Choice(val label: String, val testId: String, val selected: Boolean, val tap: () -> Unit)

/** A short message at the bottom; another [id] is another one. */
data class Toast(val text: String, val id: Int)
