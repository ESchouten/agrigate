// The robot's own display, drawn as the robot draws it (api/openapi.yaml, Panel.display): the texts in their own
// places, the selected row, the field in it that is being changed, and the pictures. The robot sends of those only
// their numbers, so they are drawn here. One that is not known shows its number.
package com.eschouten.agrigate.ui

import com.eschouten.agrigate.api.Panel

private const val CELL = 6f
private const val LINE = 8f

internal fun drawing(d: Panel.Display): Drawing {
  val shapes = mutableListOf<Shape>()
  for (a in d.inverted) shapes += Filled(box(a.x.toFloat(), a.y.toFloat(), a.width.toFloat(), a.height.toFloat()), Ink.Selected)
  for (a in d.frames) shapes += Stripe(box(a.x + 0.5f, a.y + 0.5f, a.width.toFloat(), a.height.toFloat()).let { it + it.first() }, 0.5f, Ink.Faint)
  val corners = corners(d)
  for (p in d.pictures) shapes += corners[p] ?: picture(p)
  for (t in d.texts) shapes += letters(t)
  return Drawing(d.width.toFloat(), d.height.toFloat(), shapes, Ink.Ground)
}

/** The letters below 32 are the robot's own signs. */
private fun letters(t: Panel.Display.Text): List<Shape> {
  val (x, y) = t.x.toFloat() to t.y.toFloat()
  val signs = t.text.mapIndexedNotNull { i, c ->
    fun sign(vararg at: Pair<Float, Float>) = Filled(at.map { (dx, dy) -> Dot(x + CELL * i + dx, y + dy) }, Ink.Text)
    when (c.code) {
      16 -> sign(1.5f to 1.5f, 5f to 4f, 1.5f to 6.5f)
      17 -> sign(4.5f to 1.5f, 1f to 4f, 4.5f to 6.5f)
      30 -> sign(0.5f to 6f, 5.5f to 6f, 3f to 2f)
      31 -> sign(0.5f to 2f, 5.5f to 2f, 3f to 6f)
      else -> null
    }
  }
  return signs + Letters(x, y, t.text.map { if (it.code < 32) ' ' else it }.joinToString("").trimEnd(), LINE, Ink.Text, CELL)
}

private fun stroke(vararg at: Pair<Float, Float>, width: Float = 1.2f, dotted: Float = 0f) = Stripe(at.map { Dot(it.first, it.second) }, width, Ink.Text, dotted)

private fun Shape.moved(x: Float, y: Float, mirrored: Float? = null): Shape {
  fun Dot.to() = Dot(x + (if (mirrored == null) this.x else mirrored - this.x), y + this.y)
  return when (this) {
    is Stripe -> copy(dots = dots.map { it.to() })
    is Filled -> copy(dots = dots.map { it.to() })
    is Letters -> copy(x = x + this.x, y = y + this.y)
  }
}

private fun picture(p: Panel.Display.Picture): List<Shape> = when (p.number) {
  13 -> robot()
  15 -> listOf(Filled(listOf(Dot(6f, 10f), Dot(0f, 5f), Dot(3.5f, 5f), Dot(3.5f, 0f), Dot(8.5f, 0f), Dot(8.5f, 5f), Dot(12f, 5f)), Ink.Text))   // backward
  16 -> listOf(Filled(listOf(Dot(6f, 0f), Dot(12f, 5f), Dot(8.5f, 5f), Dot(8.5f, 10f), Dot(3.5f, 10f), Dot(3.5f, 5f), Dot(0f, 5f)), Ink.Text))   // forward
  in 70..73 -> (0..3).map { i ->   // at the edge: which of its four first screens this is
    val tab = listOf(Dot(5f, 8f * i), Dot(1f, 8f * i + 2), Dot(1f, 8f * i + 6), Dot(5f, 8f * i + 8))
    if (i == p.number - 70) Filled(tab, Ink.Text) else Stripe(tab, 0.7f, Ink.Text)
  }
  82, 83 -> listOf(Stripe(box(0.5f, 1.4f, 7f, 6.2f).let { it + it.first() }, 0.9f, Ink.Text)) +   // water in the time path: with a cross, or empty
    if (p.number == 82) listOf(stroke(0.8f to 1.7f, 7.2f to 7.3f, width = 0.9f), stroke(7.2f to 1.7f, 0.8f to 7.3f, width = 0.9f)) else emptyList()
  else -> listOf(Stripe(box(0.5f, 0.5f, 7f, 7f).let { it + it.first() }, 0.7f, Ink.Text), Letters(1f, 2f, "${p.number}", 4.5f, Ink.Text))
}.map { it.moved(p.x.toFloat(), p.y.toFloat()) }

/** From above, its front up. */
private fun robot(): List<Shape> = listOf(
  stroke(4f to 11f, 5f to 6f, 9f to 2f, 15f to 0.7f, 21f to 2f, 25f to 6f, 26f to 11f, 24f to 16f, 21f to 18f),
  stroke(4f to 11f, 6f to 16f, 9f to 18f),
  stroke(8f to 30f, 8f to 18f, 11f to 8f, 15f to 6f, 19f to 8f, 22f to 18f, 22f to 30f, 8f to 30f),
  stroke(11.5f to 28f, 11.5f to 19f, 18.5f to 19f, 18.5f to 28f),
  Filled(box(5f, 21f, 2.5f, 7f), Ink.Text), Filled(box(22.5f, 21f, 2.5f, 7f), Ink.Text),
)

// ---- the pages on which the corner of a new route is chosen: "1-4  Corner -->"

private class Corner(val angle: Int?, vararg val shapes: Shape)

private fun way(vararg at: Pair<Float, Float>) = stroke(*at, width = 1.3f, dotted = 1.6f)
private fun drive(vararg at: Pair<Float, Float>) = stroke(*at, width = 1.6f)
private fun middle() = stroke(20.5f to 8f, 20.5f to 38f, width = 0.6f, dotted = 0.8f)

/** An arrow at ([x], [y]), to ([dx], [dy]) of length 1. */
private fun head(x: Float, y: Float, dx: Float, dy: Float) = Filled(listOf(Dot(x + 4 * dx, y + 4 * dy), Dot(x - 2.6f * dy, y + 2.6f * dx), Dot(x + 2.6f * dy, y - 2.6f * dx)), Ink.Text)

/** To the right, on its four pages: from the bottom up. Those to the left are their mirror image. */
private val CORNERS = listOf(
  listOf(
    Corner(null, stroke(5f to 36f, 5f to 3f, 38f to 3f, width = 1.8f), way(9f to 36f, 9f to 24f), drive(9f to 24f, 9f to 14f, 12f to 10f, 21f to 8f), head(20f, 8f, 1f, 0f), way(25f to 8f, 38f to 8f)),
    Corner(90, way(4f to 36f, 4f to 8f), drive(4f to 8f, 17f to 8f), head(16f, 8f, 1f, 0f), way(22f to 8f, 38f to 8f)),
    Corner(null, way(6f to 36f, 6f to 21f), drive(6f to 21f, 18f to 8f, 23f to 8f, 33f to 18f), head(33f, 19f, 0f, 1f), way(33f to 25f, 33f to 36f), middle()),
  ),
  listOf(
    Corner(5, way(11f to 36f, 11f to 27f), drive(11f to 27f, 14f to 16f), head(14f, 16f, 0.26f, -0.97f), way(15.5f to 10f, 17.5f to 2f)),
    Corner(25, way(12f to 36f, 12f to 28f), drive(12f to 28f, 18f to 15f), head(18f, 15f, 0.42f, -0.91f), way(20.5f to 9.5f, 24f to 2f)),
    Corner(null, way(6f to 36f, 6f to 23f), drive(6f to 23f, 15.5f to 11f, 24.5f to 19f), head(24.5f, 20f, 0f, 1f), way(24.5f to 26f, 24.5f to 36f), middle()),
  ),
  listOf(
    Corner(45, way(4f to 36f, 4f to 26f), drive(4f to 26f, 17f to 13f), head(17f, 13f, 0.7f, -0.7f), way(21.5f to 9f, 29f to 2f)),
    Corner(60, way(10f to 36f, 10f to 20f), drive(10f to 20f, 20f to 14f), head(20f, 14f, 0.87f, -0.5f), way(25f to 11f, 34f to 6f)),
    Corner(null, way(6f to 36f, 6f to 23f), drive(6f to 23f, 11f to 16f, 15.5f to 20f), head(15.5f, 21f, 0f, 1f), way(15.5f to 27f, 15.5f to 36f), middle()),
  ),
  listOf(
    Corner(90, way(9f to 36f, 9f to 14f), drive(9f to 14f, 13f to 8.5f, 17f to 8f), head(16f, 8f, 1f, 0f), way(22f to 8f, 38f to 8f)),
    Corner(90, way(9f to 36f, 9f to 22f), drive(9f to 22f, 11.5f to 14f, 16f to 9.5f, 21f to 8f), head(20f, 8f, 1f, 0f), way(26f to 8f, 38f to 8f)),
    Corner(null, drive(19f to 2f, 19f to 14f), head(19f, 14f, 0f, 1f), way(19f to 20f, 19f to 36f), way(23f to 3f, 29f to 6f, 30.5f to 10f, 28f to 14f, 23f to 16f)),
  ),
)
private const val WIDE = 128f / 3

/** What the three pictures of such a page are, by their place: their numbers were not seen yet. */
private fun corners(d: Panel.Display): Map<Panel.Display.Picture, List<Shape>> {
  val title = d.texts.filter { it.y < 10 }
  val page = title.firstNotNullOfOrNull { Regex("([1-4])-4").matchEntire(it.text.trim()) }?.groupValues?.get(1)?.toInt() ?: return emptyMap()
  val left = when { title.any { "<--" in it.text } -> true; title.any { "-->" in it.text } -> false; else -> return emptyMap() }
  return d.pictures.filter { it.y in 10..20 && it.x < 100 }.associateWith { p ->
    val column = ((p.x + 4) / WIDE).toInt().coerceIn(0, 2)
    val x = column * WIDE
    val corner = CORNERS[page - 1][column]
    val told = d.texts.any { it.y in 24..50 && it.x + 1f in x..x + WIDE }   // its angle, as a text of its own
    corner.shapes.map { it.moved(x, 13f, if (left) WIDE else null) } +
      listOfNotNull(corner.angle?.takeIf { !told }?.let { Letters(x + 27, 41f, "$it", LINE, Ink.Text, CELL) })
  }
}
