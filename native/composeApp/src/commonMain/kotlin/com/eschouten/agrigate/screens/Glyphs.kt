// The Glyph words as Material icons (iOS: SF Symbols in Glyphs.swift).
package com.eschouten.agrigate.screens

import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.BluetoothSearching
import androidx.compose.material.icons.outlined.Badge
import androidx.compose.material.icons.outlined.DeleteOutline
import androidx.compose.material.icons.outlined.Dns
import androidx.compose.material.icons.outlined.ErrorOutline
import androidx.compose.material.icons.outlined.Lock
import androidx.compose.material.icons.outlined.Map
import androidx.compose.material.icons.outlined.Pending
import androidx.compose.material.icons.outlined.Science
import androidx.compose.material.icons.outlined.Settings
import androidx.compose.material.icons.outlined.SmartToy
import androidx.compose.material.icons.outlined.TouchApp
import androidx.compose.material.icons.outlined.VerifiedUser
import androidx.compose.material.icons.outlined.Visibility
import androidx.compose.material.icons.outlined.WarningAmber
import androidx.compose.material.icons.outlined.WaterDrop
import androidx.compose.material.icons.outlined.Widgets
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.ArrowDownward
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.Bluetooth
import androidx.compose.material.icons.rounded.BluetoothDisabled
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Computer
import androidx.compose.material.icons.rounded.Dialpad
import androidx.compose.material.icons.rounded.Fence
import androidx.compose.material.icons.rounded.History
import androidx.compose.material.icons.rounded.Pets
import androidx.compose.material.icons.rounded.PhoneAndroid
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Share
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material.icons.rounded.Translate
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.addPathNodes
import androidx.compose.ui.unit.dp
import com.eschouten.agrigate.ui.Glyph

/** The app's mark, in its place on a tile of 100 by 100. The same path: androidApp's cow.xml, iosApp's cow.svg, docs/install. */
val Cow: ImageVector = ImageVector.Builder("Cow", 100.dp, 100.dp, 100f, 100f).addPath(
  addPathNodes(
    "M50,28.2c2.36,0 4.57,0.14 6.59,0.47c8.27,-0.24 15.03,-4.15 15.49,-13.91c6.24,7.2 3.84,16.8 -4.8,21.12c7.06,-4.35 16.31,-4.39 23.04,1.45c-3.64,8.18 -12.43,12.49 -22.73,10.07c-0.58,4.24 -1.71,8.5 -2.71,12.49c2.88,3.84 4.32,7.68 3.84,12c-0.96,8.16 -8.64,13.44 -18.72,13.44s-17.76,-5.28 -18.72,-13.44c-0.48,-4.32 0.96,-8.16 3.84,-12c-1,-3.99 -2.13,-8.25 -2.71,-12.49c-10.3,2.42 -19.09,-1.89 -22.73,-10.07c6.73,-5.84 15.98,-5.8 23.04,-1.45c-8.64,-4.32 -11.04,-13.92 -4.8,-21.12c0.46,9.76 7.22,13.67 15.49,13.91c2.02,-0.33 4.23,-0.47 6.59,-0.47z" +
      "M37.71,50.28a3.65,4.13 0 1,0 7.3,0a3.65,4.13 0 1,0 -7.3,0zM54.99,50.28a3.65,4.13 0 1,0 7.3,0a3.65,4.13 0 1,0 -7.3,0zM40.11,72.84a3.17,3.74 0 1,0 6.34,0a3.17,3.74 0 1,0 -6.34,0zM53.55,72.84a3.17,3.74 0 1,0 6.34,0a3.17,3.74 0 1,0 -6.34,0z", // eyes and nostrils
  ),
  fill = SolidColor(Color.Black),
).build()

val Glyph.icon: ImageVector
  get() = when (this) {
    Glyph.Play -> Icons.Rounded.PlayArrow
    Glyph.Check -> Icons.Rounded.Check
    Glyph.Stop -> Icons.Rounded.Stop
    Glyph.Science -> Icons.Outlined.Science
    Glyph.BluetoothOff -> Icons.Rounded.BluetoothDisabled
    Glyph.BluetoothSearching -> Icons.AutoMirrored.Rounded.BluetoothSearching
    Glyph.Bluetooth -> Icons.Rounded.Bluetooth
    Glyph.Lock -> Icons.Outlined.Lock
    Glyph.Pending -> Icons.Outlined.Pending
    Glyph.Visibility -> Icons.Outlined.Visibility
    Glyph.Error -> Icons.Outlined.ErrorOutline
    Glyph.Schedule -> Icons.Rounded.Schedule
    Glyph.Shield -> Icons.Outlined.VerifiedUser
    Glyph.Touch -> Icons.Outlined.TouchApp
    Glyph.Robot -> Icons.Outlined.SmartToy
    Glyph.Add -> Icons.Rounded.Add
    Glyph.Widgets -> Icons.Outlined.Widgets
    Glyph.Translate -> Icons.Rounded.Translate
    Glyph.Logbook -> Icons.Rounded.History
    Glyph.Restart -> Icons.Rounded.RestartAlt
    Glyph.Badge -> Icons.Outlined.Badge
    Glyph.Delete -> Icons.Outlined.DeleteOutline
    Glyph.Dialpad -> Icons.Rounded.Dialpad
    Glyph.Map -> Icons.Outlined.Map
    Glyph.Phone -> Icons.Rounded.PhoneAndroid
    Glyph.Computer -> Icons.Rounded.Computer
    Glyph.Server -> Icons.Outlined.Dns
    Glyph.Refresh -> Icons.Rounded.Refresh
    Glyph.Forward -> Icons.Rounded.ArrowUpward
    Glyph.Backward -> Icons.Rounded.ArrowDownward
    Glyph.Settings -> Icons.Outlined.Settings
    Glyph.Search -> Icons.Rounded.Search
    Glyph.Animal -> Icons.Rounded.Pets
    Glyph.Milk -> Icons.Outlined.WaterDrop
    Glyph.Gate -> Icons.Rounded.Fence
    Glyph.Alarm -> Icons.Outlined.WarningAmber
    Glyph.Close -> Icons.Rounded.Close
    Glyph.Share -> Icons.Rounded.Share
  }
