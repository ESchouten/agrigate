// A page: its top, its blocks one under the other, and the buttons that stay in view.
package com.eschouten.agrigate.screens

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.TextAutoSize
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.VerticalDivider
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eschouten.agrigate.texts.tr
import com.eschouten.agrigate.ui.Action
import com.eschouten.agrigate.ui.Block
import com.eschouten.agrigate.ui.Drawn
import com.eschouten.agrigate.ui.Empty
import com.eschouten.agrigate.ui.Fact
import com.eschouten.agrigate.ui.Field
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.Header
import com.eschouten.agrigate.ui.Note
import com.eschouten.agrigate.ui.Page
import com.eschouten.agrigate.ui.Pill
import com.eschouten.agrigate.ui.Press
import com.eschouten.agrigate.ui.Qr
import com.eschouten.agrigate.ui.Radar
import com.eschouten.agrigate.ui.Rows
import com.eschouten.agrigate.ui.Tone
import com.eschouten.agrigate.ui.Underway

/** In a wide window a page stays as wide as reads well, in the middle. */
private fun Modifier.column() = widthIn(max = 640.dp).fillMaxWidth()

@Composable
fun PageScreen(p: Page, back: () -> Unit) {
  Column(Modifier.fillMaxSize().imePadding().testTag(p.id), horizontalAlignment = Alignment.CenterHorizontally) {
    if (p.header == null) TopBar(p, back)
    Pulled(p, Modifier.weight(1f).fillMaxWidth()) {
      LazyColumn(
        Modifier.fillMaxSize(), scrolled(p), horizontalAlignment = Alignment.CenterHorizontally,
        contentPadding = PaddingValues(bottom = Space.xxl + if (p.buttons.isEmpty()) WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding() else 0.dp),
      ) {
        item(key = "top") { Spacer(Modifier.height(1.dp)) }   // who is at the top stays there: what is new above the rest is seen
        p.header?.let { item(key = "header") { HeaderView(p, it, back) } }
        if (p.progress != null) item(key = "title") { Text(p.title, Modifier.column().padding(start = Space.xl, top = Space.xl, end = Space.xl).semantics { heading() }, style = MaterialTheme.typography.headlineMedium) }
        if (p.lead.isNotEmpty()) item(key = "lead") {
          Text(p.lead, Modifier.column().padding(horizontal = Space.xl, vertical = Space.s), fontSize = 16.sp, lineHeight = 22.sp, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        for (block in p.blocks) block(block)
      }
    }
    if (p.buttons.isNotEmpty()) Buttons(p.buttons)
  }
}

/** The list of the page: it goes to where the page asks for it. */
@Composable
private fun scrolled(p: Page): LazyListState {
  val list = rememberLazyListState()
  var done by rememberSaveable { mutableIntStateOf(p.scroll?.id ?: 0) }
  LaunchedEffect(p.scroll?.id) {
    val scroll = p.scroll?.takeIf { it.id != done } ?: return@LaunchedEffect
    done = scroll.id
    val above = 1 + listOfNotNull(p.header, p.progress, p.lead.ifEmpty { null }).size   // "top", and what is there of the others before the blocks
    list.animateScrollToItem(above + p.blocks.take(scroll.to).sumOf { it.items })
  }
  return list
}

/** How many of the list it is, below. */
private val Block.items get() = if (this is Rows) 1 + rows.size + (if (footer.isEmpty()) 0 else 1) else 1

private fun LazyListScope.block(b: Block) {
  val m = Modifier.column().padding(horizontal = Space.gutter)
  when (b) {
    is Rows -> {
      if (b.title.isNotEmpty()) item(contentType = "title") { SectionTitle(b.title, b.action, m) } else item(contentType = "space") { Spacer(Modifier.height(Space.l)) }
      if (b.cards) itemsIndexed(b.rows, contentType = { _, _ -> "card" }) { i, r -> CardView(r, m.padding(top = if (i == 0) 0.dp else Space.m)) }
      else itemsIndexed(b.rows, contentType = { _, _ -> "row" }) { i, r -> RowView(r, i == 0, i == b.rows.lastIndex, m) }
      if (b.footer.isNotEmpty()) item(contentType = "footer") {
        if (b.rows.isEmpty()) NoteView(Note(Glyph.Visibility, b.footer), m)
        else Text(b.footer, m.padding(start = Space.xs, end = Space.xs, top = Space.s), color = MaterialTheme.colorScheme.onSurfaceVariant, fontSize = 13.sp, lineHeight = 18.sp)
      }
    }
    is Field -> item(key = b.testId) { FieldView(b, m.padding(top = Space.m)) }
    is Note -> item { NoteView(b, m.padding(top = Space.l)) }
    is Empty -> item { EmptyView(b, m) }
    is Underway -> item { UnderwayView(b, m.padding(top = Space.xl)) }
    is Radar -> item(key = "radar") { RadarView(b, m) }
    is Press -> item { ActionButton(b.action, m.padding(top = Space.xl)) }
    is Drawn -> item { DrawingView(b.drawing, b.says, m.padding(top = Space.l).testTag(b.testId)) }
    is Qr -> item { QrView(b, m.padding(top = Space.l)) }
  }
}

/** The one to press at the right, over what is left. */
@Composable
private fun Buttons(buttons: List<Action>) {
  Row(Modifier.column().padding(start = Space.xl, top = Space.m, end = Space.xl, bottom = Space.xl).navigationBarsPadding(), verticalAlignment = Alignment.CenterVertically) {
    for (a in buttons.filter { !it.primary }) {
      TextButton(a.tap, Modifier.testTag(a.testId), a.enabled) { Text(a.label, fontWeight = FontWeight.Bold) }
      Spacer(Modifier.width(Space.m))
    }
    for (a in buttons.filter { it.primary }) ActionButton(a, Modifier.weight(1f))
  }
}

/** Pulled down it reads again; the circle turns only for who pulled. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun Pulled(p: Page, modifier: Modifier, content: @Composable () -> Unit) {
  val refresh = p.refresh ?: return Box(modifier) { content() }
  var pulled by remember { mutableStateOf(false) }
  PullToRefreshBox(pulled && refresh.busy, { pulled = true; refresh.start() }, modifier) { content() }
}

// ---- the top ----

@Composable
private fun Tools(tools: List<Action>) = tools.forEach { a ->
  IconButton(a.tap, Modifier.testTag(a.testId), a.enabled) { a.glyph?.let { Icon(it.icon, a.label) } }
}

@Composable
private fun Back(back: () -> Unit) = IconButton(back, Modifier.testTag("back")) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, tr.back) }

/** Of a page without a header: its title, or how far the steps are. */
@Composable
private fun TopBar(p: Page, back: () -> Unit) {
  Row(Modifier.column().statusBarsPadding().height(64.dp).padding(horizontal = Space.xs), verticalAlignment = Alignment.CenterVertically) {
    if (p.back) Back(back) else Spacer(Modifier.width(Space.l))
    val progress = p.progress
    if (progress == null) Text(
      p.title, Modifier.weight(1f).padding(horizontal = Space.xs).semantics { heading() },
      fontSize = 22.sp, fontWeight = FontWeight.ExtraBold, letterSpacing = (-0.3).sp, maxLines = 1, overflow = TextOverflow.Ellipsis,
    ) else {
      val value by animateFloatAsState(progress, tween(400), label = "step")
      Bar(value, Modifier.weight(1f).padding(horizontal = Space.l).height(5.dp))
    }
    Tools(p.tools)
  }
}

/** The red top of a farm or a machine, with a card of facts over its edge. */
@Composable
private fun HeaderView(p: Page, h: Header, back: () -> Unit) = Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.BottomCenter) {
  Column {
    Column(
      Modifier.fillMaxWidth().background(Brush.linearGradient(listOf(Brand.red, Brand.redDeep))).statusBarsPadding(),
      horizontalAlignment = Alignment.CenterHorizontally,
    ) {
      CompositionLocalProvider(LocalContentColor provides Color.White) { Top(p, h, back) }
    }
    if (h.facts.isNotEmpty()) Spacer(Modifier.height(52.dp))
  }
  if (h.facts.isNotEmpty()) Facts(h.facts)
}

@Composable
private fun ColumnScope.Top(p: Page, h: Header, back: () -> Unit) {
  Row(Modifier.column().padding(start = if (p.back) Space.xs else Space.gutter, top = Space.s, end = Space.s).heightIn(min = 48.dp), verticalAlignment = Alignment.CenterVertically) {
    if (p.back) Back(back) else AppLogo(26.dp, inverse = true)
    Text(p.title, Modifier.weight(1f).padding(start = if (p.back) Space.xs else 10.dp), fontSize = 15.sp, fontWeight = FontWeight.ExtraBold)
    Tools(p.tools)
  }
  Column(Modifier.column().padding(start = Space.gutter, top = Space.l, end = Space.gutter, bottom = if (h.facts.isEmpty()) Space.xl else 72.dp)) {
    Text(h.name, Modifier.semantics { heading() }, fontSize = 30.sp, fontWeight = FontWeight.ExtraBold, letterSpacing = (-0.6).sp, lineHeight = 35.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
    if (h.note.isNotEmpty()) Text(h.note, color = Color.White.copy(alpha = 0.75f), fontSize = 13.5.sp)
    Spacer(Modifier.height(Space.m))
    PillView(h.pill)
  }
}

/** How it is. What is wrong stands out: white instead of a shade of the red. */
@Composable
private fun PillView(p: Pill) {
  val wrong = p.tone == Tone.Error
  Surface(
    p.tap ?: {}, Modifier.testTag("home-pill"), enabled = p.tap != null, shape = CircleShape,
    color = if (wrong) Color.White else Color.White.copy(alpha = 0.16f), contentColor = if (wrong) Brand.red else Color.White,
  ) {
    Row(Modifier.padding(start = 11.dp, top = 6.dp, end = 12.dp, bottom = 6.dp), verticalAlignment = Alignment.CenterVertically) {
      when {
        p.busy -> CircularProgressIndicator(Modifier.size(12.dp), color = Color.White, strokeWidth = 2.dp)
        wrong -> Icon(Glyph.Error.icon, null, Modifier.size(15.dp))
        else -> Dot(when (p.tone) { Tone.Ok -> Color(0xFF7EF0A6); Tone.Warn -> Color(0xFFFFD27A); else -> Color.White.copy(alpha = 0.6f) })
      }
      Text(p.text, Modifier.padding(start = Space.s).weight(1f, fill = false), fontSize = 13.5.sp, fontWeight = FontWeight.SemiBold)
      if (p.tap != null) Icon(Glyph.Refresh.icon, tr.refreshAll, Modifier.padding(start = 6.dp).size(15.dp))
    }
  }
}

@Composable
private fun Facts(facts: List<Fact>) {
  val c = MaterialTheme.colorScheme
  val shape = RoundedCornerShape(Radii.l)
  Surface(
    Modifier.column().padding(horizontal = Space.gutter).shadow(24.dp, shape, ambientColor = Color.Black.copy(alpha = 0.08f), spotColor = Color.Black.copy(alpha = 0.08f)),
    shape, c.surfaceContainerLow,
  ) {
    Row(Modifier.height(IntrinsicSize.Min).heightIn(min = 92.dp)) {   // large text: it grows with it
      facts.forEachIndexed { i, f ->
        if (i > 0) VerticalDivider(Modifier.padding(vertical = 20.dp), color = c.outlineVariant)
        FactView(f, Modifier.weight(1f))
      }
    }
  }
}

@Composable
private fun FactView(f: Fact, modifier: Modifier) {
  val c = MaterialTheme.colorScheme
  Column(
    modifier.fillMaxHeight().clickable(f.tap != null) { f.tap?.invoke() }.padding(horizontal = Space.s, vertical = Space.m).testTag(f.testId),
    verticalArrangement = Arrangement.Center, horizontalAlignment = Alignment.CenterHorizontally,
  ) {
    Text(f.label, color = c.onSurfaceVariant, autoSize = TextAutoSize.StepBased(8.sp, 12.5.sp), maxLines = 1)
    Row(Modifier.padding(top = 6.dp), verticalAlignment = Alignment.CenterVertically) {
      f.tone?.let {
        Dot(toneColors(it).first)
        Spacer(Modifier.width(6.dp))
      }
      Text(f.value, Modifier.weight(1f, fill = false), autoSize = TextAutoSize.StepBased(11.sp, 20.sp), fontWeight = FontWeight.ExtraBold, letterSpacing = (-0.3).sp, maxLines = 1, style = tabular)
      if (f.tap != null) Icon(Icons.Rounded.ChevronRight, null, Modifier.size(18.dp), tint = c.onSurfaceVariant)
    }
  }
}
