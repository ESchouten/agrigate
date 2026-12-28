// What is drawn, in the words both apps know: lines, areas and letters in units of the drawing's own. Each app has
// one renderer for it (Compose, SwiftUI), that knows the colour of every [Ink] and nothing of what it draws.
package com.eschouten.agrigate.ui

/** What something in a drawing is; its colour is the renderer's. */
enum class Ink { Ground, Text, Faint, Selected, Floor, Route, Done, Wall, Charger, Water, Robot, Label }

data class Dot(val x: Float, val y: Float)

sealed interface Shape

/** Through [dots], in order. [dotted]: that long, with as much in between. */
data class Stripe(val dots: List<Dot>, val width: Float, val ink: Ink, val dotted: Float = 0f, val round: Boolean = false) : Shape

data class Filled(val dots: List<Dot>, val ink: Ink) : Shape

/** From the top left of the first letter. Of the size [height]; each letter in a cell of [cell], 0: as wide as it is. */
data class Letters(val x: Float, val y: Float, val text: String, val height: Float, val ink: Ink, val cell: Float = 0f, val bold: Boolean = false) : Shape

/** [background]: what lies under it; null: the page. */
data class Drawing(val width: Float, val height: Float, val shapes: List<Shape>, val background: Ink? = null)

internal fun box(x: Float, y: Float, width: Float, height: Float) = listOf(Dot(x, y), Dot(x + width, y), Dot(x + width, y + height), Dot(x, y + height))
