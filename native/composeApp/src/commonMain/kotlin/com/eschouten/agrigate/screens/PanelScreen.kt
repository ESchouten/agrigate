// The robot's own panel (ui/Panel.kt): its display, and the same keys in the same place.
package com.eschouten.agrigate.screens

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.TextAutoSize
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.KeyboardReturn
import androidx.compose.material.icons.automirrored.rounded.List
import androidx.compose.material.icons.outlined.Info
import androidx.compose.material3.AssistChip
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.disabled
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.Note
import com.eschouten.agrigate.ui.PanelCell
import com.eschouten.agrigate.ui.PanelKey
import com.eschouten.agrigate.ui.PanelView
import com.eschouten.agrigate.ui.Tone

@Composable
fun PanelScreen(v: PanelView, back: () -> Unit) {
  val c = MaterialTheme.colorScheme
  Column(Modifier.fillMaxSize().testTag("panel"), horizontalAlignment = Alignment.CenterHorizontally) {
    Row(Modifier.widthIn(max = 640.dp).fillMaxWidth().statusBarsPadding().padding(Space.xs), verticalAlignment = Alignment.CenterVertically) {
      IconButton(back, Modifier.testTag("back")) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, tr.back) }
      Column(Modifier.weight(1f).padding(horizontal = Space.xs)) {
        Text(v.title, autoSize = TextAutoSize.StepBased(12.sp, 22.sp), fontWeight = FontWeight.ExtraBold, letterSpacing = (-0.3).sp, maxLines = 1)
        Text(v.name, fontSize = 13.sp, fontWeight = FontWeight.SemiBold, color = c.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
      }
      v.disconnect?.let { AssistChip(it.tap, { Text(it.label) }, Modifier.padding(end = Space.m).testTag(it.testId), leadingIcon = { Dot(LocalStatus.current.ok) }) }
    }
    Column(
      Modifier.widthIn(max = 460.dp).fillMaxWidth().verticalScroll(rememberScrollState()).padding(start = Space.gutter, end = Space.gutter, top = Space.xs, bottom = Space.xl).navigationBarsPadding(),
    ) {
      Lcd(v)
      if (v.cells.isNotEmpty()) Row(Modifier.padding(top = Space.m)) { for (cell in v.cells) CellView(cell, Modifier.weight(1f)) }
      Column(Modifier.padding(vertical = Space.l)) {
        for (row in v.keys) Row { for (key in row) Key(key, row.size, Modifier.weight(1f)) }
      }
      v.more?.let { ActionButton(it, Modifier.padding(bottom = Space.l)) }
      v.error?.let { NoteView(Note(Glyph.BluetoothOff, it, Tone.Error), Modifier.padding(bottom = Space.m)) }
      v.connect?.let { ActionButton(it.copy(glyph = Glyph.Bluetooth), Modifier.padding(bottom = Space.m)) }
      Row {
        Icon(Icons.Outlined.Info, null, Modifier.size(16.dp), tint = c.onSurfaceVariant)
        Spacer(Modifier.width(Space.s))
        Text(v.info, fontSize = 13.sp, lineHeight = 18.sp, color = c.onSurfaceVariant)
      }
    }
  }
}

/** The robot's display. */
@Composable
private fun Lcd(v: PanelView) = Box(Modifier.fillMaxWidth().clip(RoundedCornerShape(Radii.l)).background(Color(0xFF141211)).padding(3.dp)) {
  val shape = RoundedCornerShape(Radii.l - 3.dp)
  val drawing = v.drawing
  if (drawing != null) DrawingView(
    drawing, v.lines.joinToString("\n") { if (v.highlighted.isNotEmpty() && it.trim() == v.highlighted) "▸ $it" else it },
    Modifier.fillMaxWidth().clip(shape).background(Color(0xFF4A4A4A)).border(1.5.dp, Color(0xFF6A6A6A), shape).padding(8.dp).testTag("lcd"),
  ) else Column(
    Modifier.fillMaxWidth().aspectRatio(1.9f).clip(shape).background(Color(0xFF4A4A4A)).border(1.5.dp, Color(0xFF6A6A6A), shape)
      .padding(horizontal = 12.dp, vertical = 10.dp).testTag("lcd"),
  ) {
    for (line in v.lines) Text(
      line.ifEmpty { " " },
      Modifier.background(if (v.highlighted.isNotEmpty() && line.trim() == v.highlighted) Brand.red else Color.Transparent).padding(horizontal = 2.dp),
      Color.White.copy(alpha = if (v.dimmed) 0.35f else 1f), fontSize = 14.sp, fontFamily = FontFamily.Monospace, lineHeight = 19.sp,
      fontWeight = FontWeight.Medium, maxLines = 1, overflow = TextOverflow.Clip, softWrap = false,
    )
  }
}

/** What the soft key under it has set. */
@Composable
private fun CellView(cell: PanelCell, modifier: Modifier) {
  val c = MaterialTheme.colorScheme
  val st = LocalStatus.current
  val shape = RoundedCornerShape(Radii.m)
  Column(
    modifier.padding(horizontal = 5.dp).clip(shape).background(if (cell.on) st.okSoft else c.surfaceContainerLow)
      .border(if (cell.on) 2.dp else 1.dp, if (cell.on) st.ok else c.outlineVariant, shape)
      .padding(vertical = Space.s).semantics(mergeDescendants = true) {}.testTag(cell.testId),
    horizontalAlignment = Alignment.CenterHorizontally,
  ) {
    Text(cell.label, fontSize = 12.sp, color = c.onSurfaceVariant, maxLines = 1)
    Row(verticalAlignment = Alignment.CenterVertically) {
      cell.glyph?.let { Icon(it.icon, null, Modifier.size(18.dp), tint = c.primary) }
      Text(cell.value, fontSize = 15.sp, fontWeight = FontWeight.Bold, color = if (cell.on) st.ok else c.onSurface, maxLines = 1)
    }
  }
}

/** Down for as long as a finger is on it. One of [across] in its row: all rows are as high. */
@Composable
private fun Key(k: PanelKey, across: Int, modifier: Modifier) {
  val shape = RoundedCornerShape(Radii.m)
  val haptic = LocalHapticFeedback.current
  var pressed by remember { mutableStateOf(false) }
  val hold by rememberUpdatedState(k.hold)
  Box(
    modifier.padding(5.dp).aspectRatio(1.25f * 3 / across).alpha(if (k.enabled) 1f else 0.45f).shadow(6.dp, shape).clip(shape)
      .background(Brush.verticalGradient(listOf(Color(0xFFD8283F), Brand.red, Brand.redDeep)))
      .pointerInput(k.enabled) {
        if (k.enabled) detectTapGestures(onPress = {
          pressed = true
          haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
          hold(true)
          try {
            tryAwaitRelease()
          } finally {
            hold(false)
            pressed = false
          }
        })
      }
      .semantics {
        contentDescription = k.label
        role = Role.Button
        if (k.enabled) onClick { hold(true); hold(false); true } else disabled()
      }
      .testTag(k.testId),
    contentAlignment = Alignment.Center,
  ) {
    if (pressed) Box(Modifier.matchParentSize().background(Color.Black.copy(alpha = 0.18f)))
    Face(k)
  }
}

@Composable
private fun Face(k: PanelKey) = when (val key = k.testId.removePrefix("key-")) {
  "soft1", "soft2", "soft3" -> Box(Modifier.size(20.dp).background(Color.White, CircleShape))
  "up", "down" -> Canvas(Modifier.size(38.dp, 30.dp)) {
    val base = if (key == "up") size.height else 0f
    drawPath(Path().apply { moveTo(size.width / 2, size.height - base); lineTo(size.width, base); lineTo(0f, base); close() }, Color.White)
  }
  "startstop" -> Column(horizontalAlignment = Alignment.CenterHorizontally) {
    Text("START", color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.ExtraBold, letterSpacing = 0.5.sp)
    Box(Modifier.padding(vertical = 3.dp).size(44.dp, 1.5.dp).background(Color.White))
    Text("STOP", color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.ExtraBold, letterSpacing = 0.5.sp)
  }
  "prog" -> Icon(Icons.AutoMirrored.Rounded.List, null, Modifier.size(36.dp), tint = Color.White)
  "enter" -> Icon(Icons.AutoMirrored.Rounded.KeyboardReturn, null, Modifier.size(36.dp), tint = Color.White)
  else -> Text(k.label, Modifier.padding(horizontal = Space.xs), Color.White, autoSize = TextAutoSize.StepBased(11.sp, 18.sp), fontWeight = FontWeight.ExtraBold, maxLines = 1)
}
