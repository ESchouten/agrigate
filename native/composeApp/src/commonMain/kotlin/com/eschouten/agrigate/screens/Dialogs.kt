// The questions over a page.
package com.eschouten.agrigate.screens

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.eschouten.agrigate.ui.Choices
import com.eschouten.agrigate.ui.Confirm
import com.eschouten.agrigate.ui.Dialog
import com.eschouten.agrigate.ui.TextDialog

@Composable
fun DialogView(d: Dialog, dismiss: () -> Unit) {
  when (d) {
    is Confirm -> AlertDialog(
      dismiss,
      icon = { Icon(d.glyph.icon, null) },
      title = { Text(d.title, textAlign = TextAlign.Center) },
      text = { Text(d.body) },
      confirmButton = { Button(d.confirmed, Modifier.testTag("confirm-ok")) { Text(d.ok) } },
      dismissButton = { TextButton(dismiss, Modifier.testTag("confirm-cancel")) { Text(d.cancel) } },
      containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
    )
    is TextDialog -> Question(d, dismiss)
    is Choices -> AlertDialog(
      dismiss,
      title = { Text(d.title) },
      text = {
        Column(Modifier.verticalScroll(rememberScrollState())) {
          for (choice in d.choices) {
            Row(Modifier.fillMaxWidth().clickable(onClick = choice.tap).padding(vertical = 14.dp).testTag(choice.testId), verticalAlignment = Alignment.CenterVertically) {
              Text(choice.label, Modifier.weight(1f), fontSize = 16.sp)
              if (choice.selected) Icon(Icons.Rounded.Check, null, tint = MaterialTheme.colorScheme.primary)
            }
          }
        }
      },
      confirmButton = {},
      containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
    )
  }
}

/** A text to type; the keyboard is there at once. */
@Composable
private fun Question(d: TextDialog, dismiss: () -> Unit) {
  var text by remember { mutableStateOf(d.field.value) }
  val focus = remember { FocusRequester() }
  LaunchedEffect(Unit) { focus.requestFocus() }
  AlertDialog(
    dismiss,
    title = { Text(d.title) },
    text = { FieldView(d.field.copy(label = "", changed = { text = it }), Modifier.focusRequester(focus)) { d.saved(text) } },
    confirmButton = { Button({ d.saved(text) }, Modifier.testTag("dialog-save")) { Text(d.ok) } },
    dismissButton = { TextButton(dismiss) { Text(d.cancel) } },
    containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
  )
}
