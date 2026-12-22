// The sheet of one route (ui/Run.kt): slide to start, how far it is, how it ended.
package com.eschouten.agrigate.screens

import androidx.compose.animation.animateContentSize
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.animate
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.TextAutoSize
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.KeyboardDoubleArrowRight
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.SheetValue
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eschouten.agrigate.ui.Action
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.RunSheet
import kotlin.math.roundToInt

/** [now]: null when there is none; the one that was there slides away then. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun RouteSheet(now: RunSheet?) {
  var shown by remember { mutableStateOf(now) }
  if (now != null && now != shown) shown = now
  val s = shown ?: return
  val mayClose by rememberUpdatedState(now == null || now.close != null)
  val state = rememberModalBottomSheetState(skipPartiallyExpanded = true, confirmValueChange = { it != SheetValue.Hidden || mayClose })
  LaunchedEffect(now == null) {
    if (now == null) {
      state.hide()
      shown = null
    }
  }
  val haptic = LocalHapticFeedback.current
  LaunchedEffect(s.result?.title) { s.result?.let { haptic.performHapticFeedback(if (it.ok) HapticFeedbackType.Confirm else HapticFeedbackType.Reject) } }
  ModalBottomSheet(
    { s.close?.invoke() }, Modifier.testTag("run-sheet"), state,
    containerColor = MaterialTheme.colorScheme.surfaceContainerLow, shape = RoundedCornerShape(topStart = Radii.xl, topEnd = Radii.xl),
  ) {
    Column(Modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(start = Space.xl, end = Space.xl, bottom = Space.xl).navigationBarsPadding().animateContentSize()) {
      Row(Modifier.padding(bottom = Space.xl), verticalAlignment = Alignment.CenterVertically) {
        RouteBadge(s.route, 56.dp)
        Spacer(Modifier.width(Space.l))
        Column(Modifier.weight(1f)) {
          Text(s.title, style = MaterialTheme.typography.headlineSmall, maxLines = 2, overflow = TextOverflow.Ellipsis)
          Text(s.subtitle, Modifier.testTag("run-subtitle"), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
      }
      for (f in s.facts) Row(Modifier.padding(bottom = Space.m), verticalAlignment = Alignment.CenterVertically) {
        f.glyph?.let { Tile(it) }
        Spacer(Modifier.width(Space.m))
        Text(f.title, Modifier.weight(1f), fontSize = 14.5.sp, lineHeight = 20.sp)
      }
      s.slide?.let { SlideToConfirm(it, Modifier.padding(top = Space.m)) }
      s.dry?.let { DryRun(it) }
      s.progress?.let {
        UnderwayView(it, Modifier.testTag("run-progress"))
        Row(Modifier.padding(top = Space.m), verticalAlignment = Alignment.CenterVertically) {
          Icon(Glyph.Phone.icon, null, Modifier.size(16.dp), tint = MaterialTheme.colorScheme.onSurfaceVariant)
          Spacer(Modifier.width(Space.s))
          Text(s.keepOpen, fontSize = 13.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
      }
      s.result?.let { ResultView(it) }
      s.buttons.forEachIndexed { i, a -> ActionButton(a, Modifier.padding(top = if (i == 0) Space.xl else Space.s)) }
    }
  }
}

@Composable
private fun DryRun(a: Action) = TextButton(a.tap, Modifier.fillMaxWidth().padding(top = Space.s).heightIn(min = 48.dp).testTag(a.testId)) {
  a.glyph?.let { Icon(it.icon, null, Modifier.size(20.dp)) }
  Spacer(Modifier.width(Space.s))
  Text(a.label, fontWeight = FontWeight.Bold)
}

@Composable
private fun ResultView(r: RunSheet.Result) {
  val c = MaterialTheme.colorScheme
  val (fg, bg) = toneColors(r.tone)
  val pop = remember { Animatable(0.6f) }
  LaunchedEffect(r.title) { pop.animateTo(1f, spring(Spring.DampingRatioMediumBouncy)) }
  var details by remember { mutableStateOf(false) }
  Column(Modifier.fillMaxWidth().testTag("run-result"), horizontalAlignment = Alignment.CenterHorizontally) {
    Box(Modifier.size(84.dp).scale(pop.value).clip(CircleShape).background(bg), contentAlignment = Alignment.Center) { Icon(r.glyph.icon, null, Modifier.size(44.dp), tint = fg) }
    Text(r.title, Modifier.padding(top = Space.l).testTag("run-result-title"), textAlign = TextAlign.Center, style = MaterialTheme.typography.headlineSmall)
    Text(r.body, Modifier.padding(top = Space.s), textAlign = TextAlign.Center, color = c.onSurfaceVariant, fontSize = 15.sp, lineHeight = 21.sp)
    if (r.details.isNotEmpty()) TextButton({ details = !details }, Modifier.padding(top = Space.s).testTag("run-details")) { Text(r.details, color = c.onSurfaceVariant, fontWeight = FontWeight.Bold) }
    if (details) Column(Modifier.fillMaxWidth()) {
      for (step in r.done) StepLine(Glyph.Check.icon, LocalStatus.current.ok, step)
      if (r.stopped.isNotEmpty()) StepLine(Glyph.Close.icon, c.error, r.stopped)
      if (r.message.isNotEmpty()) Text(r.message, Modifier.padding(top = 6.dp), fontSize = 13.sp, color = c.onSurfaceVariant)
    }
  }
}

/** Dragged to the end it starts: that does not happen by accident, and this makes a robot drive. A screen
 *  reader gets a plain tap. */
@Composable
private fun SlideToConfirm(a: Action, modifier: Modifier) {
  val c = MaterialTheme.colorScheme
  val height = 64.dp
  val haptic = LocalHapticFeedback.current
  var x by remember { mutableFloatStateOf(0f) }
  var done by remember { mutableStateOf(false) }
  BoxWithConstraints(
    modifier.fillMaxWidth().height(height).semantics { role = Role.Button; contentDescription = a.label; onClick(a.label) { a.tap(); true } }.testTag(a.testId),
  ) {
    val end = with(LocalDensity.current) { (maxWidth - height).toPx() }
    val part = if (end <= 0f) 0f else (x / end).coerceIn(0f, 1f)
    Box(Modifier.matchParentSize().clip(CircleShape).background(c.primaryContainer))
    Row(Modifier.matchParentSize().padding(start = height, end = Space.l).alpha(1 - part), Arrangement.Center, Alignment.CenterVertically) {
      Text(a.label, Modifier.weight(1f, fill = false), c.onPrimaryContainer, autoSize = TextAutoSize.StepBased(10.sp, 16.sp), fontWeight = FontWeight.ExtraBold, maxLines = 1)
      Icon(Icons.Rounded.KeyboardDoubleArrowRight, null, Modifier.padding(start = 6.dp), tint = c.onPrimaryContainer.copy(alpha = 0.6f))
    }
    Box(Modifier.width(with(LocalDensity.current) { x.toDp() } + height).height(height).clip(CircleShape).background(c.primary.copy(alpha = 0.25f * part)))
    Surface(
      Modifier.offset { IntOffset(x.roundToInt(), 0) }.size(height).draggable(
        rememberDraggableState { by -> x = (x + by).coerceIn(0f, end) }, Orientation.Horizontal, enabled = !done,
        onDragStopped = {
          if (x >= end * 0.9f) {
            x = end
            done = true
            haptic.performHapticFeedback(HapticFeedbackType.LongPress)
            a.tap()
          } else animate(x, 0f, animationSpec = tween(250)) { v, _ -> x = v }
        },
      ).padding(5.dp).shadow(6.dp, CircleShape).testTag("slide-thumb"),
      CircleShape, c.primary,
    ) { Box(contentAlignment = Alignment.Center) { Icon(Icons.Rounded.PlayArrow, null, Modifier.size(30.dp), tint = c.onPrimary) } }
  }
}
