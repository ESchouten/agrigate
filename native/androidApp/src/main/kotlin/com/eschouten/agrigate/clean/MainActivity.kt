package com.eschouten.agrigate.clean

import android.Manifest
import android.content.Intent
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.addCallback
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.lifecycle.lifecycleScope
import com.eschouten.agrigate.screens.App
import com.eschouten.agrigate.ui.Shell
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
  private val app get() = application as AgrigateApp
  private lateinit var shell: Shell
  private val permissions = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { app.bluetoothAsked?.complete(Unit) }

  fun askBluetooth() = permissions.launch(
    if (Build.VERSION.SDK_INT >= 31) arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
    else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION),
  )

  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)
    app.activity = this
    shell = app.shell(intent.getStringExtra("demo"))
    onBackPressedDispatcher.addCallback(this) { if (!shell.back()) moveTaskToBack(true) }
    lifecycleScope.launch {
      shell.display.map { it.welcome != null || it.page?.header != null }.distinctUntilChanged().collect(::statusBar)
    }
    setContent { App(shell) }
    if (savedInstanceState == null) open(intent)
  }

  /** The clock and its neighbours stay white over a red header, at night too. */
  private fun statusBar(red: Boolean) =
    enableEdgeToEdge(if (red) SystemBarStyle.dark(Color.TRANSPARENT) else SystemBarStyle.auto(Color.TRANSPARENT, Color.TRANSPARENT))

  override fun onNewIntent(intent: Intent) {
    super.onNewIntent(intent)
    open(intent)
  }

  /** A agrigate-clean://add link: a QR code the camera saw. */
  private fun open(intent: Intent) {
    val link = intent.dataString ?: return
    lifecycleScope.launch { shell.openLink(link) }
  }

  override fun onStart() {
    super.onStart()
    shell.front(true)
  }

  override fun onStop() {
    shell.front(false)
    super.onStop()
  }

  override fun onDestroy() {
    if (app.activity == this) app.activity = null
    super.onDestroy()
  }
}
