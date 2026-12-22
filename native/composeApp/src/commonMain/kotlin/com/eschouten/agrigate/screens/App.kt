// The app in Compose (Android, desktop, web page): draws what ui/Shell.kt says there is to see, and
// decides nothing. A page is drawn block by block (PageScreen.kt, Blocks.kt).
package com.eschouten.agrigate.screens

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Snackbar
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.VerticalDivider
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.eschouten.agrigate.ui.Display
import com.eschouten.agrigate.ui.Shell

private data class Place(val key: String, val depth: Int)

@Composable
fun App(shell: Shell, dark: Boolean = isSystemInDarkTheme()) = AppTheme(dark) {
  val now by shell.display.collectAsState()
  Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.surface) {
    BoxWithConstraints(Modifier.fillMaxSize()) {
      val back: () -> Unit = { shell.back() }
      val first = now.first ?: now.page?.takeIf { now.depth == 0 }
      if (maxWidth >= 840.dp && first != null) Row {
        Box(Modifier.width(400.dp)) { PageScreen(first, back) }
        VerticalDivider(color = MaterialTheme.colorScheme.outlineVariant)
        Screens(now, beside = true, back)
      } else Screens(now, beside = false, back)
      RouteSheet(now.sheet)
      now.dialog?.let { DialogView(it, shell::dismiss) }
      Toasts(now, Modifier.align(Alignment.BottomCenter))
    }
  }
}

/** One slides over the other, and the one that goes stays as it was. A screen that somebody comes back to
 *  is scrolled as they left it, one that is opened starts at the top. [beside]: the first screen has a place
 *  of its own. */
@Composable
private fun Screens(now: Display, beside: Boolean, back: () -> Unit) {
  val place = Place(now.key, now.depth)
  val kept = rememberSaveableStateHolder()
  val before = remember { arrayOf(place) }
  if (before[0] != place) {
    if (place.depth > before[0].depth) kept.removeState(place.key)
    before[0] = place
  }
  AnimatedContent(
    place,
    transitionSpec = {
      if (targetState.depth >= initialState.depth) (slideInHorizontally { it / 3 } + fadeIn()) togetherWith fadeOut()
      else fadeIn() togetherWith (slideOutHorizontally { it / 3 } + fadeOut())
    },
    label = "screens",
  ) { of ->
    val last = remember { arrayOf(now) }
    if (now.key == of.key) last[0] = now
    kept.SaveableStateProvider(of.key) {
      val d = last[0]
      if (beside && d.depth == 0) Box(Modifier.fillMaxSize().alpha(0.12f), contentAlignment = Alignment.Center) { AppLogo(120.dp) }
      else d.page?.let { PageScreen(it, back) }
      d.welcome?.let { WelcomeScreen(it) }
      d.panel?.let { PanelScreen(it, back) }
    }
  }
}

@Composable
private fun Toasts(now: Display, modifier: Modifier) {
  val host = remember { SnackbarHostState() }
  val toast = now.toast
  LaunchedEffect(toast?.id) { if (toast != null) host.showSnackbar(toast.text) }
  SnackbarHost(host, modifier.safeDrawingPadding().padding(Space.l)) { shown ->
    Snackbar(
      Modifier.testTag("toast"), shape = MaterialTheme.shapes.small,
      containerColor = MaterialTheme.colorScheme.inverseSurface, contentColor = MaterialTheme.colorScheme.inverseOnSurface,
    ) { Text(shown.visuals.message, fontWeight = FontWeight.SemiBold) }
  }
}
