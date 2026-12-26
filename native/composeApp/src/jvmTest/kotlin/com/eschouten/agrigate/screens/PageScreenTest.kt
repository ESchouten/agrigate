@file:OptIn(ExperimentalTestApi::class)

package com.eschouten.agrigate.screens

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.ExperimentalTestApi
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.v2.runDesktopComposeUiTest
import com.eschouten.agrigate.ui.Field
import com.eschouten.agrigate.ui.Glyph
import com.eschouten.agrigate.ui.Note
import com.eschouten.agrigate.ui.Page
import com.eschouten.agrigate.ui.Row
import com.eschouten.agrigate.ui.Rows
import kotlin.test.Test

class PageScreenTest {
  /** What goes wrong while somebody looks comes above the rest, where they see it. */
  @Test fun aNoteThatComesLaterIsSeen() = runDesktopComposeUiTest(412, 400) {
    val log = listOf(Field("search", "Search", "", Field.Kind.Search), Rows("Today", List(50) { Row("$it", "Line $it") }))
    var page by mutableStateOf(Page("log", "Log", log))
    setContent { PageScreen(page) {} }
    onNodeWithText("Line 1").assertIsDisplayed()
    page = page.copy(blocks = listOf(Note(Glyph.Error, "Crashed")) + log)
    onNodeWithText("Crashed").assertIsDisplayed()
  }
}
