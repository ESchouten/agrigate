// The computer the desktop app runs on: its files and USB traffic (on Windows, for a farm program that runs on
// it), the rights that takes, and starting the app when the user signs in.
package com.eschouten.agrigate.host

import com.eschouten.agrigate.link.Line
import com.eschouten.agrigate.link.UsbPcapLine
import com.eschouten.agrigate.texts.tr
import java.io.File
import java.nio.file.Files
import java.util.Base64

object ThisComputer : Computer {
  private val system = System.getProperty("os.name").lowercase()
  val windows = system.startsWith("windows")
  private val mac = system.startsWith("mac")

  /** The installed program; null when it runs from a build. */
  val program: String? = System.getProperty("jpackage.app-path")

  /** Does [command]; how it ended, and what it said. */
  internal fun run(vararg command: String): Pair<Int, String> {
    val running = ProcessBuilder(*command).redirectErrorStream(true).start()
    running.outputStream.close()
    val said = running.inputStream.readBytes().decodeToString()
    return running.waitFor() to said
  }

  private fun powershell(script: String): Boolean {
    val whole = "\$ErrorActionPreference = 'Stop'\n$script".toByteArray(Charsets.UTF_16LE)
    return run("powershell", "-NoProfile", "-NonInteractive", "-EncodedCommand", Base64.getEncoder().encodeToString(whole)).first == 0
  }

  private fun quoted(text: String) = "'" + text.replace("'", "''") + "'"

  // ---- what is on it ----

  override fun reaches(over: String) = windows && (over == "file" || over == "usbpcap")

  override fun usb(hub: String): Line = UsbPcapLine(hub)

  /** On Windows a snapshot of it: the program that keeps the file has it open. */
  override fun read(address: String, file: String): ByteArray {
    val name = file.substringAfterLast('\\')
    val places = if (address.isEmpty()) File.listRoots().map { File(it, file) } else listOf(File(address), File(address, name))
    val path = places.firstOrNull { it.isFile } ?: error(tr.fileNotFound(name, address))
    if (!windows) return path.readBytes()
    val folder = Files.createTempDirectory("agrigate").toFile()
    try {
      val copy = File(folder, name)
      val (ended, said) = run("esentutl", "/y", "/vss", path.path, "/d", copy.path)
      if (ended != 0 || !copy.isFile) error(tr.noSnapshot(path.path, said.split(Regex("\\s+")).joinToString(" ").trim().takeLast(300)))
      return copy.readBytes()
    } finally {
      folder.deleteRecursively()
    }
  }

  // ---- an administrator, on Windows ----

  /** Windows' word for a program that runs with those rights: its integrity is high. */
  override val administrator by lazy { !windows || "S-1-16-12288" in run("whoami", "/groups").second }

  /** Starts the app again with those rights, for which Windows asks; false when that was refused. The new one
   *  waits for this one to end ([waited]). */
  fun again(vararg words: String): Boolean {
    val list = (listOf(AFTER, "${ProcessHandle.current().pid()}") + words).joinToString(",", transform = ::quoted)
    return program != null && powershell("Start-Process -FilePath ${quoted(program)} -ArgumentList $list -Verb RunAs")
  }

  /** First of all: until the one that started this one has ended, and with it has let go of its settings and machines. */
  fun waited(args: Array<String>) {
    val before = args.getOrNull(args.indexOf(AFTER) + 1)?.toLongOrNull() ?: return
    ProcessHandle.of(before).ifPresent { it.onExit().get() }
  }

  private const val AFTER = "--after"

  // ---- when the user signs in ----

  /** Has the app start with [HIDDEN] when the user signs in, or no more. On Windows it is among the user's own
   *  programs to start; as an administrator it is a task of the scheduler, as from that list Windows starts none
   *  with those rights. */
  fun startAtSignIn(on: Boolean) {
    val program = program ?: return
    val home = System.getProperty("user.home")
    when {
      windows -> {
        val there = (if (administrator) run("schtasks", "/query", "/tn", NAME) else run("reg", "query", RUN, "/v", NAME)).first == 0
        if (!there || !on) powershell(signIn(if (on) program else null))
      }
      // the app's bundle, not the program in it: what a Mac allowed is the bundle's
      mac -> entry(File(home, "Library/LaunchAgents/com.eschouten.agrigate.plist"), """
        <?xml version="1.0" encoding="UTF-8"?>
        <!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
        <plist version="1.0"><dict>
          <key>Label</key><string>com.eschouten.agrigate</string>
          <key>ProgramArguments</key><array>
            <string>/usr/bin/open</string><string>-g</string><string>${program.substringBefore(".app/")}.app</string><string>--args</string><string>$HIDDEN</string>
          </array>
          <key>RunAtLoad</key><true/>
        </dict></plist>
      """.takeIf { on })
      else -> entry(File(home, ".config/autostart/agrigate.desktop"), """
        [Desktop Entry]
        Type=Application
        Name=$NAME
        Exec="$program" $HIDDEN
      """.takeIf { on })
    }
  }

  /** Windows: takes [name] off what starts when the user signs in. */
  fun notAtSignIn(name: String) = windows && powershell(notAnyMore(name))

  private fun entry(file: File, text: String?) {
    if (text == null) file.delete()
    else file.apply { parentFile.mkdirs() }.writeText(text.trimIndent().trim() + "\n")
  }

  private fun notAnyMore(name: String) = """
    Remove-ItemProperty 'Registry::$RUN' '$name' -ErrorAction SilentlyContinue
    Unregister-ScheduledTask '$name' -Confirm:${'$'}false -ErrorAction SilentlyContinue
  """

  /** The scheduler's defaults stop a task after three days, and on a battery. */
  private fun signIn(program: String?) = notAnyMore(NAME) + when {
    program == null -> ""
    administrator -> """
    Register-ScheduledTask -Force -TaskName '$NAME' -Action (New-ScheduledTaskAction -Execute ${quoted(program)} -Argument '$HIDDEN') `
      -Trigger (New-ScheduledTaskTrigger -AtLogOn -User ${'$'}env:USERNAME) `
      -Principal (New-ScheduledTaskPrincipal -UserId ${'$'}env:USERNAME -LogonType Interactive -RunLevel Highest) `
      -Settings (New-ScheduledTaskSettingsSet -ExecutionTimeLimit 0 -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries)
    """
    else -> """
    if (!(Test-Path 'Registry::$RUN')) { New-Item 'Registry::$RUN' -Force | Out-Null }
    Set-ItemProperty 'Registry::$RUN' '$NAME' ${quoted("\"$program\" $HIDDEN")}
    """
  }

  /** Started without its window. */
  const val HIDDEN = "--hidden"
  private const val NAME = "Agrigate"
  private const val RUN = """HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run"""
}
