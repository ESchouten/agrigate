// Draws a Drawing (shared ui/Drawing.kt): lines, areas and letters, each ink in its colour.
package com.eschouten.agrigate.screens

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import com.eschouten.agrigate.ui.Dot
import com.eschouten.agrigate.ui.Drawing
import com.eschouten.agrigate.ui.Filled
import com.eschouten.agrigate.ui.Ink
import com.eschouten.agrigate.ui.Letters
import com.eschouten.agrigate.ui.Stripe

/** As wide as there is place for. [says]: for who cannot see it. */
@Composable
fun DrawingView(d: Drawing, says: String, modifier: Modifier = Modifier) {
  val measurer = rememberTextMeasurer(cacheSize = 128)
  val colors = Ink.entries.associateWith { it.color() }
  Canvas(modifier.aspectRatio(d.width / d.height).semantics { contentDescription = says }) {
    val s = size.width / d.width
    fun path(dots: List<Dot>, close: Boolean) = Path().apply {
      dots.forEachIndexed { i, p -> if (i == 0) moveTo(p.x * s, p.y * s) else lineTo(p.x * s, p.y * s) }
      if (close) close()
    }
    d.background?.let { drawRect(colors.getValue(it)) }
    for (shape in d.shapes) when (shape) {
      is Filled -> drawPath(path(shape.dots, close = true), colors.getValue(shape.ink))
      is Stripe -> drawPath(
        path(shape.dots, close = false), colors.getValue(shape.ink),
        style = Stroke(
          shape.width * s, cap = if (shape.round) StrokeCap.Round else StrokeCap.Butt, join = if (shape.round) StrokeJoin.Round else StrokeJoin.Miter,
          pathEffect = if (shape.dotted > 0) PathEffect.dashPathEffect(floatArrayOf(shape.dotted * s, shape.dotted * s)) else null,
        ),
      )
      is Letters -> {
        val style = TextStyle(
          colors.getValue(shape.ink), (shape.height * s / LETTER).toSp(), if (shape.bold) FontWeight.Bold else FontWeight.Medium,
          fontFamily = if (shape.cell > 0) FontFamily.Monospace else null,
        )
        fun put(text: String, x: Float, width: Float?) {
          val laid = measurer.measure(text, style, softWrap = false, maxLines = 1)
          drawText(laid, topLeft = Offset(if (width == null) x * s else x * s + (width * s - laid.size.width) / 2, (shape.y + shape.height / 2) * s - laid.size.height / 2f))
        }
        if (shape.cell > 0) shape.text.forEachIndexed { i, c -> if (c != ' ') put(c.toString(), shape.x + i * shape.cell, shape.cell) }
        else put(shape.text, shape.x, null)
      }
    }
  }
}

/** The height of a letter in its line, of the size of its font. */
private const val LETTER = 0.92f

@Composable
private fun Ink.color(): Color {
  val c = MaterialTheme.colorScheme
  return when (this) {
    Ink.Ground -> Color(0xFF4A4A4A)
    Ink.Text -> Color.White
    Ink.Faint -> Color(0xFF8A8A8A)
    Ink.Selected -> Brand.red
    Ink.Floor -> c.surfaceContainerHighest
    Ink.Route -> c.primary.copy(alpha = 0.30f)
    Ink.Done, Ink.Charger -> LocalStatus.current.ok
    Ink.Wall -> c.onSurfaceVariant
    Ink.Water -> Color(0xFF2E7CB8)
    Ink.Robot -> Brand.red
    Ink.Label -> c.onSurface
  }
}
