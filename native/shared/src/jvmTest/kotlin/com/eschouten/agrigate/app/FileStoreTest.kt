package com.eschouten.agrigate.app

import java.io.File
import java.nio.file.Files
import java.nio.file.attribute.PosixFileAttributeView
import java.nio.file.attribute.PosixFilePermissions
import kotlin.test.Test
import kotlin.test.assertEquals

class FileStoreTest {
  private fun dir() = Files.createTempDirectory("filestore").toFile()

  @Test fun everySaveReplacesTheFile() {
    val f = File(dir(), "settings.json")
    FileStore(f).apply {
      putString("a", "1")
      putString("b", "2")   // the second save once got lost on Windows
      putString("a", null)
    }
    val back = FileStore(f)
    assertEquals(null, back.getString("a"))
    assertEquals("2", back.getString("b"))
    assertEquals(false, File(f.path + ".tmp").exists())
  }

  @Test fun onlyItsUserReadsTheFolder() {
    val home = dir()
    File(home, ".config/agrigate").mkdirs()   // one that is there already, too
    val view = Files.getFileAttributeView(FileStore.folder(home).toPath(), PosixFileAttributeView::class.java) ?: return   // Windows
    assertEquals("rwx------", PosixFilePermissions.toString(view.readAttributes().permissions()))
  }
}
