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
import androidx.compose.ui.graphics.vector.ImageVector
import com.eschouten.agrigate.ui.Glyph

val Glyph.icon: ImageVector
  get() = when (this) {
    Glyph.App, Glyph.Play -> Icons.Rounded.PlayArrow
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
