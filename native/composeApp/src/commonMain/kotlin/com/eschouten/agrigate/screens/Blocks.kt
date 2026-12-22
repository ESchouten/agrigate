// The parts a page is made of: rows, notes, fields and what else a Block can be.
package com.eschouten.agrigate.screens

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.Visibility
import androidx.compose.material.icons.outlined.VisibilityOff
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.Action
import com.eschouten.agrigate.ui.Empty
import com.eschouten.agrigate.ui.Field
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.Note
import com.eschouten.agrigate.ui.Qr
import com.eschouten.agrigate.ui.Radar
import com.eschouten.agrigate.ui.Tone
import com.eschouten.agrigate.ui.Underway
import kotlin.math.min
import com.eschouten.agrigate.ui.Row as RowModel

// ---- lists ----

/** The title above a list, and what can be done with all of it. */
@Composable
fun SectionTitle(title: String, action: Action?, modifier: Modifier = Modifier) {
  Row(modifier.fillMaxWidth().padding(start = Space.xs, top = Space.xl, bottom = Space.s).heightIn(min = 24.dp), verticalAlignment = Alignment.CenterVertically) {
    Text(
      title.uppercase(), Modifier.weight(1f).semantics { heading() },
      fontSize = 12.5.sp, fontWeight = FontWeight.ExtraBold, letterSpacing = 0.8.sp, color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
    action?.let { TextButton(it.tap, Modifier.testTag(it.testId)) { Text(it.label, fontWeight = FontWeight.Bold) } }
  }
}

/** The look of a card: no shadow, a hairline around it. Of a card in pieces (a list of hundreds is drawn row by
 *  row) this is the one that is [first], [last], both or between. */
@Composable
private fun Modifier.card(first: Boolean = true, last: Boolean = true, chosen: Boolean = false): Modifier {
  val c = MaterialTheme.colorScheme
  val fill = if (chosen) c.primaryContainer else c.surfaceContainerLow
  val line = if (chosen) c.primary else c.outlineVariant.copy(alpha = if (c.isDark) 1f else 0.7f)
  val top = if (first) Radii.l else 0.dp
  val bottom = if (last) Radii.l else 0.dp
  return clip(RoundedCornerShape(top, top, bottom, bottom)).drawBehind {
    val r = Radii.l.toPx()
    val w = 1.dp.toPx()
    val from = if (first) 0f else -2 * r
    val to = if (last) size.height else size.height + 2 * r
    drawRect(fill)
    drawRoundRect(line, Offset(w / 2, from + w / 2), Size(size.width - w, to - from - w), CornerRadius(r - w / 2), style = Stroke(w))
  }
}

/** A row of a list; [first] and [last] make its corners. */
@Composable
fun RowView(r: RowModel, first: Boolean, last: Boolean, modifier: Modifier = Modifier) {
  val c = MaterialTheme.colorScheme
  // a fact: what it is and its value, without a picture
  val plain = r.glyph == null && r.badge == null && r.subtitle.isEmpty() && r.value.isNotEmpty()
  Column(modifier.fillMaxWidth().card(first, last)) {
    Row(
      Modifier.fillMaxWidth().tappable(r).padding(horizontal = Space.l, vertical = if (plain) 14.dp else Space.m).testTag(r.testId),
      verticalAlignment = Alignment.CenterVertically,
    ) {
      if (r.badge != null) RouteBadge(r.badge!!, 36.dp, muted = r.muted)
      else r.glyph?.let { Tile(it, r.tone, r.checked) }
      if (r.badge != null || r.glyph != null) Spacer(Modifier.width(Space.l))
      Column(Modifier.weight(1f)) {
        Text(r.title, fontSize = 16.sp, fontWeight = if (plain) FontWeight.Normal else FontWeight.SemiBold, color = if (plain) c.onSurfaceVariant else c.onSurface)
        if (r.subtitle.isNotEmpty()) Row(verticalAlignment = Alignment.CenterVertically) {
          if (r.badge != null) r.glyph?.let {
            Icon(it.icon, null, Modifier.size(14.dp), tint = toneColors(r.tone ?: Tone.Neutral).first)
            Spacer(Modifier.width(Space.xs))
          }
          Text(r.subtitle, fontSize = 13.5.sp, lineHeight = 17.5.sp, color = c.onSurfaceVariant)
        }
      }
      if (r.value.isNotEmpty()) Text(
        r.value, Modifier.padding(start = Space.m), fontSize = if (plain) 16.sp else 14.sp, fontWeight = FontWeight.SemiBold,
        color = if (plain) c.onSurface else c.onSurfaceVariant, textAlign = TextAlign.End, style = tabular,
      )
      End(r)
    }
    if (!last) HorizontalDivider(Modifier.padding(start = if (plain) Space.l else 68.dp), color = c.outlineVariant)
  }
}

/** A row that is a card of its own. */
@Composable
fun CardView(r: RowModel, modifier: Modifier = Modifier) {
  val c = MaterialTheme.colorScheme
  Row(
    modifier.fillMaxWidth().card(chosen = r.checked).tappable(r).padding(start = Space.l, top = Space.l, end = Space.m, bottom = Space.l).testTag(r.testId),
    verticalAlignment = Alignment.CenterVertically,
  ) {
    r.badge?.let { RouteBadge(it, muted = r.muted) } ?: r.glyph?.let { Tile(it, r.tone, size = 52.dp) }
    Spacer(Modifier.width(Space.l))
    Column(Modifier.weight(1f)) {
      Text(r.title, style = MaterialTheme.typography.titleMedium, maxLines = 2, overflow = TextOverflow.Ellipsis)
      if (r.subtitle.isNotEmpty()) Text(r.subtitle, Modifier.padding(top = 2.dp), color = if (r.checked) c.onPrimaryContainer else c.onSurfaceVariant, fontSize = 13.5.sp, lineHeight = 18.sp)
    }
    if (r.value.isNotEmpty()) Text(r.value, Modifier.padding(start = Space.m), fontSize = 14.sp, fontWeight = FontWeight.SemiBold, color = c.onSurfaceVariant, style = tabular)
    End(r)
  }
}

private fun Modifier.tappable(r: RowModel) = r.tap?.let { clickable(enabled = r.enabled, onClick = it) } ?: this

/** What is at the right of a row. */
@Composable
private fun End(r: RowModel) {
  val c = MaterialTheme.colorScheme
  val switch = r.switch
  val play = r.play
  if (switch != null) Switch(
    r.on == true, switch, Modifier.padding(start = Space.m).testTag(r.testId + "-switch"), enabled = r.enabled,
    colors = SwitchDefaults.colors(checkedThumbColor = Color.White, checkedTrackColor = c.primary),
  ) else if (play != null) Box(
    Modifier.padding(start = Space.m).size(48.dp).clip(CircleShape).background(if (r.enabled) c.primaryContainer else c.surfaceContainerHigh).semantics { contentDescription = play },
    contentAlignment = Alignment.Center,
  ) {
    Icon(Icons.Rounded.PlayArrow, null, Modifier.size(28.dp), tint = if (r.enabled) c.primary else c.onSurfaceVariant)
  } else if (r.busy) CircularProgressIndicator(Modifier.padding(start = Space.m).size(20.dp), strokeWidth = 2.5.dp)
  else if (r.checked) Icon(Icons.Rounded.CheckCircle, null, Modifier.padding(start = Space.m), tint = c.primary)
  else if (r.tap != null) Icon(Icons.Rounded.ChevronRight, null, Modifier.padding(start = Space.xs).alpha(if (r.enabled) 1f else 0.4f), tint = c.onSurfaceVariant)
}

/** A route's letter. */
@Composable
fun RouteBadge(letter: String, size: Dp = 52.dp, muted: Boolean = false) {
  val c = MaterialTheme.colorScheme
  Box(Modifier.size(size).clip(RoundedCornerShape(size * 0.3f)).background(if (muted) c.surfaceContainerHigh else c.primary), contentAlignment = Alignment.Center) {
    val height = (size.value * 0.46f).sp
    Text(letter, color = if (muted) c.onSurfaceVariant else c.onPrimary, fontSize = height, fontWeight = FontWeight.ExtraBold, lineHeight = height)
  }
}

/** An icon in a soft square. */
@Composable
fun Tile(glyph: Glyph, tone: Tone? = null, chosen: Boolean = false, size: Dp = 36.dp) {
  if (glyph == Glyph.App) return AppLogo(size)
  val (fg, bg) = toneColors(if (chosen) Tone.Brand else tone ?: Tone.Neutral)
  Box(Modifier.size(size).clip(RoundedCornerShape(size * 0.3f)).background(bg), contentAlignment = Alignment.Center) {
    Icon(glyph.icon, null, Modifier.size(size * 0.54f), tint = fg)
  }
}

@Composable
fun Dot(color: Color, size: Dp = 8.dp) = Box(Modifier.size(size).clip(CircleShape).background(color))

/** The app's mark: a play button in a ring. [inverse]: red on a white tile. */
@Composable
fun AppLogo(size: Dp, inverse: Boolean = false) = Canvas(Modifier.size(size)) {
  val w = this.size.width
  val fg = if (inverse) Brand.red else Color.White
  val tile = if (inverse) Brush.linearGradient(listOf(Color.White, Color.White)) else Brush.linearGradient(listOf(Brand.redLight, Brand.red, Brand.redDeep), Offset.Zero, Offset(w, w))
  drawRoundRect(tile, cornerRadius = CornerRadius(w * 0.27f))
  drawCircle(fg, w * 0.29f, Offset(w / 2, w / 2), style = Stroke(w * 0.065f))
  val play = Path().apply {
    moveTo(w * 0.435f, w * 0.375f)
    lineTo(w * 0.435f, w * 0.625f)
    lineTo(w * 0.64f, w * 0.50f)
    close()
  }
  drawPath(play, fg)
  drawPath(play, fg, style = Stroke(w * 0.05f, join = StrokeJoin.Round))
}

// ---- buttons ----

/** A button over the full width: filled when it is the one to press, else outlined. */
@Composable
fun ActionButton(a: Action, modifier: Modifier = Modifier) {
  val m = modifier.fillMaxWidth().heightIn(min = 54.dp).testTag(a.testId)
  if (a.primary) Button(a.tap, m, a.enabled, RoundedCornerShape(Radii.m)) { ButtonFace(a, 16) }
  else OutlinedButton(a.tap, m, a.enabled, RoundedCornerShape(Radii.m), outlined(a), border = BorderStroke(1.5.dp, MaterialTheme.colorScheme.outlineVariant)) { ButtonFace(a, 16) }
}

@Composable
private fun SmallButton(a: Action) {
  val m = Modifier.testTag(a.testId)
  if (a.primary) Button(a.tap, m, a.enabled, RoundedCornerShape(Radii.s)) { ButtonFace(a, 14) }
  else OutlinedButton(a.tap, m, a.enabled, RoundedCornerShape(Radii.s), outlined(a), border = BorderStroke(1.dp, MaterialTheme.colorScheme.outline)) { ButtonFace(a, 14) }
}

@Composable
private fun outlined(a: Action) = ButtonDefaults.outlinedButtonColors(contentColor = MaterialTheme.colorScheme.run { if (a.danger) error else onSurface })

@Composable
private fun ButtonFace(a: Action, size: Int) {
  if (a.busy) CircularProgressIndicator(Modifier.size(18.dp), color = LocalContentColor.current, strokeWidth = 2.5.dp)
  else a.glyph?.let { Icon(it.icon, null, Modifier.size((size + 4).dp)) }
  if (a.busy || a.glyph != null) Spacer(Modifier.width(Space.s))
  Text(a.label, fontSize = size.sp, fontWeight = FontWeight.Bold, textAlign = TextAlign.Center)
}

// ---- something to know ----

@Composable
fun NoteView(n: Note, modifier: Modifier = Modifier) {
  val (fg, bg) = toneColors(n.tone)
  val c = MaterialTheme.colorScheme
  Row(
    modifier.fillMaxWidth().clip(RoundedCornerShape(Radii.m)).background(bg).then(n.tap?.let { Modifier.clickable(onClick = it) } ?: Modifier)
      .padding(start = Space.l, top = Space.l, end = if (n.close == null) Space.l else Space.xs, bottom = Space.l).then(if (n.testId.isEmpty()) Modifier else Modifier.testTag(n.testId)),
    verticalAlignment = if (n.close == null) Alignment.Top else Alignment.CenterVertically,
  ) {
    Icon(n.glyph.icon, null, Modifier.size(20.dp), tint = fg)
    Spacer(Modifier.width(Space.m))
    Column(Modifier.weight(1f)) {
      if (n.title.isNotEmpty()) Text(n.title, fontWeight = FontWeight.ExtraBold, color = c.onSurface)
      if (n.text.isNotEmpty()) Text(n.text, Modifier.padding(top = if (n.title.isEmpty()) 0.dp else 2.dp), color = c.onSurface, fontSize = 14.5.sp, lineHeight = 20.sp)
      if (n.actions.isNotEmpty()) Row(Modifier.padding(top = Space.m), horizontalArrangement = Arrangement.spacedBy(Space.s)) { n.actions.forEach { SmallButton(it) } }
    }
    n.close?.let { IconButton(it.tap, Modifier.testTag(it.testId)) { Icon(it.glyph?.icon ?: Glyph.Close.icon, it.label, Modifier.size(20.dp)) } }
    if (n.tap != null) Icon(Icons.Rounded.ChevronRight, null, tint = c.onSurfaceVariant)
  }
}

@Composable
fun EmptyView(e: Empty, modifier: Modifier = Modifier) {
  val c = MaterialTheme.colorScheme
  Column(modifier.fillMaxWidth().padding(top = 72.dp), horizontalAlignment = Alignment.CenterHorizontally) {
    Icon(e.glyph.icon, null, Modifier.size(56.dp), tint = c.onSurfaceVariant)
    Text(e.title, Modifier.padding(top = Space.l).testTag(e.testId), style = MaterialTheme.typography.titleLarge, textAlign = TextAlign.Center)
    if (e.text.isNotEmpty()) Text(e.text, Modifier.padding(top = Space.s).widthIn(max = 420.dp), color = c.onSurfaceVariant, textAlign = TextAlign.Center)
    e.action?.let { ActionButton(it, Modifier.padding(top = Space.xl).widthIn(max = 280.dp)) }
  }
}

// ---- a field ----

/** What is typed stays here; the page hears of it. [done]: the keyboard's own button. */
@Composable
fun FieldView(f: Field, modifier: Modifier = Modifier, done: (() -> Unit)? = null) {
  var text by remember { mutableStateOf(f.value) }
  var show by remember { mutableStateOf(false) }
  val pin = f.kind == Field.Kind.Pin
  val secret = f.kind == Field.Kind.Password || pin
  fun type(typed: String) {
    text = if (pin) typed.filter(Char::isDigit) else typed
    f.changed(text)
  }
  OutlinedTextField(
    text, ::type, modifier.fillMaxWidth().testTag(f.testId),
    label = if (f.label.isEmpty() || f.kind == Field.Kind.Search) null else ({ Text(f.label) }),
    placeholder = (f.hint.ifEmpty { if (f.kind == Field.Kind.Search) f.label else "" }).ifEmpty { null }?.let { { Text(it) } },
    supportingText = f.help.ifEmpty { null }?.let { { Text(it) } },
    singleLine = true,
    textStyle = if (pin) MaterialTheme.typography.headlineSmall.copy(letterSpacing = 6.sp) else MaterialTheme.typography.bodyLarge,
    leadingIcon = if (f.kind == Field.Kind.Search) ({ Icon(Glyph.Search.icon, null) }) else null,
    trailingIcon = if (secret) ({ IconButton({ show = !show }) { Icon(if (show) Icons.Outlined.VisibilityOff else Icons.Outlined.Visibility, if (show) tr.hide else tr.show) } })
    else if (f.kind == Field.Kind.Search && text.isNotEmpty()) ({ IconButton({ type("") }) { Icon(Glyph.Close.icon, tr.clear) } })
    else null,
    visualTransformation = if (secret && !show) PasswordVisualTransformation() else VisualTransformation.None,
    keyboardOptions = KeyboardOptions(
      autoCorrectEnabled = if (f.kind == Field.Kind.Text) null else false,
      keyboardType = when (f.kind) { Field.Kind.Pin -> KeyboardType.NumberPassword; Field.Kind.Password -> KeyboardType.Password; Field.Kind.Address -> KeyboardType.Uri; else -> KeyboardType.Text },
      imeAction = if (f.kind == Field.Kind.Search) ImeAction.Search else if (done != null) ImeAction.Done else ImeAction.Unspecified,
    ),
    keyboardActions = KeyboardActions(onDone = { done?.invoke() }),
    shape = RoundedCornerShape(Radii.m),
  )
}

// ---- something that takes a while ----

/** What it does now, how far it is, and what it did. */
@Composable
fun UnderwayView(u: Underway, modifier: Modifier = Modifier) {
  val value by animateFloatAsState(u.value, tween(350), label = "progress")
  Column(modifier) {
    Text(u.headline, Modifier.testTag("progress-headline"), style = MaterialTheme.typography.titleLarge)
    Bar(value, Modifier.fillMaxWidth().padding(top = Space.m, bottom = Space.s).height(8.dp))
    for (step in u.done) StepLine(Icons.Rounded.Check, LocalStatus.current.ok, step)
  }
}

@Composable
fun Bar(value: Float, modifier: Modifier) = LinearProgressIndicator(
  { value }, modifier.clip(CircleShape), trackColor = MaterialTheme.colorScheme.surfaceContainerHigh, drawStopIndicator = {}, gapSize = 0.dp,
)

@Composable
fun StepLine(icon: ImageVector, color: Color, text: String) = Row(Modifier.padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
  Icon(icon, null, Modifier.size(18.dp), tint = color)
  Spacer(Modifier.width(Space.m))
  Text(text, color = MaterialTheme.colorScheme.onSurfaceVariant, fontSize = 14.5.sp)
}

/** The search for a machine: circles that go out from the middle. */
@Composable
fun RadarView(r: Radar, modifier: Modifier = Modifier) {
  val color = MaterialTheme.colorScheme.primary
  Column(modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
    Box(Modifier.fillMaxWidth().height(150.dp), contentAlignment = Alignment.Center) {
      if (r.scanning) Circles(color) else Canvas(Modifier.fillMaxSize()) { drawCircle(color.copy(alpha = 0.08f), min(size.width, size.height) * 0.375f) }
      Box(Modifier.size(60.dp).clip(CircleShape).background(color), contentAlignment = Alignment.Center) {
        Icon(Glyph.BluetoothSearching.icon, null, Modifier.size(30.dp), tint = Color.White)
      }
    }
    Text(r.headline, Modifier.padding(top = Space.s).testTag("scan-headline"), textAlign = TextAlign.Center, style = MaterialTheme.typography.titleMedium)
  }
}

@Composable
private fun Circles(color: Color) {
  val phase by rememberInfiniteTransition(label = "radar").animateFloat(0f, 1f, infiniteRepeatable(tween(1600, easing = LinearEasing), RepeatMode.Restart), label = "pulse")
  Canvas(Modifier.fillMaxSize()) {
    val inner = 30.dp.toPx()
    for (i in 0 until 3) {
      val p = (phase + i / 3f) % 1f
      drawCircle(color.copy(alpha = 0.22f * (1 - p)), inner + (min(size.width, size.height) / 2 - inner) * p)
    }
  }
}

/** For a phone's camera, always dark on white. */
@Composable
fun QrView(q: Qr, modifier: Modifier = Modifier) = Box(modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
  Canvas(Modifier.size(260.dp).background(Color.White, RoundedCornerShape(Radii.m)).padding(Space.l).testTag("qr")) {
    val cell = size.minDimension / q.rows.size
    q.rows.forEachIndexed { y, row -> row.forEachIndexed { x, dark -> if (dark) drawRect(Color.Black, Offset(x * cell, y * cell), Size(cell + 0.5f, cell + 0.5f)) } }
  }
}
