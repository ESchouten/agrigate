package com.eschouten.agrigate.app

import kotlinx.serialization.json.Json
import java.io.File
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.Files
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING
import java.nio.file.attribute.PosixFileAttributeView
import java.nio.file.attribute.PosixFilePermissions

/** Desktop: one JSON file, by default settings.json in [FOLDER]. Saved through a
 *  .tmp next to it that replaces the file (File.renameTo cannot replace a file on Windows). */
class FileStore(private val file: File = File(FOLDER, "settings.json")) : Store {
  private val map: MutableMap<String, String> =
    runCatching { Json.decodeFromString<Map<String, String>>(file.readText()) }.getOrDefault(emptyMap()).toMutableMap()

  @Synchronized override fun getString(key: String): String? = map[key]

  @Synchronized override fun putString(key: String, value: String?) {
    if (value == null) map.remove(key) else map[key] = value
    write(file, Json.encodeToString(map))
  }

  /** Next to it, in a folder of its driver's. */
  override fun getFile(name: String): String? = runCatching { beside(name).readText() }.getOrNull()

  @Synchronized override fun putFile(name: String, text: String?) {
    if (text != null) return write(beside(name), text)
    val old = beside(name)
    if (old.delete()) old.parentFile.delete()   // the folder: only when nothing else is in it
  }

  private fun beside(name: String) = File(file.absoluteFile.parentFile, name)

  private fun write(file: File, text: String) {
    file.parentFile?.mkdirs()
    val tmp = File(file.path + ".tmp")
    tmp.writeText(text)
    try {
      Files.move(tmp.toPath(), file.toPath(), REPLACE_EXISTING, ATOMIC_MOVE)
    } catch (e: AtomicMoveNotSupportedException) {
      Files.move(tmp.toPath(), file.toPath(), REPLACE_EXISTING)
    }
  }

  companion object {
    /** What the app keeps on a computer. */
    val FOLDER by lazy { folder(File(System.getProperty("user.home"))) }

    /** Passwords are in it: other users of the computer cannot read it (on Windows no user's folder can be). */
    internal fun folder(home: File) = File(home, ".config/agrigate").apply {
      mkdirs()
      runCatching { Files.getFileAttributeView(toPath(), PosixFileAttributeView::class.java)?.setPermissions(PosixFilePermissions.fromString("rwx------")) }
    }
  }
}
