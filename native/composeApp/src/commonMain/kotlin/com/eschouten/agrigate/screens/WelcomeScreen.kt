// The first screen of a new app.
package com.eschouten.agrigate.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eschouten.agrigate.ui.Welcome

@Composable
fun WelcomeScreen(w: Welcome) = Box(
  Modifier.fillMaxSize().background(Brush.verticalGradient(listOf(Brand.red, Brand.redDeep))).testTag("welcome"), contentAlignment = Alignment.TopCenter,
) {
  Column(Modifier.widthIn(max = 520.dp).fillMaxSize().safeDrawingPadding()) {
    val scroll = rememberScrollState()
    Box(Modifier.weight(1f)) {
      Column(Modifier.fillMaxSize().verticalScroll(scroll).padding(start = 28.dp, end = 28.dp, top = 56.dp, bottom = Space.xl)) {
        AppLogo(72.dp, inverse = true)
        Text(w.title, Modifier.padding(top = Space.xl), Color.White, fontSize = 34.sp, fontWeight = FontWeight.ExtraBold, lineHeight = 38.sp, letterSpacing = (-0.8).sp)
        Text(w.lead, Modifier.padding(top = Space.m, bottom = 40.dp), Color.White.copy(alpha = 0.85f), fontSize = 16.sp, lineHeight = 22.sp)
        for (f in w.features) Row(Modifier.padding(bottom = Space.xl)) {
          Box(Modifier.size(44.dp).clip(RoundedCornerShape(Radii.m)).background(Color.White.copy(alpha = 0.14f)), contentAlignment = Alignment.Center) {
            f.glyph?.let { Icon(it.icon, null, tint = Color.White) }
          }
          Spacer(Modifier.width(Space.l))
          Column(Modifier.weight(1f)) {
            Text(f.title, color = Color.White, fontWeight = FontWeight.ExtraBold, fontSize = 16.sp)
            Text(f.subtitle, Modifier.padding(top = 3.dp), Color.White.copy(alpha = 0.82f), fontSize = 14.5.sp, lineHeight = 20.sp)
          }
        }
        Text(w.disclaimer, color = Color.White.copy(alpha = 0.65f), fontSize = 12.5.sp, lineHeight = 17.sp)
      }
      // more below (large text): it fades out above the button instead of running under it
      if (scroll.canScrollForward) Box(Modifier.align(Alignment.BottomCenter).fillMaxWidth().height(36.dp).background(Brush.verticalGradient(listOf(Color.Transparent, Brand.redDeep))))
    }
    Button(
      w.start.tap, Modifier.padding(start = 28.dp, end = 28.dp, top = Space.s, bottom = Space.xl).fillMaxWidth().heightIn(min = 54.dp).testTag(w.start.testId),
      shape = RoundedCornerShape(Radii.m), colors = ButtonDefaults.buttonColors(containerColor = Color.White, contentColor = Brand.red),
    ) { Text(w.start.label, fontSize = 16.sp, fontWeight = FontWeight.Bold) }
  }
}
